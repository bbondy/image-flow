#include "cairo_surface.h"
#include "cli_json.h"
#include "cli_ops_resolve.h"
#include "cli_parse.h"
#include "rules.h"
#include "scene.h"
#include "session.h"
#include "shapes.h"
#include <set>

using Json = nlohmann::json;
namespace {
using Names = std::set<std::string>;
// Conservative canvas-space bounds. Curves stay within their control hull.
// Keep a one-pixel fringe for antialiasing, plus a possible miter extension.
bool nearby(const Json &shape, const Transform2D &world, const Json &area) {
    auto [x, y, w, h] = area.get<std::array<int, 4>>();
    double x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY;
    auto add = [&](double u, double v) {
        x0 = std::min(x0, u);
        y0 = std::min(y0, v);
        x1 = std::max(x1, u);
        y1 = std::max(y1, v);
    };
    auto num = [&](const char *key) { return parseDoubleStrict(shape.at(key), key); };
    auto name = shape.at("action").get<std::string>();
    bool stroke = name.find("draw-fill-") != 0;
    if (name == "draw-path") {
        CairoSurface surface(CAIRO_FORMAT_A8, 1, 1);
        svgPath(surface.get(), shape.at("d"));
        cairo_path_extents(surface.get(), &x0, &y0, &x1, &y1);
        stroke = shape.contains("stroke");
    } else if (shape.contains("points")) {
        for (auto [u, v] : parseDrawPoints(shape.at("points"), 2, name))
            add(u, v);
    } else if (shape.contains("x0")) {
        add(num("x0"), num("y0"));
        add(num("x1"), num("y1"));
        if (shape.contains("cx")) add(num("cx"), num("cy"));
        if (shape.contains("cx1")) {
            add(num("cx1"), num("cy1"));
            add(num("cx2"), num("cy2"));
        }
    } else if (shape.contains("cx")) {
        double rx = shape.contains("rx") ? num("rx") : num("radius");
        double ry = shape.contains("ry") ? num("ry") : rx;
        add(num("cx") - rx, num("cy") - ry);
        add(num("cx") + rx, num("cy") + ry);
    } else if (shape.contains("width")) {
        add(num("x"), num("y"));
        add(num("x") + num("width"), num("y") + num("height"));
    } else return true;
    double pad = 1;
    if (stroke)
        pad += (shape.contains("stroke_width") ? num("stroke_width") : 1.) *
               (shape.contains("miter_limit") ? num("miter_limit") : 10.);
    auto [u, v] = world.apply((x0 + x1) / 2, (y0 + y1) / 2);
    double a = (x1 - x0) / 2 + pad, b = (y1 - y0) / 2 + pad;
    double dx = std::abs(world.a()) * a + std::abs(world.c()) * b;
    double dy = std::abs(world.b()) * a + std::abs(world.d()) * b;
    return u + dx >= x && v + dy >= y && u - dx < x + w && v - dy < y + h;
}

bool intersects(const Json &entry, const Names &paths) {
    if (paths.count(entry.value("path", ""))) return true;
    for (auto key : {"paths", "watch"})
        for (auto &p : entry.value(key, Names{}))
            if (paths.count(p)) return true;
    return false;
}
Json inbox(const Json &log, const Json &board, const std::string &author, int after) {
    auto sub = board.at("subscriptions").value(author, Json::object());
    auto paths = sub.value("paths", Names{}), threads = sub.value("threads", Names{});
    Json messages = Json::array();
    int i = log.at("head");
    bool reset = false;
    for (; i > 0 && i != after;) {
        auto &rev = log.at("revisions").at(i);
        reset |= rev.contains("removed");
        auto e = rev.value("work", Json::object());
        bool relevant = intersects(e, paths) || threads.count(e.value("thread", "")) ||
                        e.value("mentions", Names{}).count(author) || e.value("to", "") == author;
        auto id = e.value("id", "");
        for (auto key : {"proposals", "tasks"})
            if (board.at(key).contains(id)) {
                auto &item = board.at(key).at(id);
                relevant |=
                    item.at("author") == author || item.value("owner", "") == author || intersects(item, paths);
            }
        Names changes;
        for (auto &p : rev.value("affected", Names{}))
            if (paths.count(p)) changes.insert(p);
        for (auto &op : rev.at("ops")) {
            auto path = op.value("path", "@" + op.value("id", ""));
            if (paths.count(path)) changes.insert(path);
        }
        if (relevant || !changes.empty()) {
            e.erase("ops");
            e.update({{"revision", i}, {"author", rev.at("author")}, {"changed", changes}});
            messages.push_back(e);
        }
        i = rev.at("parent");
    }
    // A stale branch cursor must not deliver obsolete messages as new work.
    reset |= after != i;
    if (reset) messages.clear();
    std::reverse(messages.begin(), messages.end());
    return {{"messages", messages}, {"reset", reset}};
}
} // namespace

