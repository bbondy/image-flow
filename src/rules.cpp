#include "rules.h"
#include "cli_ops_resolve.h"
#include "cli_parse.h"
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
} // namespace
bool applyRule(Document &doc, const Operation &op) {
    const auto &a = op.action;
    if (a != "link" && a != "unlink" && a != "assign" && a != "unassign") return false;
    const auto &p = op.params;
    auto rules = doc.rules.empty() ? Json::object() : Json::parse(doc.rules);
    auto &node = resolveNodePath(doc, p.at("path"));
    auto path = "@" + node.id();
    auto &rule = rules[path];
    if (a == "assign") {
        if (p.at("agent").size() > 256) throw std::runtime_error("Invalid agent");
        rule["owner"] = {{"agent", p.at("agent")}, {"role", p.at("role")}};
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
        if (!rule.is_object() || !rule.erase(a == "unlink" ? "link" : "owner"))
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
