#include "rules.h"
#include "cli_ops_resolve.h"
#include "cli_parse.h"
#include "cli_shared.h"
#include <climits>
#include <nlohmann/json.hpp>
#include <set>

using Json = nlohmann::json;
namespace {
double x(const Layer &l) { return l.offsetX() + l.transform().tx(); }
double y(const Layer &l) { return l.offsetY() + l.transform().ty(); }
int coordinate(double value) {
    if (!std::isfinite(value) || value < INT_MIN || value > INT_MAX)
        throw std::runtime_error("Linked offset outside range");
    return std::lround(value);
}
Transform2D parentPose(Document &doc, const std::string &path) {
    auto indices = doc.pathForId(path.substr(1));
    auto *parent = &doc.rootGroup();
    Transform2D pose;
    for (size_t i = 0; i + 1 < indices.size(); ++i) {
        parent = &parent->node(indices[i]).asGroup();
        pose *= Transform2D::translation(parent->offsetX(), parent->offsetY()) * parent->transform();
    }
    return pose;
}
void alignAnchors(Document &doc, const Json &link, const std::string &source, const std::string &target) {
    const auto &from = resolveLayerPath(doc, source);
    auto &to = resolveLayerPath(doc, target);
    const auto [u, v] = link.at("at").get<std::array<double, 2>>();
    const auto [a, b] = link.at("anchor").get<std::array<double, 2>>();
    const auto [dx, dy] = link.at("gap").get<std::array<int, 2>>();
    const auto world =
        parentPose(doc, source) * Transform2D::translation(from.offsetX(), from.offsetY()) * from.transform();
    const auto [sx, sy] = world.apply(u * from.width(), v * from.height());
    const auto parent = parentPose(doc, target);
    if (std::abs(parent.a() * parent.d() - parent.b() * parent.c()) <= 1e-12)
        throw std::runtime_error("Cannot attach through a singular parent transform");
    const auto [px, py] = parent.applyInverse(sx + dx, sy + dy);
    const auto [tx, ty] = to.transform().apply(a * to.width(), b * to.height());
    to.setOffset(coordinate(px - tx), coordinate(py - ty));
}
} // namespace
bool applyRule(Document &doc, const Operation &op) {
    const auto &a = op.action;
    if (a != "attach" && a != "protect" && a != "unprotect" && a != "link" && a != "unlink" &&
        a != "assign" && a != "unassign")
        return false;
    const auto &p = op.params;
    auto rules = doc.rules.empty() ? Json::object() : Json::parse(doc.rules);
    auto &node = resolveNodePath(doc, p.at("path"));
    auto path = "@" + node.id();
    auto &rule = rules[path];
    if (a == "protect") {
        rule["protect"] = {
            {"minimum", std::stod(p.at("minimum"))},
            {"mode", p.count("mode") ? toLower(p.at("mode")) : "strict"},
            {"axis", p.count("axis") ? toLower(p.at("axis")) : "x"},
            {"distance", p.count("distance") ? parseIntInRange(p.at("distance"), "distance", 1, 1024) : 64}};
    } else if (a == "assign") {
        if (p.at("agent").size() > 256) throw std::runtime_error("Invalid agent");
        rule["owner"] = {{"agent", p.at("agent")}, {"role", p.at("role")}};
    } else if (a == "attach") {
        const auto &source = resolveNodePath(doc, p.at("source"));
        auto at = parseDoublePair(p.count("at") ? p.at("at") : "0.5,0.5");
        auto anchor = parseDoublePair(p.count("anchor") ? p.at("anchor") : "0.5,0.5");
        auto gap = parseIntPair(p.count("gap") ? p.at("gap") : "0,0");
        rule["link"] = {{"source", "@" + source.id()}, {"at", at}, {"anchor", anchor}, {"gap", gap}};
    } else if (a == "link") {
        auto &source = resolveNodePath(doc, p.at("source"));
        auto &from = source.asLayer();
        auto &to = node.asLayer();
        auto factor = parseDoublePair(p.count("factor") ? p.at("factor") : "1,1");
        rule["link"] = {{"source", "@" + source.id()},
                        {"origin", {x(from), y(from), from.opacity()}},
                        {"base", {to.offsetX(), to.offsetY(), to.opacity()}},
                        {"factor", {factor.first, factor.second}},
                        {"light", p.count("light") ? std::stod(p.at("light")) : 0.},
                        {"opacity", p.count("opacity") ? std::stod(p.at("opacity")) : 0.}};
    } else {
        if (!rule.is_object() || !rule.erase(a == "unlink" ? "link" : a == "unprotect" ? "protect" : "owner"))
            throw std::runtime_error("Rule missing on " + path);
    }
    if (rule.empty()) rules.erase(path);
    doc.rules = rules.empty() ? "" : rules.dump();
    return true;
}

