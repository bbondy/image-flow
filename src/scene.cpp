#include "scene.h"
#include "cli_args.h"
#include "cli_ops_resolve.h"
#include "cli_parse.h"
#include "cli_shared.h"
#include "session.h"
#include "rules.h"
#include <iostream>
#include <nlohmann/json.hpp>

using Json = nlohmann::json;
std::vector<const LayerNode *> visibleLayers(const LayerGroup &group) {
    std::vector<const LayerNode *> layers;
    std::function<void(const LayerGroup &)> collect = [&](const LayerGroup &g) {
        for (size_t i = 0; i < g.nodeCount(); ++i) {
            auto &n = g.node(i);
            if (n.isGroup()) {
                if (n.asGroup().visible() && n.asGroup().opacity() > 0) collect(n.asGroup());
            } else if (n.asLayer().visible() && n.asLayer().opacity() > 0)
                layers.push_back(&n);
        }
    };
    collect(group);
    return layers;
}
namespace {
struct Bounds {
    int x, y, w, h;
    int count = 0;
};
Bounds bounds(const ImageBuffer &image, Bounds region) {
    int left = image.width(), top = image.height(), right = -1, bottom = -1, count = 0;
    for (int y = region.y; y < region.y + region.h; ++y)
        for (int x = region.x; x < region.x + region.w; ++x)
            if (image.getPixel(x, y).a) {
                ++count;
                left = std::min(left, x);
                top = std::min(top, y);
                right = std::max(right, x);
                bottom = std::max(bottom, y);
            }
    return {left, top, right - left + 1, bottom - top + 1, count};
}
// The histogram for each scanline stores the height of the clear run above each pixel.
// Popping a height from the stack determines the widest rectangle with that height.
Json largestEmpty(const std::vector<bool> &taken, Bounds r) {
    std::vector<int> heights(r.w + 1);
    Json best = nullptr;
    long long area = 0;
    for (int y = 0; y < r.h; ++y) {
        std::vector<int> stack;
        for (int x = 0; x <= r.w; ++x) {
            if (x < r.w) heights[x] = taken[size_t(y) * r.w + x] ? 0 : heights[x] + 1;
            while (!stack.empty() && heights[stack.back()] > heights[x]) {
                int height = heights[stack.back()];
                stack.pop_back();
                int start = stack.empty() ? 0 : stack.back() + 1;
                long long candidate = 1LL * height * (x - start);
                if (candidate > area) {
                    best = {r.x + start, r.y + y + 1 - height, x - start, height};
                    area = candidate;
                }
            }
            stack.push_back(x);
        }
    }
    return best;
}
void spatial(const Document &doc, Bounds r, const Json &opts, Json &out) {
    auto layers = visibleLayers(doc.rootGroup());
    auto &hits = out["hits"] = Json::array();
    auto &overlaps = out["overlaps"] = Json::array();
    std::vector<bool> taken(size_t(r.w) * r.h);
    std::vector<std::vector<uint64_t>> masks;
    for (auto *node : layers) {
        auto image = doc.composite(&node->asLayer());
        if (opts.contains("point")) {
            auto &p = opts.at("point");
            auto c = image.getPixel(p.at(0), p.at(1));
            if (c.a)
                hits.push_back(
                    {{"selector", "@" + node->id()}, {"creator", node->creator()}, {"alpha", c.a}});
        }
        std::vector<uint64_t> mask((taken.size() + 63) / 64);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x)
                if (image.getPixel(x + r.x, y + r.y).a) {
                    auto i = size_t(y) * r.w + x;
                    taken[i] = true;
                    mask[i / 64] |= uint64_t{1} << (i % 64);
                }
        for (size_t i = 0; i < masks.size(); ++i) {
            size_t count = 0;
            for (size_t j = 0; j < mask.size(); ++j)
                count += __builtin_popcountll(mask[j] & masks[i][j]);
            if (count)
                overlaps.push_back(
                    {{"layers", {"@" + layers[i]->id(), "@" + node->id()}}, {"pixels", count}});
        }
        masks.push_back(std::move(mask));
    }
    std::reverse(hits.begin(), hits.end());
    auto claims = opts.value("reservations", Json::array());
    for (auto &claim : claims) {
        auto [x, y, w, h] = claim.at("region").get<std::array<int, 4>>();
        for (int j = std::max(y, r.y); j < std::min(y + h, r.y + r.h); ++j)
            for (int i = std::max(x, r.x); i < std::min(x + w, r.x + r.w); ++i)
                taken[size_t(j - r.y) * r.w + i - r.x] = true;
    }
    out["reservations"] = claims;
    out["largest_empty"] = largestEmpty(taken, r);
}
template <class F> void visit(LayerNode &node, F fn) {
    if (node.isLayer())
        fn(node.asLayer());
    else
        fn(node.asGroup());
}
bool isolate(LayerGroup &group, const LayerNode *target) {
    bool found = false;
    for (size_t i = 0; i < group.nodeCount(); ++i) {
        auto &n = group.node(i);
        bool keep = &n == target || (n.isGroup() && isolate(n.asGroup(), target));
        visit(n, [&](auto &item) { item.setVisible(keep); });
        found |= keep;
    }
    return found;
}
void tint(LayerNode &node, PixelRGBA8 c) {
    if (node.isGroup()) {
        auto &group = node.asGroup();
        for (size_t i = 0; i < group.nodeCount(); ++i)
            tint(group.node(i), c);
    } else {
        auto &image = node.asLayer().image();
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x) {
                auto pixel = c;
                pixel.a = (image.getPixel(x, y).a * c.a + 127) / 255;
                image.setPixel(x, y, pixel);
            }
    }
}
std::pair<double, double> scalePair(const std::string &value) {
    if (value.find(',') != std::string::npos) return parseDoublePair(value);
    return {std::stod(value), std::stod(value)};
}
template <class T>
void animate(T &item, const Operation &op, int delay, const std::function<void(int)> &capture) {
    const auto &p = op.params;
    int frames = std::stoi(p.at("frames"));
    auto ease = p.count("ease") ? toLower(p.at("ease")) : "linear";
    auto [x, y] = parseDoublePair(p.count("translate") ? p.at("translate") : "0,0");
    auto [px, py] = parseDoublePair(p.count("pivot") ? p.at("pivot") : "0,0");
    auto [sx, sy] = scalePair(p.count("scale") ? p.at("scale") : "1");
    double angle = p.count("rotate") ? std::stod(p.at("rotate")) : 0;
    double start = item.opacity(), end = p.count("opacity") ? std::stod(p.at("opacity")) : start;
    auto base = item.transform();
    for (int i = 1; i <= frames; ++i) {
        double t = double(i) / frames;
        if (ease == "in")
            t *= t;
        else if (ease == "out")
            t = t * (2 - t);
        else if (ease == "in-out")
            t = t * t * (3 - 2 * t);
        // Translate in parent coordinates. Rotate and scale around the local pivot,
        // preserving any movement from earlier keyframes.
        Transform2D pose = Transform2D::translation(x * t, y * t) * base;
        pose.rotateDegrees(angle * t, px, py).scale(1 + (sx - 1) * t, 1 + (sy - 1) * t, px, py);
        item.transform() = pose;
        item.setOpacity(start + (end - start) * t);
        capture(delay);
    }
}
ImageBuffer thumbnailImage(ImageBuffer image, int limit) {
    int w = image.width(), h = image.height();
    double factor = std::min(1., double(limit) / std::max(w, h));
    if (factor < 1) {
        Layer preview;
        preview.image() = std::move(image);
        resizeLayer(preview, std::max(1, int(std::round(w * factor))),
                    std::max(1, int(std::round(h * factor))), ResizeFilter::BoxAverage);
        image = std::move(preview.image());
    }
    return image;
}
} // namespace

