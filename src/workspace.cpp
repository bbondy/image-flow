#include "cli_json.h"
#include "cli_ops_resolve.h"
#include "scene.h"
#include "session.h"
#include "shapes.h"
#include <algorithm>
#include <ctime>
#include <iterator>
#include <set>
#include <sstream>

using Json = nlohmann::json;
namespace {
using Names = std::set<std::string>;
void require(bool ok, const std::string &reason) {
    if (!ok) throw std::runtime_error(reason);
}
std::string text(const Json &v, const char *key, size_t limit = 256) {
    auto s = v.at(key).get<std::string>();
    require(!s.empty() && s.size() <= limit, std::string("Invalid ") + key);
    return s;
}
Names names(const Json &v, const char *key) {
    Names out;
    if (!v.contains(key)) return out;
    auto &a = v.at(key);
    require(a.is_array() && a.size() <= 128, "Expected a list of up to 128 names");
    for (auto &s : a)
        require(s.is_string() && !s.get_ref<const std::string &>().empty() && out.insert(s).second,
                "Expected unique names");
    return out;
}
bool overlap(const Json &a, const Json &b) {
    if (a.is_null() || b.is_null()) return false;
    auto [x, y, w, h] = a.get<std::array<long long, 4>>();
    auto [u, v, p, q] = b.get<std::array<long long, 4>>();
    return x < u + p && u < x + w && y < v + q && v < y + h;
}
Names targets(const Json &ops) {
    Names paths;
    for (auto &op : ops) {
        for (auto key : {"path", "source", "parent"})
            if (op.contains(key)) paths.insert(op.at(key));
        if (op.contains("id")) paths.insert("@" + op.at("id").get<std::string>());
    }
    return paths;
}
bool collision(const Json &left, const Json &right) {
    auto a = targets(Json::array({left})), b = targets(Json::array({right}));
    if (a.empty() || b.empty()) return true;
    for (auto &s : a)
        if (b.count(s) && !(left.contains("sid") && right.contains("sid") && left.at("sid") != right.at("sid")))
            return true;
    return false;
}
void expire(Json &board, long long now) {
    for (auto &task : board.at("tasks"))
        if (task.at("state") == "active" && task.at("expires") <= now) {
            task["state"] = "open";
            task.erase("owner");
            task.erase("expires");
        }
}
void account(Json &b, const std::string &author, const Json &amounts, bool limits) {
    require(amounts.is_object(), "Expected budget amounts");
    for (auto &entry : amounts.items()) {
        auto &key = entry.key();
        auto &n = entry.value();
        require(Names{"tokens", "seconds", "renders", "revisions"}.count(key) && n.is_number_integer() &&
                    n >= 0 && n <= 1000000000000LL,
                "Invalid resource or amount");
        if (limits) b["limits"][key] = n;
        else {
            b["used"][key] = b["used"].value(key, 0LL) + n.get<long long>();
            auto &by = b["spending"][author];
            if (by.is_null()) by = Json::object();
            by[key] = by.value(key, 0LL) + n.get<long long>();
        }
        require(!b["limits"].contains(key) || b["used"].value(key, 0LL) <= b["limits"][key],
                "Workspace budget exceeded for " + key);
    }
}
void updateTask(Json &b, const Json &e, long long now) {
    auto kind = text(e, "kind"), author = text(e, "author"), id = text(e, "id");
    auto &tasks = b["tasks"];
    if (kind == "task") {
        require(!tasks.contains(id), "Duplicate task");
        text(e, "title", 1024);
        for (auto &dep : names(e, "needs"))
            require(tasks.contains(dep), "Unknown prerequisite " + dep);
        if (e.contains("parent")) {
            auto parent = text(e, "parent");
            require(tasks.contains(parent), "Unknown parent");
            // A parent must wait for each child. A new child cannot also
            // wait on its parent, directly or through another prerequisite.
            auto pending = names(e, "needs");
            Names visited;
            while (!pending.empty()) {
                auto next = *pending.begin();
                pending.erase(pending.begin());
                if (!visited.insert(next).second) continue;
                require(next != parent, "Circular task dependency");
                for (auto &dep : names(tasks.at(next), "needs"))
                    pending.insert(dep);
                for (auto &child : tasks.items())
                    if (child.value().value("parent", "") == next) pending.insert(child.key());
            }
        }
        if (e.contains("group")) require(b["groups"].contains(text(e, "group")), "Unknown group");
        if (e.contains("priority"))
            require(e.at("priority").is_number_integer() && e.at("priority") >= 0 && e.at("priority") <= 100,
                    "Invalid priority");
        auto &task = tasks[id] = e;
        task["state"] = "open";
        task.erase("owner");
        task.erase("expires");
        return;
    }
    auto &t = tasks.at(id);
    auto state = text(t, "state");
    if (kind == "reopen") {
        require(state == "done" || state == "review", "Expected completed or submitted work");
        t["state"] = "open";
        t.erase("owner");
        return;
    }
    require(state != "blocked" && state != "done", "Task unavailable");
    if (kind == "complete") {
        require(state == "review", "Task needs review");
        for (auto &child : tasks)
            require(child.value("parent", "") != id || child["state"] == "done", "Unfinished subtask");
        t["state"] = "done";
        t["reviewer"] = author;
    } else if (kind == "submit") {
        require(state == "active" && t.at("owner") == author, "Claim first");
        t["state"] = "review";
        t.erase("expires");
    } else {
        require(state == "open" || (state == "active" && t.at("owner") == author), "Task already claimed");
        auto owner = author;
        if (kind == "delegate") {
            require(t.at("author") == author || t.value("owner", "") == author, "Cannot delegate");
            owner = text(e, "to");
        } else if (kind == "escalate") {
            auto &g = b.at("groups").at(text(t, "group"));
            owner = text(g, "lead");
            if (owner == author && g.contains("parent")) {
                t["group"] = g.at("parent");
                owner = text(b.at("groups").at(text(t, "group")), "lead");
            }
        } else require(kind == "claim", "Unknown workspace action");
        if (e.contains("ttl"))
            require(e.at("ttl").is_number_integer() && e.at("ttl") >= 1 && e.at("ttl") <= 86400, "Invalid TTL");
        auto ttl = e.value("ttl", 300);
        require(ttl >= 1 && ttl <= 86400, "Invalid claim duration");
        t.update({{"owner", owner}, {"expires", now + ttl}, {"state", "active"}});
    }
}
void updateProposal(Json &b, const Json &e) {
    auto &proposals = b["proposals"];
    auto kind = text(e, "kind"), author = text(e, "author");
    if (kind == "publish") {
        for (auto &id : names(e, "ids")) {
            auto &p = proposals.at(id);
            require(p.at("state") == "approved", "Approval required for " + id);
            p["state"] = "published";
            p["published"] = e.at("revision");
        }
        account(b, author, {{"revisions", 1}}, false);
        return;
    }
    auto id = text(e, "id");
    text(e, "why", 2048);
    if (kind == "choose") {
        auto ids = names(e, "ids");
        require(ids.size() >= 2 && ids.size() <= 12 && ids.count(id), "Choose one of 2..12 proposals");
        // One reversible event. Apply the same review and authorship checks to every draft.
        for (const auto &candidate : ids) {
            Json review = {{"kind", "review"}, {"author", author}, {"id", candidate},
                           {"why", e.at("why")}, {"decision", candidate == id ? "approved" : "rejected"},
                           {"winner", id}};
            if (e.contains("revision")) review["revision"] = e.at("revision");
            updateProposal(b, review);
        }
        return;
    }
    if (kind == "review") {
        auto &p = proposals.at(id);
        require(p.at("state") == "pending" || p.at("state") == "approved", "Proposal closed");
        auto decision = text(e, "decision");
        require(Names{"approved", "changes", "rejected"}.count(decision), "Unknown review decision");
        require(p.at("author") != author, "Ask another artist for review");
        p["state"] = decision;
        p["reviews"].push_back(e);
        return;
    }
    Json prior = Json::array();
    if (kind == "revise") {
        auto &old = proposals.at(id);
        require(old.at("author") == author && old.at("state") != "published", "Cannot revise");
        prior = old.at("previous");
        auto copy = old;
        copy.erase("previous");
        prior.push_back(std::move(copy));
    } else require(!proposals.contains(id), "Duplicate proposal");
    auto &p = proposals[id] = e;
    p["state"] = "pending";
    p["reviews"] = Json::array();
    p["previous"] = std::move(prior);
    account(b, author, {{"renders", 1}}, false);
}
// Each jury belongs to a single canvas and one set of five pending drafts.
// Order in ids is the precommitted fallback for an exact tie.
void updateJury(Json &board, const Json &e) {
    auto &juries = board["juries"];
    auto id = text(e, "id"), author = text(e, "author");
    if (e.at("kind") == "jury") {
        require(!juries.contains(id), "Duplicate jury");
        auto ids = names(e, "ids"), voters = names(e, "voters");
        require(ids.size() == 5 && voters.size() == 5, "Expected five drafts and five voters");
        Names people = voters;
        require(people.insert(author).second, "Coordinator cannot vote");
        for (auto &key : ids) {
            const auto &p = board.at("proposals").at(key);
            require(p.at("state") == "pending", "Expected pending proposals");
            require(people.insert(text(p, "author")).second, "Use separate artists, voters and coordinator");
            for (const auto &other : juries)
                require(other.at("state") != "open" || !names(other, "ids").count(key),
                        "Draft already before a jury");
        }
        juries[id] = {{"id", id}, {"author", author}, {"ids", e.at("ids")}, {"voters", e.at("voters")},
                      {"state", "open"}, {"ballots", Json::object()}};
        return;
    }
    auto &jury = juries.at(id);
    require(jury.at("state") == "open", "Jury closed or stale");
    require(names(jury, "voters").count(author), "Not a voter on this jury");
    auto &ballots = jury["ballots"];
    require(!ballots.contains(author), "Already voted");
    require(names(e, "rank") == names(jury, "ids"), "Rank each draft once");
    ballots[author] = {{"rank", e.at("rank")}, {"why", text(e, "why", 2048)}};
    if (ballots.size() < 5) return;

    std::string winner;
    int best = -1, least = 26;
    for (const auto &key : jury.at("ids")) {
        int votes = 0, sum = 0;
        for (const auto &ballot : ballots) {
            const auto &rank = ballot.at("rank");
            votes += rank.at(0) == key;
            sum += 1 + std::distance(rank.begin(), std::find(rank.begin(), rank.end(), key));
        }
        jury["scores"][key.get<std::string>()] = {{"votes", votes}, {"rank_sum", sum}};
        if (votes > best || (votes == best && sum < least)) {
            winner = key.get<std::string>();
            best = votes;
            least = sum;
        }
    }
    jury["winner"] = winner;
    jury["state"] = "decided";
    Json choice = {{"kind", "choose"}, {"author", jury.at("author")}, {"id", winner},
                   {"ids", jury.at("ids")}, {"why", "Jury " + id + " selected " + winner +
                                                        " with " + std::to_string(best) + "/5 first choices"}};
    if (e.contains("revision")) choice["revision"] = e.at("revision");
    updateProposal(board, choice);
}

void applyEvent(Json &b, const Json &e, long long now) {
    auto kind = text(e, "kind"), author = text(e, "author");
    if (kind == "jury" || kind == "vote") {
        updateJury(b, e);
        return;
    }
    if (kind == "review" || kind == "choose" || kind == "revise") {
        Names selected = kind == "choose" ? names(e, "ids") : Names{text(e, "id")};
        for (auto &jury : b["juries"]) {
            if (jury.at("state") != "open") continue;
            for (auto &key : names(jury, "ids")) {
                if (!selected.count(key)) continue;
                require(kind == "revise", "Await all five votes");
                jury["state"] = "stale";
            }
        }
    }
    if (kind == "comment") {
        text(e, "body", 4096);
        auto thread = text(e, "thread");
        names(e, "mentions");
        b["threads"][thread].push_back(e);
    } else if (kind == "subscribe") {
        names(e, "paths");
        names(e, "threads");
        b["subscriptions"][author] = e;
    } else if (kind == "object") {
        text(e, "name");
        require(!names(e, "paths").empty(), "Supply object paths");
        names(e, "watch");
        b["objects"][text(e, "id")] = e;
    } else if (kind == "group") {
        text(e, "lead");
        auto id = text(e, "id");
        require(!b["groups"].contains(id), "Duplicate group");
        if (e.contains("parent")) require(b["groups"].contains(text(e, "parent")), "Unknown parent team");
        names(e, "members");
        b["groups"][id] = e;
    } else if (kind == "budget" || kind == "spend") account(b, author, e.at("amounts"), kind == "budget");
    else if (Names{"propose", "revise", "review", "choose", "publish"}.count(kind)) updateProposal(b, e);
    else updateTask(b, e, now);
}

// Task references point to earlier tasks. Iterate to propagate invalidation
// through dependencies and completed parent tasks, regardless of ID ordering.
void invalidate(Json &tasks, const Names &changed) {
    bool again;
    do {
        again = false;
        for (auto &item : tasks.items()) {
            auto &t = item.value();
            bool invalid = false, blocked = false;
            for (auto &path : names(t, "watch"))
                invalid |= changed.count(path) > 0;
            for (auto &dep : names(t, "needs"))
                blocked |= tasks.at(dep).at("state") != "done";
            if (t["state"] == "done" || t["state"] == "review")
                for (auto &child : tasks)
                    invalid |= child.value("parent", "") == item.key() && child.at("state") != "done";
            if (blocked || t["state"] == "blocked" ||
                (invalid && (t["state"] == "done" || t["state"] == "review"))) {
                std::string next = blocked ? "blocked" : "open";
                again |= t["state"] != next;
                t["state"] = next;
                t.erase("owner");
                t.erase("expires");
            }
        }
    } while (again);
}
} // namespace