void syncRules(Document &doc) {
    if (doc.rules.empty()) return;
    auto rules = Json::parse(doc.rules);
    // Walk towards each source, then update followers from the root outwards.
    // Recompute from the recorded pose to avoid rounding drift across edits.
    std::set<std::string> done;
    for (const auto &entry : rules.items()) {
        auto path = entry.key();
        resolveNodePath(doc, path);
        std::vector<std::string> chain;
        std::set<std::string> visiting;
        while (!done.count(path) && rules.contains(path) && rules.at(path).contains("link")) {
            if (!visiting.insert(path).second) throw std::runtime_error("Cyclic link at " + path);
            chain.push_back(path);
            path = rules.at(path).at("link").at("source").get<std::string>();
        }
        while (!chain.empty()) {
            auto target = chain.back();
            chain.pop_back();
            const auto &link = rules.at(target).at("link");
            if (link.contains("at")) {
                alignAnchors(doc, link, path, target);
                done.insert(target);
                path = target;
                continue;
            }
            auto &from = resolveLayerPath(doc, path);
            auto &to = resolveLayerPath(doc, target);
            auto [ox, oy, oa] = link.at("origin").get<std::array<double, 3>>();
            auto [bx, by, ba] = link.at("base").get<std::array<double, 3>>();
            auto [fx, fy] = link.at("factor").get<std::array<double, 2>>();
            to.setOffset(coordinate(bx + (x(from) - ox) * fx), coordinate(by + (y(from) - oy) * fy));
            auto light = link.at("light").get<double>(), opacity = link.at("opacity").get<double>();
            if (light != 0 || opacity != 0) {
                auto alpha = ba + (y(from) - oy) * light + (from.opacity() - oa) * opacity;
                if (!std::isfinite(alpha)) throw std::runtime_error("Invalid linked opacity");
                to.setOpacity(std::clamp(alpha, 0., 1.));
            }
            done.insert(target);
            path = target;
        }
    }
}

