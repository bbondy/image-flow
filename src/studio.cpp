#include "cli_ops_resolve.h"
#include "rules.h"
#include "session.h"
#include <set>

namespace {
using Json = nlohmann::json;
void require(bool condition, const std::string &message) {
    if (!condition) throw std::runtime_error("Studio: " + message);
}
std::string text(const Json &item, const char *key) {
    auto s = item.at(key).get<std::string>();
    require(!s.empty() && s.size() <= 1024, std::string("invalid ") + key);
    return s;
}
void tally(Json &table, const std::string &key, bool positive) {
    auto &score = table[key];
    if (score.is_null()) score = {{"positive", 0}, {"negative", 0}};
    const char *name = positive ? "positive" : "negative";
    score[name] = score.at(name).get<int>() + 1;
    // A new contributor starts neutral. One review cannot dominate a long record.
    int yes = score.at("positive"), no = score.at("negative");
    score["confidence"] = (yes + 1.) / (yes + no + 2.);
}

// Fold only active revisions. Do not let a checkout, a selective undo or a
// reused layer name inherit votes from an unrelated delivery.
struct Board {
    Json profiles = Json::object(), targets = Json::object(), plans = Json::object(),
         delivered = Json::object();
    Json agreements = Json::object(), ratings = Json::object(), techniques = Json::object();
    Json demandBy = Json::object();
    Json direction = nullptr, ideas = Json::object();
    std::set<std::string> roles;

    void reopen(const Json &work) {
        if (!work.contains("ideas")) return;
        for (const auto &id : work.at("ideas")) {
            auto &idea = ideas.at(id.get<std::string>());
            idea.erase("path");
            idea.erase("artist");
            idea["state"] = "open";
        }
    }