// Replay only this ancestry. Validate dependent writes again on selective undo.
Json Session::workBoard(const Json &pending) const {
    Json board;
    for (auto key :
         {"objects", "groups", "threads", "tasks", "juries", "proposals", "subscriptions", "used", "limits", "spending"})
        board[key] = Json::object();
    std::vector<int> chain;
    std::set<int> removed;
    auto &revs = log.at("revisions");
    auto collect = [&](const Json &r) {
        for (int i : r.value("removed", std::vector<int>{}))
            removed.insert(i);
    };
    if (!pending.is_null()) collect(pending);
    for (int i = log.at("head"); i > 0;) {
        auto &r = revs.at(i);
        collect(r);
        if (!removed.count(i)) chain.push_back(i);
        int parent = r.at("parent");
        require(parent >= 0 && parent < i, "Invalid ancestry");
        i = parent;
    }
    auto now = std::time(nullptr);
    auto replay = [&](const Json &r, int i) {
        if (r.contains("work")) {
            auto event = r.at("work");
            event["revision"] = i;
            auto when = r.value("time", now);
            expire(board, when);
            applyEvent(board, event, when);
        }
        if (!r.at("ops").empty())
            for (auto &jury : board["juries"])
                if (jury.at("state") == "open") jury["state"] = "stale";
        auto changed = targets(r.at("ops"));
        for (auto &path : r.value("affected", Names{}))
            changed.insert(path);
        for (auto &repair : r.value("repairs", Json::array()))
            if (repair.contains("path")) changed.insert(repair.at("path"));
        invalidate(board["tasks"], changed);
    };
    for (auto it = chain.rbegin(); it != chain.rend(); ++it)
        replay(revs.at(*it), *it);
    if (!pending.is_null()) replay(pending, revs.size());
    expire(board, now);
    return board;
}