namespace {
// Measure the fraction of a tile's own masked ink left on screen. Keep
// clipped samples in the denominator so cropping cannot "fix" occlusion.
double coverage(const Layer &tile, const ImageBuffer &above) {
    if (!(Transform2D::translation(-tile.transform().tx(), -tile.transform().ty()) * tile.transform())
             .isIdentity())
        throw std::runtime_error("Protected layers support translation only");
    double left = std::ceil(x(tile) - .5), top = std::ceil(y(tile) - .5);
    double total = 0, shown = 0;
    for (int j = 0; j < tile.height(); ++j)
        for (int i = 0; i < tile.width(); ++i) {
            auto ink = tile.pixelAlpha(i, j);
            total += ink;
            if (ink && left + i >= 0 && top + j >= 0 && left + i < above.width() && top + j < above.height())
                shown += ink * (255 - above.getPixel(int(left + i), int(top + j)).a) / 255.;
        }
    return total ? shown / total : 0;
}
size_t rootIndex(Document &doc, const std::string &path) {
    const auto indices = doc.pathForId(path.substr(1));
    if (indices.size() != 1) throw std::runtime_error("Protect a top-level layer");
    return indices.front();
}
std::string driver(const Json &rules, std::string path) {
    for (size_t depth = 0; rules.contains(path) && rules.at(path).contains("link"); ++depth) {
        if (depth >= rules.size()) throw std::runtime_error("Cyclic link");
        path = rules.at(path).at("link").at("source");
    }
    return path;
}
double measure(Document &doc, const std::string &path) {
    return coverage(resolveLayerPath(doc, path), doc.composite(nullptr, rootIndex(doc, path) + 1));
}
bool repair(Document &doc, const Json &rules, const std::string &path, Json &repairs) {
    const auto &p = rules.at(path).at("protect");
    auto source = driver(rules, path);
    auto &moved = resolveLayerPath(doc, source);
    auto &tile = resolveLayerPath(doc, path);
    int ox = moved.offsetX(), oy = moved.offsetY();
    auto index = rootIndex(doc, path);
    bool fixed = doc.pathForId(source.substr(1)).front() <= index;
    // A static foreground is common (a boat in front of a reflection).
    // Reuse it across trials unless a follower can change that foreground.
    for (const auto &item : rules.items())
        if (item.value().contains("link") && driver(rules, item.key()) == source &&
            doc.pathForId(item.key().substr(1)).front() > index)
            fixed = false;
    auto above = doc.composite(nullptr, index + 1);
    if (coverage(tile, above) >= p.at("minimum").get<double>()) return true;
    bool horizontal = p.at("axis") == "x";
    int limit = p.at("distance");
    if (limit < 1 || limit > 1024) throw std::runtime_error("Invalid repair distance");
    for (int d = 1; d <= limit; ++d)
        for (int sign : {-1, 1}) {
            int dx = horizontal ? sign * d : 0, dy = horizontal ? 0 : sign * d;
            moved.setOffset(coordinate(double(ox) + dx), coordinate(double(oy) + dy));
            syncRules(doc);
            if (!fixed) above = doc.composite(nullptr, index + 1);
            if (coverage(tile, above) >= p.at("minimum").get<double>()) {
                repairs.push_back({{"path", path}, {"driver", source}, {"delta", {dx, dy}}});
                return true;
            }
        }
    moved.setOffset(ox, oy);
    syncRules(doc);
    return false;
}
} // namespace
double visibilityOf(Document &doc, const std::string &path) { return measure(doc, path); }
Json checkRules(Document &doc, bool enforce) {
    Json result = {{"tasks", Json::array()}, {"repairs", Json::array()}, {"visibility", Json::object()}};
    if (doc.rules.empty()) return result;
    const auto rules = Json::parse(doc.rules);
    if (enforce)
        for (const auto &entry : rules.items()) {
            if (entry.value().contains("protect") && entry.value().at("protect").at("mode") == "repair")
                repair(doc, rules, entry.key(), result["repairs"]);
        }
    // Always check the final arrangement. One repair can occlude a peer.
    for (const auto &entry : rules.items()) {
        if (!entry.value().contains("protect")) continue;
        auto path = entry.key();
        const auto &p = entry.value().at("protect");
        double ratio = measure(doc, path);
        result["visibility"][path] = ratio;
        if (ratio >= p.at("minimum").get<double>()) continue;
        if (enforce && p.at("mode") == "strict")
            throw std::runtime_error("Visibility below minimum on " + path);
        auto task = entry.value().value(
            "owner", Json{{"agent", resolveNodePath(doc, path).creator()}, {"role", "creator"}});
        task.update({{"path", path},
                     {"driver", driver(rules, path)},
                     {"visible", ratio},
                     {"minimum", p.at("minimum")}});
        result["tasks"].push_back(task);
    }
    return result;
}