    void event(const Json &e, const std::string &author, int revision) {
        auto kind = text(e, "kind");
        if (kind == "profile") {
            auto &skills = e.at("specialties");
            require(skills.is_array() && !skills.empty() && skills.size() <= 24,
                    "expected 1..24 specialties");
            for (auto &s : skills)
                require(s.is_string() && !s.empty(), "invalid specialty");
            profiles[author] = {{"specialties", skills},
                                {"style", text(e, "style")},
                                {"preferences", e.value("preferences", "")},
                                {"revision", revision}};
            return;
        }
        auto why = text(e, "why");
        if (kind == "direction") {
            const auto &batch = e.at("ideas");
            require(batch.is_array() && batch.size() <= 32, "expected at most 32 ideas");
            direction = {
                {"author", author}, {"revision", revision}, {"vision", text(e, "vision")}, {"why", why}};
            size_t i = 0;
            for (const auto &proposal : batch) {
                auto id = "r" + std::to_string(revision) + "-" + std::to_string(++i);
                ideas[id] = {{"director", author},
                             {"revision", revision},
                             {"role", text(proposal, "role")},
                             {"pitch", text(proposal, "pitch")},
                             {"state", "open"},
                             {"declines", Json::object()}};
                if (proposal.contains("box")) ideas[id]["box"] = proposal.at("box");
            }
            return;
        }
        if (kind == "decline" || kind == "retire-idea") {
            auto id = text(e, "idea");
            require(ideas.contains(id) && ideas.at(id).at("state") == "open", "idea unavailable " + id);
            auto &idea = ideas.at(id);
            if (kind == "retire-idea") {
                require(idea.at("director") == author, "only the proposer may retire an idea");
                idea["state"] = "retired";
                idea["reason"] = why;
            } else {
                require(idea.at("director") != author, "use retire-idea for your own pitch");
                idea["declines"][author] = why;
            }
            return;
        }
        if (kind == "demand") {
            auto role = text(e, "role");
            auto &count = e.at("count");
            require(count.is_number_integer() && count >= 0 && count <= 1000000, "invalid target count");
            targets[role] = count;
            roles.insert(role);
            demandBy[role] = {{"author", author}, {"why", why}, {"revision", revision}};
            return;
        }
        auto path = text(e, "path");
        require(path[0] == '@' && validNodeId(path.substr(1), false), "use an explicit @id");
        if (kind == "intend") {
            require(profiles.contains(author), "publish a profile first");
            require(!delivered.contains(path) && !plans.contains(path), "already claimed " + path);
            auto role = text(e, "role");
            roles.insert(role);
            auto &p = plans[path];
            p = {{"role", role}, {"author", author}, {"why", why}, {"revision", revision}};
            if (e.contains("ideas")) {
                const auto &claims = e.at("ideas");
                require(claims.is_array() && !claims.empty() && claims.size() <= 8, "claim 1..8 ideas");
                for (const auto &claim : claims) {
                    auto id = claim.get<std::string>();
                    require(ideas.contains(id) && ideas.at(id).at("state") == "open",
                            "idea unavailable " + id);
                    auto &idea = ideas.at(id);
                    require(idea.at("director") != author, "director cannot claim own pitch");
                    idea.update({{"state", "claimed"}, {"path", path}, {"artist", author}});
                }
                p["ideas"] = claims;
            }
            if (e.contains("recipe")) p["recipe"] = e.at("recipe");
            return;
        }
        if (kind == "cancel") {
            require(plans.contains(path) && plans.at(path).at("author") == author,
                    "only the planner can cancel");
            reopen(plans.at(path));
            plans.erase(path);
            return;
        }
        require(delivered.contains(path), "missing delivery " + path);
        auto &work = delivered.at(path);
        auto owner = work.at("author").get<std::string>();
        if (kind == "review") {
            require(author != owner, "self review");
            require(e.at("approve").is_boolean(), "approve must be boolean");
            require(!work.at("reviews").contains(author), "already reviewed " + path);
            bool positive = e.at("approve");
            work["reviews"][author] = {{"approve", positive}, {"why", why}, {"revision", revision}};
            tally(ratings, owner, positive);
            if (work.contains("recipe")) {
                auto &recipe = work.at("recipe");
                auto key = recipe.at("revision").dump();
                tally(techniques, key, positive);
                techniques[key]["recipe"] = recipe;
            }
            return;
        }
        if (kind == "offer") {
            auto partner = text(e, "partner");
            auto &minimum = e.at("minimum");
            require(owner == author && partner != owner && partner.size() <= 256,
                    "owner must name another partner");
            require(minimum.is_number() && minimum > 0 && minimum <= 1, "expected minimum in (0,1]");
            require(!agreements.contains(path), "agreement already exists");
            agreements[path] = {{"owner", owner}, {"partner", partner},   {"minimum", minimum},
                                {"why", why},     {"revision", revision}, {"active", false}};
            return;
        }
        require(agreements.contains(path), "missing agreement");
        auto &c = agreements.at(path);
        bool active = c.at("active"), partner = c.at("partner") == author;
        if (kind == "accept") {
            require(partner && !active, "only named partner can accept once");
            c["active"] = true;
            c["accepted"] = revision;
            c["reason"] = why;
        } else if (kind == "release") {
            require(partner || author == owner, "only signatories may release");
            if (!active || (c.contains("release_by") && c.at("release_by") != author))
                agreements.erase(path);
            else {
                c["release_by"] = author;
                c["release_reason"] = why;
            }
        } else
            throw std::runtime_error("Unknown studio event");
    }

    void fold(const Json &rev, int id) {
        auto author = rev.at("author").get<std::string>();
        if (rev.contains("studio")) return event(rev.at("studio"), author, id);
        if (plans.empty() && delivered.empty()) return;
        size_t index = 0, part = 0;
        for (auto &op : rev.at("ops")) {
            if (rev.contains("parts") && part < rev.at("parts").size() &&
                rev.at("parts").at(part).at("start") == index)
                author = rev.at("parts").at(part++).at("author");
            ++index;
            if (op.at("action") == "delete-node") {
                auto path = op.at("path").get<std::string>();
                require(!agreements.contains(path) || !agreements.at(path).at("active").get<bool>(),
                        "release agreement before deleting " + path);
                if (delivered.contains(path)) reopen(delivered.at(path));
                delivered.erase(path);
                agreements.erase(path);
            }
            if (!op.contains("id")) continue;
            auto path = "@" + op.at("id").get<std::string>();
            if (!plans.contains(path)) continue;
            auto &p = plans.at(path);
            require(op.at("action") == "add-layer" && p.at("author") == author,
                    "claimed by " + p.at("author").dump() + " for add-layer " + path);
            if (p.contains("ideas"))
                for (const auto &claim : p.at("ideas"))
                    ideas.at(claim.get<std::string>())["state"] = "delivered";
            delivered[path] = p;
            delivered[path].update({{"delivered", id}, {"reviews", Json::object()}});
            plans.erase(path);
        }
    }

