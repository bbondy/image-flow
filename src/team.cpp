#include "cli_json.h"
#include "cli_ops_resolve.h"
#include "rules.h"
#include "scene.h"
#include "session.h"
#include <ctime>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>

using Json = nlohmann::json;
namespace {
int number(const Json &n, int max) {
    if (!n.is_number_integer() || n < 0 || n > max) throw std::runtime_error("Team parameter outside range");
    return n.get<int>();
}
std::pair<int, int> pairOf(const Json &p, int w, int h) {
    if (!p.is_array() || p.size() != 2) throw std::runtime_error("Expected a coordinate pair");
    return {number(p[0], w), number(p[1], h)};
}
struct Box {
    int x, y, w, h;
    bool intersects(const Box &b) const {
        return x < b.x + b.w && b.x < x + w && y < b.y + b.h && b.y < y + h;
    }
};
struct Choice {
    std::string id, slot, plane;
    Box box;
    int rank, score;
};
struct Plan {
    std::vector<const Choice *> chosen;
    int score = 0, rank = 0;
    bool operator<(const Plan &b) const {
        if (chosen.size() != b.chosen.size()) return chosen.size() > b.chosen.size();
        if (score != b.score) return score > b.score;
        return rank < b.rank;
    }
};
// Each slot is one design decision. Keep competing partial layouts so a
// flexible bidder can yield its preferred spot to a constrained neighbour.
Json plan(Document &doc, const Json &request, const Json &claims) {
    const auto &offers = request.at("offers");
    if (!offers.is_array() || offers.empty() || offers.size() > 64)
        throw std::runtime_error("Expected 1..64 offers");
    auto avoid = request.value("avoid", std::vector<std::string>{});
    std::vector<Box> blocked;
    for (const auto &path : avoid) {
        auto mask = doc.composite(&resolveLayerPath(doc, path));
        int x0 = doc.width(), y0 = doc.height(), x1 = -1, y1 = -1;
        for (int y = 0; y < doc.height(); ++y)
            for (int x = 0; x < doc.width(); ++x)
                if (mask.getPixel(x, y).a) {
                    x0 = std::min(x, x0);
                    y0 = std::min(y, y0);
                    x1 = std::max(x, x1);
                    y1 = std::max(y, y1);
                }
        if (x1 >= 0) blocked.push_back({x0, y0, x1 - x0 + 1, y1 - y0 + 1});
    }
    std::map<std::string, std::vector<Choice>> slots;
    std::set<std::string> ids;
    for (const auto &o : offers) {
        auto id = o.at("id").get<std::string>(), author = o.at("author").get<std::string>();
        auto slot = o.value("slot", id), plane = o.value("plane", "front");
        if (!validNodeId(id, false) || !ids.insert(id).second || author.empty() || slot.empty() ||
            plane.empty())
            throw std::runtime_error("Invalid or duplicate offer");
        const auto &positions = o.at("positions");
        auto [w, h] = pairOf(o.at("size"), doc.width(), doc.height());
        if (!w || !h || !positions.is_array() || positions.empty() || positions.size() > 16)
            throw std::runtime_error("Expected positive size and 1..16 positions");
        int rank = 0, score = number(o.value("score", Json(0)), 100);
        for (const auto &p : positions) {
            auto [x, y] = pairOf(p, doc.width() - w, doc.height() - h);
            Choice c{id, slot, plane, {x, y, w, h}, rank++, score};
            if (std::any_of(blocked.begin(), blocked.end(),
                            [&](const Box &b) { return c.box.intersects(b); }))
                continue;
            bool taken = false;
            for (const auto &r : claims) {
                auto [a, b, u, v] = r.at("region").get<std::array<int, 4>>();
                if (r.at("author") != author && c.box.intersects({a, b, u, v})) taken = true;
            }
            if (!taken) slots[slot].push_back(c);
        }
    }
    std::vector<Plan> plans(1);
    for (const auto &entry : slots) {
        auto next = plans;
        for (const auto &c : entry.second)
            for (const auto &base : plans) {
                if (std::any_of(base.chosen.begin(), base.chosen.end(), [&](auto other) {
                        return other->plane == c.plane && other->box.intersects(c.box);
                    }))
                    continue;
                auto &p = next.emplace_back(base);
                p.chosen.push_back(&c);
                p.score += c.score;
                p.rank += c.rank;
            }
        std::stable_sort(next.begin(), next.end());
        if (next.size() > 128) next.resize(128);
        plans = std::move(next);
    }
    Json placements = Json::array();
    for (auto c : plans.front().chosen) {
        ids.erase(c->id);
        placements.push_back({{"id", c->id},
                              {"slot", c->slot},
                              {"offset", {c->box.x, c->box.y}},
                              {"rank", c->rank},
                              {"score", c->score}});
    }
    return {{"placements", placements}, {"rejected", ids}};
}
Json sample(const Document &doc, int x, int y) {
    if (x >= doc.width() || y >= doc.height()) return nullptr;
    auto c = doc.composite().getPixel(x, y);
    return {c.r, c.g, c.b, c.a};
}
} // namespace