bool pixelChanged(PixelRGBA8 a, PixelRGBA8 b) {
    return a.a != b.a || (a.a && (a.r != b.r || a.g != b.g || a.b != b.b));
}

Json editFeedback(const Document &before, const Document &after, const std::string &prefix, bool images) {
    auto a = before.composite(), b = after.composite();
    int w = std::max(a.width(), b.width()), h = std::max(a.height(), b.height());
    int left = w, top = h, right = -1, bottom = -1;
    size_t count = 0;
    const int limit = images ? 1024 : 256;
    double factor = std::min(1., double(limit) / std::max(w, h));
    ImageBuffer diff(std::max(1, int(std::round(w * factor))), std::max(1, int(std::round(h * factor))));
    // Map every change into thumbnail space so even one erased pixel stays visible.
    auto scan = [&](const ImageBuffer &im, bool removed) {
        for (int y = 0; y < im.height(); ++y)
            for (int x = 0; x < im.width(); ++x) {
                if (removed && b.inBounds(x, y)) continue;
                auto c = im.getPixel(x, y);
                bool changed =
                    pixelChanged(c, removed || !a.inBounds(x, y) ? PixelRGBA8() : a.getPixel(x, y));
                int dx = int(int64_t(x) * diff.width() / w), dy = int(int64_t(y) * diff.height() / h);
                if (changed) {
                    ++count;
                    left = std::min(left, x);
                    top = std::min(top, y);
                    right = std::max(right, x);
                    bottom = std::max(bottom, y);
                    diff.setPixel(dx, dy, {255, 40, 110, 255});
                } else if (c.a && diff.getPixel(dx, dy).a == 0)
                    diff.setPixel(dx, dy, {84, 99, 120, 150});
            }
    };
    scan(b, false);
    if (a.width() > b.width() || a.height() > b.height()) scan(a, true);
    Json result = {{"changed_pixels", count}, {"bounds", nullptr}};
    if (count) result["bounds"] = {left, top, right - left + 1, bottom - top + 1};
    if (images) {
        result["proof"] = {{"before", pngBase64(thumbnailImage(std::move(a), limit))},
                           {"after", pngBase64(thumbnailImage(std::move(b), limit))}, {"diff", pngBase64(diff)}};
        return result;
    }
    if (prefix.empty()) return result;
    auto write = [&](const std::string &name, const ImageBuffer &image) {
        auto path = prefix + "-" + name + ".png";
        if (!saveCompositeByExtension(image, path)) throw std::runtime_error("Cannot save edit preview");
        result[name] = path;
    };
    write("before", thumbnailImage(std::move(a), limit));
    write("after", thumbnailImage(std::move(b), limit));
    write("diff", diff);
    return result;
}