    Json report(Document &doc, bool enforce) {
        Json counts = Json::object();
        for (auto &role : roles)
            counts[role] = {{"target", targets.value(role, 0)}, {"planned", 0}, {"visible", 0}};
        for (auto &plan : plans) {
            auto &n = counts.at(plan.at("role").get<std::string>()).at("planned");
            n = n.get<int>() + 1;
        }
        for (auto &item : delivered.items()) {
            auto &work = item.value();
            auto &path = item.key();
            double ratio = visibilityOf(doc, path);
            work["visible"] = ratio;
            if (ratio > 0) {
                auto &n = counts.at(work.at("role").get<std::string>()).at("visible");
                n = n.get<int>() + 1;
            }
            if (agreements.contains(path)) {
                auto &c = agreements.at(path);
                c["satisfied"] = ratio >= c.at("minimum").get<double>();
                require(!enforce || !c.at("active").get<bool>() || c.at("satisfied").get<bool>(),
                        "visibility agreement on " + path + " with " + c.at("partner").dump() + ": " +
                            c.at("why").get<std::string>());
            }
        }
        for (auto &c : counts) {
            int gap = c.at("target").get<int>() - c.at("visible").get<int>() - c.at("planned").get<int>();
            c["shortage"] = std::max(0, gap);
            c["surplus"] = std::max(0, -gap);
        }
        return {{"direction", direction},  {"ideas", ideas},        {"profiles", profiles},
                {"demand", demandBy},      {"intentions", plans},   {"deliveries", delivered},
                {"contracts", agreements}, {"reputation", ratings}, {"techniques", techniques},
                {"supply", counts}};
    }
};
} // namespace

Json Session::studio(Document &doc, const Json &pending, bool enforce) const {
    std::set<int> excluded;
    std::vector<int> active;
    auto &revs = log.at("revisions");
    if (pending.contains("removed"))
        for (int id : pending.at("removed"))
            excluded.insert(id);
    for (int i = log.at("head"); i > 0;) {
        auto &rev = revs.at(i);
        if (rev.contains("removed"))
            for (int id : rev.at("removed"))
                excluded.insert(id);
        if (!excluded.count(i)) active.push_back(i);
        int parent = rev.at("parent");
        require(parent >= 0 && parent < i, "invalid revision parent");
        i = parent;
    }
    Board board;
    for (auto it = active.rbegin(); it != active.rend(); ++it)
        board.fold(revs.at(*it), *it);
    if (!pending.is_null()) board.fold(pending, revs.size());
    return board.report(doc, enforce);
}

Json Session::studioEvent(Document &doc, const Json &request) {
    require(request.contains("expect"), "supply expect");
    auto author = text(request, "author");
    auto event = request.at("event");
    auto kind = text(event, "kind");
    require(author.size() <= 256 && event.is_object() &&
                event.dump().size() <= (kind == "direction" ? 32768 : 8192),
            "invalid author or event");
    require(!event.contains("recipe"), "use technique to name a shared recipe");
    if (kind == "direction") {
        require(event.size() == 4, "direction takes only kind, vision, ideas and why");
        for (const auto &proposal : event.at("ideas")) {
            require(proposal.is_object() && proposal.size() == (proposal.contains("box") ? 3 : 2),
                    "ideas contain only role, pitch and optional box");
            if (!proposal.contains("box")) continue;
            const auto &box = proposal.at("box");
            require(box.is_array() && box.size() == 4, "expected box [x,y,width,height]");
            for (const auto &n : box)
                require(n.is_number_integer() && n >= 0 && n <= std::max(doc.width(), doc.height()),
                        "invalid idea bounds");
            auto [x, y, w, h] = box.get<std::array<int, 4>>();
            require(w && h && x <= doc.width() - w && y <= doc.height() - h, "idea outside canvas");
        }
    }
    if (kind == "intend") {
        auto path = text(event, "path");
        auto exists = [&]() {
            try {
                doc.pathForId(path.substr(1));
                return true;
            } catch (const std::runtime_error &) {
                return false;
            }
        };
        require(!exists(), "layer already exists " + path);
        if (event.contains("technique")) {
            auto entries = knowledge();
            auto &recipe = entries.at(text(event, "technique"));
            require(recipe.at("kind") == "technique", "expected a technique");
            event["recipe"] = {{"id", recipe.at("id")},
                               {"author", recipe.at("author")},
                               {"revision", recipe.at("revision")}};
        }
    }
    return commit(doc,
                  {{"author", author}, {"firstId", doc.m_nextId}, {"ops", Json::array()}, {"studio", event}});
}