Json Session::trace(Document &doc, const Json &point) const {
    auto [x, y] = pairOf(point, doc.width() - 1, doc.height() - 1);
    auto view = inspectScene(doc, {{"point", point}, {"region", {x, y, 1, 1}}, {"spatial", true}}, "");
    const auto rules = doc.rules.empty() ? Json::object() : Json::parse(doc.rules);
    Json dependencies = Json::object();
    for (auto &hit : view.at("hits")) {
        auto path = hit.at("selector").get<std::string>();
        // Compare the actual composite to a counterfactual, including group
        // isolation and blend modes. Same-colour overdraw may be redundant.
        auto &layer = resolveLayerPath(doc, path);
        layer.setVisible(false);
        hit["changes_without"] = sample(doc, x, y) != view.at("rgba");
        layer.setVisible(true);
        while (!dependencies.contains(path)) {
            auto &node = resolveNodePath(doc, path);
            auto entry = rules.value(path, Json::object());
            entry["creator"] = node.creator();
            dependencies[path] = entry;
            if (!entry.contains("link")) break;
            path = entry.at("link").at("source").get<std::string>();
        }
    }
    const auto &revs = log.at("revisions");
    Json events = Json::array(), after = view.at("rgba");
    std::set<int> removed;
    for (int i = log.at("head"); i > 0;) {
        const auto &rev = revs.at(i);
        int parent = rev.at("parent");
        if (parent < 0 || parent >= i) throw std::runtime_error("Invalid revision parent");
        for (int r : rev.value("removed", std::vector<int>{}))
            removed.insert(r);
        if (rev.contains("bounds")) {
            auto &b = rev.at("bounds");
            if (b.is_null() || x < b.at(0) || y < b.at(1) ||
                x - b.at(0).get<int>() >= b.at(2) || y - b.at(1).get<int>() >= b.at(3)) {
                i = parent;
                continue;
            }
        }
        auto before = sample(loadDocumentIFLOW(snapshot(parent).string()), x, y);
        if (before != after) {
            Json change = {{"revision", i},  {"author", rev.at("author")}, {"before", before},
                           {"after", after}, {"ops", rev.at("ops")},       {"undone", removed.count(i) != 0}};
            for (auto key : {"removed", "repairs", "parts"})
                if (rev.contains(key)) change[key] = rev.at(key);
            events.push_back(std::move(change));
        }
        after = before;
        i = parent;
    }
    std::reverse(events.begin(), events.end());
    return {{"point", point},
            {"rgba", view.at("rgba")},
            {"hits", view.at("hits")},
            {"dependencies", dependencies},
            {"changes", events}};
}

Json Session::observe(Document &doc, const Json &request) const {
    auto result = status();
    int after = number(request.value("after", Json(0)), INT_MAX);
    int cursor = log.at("head");
    auto &events = result["events"] = Json::array();
    // Follow ancestry, not insertion order: another branch can contain larger IDs.
    std::set<int> removed;
    bool rebuild = false;
    while (cursor > 0 && (cursor != after || rebuild)) {
        const auto &rev = log.at("revisions").at(cursor);
        if (rev.contains("removed")) {
            for (int id : rev.at("removed"))
                removed.insert(id);
            rebuild = after != 0;
        }
        Json event = {{"revision", cursor}, {"author", rev.at("author")}};
        for (auto key : {"time", "bounds", "changed_pixels", "repairs", "removed", "signal", "memory", "parts", "studio", "work"})
            if (rev.contains(key)) event[key] = rev.at(key);
        if (event.contains("work")) event["work"].erase("ops");
        std::set<std::string> targets, actions;
        for (const auto &op : rev.at("ops")) {
            actions.insert(op.at("action").get<std::string>());
            if (op.contains("path")) targets.insert(op.at("path").get<std::string>());
            if (op.contains("id")) targets.insert("@" + op.at("id").get<std::string>());
        }
        event["targets"] = targets;
        event["actions"] = actions;
        if (!removed.count(cursor)) events.push_back(std::move(event));
        int parent = rev.at("parent");
        if (parent < 0 || parent >= cursor) throw std::runtime_error("Invalid revision parent");
        cursor = parent;
    }
    std::reverse(events.begin(), events.end());
    result["reset"] = rebuild || cursor != after;
    result["peers"] = presence(Json::object());
    result["document"] = Json::parse(documentJson(doc));
    result.update(checkRules(doc, false));
    result.update(evaluate(doc, false));
    result["studio"] = studio(doc);
    Json options = {{"spatial", true}, {"reservations", reservations()}};
    for (auto key : {"region", "hide"})
        if (request.contains(key)) options[key] = request.at(key);
    result["space"] = inspectScene(doc, options, "");
    auto &opportunities = result["opportunities"] = Json::array();
    for (auto task : result.at("tasks")) {
        task["kind"] = "repair";
        opportunities.push_back(task);
    }
    for (const auto &entry : result["studio"]["ideas"].items()) {
        if (entry.value().at("state") != "open") continue;
        auto offer = entry.value();
        offer.update({{"kind","idea"},{"id",entry.key()}});
        opportunities.push_back(std::move(offer));
    }
    for (const auto &entry : result["studio"]["supply"].items()) {
        const auto &supply = entry.value();
        if (supply.at("shortage") == 0) continue;
        const auto &need = result["studio"]["demand"].at(entry.key());
        opportunities.push_back({{"kind", "shortage"}, {"role", entry.key()},
                                 {"count", supply.at("shortage")}, {"why", need.at("why")},
                                 {"unfilled", supply.at("visible") == 0 && supply.at("planned") == 0}});
    }
    if (!result["space"]["largest_empty"].is_null())
        opportunities.push_back({{"kind", "open-space"}, {"region", result["space"]["largest_empty"]}});
    return result;
}