namespace {
// Measure composition on the flattened frame. Include alpha edges and
// premultiply colors so transparent RGB data cannot skew contrast.
Json composition(const ImageBuffer &image) {
    auto edge = [](PixelRGBA8 a, PixelRGBA8 b) {
        return std::max({std::abs(a.r * a.a - b.r * b.a), std::abs(a.g * a.a - b.g * b.a),
                         std::abs(a.b * a.a - b.b * b.a), 255 * std::abs(a.a - b.a)}) /
               65025.;
    };
    double total = 0, mx = 0, my = 0;
    int w = image.width(), h = image.height();
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            auto p = image.getPixel(x, y);
            double dx = x ? edge(p, image.getPixel(x - 1, y)) : 0;
            double dy = y ? edge(p, image.getPixel(x, y - 1)) : 0;
            total += dx + dy;
            mx += dx * x + dy * (x + .5);
            my += dy * y + dx * (y + .5);
        }
    return {{"edge_density", total / (2. * w * h)},
            {"edge_center", total ? Json{mx / total / w, my / total / h} : Json(nullptr)}};
}
} // namespace

Json Session::compare(Document &doc, const Json &request, const Json &pending) const {
    auto path = request.at("path").get<std::string>();
    auto watch = request.value("watch", std::vector<std::string>{});
    auto size = request.value("size", Json(256));
    if (path.empty() || path.front() != '@' || watch.size() > 32 || !size.is_number_integer() || size < 1 ||
        size > 1024)
        throw std::runtime_error("Expected @path, up to 32 watched layers and size 1..1024");
    auto measure = [&](Document &scene) {
        auto image = scene.composite();
        auto result = composition(image);
        if (request.value("thumbnail", false))
            result["png"] = pngBase64(thumbnailImage(std::move(image), size.get<int>()));
        auto rules = checkRules(scene, false);
        auto &visible = result["visibility"] = rules.at("visibility");
        for (auto &id : watch) {
            if (id.empty() || id.front() != '@') throw std::runtime_error("Watch stable layer IDs");
            visible[id] = visibilityOf(scene, id);
        }
        result["tasks"] = rules.at("tasks");
        result["checks"] = evaluate(scene, false, pending).at("checks");
        auto board = studio(scene, pending, false);
        result["contracts"] = board.at("contracts");
        result["supply"] = board.at("supply");
        return result;
    };
    // This document is private to the request. Omit only the named subtree,
    // leaving linked objects in place and never running automatic repairs.
    Document omitted = doc;
    visit(resolveNodePath(omitted, path), [](auto &node) { node.setVisible(false); });
    return {{"path", path},
            {"with", measure(doc)},
            {"without", measure(omitted)},
            {"impact", editFeedback(doc, omitted, "")}};
}