Json Session::workspace(Document &doc, const Json &request) {
    Json e = request.value("work", Json{{"kind", "board"}});
    auto kind = text(e, "kind");
    auto result = status();
    if (kind == "help") {
        result["actions"] = {{"board", "optional detail:true for proposal ops and previous drafts"},
                             {"focus", "path or object, optional sid, region, thumbnail, size"},
                             {"discover", "optional path or object, returns suggested tasks"},
                             {"object", "id name paths [watch]"},
                             {"group", "id lead members [parent]"},
                             {"task", "id title [criteria priority needs parent group path watch]"},
                             {"claim", "id [ttl]"},
                             {"delegate", "id to [ttl]"},
                             {"escalate", "id [ttl]"},
                             {"submit", "id"},
                             {"complete", "id"},
                             {"reopen", "id"},
                             {"comment", "thread body [path sid point region mentions]"},
                             {"subscribe", "paths threads"},
                             {"inbox", "after (head revision)"},
                             {"budget", "amounts {tokens,seconds,renders,revisions}"},
                             {"spend", "amounts"},
                             {"propose", "id why ops [watch]"},
                             {"revise", "id why ops [watch]"},
                             {"review", "id decision (approved, changes, rejected) why"},
                             {"alternatives", "2..12 ids, render each separately against the current canvas"},
                             {"jury", "id, five pending ids in tie-break order, five voters"},
                             {"vote", "jury id, rank of all five proposals best first, why"},
                             {"choose", "ids, winner id and why, reviews all choices in one revision"},
                             {"proof", "ids in paint order"},
                             {"publish", "ids in paint order"}};
        return result;
    }
    auto board = workBoard();
    if (kind == "board") {
        if (!e.value("detail", false))
            for (auto &p : board["proposals"]) {
                p.erase("ops");
                p.erase("previous");
            }
        for (auto &jury : board["juries"]) {
            jury["received"] = jury.at("ballots").size();
            if (jury.at("state") != "decided") jury.erase("ballots");
        }
        result["workspace"] = std::move(board);
        result["peers"] = presence(Json::object());
        result["rules"] = doc.rules.empty() ? Json::object() : Json::parse(doc.rules);
        return result;
    }
    if (kind == "focus" || kind == "discover" || kind == "inbox") return focus(doc, request, std::move(board));
    auto author = request.value("author", "");
    if (kind == "alternatives") {
        auto ids = names(e, "ids");
        require(ids.size() >= 2 && ids.size() <= 12, "Compare 2..12 proposals");
        result["alternatives"] = Json::array();
        for (const auto &id : e.at("ids")) {
            const auto &p = board.at("proposals").at(id.get<std::string>());
            Json trial = {{"parts", Json::array({p})}, {"analyze", false}, {"apply", false}};
            auto view = merge(trial, e);
            if (!view.at("ok").get<bool>()) throw std::runtime_error(view.at("error").get<std::string>());
            auto &impact = view.at("impact");
            result["alternatives"].push_back({{"id", id}, {"changed_pixels", impact.at("changed_pixels")},
                                              {"png", std::move(impact.at("proof").at("after"))}});
        }
        return result;
    }
    if (kind != "proof") {
        require(request.contains("expect"), "Supply current expect version");
        author = text(request, "author");
    }
    for (auto key : {"thread", "to", "id", "path", "sid", "group", "criteria", "parent"})
        if (e.contains(key)) text(e, key, 2048);
    for (auto key : {"mentions", "threads", "members", "needs"})
        names(e, key);
    require(e.dump().size() <= 262144, "Workspace event too large");
    e["author"] = author;
    e.erase("revision");
    if (kind == "proof" || kind == "publish") {
        bool publish = kind == "publish";
        auto ids = names(e, "ids");
        require(ids.size() >= 1 && ids.size() <= 12, "Choose 1..12 proposals");
        Json parts = Json::array(), combined = Json::array();
        for (auto &key : e.at("ids")) {
            auto &p = board.at("proposals").at(key.get<std::string>());
            if (publish) {
                for (auto &other : parts) {
                    auto &peer = board.at("proposals").at(other.at("proposal").get<std::string>());
                    auto inputs = names(peer, "watch"), altered = names(peer, "paths");
                    for (auto &path : names(p, "paths"))
                        require(!inputs.count(path), "Competing proposal input");
                    for (auto &path : names(p, "watch"))
                        require(!altered.count(path), "Competing proposal input");
                }
                require(p.at("state") == "approved", "Approval required");
                // Reject any intervening edit touching the same primitive, a
                // declared input, or pixels in the reviewed footprint.
                int i = log.at("head");
                for (; i > 0 && i != p.at("base");) {
                    const auto &r = log.at("revisions").at(i);
                    auto inputs = names(p, "watch");
                    for (auto &path : r.value("affected", Names{}))
                        require(!inputs.count(path) && !names(p, "paths").count(path),
                                "Linked pose changed. Revise first");
                    for (auto &path : targets(r.at("ops")))
                        require(!inputs.count(path), "Proposal input changed. Revise first");
                    require(!r.contains("removed") && !overlap(p.at("bounds"), r.at("bounds")),
                            "Proposal footprint changed. Revise first");
                    for (auto &a : p.at("ops"))
                        for (auto &b : r.at("ops"))
                            require(!collision(a, b), "Proposal target changed. Revise first");
                    i = r.at("parent");
                }
                require(i == p.at("base"), "Proposal base no longer on branch");
                for (auto &a : p.at("ops"))
                    for (auto &b : combined)
                        require(!collision(a, b), "Competing proposal targets");
                for (auto &a : p.at("ops"))
                    combined.push_back(a);
            }
            parts.push_back(
                {{"proposal", key}, {"author", p.at("author")}, {"why", p.at("why")}, {"ops", p.at("ops")}});
        }
        Json trial = {{"parts", parts}, {"expect", log.at("version")}, {"apply", publish}};
        if (publish) {
            e = {{"kind", "publish"}, {"ids", e.at("ids")}, {"author", author}};
            account(board, author, {{"revisions", 1}}, false);
        }
        auto merged = merge(trial, e);
        if (merged.at("ok")) {
            merged["proof"] = std::move(merged["impact"]["proof"]);
            merged["impact"].erase("proof");
        }
        return merged;
    }
    if (e.contains("sid")) require(e.contains("path"), "A shape anchor requires a layer path");
    if (e.contains("path")) {
        auto path = text(e, "path");
        require(path[0] == '@', "Expected stable path");
        auto &node = resolveNodePath(doc, path);
        if (e.contains("sid")) {
            auto shapes = drawingCommands(node.asLayer());
            auto sid = text(e, "sid");
            require(
                std::any_of(shapes.begin(), shapes.end(), [&](auto &s) { return s.value("sid", "") == sid; }),
                "Unknown shape anchor");
        }
    }
    for (auto key : {"watch", "paths"})
        for (auto &path : names(e, key)) {
            require(path[0] == '@', "Use stable paths");
            resolveNodePath(doc, path);
        }
    if (e.contains("point") || e.contains("region")) {
        Json options = Json::object();
        for (auto key : {"point", "region"})
            if (e.contains(key)) options[key] = e.at(key);
        inspectScene(doc, options, "");
    }
    if (kind == "propose" || kind == "revise") {
        require(!board["limits"].contains("renders") ||
                    board["used"].value("renders", 0LL) < board["limits"]["renders"],
                "Workspace render budget exhausted");
        std::istringstream input(e.at("ops").dump());
        auto ops = readJsonOps(input, "proposal");
        Json batch = Json::array();
        for (auto &op : ops) {
            for (auto key : {"path", "parent", "source"})
                if (op.params.count(key)) require(op.params.at(key).front() == '@', "Propose using stable IDs");
            for (auto key : {"file", "out", "font"})
                require(!op.params.count(key), "File access disabled");
            if (op.action == "add-layer" || op.action == "add-group")
                require(op.params.count("id"), "Name new layers");
            Json item = op.params;
            item["action"] = op.action;
            batch.push_back(item);
        }
        require(targets(batch).size() <= 128, "Too many proposal targets");
        auto preview = applyEdit(ops, author, true, nullptr, nullptr, e);
        auto &impact = preview.at("impact");
        e["base"] = log.at("head");
        e["ops"] = batch;
        auto touched = targets(batch);
        e["paths"] = touched;
        // A group pose or a linked driver may change a target without an
        // operation naming it. Include those inputs in the rebase guard.
        auto rules = doc.rules.empty() ? Json::object() : Json::parse(doc.rules);
        auto watch = names(e, "watch");
        Names existing;
        std::function<void(const LayerGroup &)> collect = [&](const LayerGroup &group) {
            for (size_t i = 0; i < group.nodeCount(); ++i) {
                const auto &node = group.node(i);
                existing.insert("@" + node.id());
                if (node.isGroup()) collect(node.asGroup());
            }
        };
        collect(doc.rootGroup());
        std::vector<std::string> pending(touched.begin(), touched.end());
        while (!pending.empty()) {
            auto path = pending.back();
            pending.pop_back();
            if (!existing.count(path)) continue;
            if (rules.contains(path) && rules.at(path).contains("link")) {
                auto source = rules.at(path).at("link").at("source").get<std::string>();
                if (watch.insert(source).second) pending.push_back(source);
            }
            auto indices = doc.pathForId(path.substr(1));
            auto *group = &doc.rootGroup();
            for (size_t i = 0; i + 1 < indices.size(); ++i) {
                auto &node = group->node(indices[i]);
                watch.insert("@" + node.id());
                group = &node.asGroup();
            }
        }
        require(watch.size() <= 128, "Too many proposal dependencies");
        e["watch"] = watch;
        e["bounds"] = impact.at("bounds");
        e["changed_pixels"] = impact.at("changed_pixels");
        result["proof"] = std::move(impact["proof"]);
        impact.erase("proof");
        result["impact"] = impact;
    }
    auto now = std::time(nullptr);
    expire(board, now);
    applyEvent(board, e, now);
    result.update(commit(
        doc,
        {{"work", e}, {"time", now}, {"author", author}, {"ops", Json::array()}, {"firstId", doc.m_nextId}}));
    return result;
}