Json Session::team(const Json &request) {
    if (!request.is_object()) throw std::runtime_error("Expected a team request");
    if (request.contains("expect")) expect(number(request.at("expect"), INT_MAX));
    auto action = request.value("action", "status");
    if (action == "presence") {
        auto result = status();
        result["peers"] = presence(request);
        return result;
    }
    if (action == "merge") return merge(request);
    if (action == "preview" || (action == "counterfactual" && request.contains("ops"))) {
        std::istringstream input(request.at("ops").dump());
        auto ops = readJsonOps(input, "ops");
        for (const auto &op : ops)
            if (op.params.count("file") || op.params.count("font") || op.params.count("out"))
                throw std::runtime_error("File access is disabled in previews");
        return applyEdit(ops, request.value("author", "cli"), true, nullptr,
                         action == "counterfactual" ? request : Json(nullptr));
    }
    auto doc = read();
    auto result = status();
    if (action == "workspace") return workspace(doc, request);
    if (action == "counterfactual") {
        result["comparison"] = compare(doc, request);
        return result;
    }
    if (action == "studio") {
        if (request.contains("event")) return studioEvent(doc, request);
        result["studio"] = studio(doc);
        return result;
    }
    if (action == "remember") return remember(doc, request);
    if (action == "recall") return recall(request);
    if (action == "observe") return observe(doc, request);
    if (action == "signal") {
        auto author = request.at("author").get<std::string>();
        auto signal = request.at("signal");
        if (author.empty() || author.size() > 256 || !signal.is_object() || !signal.contains("kind") ||
            !signal.at("kind").is_string() || signal.at("kind").empty() || signal.dump().size() > 8192)
            throw std::runtime_error("Expected author and signal object with kind (max 8192 bytes)");
        return commit(
            doc, {{"author", author}, {"ops", Json::array()}, {"firstId", doc.m_nextId}, {"signal", signal}});
    }
    if (action == "plan")
        result.update(plan(doc, request, reservations()));
    else if (action == "trace")
        result.update(trace(doc, request.at("point")));
    else if (action == "status") {
        result.update(evaluate(doc, false));
        result["reservations"] = reservations();
        result.update(checkRules(doc, false));
        result["rules"] = doc.rules.empty() ? Json::object() : Json::parse(doc.rules);
    } else
        throw std::runtime_error("Unknown team action");
    return result;
}
int runTeam(const std::vector<std::string> &args) {
    std::string path, file;
    for (size_t i = 2; i < args.size(); i += 2) {
        if (i + 1 >= args.size()) throw std::runtime_error("Missing team argument");
        if (args[i] == "--project")
            path = args[i + 1];
        else if (args[i] == "--json")
            file = args[i + 1];
        else
            throw std::runtime_error("Unknown team option");
    }
    if (path.empty()) throw std::runtime_error("Expected --project");
    Json request = Json::object();
    if (file == "-")
        request = Json::parse(std::cin);
    else if (!file.empty())
        request = Json::parse(std::ifstream(file));
    std::cout << Session(path).team(request).dump() << "\n";
    return 0;
}