Json inspectScene(Document &doc, const Json &options, const std::string &thumbnail) {
    auto selector = options.value("path", "/");
    if (selector != "/") isolate(doc.rootGroup(), &resolveNodePath(doc, selector));
    for (auto &id : options.value("show", std::vector<std::string>{}))
        visit(resolveNodePath(doc, id), [](auto &item) { item.setVisible(true); });
    for (auto &id : options.value("hide", std::vector<std::string>{}))
        visit(resolveNodePath(doc, id), [](auto &item) { item.setVisible(false); });
    int w = doc.width(), h = doc.height();
    Bounds region{0, 0, w, h};
    if (options.contains("region")) {
        auto r = options.at("region").get<std::vector<int>>();
        if (r.size() != 4 || r[0] < 0 || r[1] < 0 || r[2] <= 0 || r[3] <= 0 || r[0] > w - r[2] ||
            r[1] > h - r[3])
            throw std::runtime_error("Expected region x,y,width,height within canvas");
        region = {r[0], r[1], r[2], r[3]};
    }
    if (options.value("tile",false)) {
        if (thumbnail.empty() || !options.contains("region")) throw std::runtime_error("Tile needs region and thumbnail");
        auto tile = doc.compositeRegion(region.x,region.y,region.w,region.h);
        if (!saveCompositeByExtension(tile,thumbnail)) throw std::runtime_error("Cannot write tile");
        return {{"width",region.w},{"height",region.h}};
    }
    auto image = doc.composite();
    auto b = bounds(image, region);
    Json result = {{"width", w},
                   {"height", h},
                   {"path", selector},
                   {"occupied", b.count},
                   {"area", region.w * region.h},
                   {"bounds", nullptr}};
    if (b.count) result["bounds"] = {b.x, b.y, b.w, b.h};
    if (options.contains("point")) {
        auto xy = options.at("point").get<std::vector<int>>();
        if (xy.size() != 2 || !image.inBounds(xy[0], xy[1])) throw std::runtime_error("Point outside canvas");
        auto c = image.getPixel(xy[0], xy[1]);
        result["rgba"] = {c.r, c.g, c.b, c.a};
    }
    if (options.value("spatial", false)) spatial(doc, region, options, result);
    if (options.contains("against")) {
        const auto other = loadDocumentIFLOW(options.at("against").get<std::string>()).composite();
        if (other.width() != w || other.height() != h)
            throw std::runtime_error("Comparison requires equal canvases");
        double difference = 0;
        int changed = 0, occupied = 0;
        for (int y = region.y; y < region.y + region.h; ++y)
            for (int x = region.x; x < region.x + region.w; ++x) {
                auto a = image.getPixel(x, y), b = other.getPixel(x, y);
                if (!a.a && !b.a) continue;
                ++occupied;
                auto channel = [&](int l, int r) { return std::abs(l * a.a - r * b.a) / 65025.; };
                double error = std::max(
                    {channel(a.r, b.r), channel(a.g, b.g), channel(a.b, b.b), std::abs(a.a - b.a) / 255.});
                if (error > 0) ++changed;
                difference += error;
            }
        result["changed_pixels"] = changed;
        result["similarity"] = occupied ? 1. - difference / occupied : 1.;
    }
    if (options.value("crop", false)) {
        auto limit = options.value("size", 512);
        if (limit < 1 || limit > 1024) throw std::runtime_error("Expected crop size 1..1024");
        ImageBuffer tile(region.w,region.h);
        for (int y = 0; y < region.h; ++y)
            for (int x = 0; x < region.w; ++x)
                tile.setPixel(x,y,image.getPixel(region.x+x,region.y+y));
        result["png"] = pngBase64(thumbnailImage(std::move(tile),limit));
    }
    if (!thumbnail.empty()) {
        int limit = options.value("size", 256);
        if (limit < 1 || limit > 16384) throw std::runtime_error("Size must be 1..16384");
        image = thumbnailImage(std::move(image), limit);
        if (!saveCompositeByExtension(image, thumbnail)) throw std::runtime_error("Cannot write preview");
    }
    return result;
}