Json Session::focus(Document &doc, const Json &request, Json board) const {
    auto &q = request.at("work");
    auto result = status();
    if (q.at("kind") == "inbox") {
        result.update(inbox(log, board, request.at("author"), q.value("after", 0)));
        return result;
    }
    Names paths;
    if (q.contains("path")) paths.insert(q.at("path"));
    if (q.contains("object")) {
        auto &obj = board.at("objects").at(q.at("object").get<std::string>());
        paths = obj.at("paths").get<Names>();
    }
    auto rules = doc.rules.empty() ? Json::object() : Json::parse(doc.rules);
    auto &scope = result["objects"] = Json::object();
    auto initial = paths;
    for (auto &item : board.at("objects").items()) {
        if (!intersects(item.value(), initial)) continue;
        scope[item.key()] = item.value();
        for (auto key : {"paths", "watch"})
            for (auto &p : item.value().value(key, Names{}))
                paths.insert(p);
    }
    auto related = paths;
    for (auto &item : rules.items()) {
        if (!item.value().contains("link")) continue;
        std::string source = item.value().at("link").at("source");
        if (related.count(source) || related.count(item.key())) {
            paths.insert(source);
            paths.insert(item.key());
        }
    }
    bool discover = q.at("kind") == "discover";
    if (discover) {
        auto checks = checkRules(doc, false);
        auto &ideas = result["suggestions"] = Json::array();
        for (auto &t : checks.at("tasks"))
            if (paths.empty() || intersects(t, paths))
                ideas.push_back({{"kind", "task"},
                                 {"path", t.at("path")},
                                 {"title", "Restore visibility"},
                                 {"evidence", t}});
        auto image = doc.composite();
        for (auto *n : visibleLayers(doc.rootGroup())) {
            auto path = "@" + n->id();
            if (!paths.empty() && !paths.count(path)) continue;
            auto &layer = resolveLayerPath(doc, path);
            layer.setVisible(false);
            auto without = doc.composite();
            layer.setVisible(true);
            bool different = false;
            for (int y = 0; !different && y < doc.height(); ++y)
                for (int x = 0; x < doc.width(); ++x)
                    if (pixelChanged(image.getPixel(x, y), without.getPixel(x, y))) {
                        different = true;
                        break;
                    }
            if (!different)
                ideas.push_back({{"kind", "task"},
                                 {"title", "Check for occlusion or redundant ink"},
                                 {"path", path},
                                 {"evidence", {{"changed_pixels_without", 0}}}});
        }
        result["available"] = Json::array();
        for (auto &t : board.at("tasks"))
            if (t.at("state") == "open" && (paths.empty() || intersects(t, paths)))
                result["available"].push_back(t);
        auto &open = result["available"];
        std::stable_sort(open.begin(), open.end(),
                         [](auto &a, auto &b) { return a.value("priority", 0) > b.value("priority", 0); });
        return result;
    }
    if (paths.empty() && !q.contains("region")) throw std::runtime_error("Choose a path, object or region");
    Json geometry = Json::object();
    auto document = Json::parse(documentJson(doc));
    std::function<void(const Json &)> index = [&](const Json &group) {
        for (auto &n : group.at("children")) {
            geometry[n.at("selector").get<std::string>()] = n;
            if (n.contains("children")) index(n);
        }
    };
    index(document.at("root"));
    Json options = {{"size", q.value("size", 512)}, {"crop", true}};
    if (q.contains("region")) {
        auto &region = options["region"] = q.at("region");
        if (!region.is_array() || region.size() != 4) throw std::runtime_error("Expected region x,y,w,h");
        for (auto &v : region)
            if (!v.is_number_integer() || v < 0 || v > INT_MAX)
                throw std::runtime_error("Invalid region coordinate");
        if (region.at(2) == 0 || region.at(3) == 0 || region.at(0) > doc.width() - region.at(2).get<int>() ||
            region.at(1) > doc.height() - region.at(3).get<int>())
            throw std::runtime_error("Region outside canvas");
        for (auto *n : visibleLayers(doc.rootGroup())) {
            auto path = "@" + n->id();
            auto &r = q.at("region");
            auto tile = doc.compositeRegion(r.at(0), r.at(1), r.at(2), r.at(3), &n->asLayer());
            for (int y = 0; y < tile.height() && !paths.count(path); ++y)
                for (int x = 0; x < tile.width(); ++x)
                    if (tile.getPixel(x, y).a) {
                        paths.insert(path);
                        break;
                    }
        }
    }
    if (q.value("thumbnail", false)) result["crop"] = inspectScene(doc, options, "");
    for (auto &path : paths) {
        if (!geometry.contains(path)) {
            result["missing"].push_back(path);
            continue;
        }
        auto &out = result["nodes"][path] = geometry.at(path);
        if (rules.contains(path)) out["rules"] = rules.at(path);
        auto &node = resolveNodePath(doc, path);
        if (!node.isLayer()) continue;
        auto &shapes = out["shapes"] = Json::array();
        Transform2D world;
        auto *group = &doc.rootGroup();
        for (auto i : doc.pathForId(node.id())) {
            auto &n = group->node(i);
            auto apply = [&](auto &part) {
                world *= Transform2D::translation(part.offsetX(), part.offsetY()) * part.transform();
            };
            if (n.isLayer()) apply(n.asLayer());
            else {
                group = &n.asGroup();
                apply(*group);
            }
        }
        for (auto &s : drawingCommands(node.asLayer())) {
            if (!s.contains("sid") || (q.contains("sid") && q.at("sid") != s.at("sid"))) continue;
            if (q.contains("region") && !nearby(s, world, q.at("region"))) continue;
            if (!s.contains("creator")) s["creator"] = node.creator();
            shapes.push_back(s);
        }
    }
    auto shared = studio(doc);
    if (!shared.at("direction").empty()) result["direction"] = shared.at("direction");
    for (auto &path : paths) {
        for (auto key : {"deliveries", "contracts", "intentions"})
            if (shared.at(key).contains(path)) result[key][path] = shared.at(key).at(path);
        if (!geometry.contains(path)) continue;
        auto artist = geometry.at(path).at("creator").get<std::string>();
        for (auto key : {"profiles", "reputation"})
            if (shared.at(key).contains(artist)) result[key][artist] = shared.at(key).at(artist);
    }
    auto memories = knowledge();
    for (auto &pair : memories.items()) {
        auto &m = pair.value();
        if (!m.contains("check") || intersects(m.at("check"), paths)) result["memory"][pair.key()] = m;
    }
    for (auto &item : board.at("threads").items()) {
        bool relevant = false;
        for (auto &post : item.value()) {
            relevant |= intersects(post, paths);
            if (q.contains("region") && (post.contains("point") || post.contains("region"))) {
                auto [x, y, w, h] = q.at("region").get<std::array<int, 4>>();
                auto r = post.value("region", post.value("point", Json::array()));
                if (r.size() == 2) {
                    r.push_back(1);
                    r.push_back(1);
                }
                auto [u, v, a, b] = r.get<std::array<long long, 4>>();
                relevant |= u < x + w && v < y + h && u + a > x && v + b > y;
            }
        }
        if (relevant) result["threads"][item.key()] = item.value();
    }
    for (auto &item : board.at("tasks"))
        if (intersects(item, paths)) result["tasks"].push_back(item);
    auto include = [&](const Json &p) {
        if (!intersects(p, paths)) return;
        result["reviews"].push_back({{"id", p.at("id")},
                                     {"why", p.at("why")},
                                     {"state", p.at("state")},
                                     {"reviews", p.at("reviews")},
                                     {"base", p.at("base")}});
    };
    for (auto &item : board.at("proposals")) {
        for (auto &prior : item.at("previous"))
            include(prior);
        include(item);
    }
    return result;
}