int runInspect(const std::vector<std::string> &args) {
    std::string path, thumbnail, v;
    if (!getFlagValue(args, "--in", path)) throw std::runtime_error("inspect requires --in");
    Json opts = Json::object();
    for (size_t i = 2; i < args.size(); i += 2) {
        auto flag = args[i];
        if (flag == "--spatial" || flag == "--tile") {
            opts[flag.substr(2)] = true;
            --i;
            continue;
        }
        if (i + 1 == args.size()) throw std::runtime_error("Missing value for " + flag);
        v = args[i + 1];
        if (flag == "--in") continue;
        if (flag == "--against")
            opts["against"] = v;
        else if (flag == "--path")
            opts["path"] = v;
        else if (flag == "--hide" || flag == "--show")
            opts[flag.substr(2)].push_back(v);
        else if (flag == "--thumbnail")
            thumbnail = v;
        else if (flag == "--size")
            opts["size"] = parseIntStrict(v, flag);
        else if (flag == "--region" || flag == "--point") {
            for (auto &n : splitByChar(v, ','))
                opts[flag.substr(2)].push_back(parseIntStrict(n, flag));
        } else
            throw std::runtime_error("Unknown inspect flag " + flag);
    }
    std::unique_ptr<Session> session;
    if (opts.value("spatial", false) &&
        std::filesystem::exists(std::filesystem::canonical(path).string() + ".history/index.json")) {
        session = std::make_unique<Session>(path);
        opts["reservations"] = session->reservations();
    }
    auto doc = loadDocumentIFLOW(path);
    std::cout << inspectScene(doc, opts, thumbnail).dump() << "\n";
    return 0;
}

bool applyScene(Document &doc, const Operation &op) {
    const auto &p = op.params;
    if (op.action == "instance" || op.action == "merge-project") {
        LayerNode node = op.action == "instance" ? resolveNodePath(doc, p.at("path"))
                                                 : LayerNode(loadDocumentIFLOW(p.at("file")).rootGroup());
        doc.assignNewIds(node, p.at("id"), op.action == "merge-project");
        visit(node, [&](auto &item) {
            item.setVisible(true);
            item.setName(p.at("id"));
            if (p.count("opacity")) item.setOpacity(std::stof(p.at("opacity")));
            if (p.count("offset")) {
                auto [x, y] = parseIntPair(p.at("offset"));
                item.setOffset(x, y);
            }
            if (p.count("rotate")) item.transform().rotateDegrees(std::stod(p.at("rotate")));
            if (p.count("scale")) {
                auto [x, y] = scalePair(p.at("scale"));
                item.transform().scale(x, y);
            }
        });
        if (p.count("tint")) tint(node, parseRGBA(p.at("tint"), true));
        auto &parent = resolveGroupPath(doc, p.count("parent") ? p.at("parent") : "/");
        parent.insertNode(parent.nodeCount(), std::move(node));
        return true;
    }
    if (op.action != "trim-canvas" && op.action != "fit-canvas") return false;
    auto b = bounds(doc.composite(), {0, 0, doc.width(), doc.height()});
    if (!b.count) throw std::runtime_error("Canvas is transparent");
    int pad = p.count("padding") ? parseIntInRange(p.at("padding"), "padding", 0, 1000000) : 0;
    int w = p.count("width") ? std::stoi(p.at("width")) : b.w + 2 * pad;
    int h = p.count("height") ? std::stoi(p.at("height")) : b.h + 2 * pad;
    if (w <= pad * 2 || h <= pad * 2) throw std::runtime_error("Padding leaves no usable space");
    double scale = std::min(double(w - 2 * pad) / b.w, double(h - 2 * pad) / b.h);
    Transform2D fit;
    fit.translate((w - b.w * scale) / 2, (h - b.h * scale) / 2).scale(scale, scale).translate(-b.x, -b.y);
    doc.resizeCanvas(w, h);
    for (size_t i = 0; i < doc.nodeCount(); ++i)
        visit(doc.node(i), [&](auto &item) {
            item.transform() =
                fit * Transform2D::translation(item.offsetX(), item.offsetY()) * item.transform();
            item.setOffset(0, 0);
        });
    return true;
}

void keyframe(Document &doc, const Operation &op, int delay, const std::function<void(int)> &capture) {
    visit(resolveNodePath(doc, op.params.at("path")), [&](auto &item) { animate(item, op, delay, capture); });
}
