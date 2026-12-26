#include "session.h"
#include "cli_args.h"
#include "cli_json.h"
#include "cli_ops_resolve.h"
#include "cli_parse.h"
#include "cli_shared.h"
#include "history_storage.h"
#include "scene.h"
#include "rules.h"
#include <array>
#include <climits>
#include <ctime>
#include <fcntl.h>
#include <fstream>
#include <iostream>
#include <set>
#include <sys/file.h>
#include <unistd.h>

namespace fs = std::filesystem;
using Json = nlohmann::json;
namespace {
bool identical(const fs::path &a, const fs::path &b) {
    if (fs::file_size(a) != fs::file_size(b)) return false;
    std::ifstream left(a, std::ios::binary), right(b, std::ios::binary);
    std::array<char, 65536> x, y;
    while (left && right) {
        left.read(x.data(), x.size());
        right.read(y.data(), y.size());
        if (left.gcount() != right.gcount() || !std::equal(x.begin(), x.begin() + left.gcount(), y.begin()))
            return false;
    }
    return left.eof() && right.eof() && !left.bad() && !right.bad();
}

void saveJson(const fs::path &path, const Json &data) {
    fs::path tmp = path.string() + ".tmp";
    std::ofstream out(tmp);
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out << data.dump() << '\n';
    out.close();
    fs::rename(tmp, path);
}
} // namespace

Session::Session(const fs::path &path) : project(fs::canonical(path)), dir(project.string() + ".history") {
    if (!fs::is_regular_file(project)) throw std::runtime_error("Expected an existing project");
    fs::create_directory(dir);
    lock = open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
    if (lock < 0) throw std::runtime_error("Cannot open project history");
    try {
        if (flock(lock, LOCK_EX)) throw std::runtime_error("Cannot lock project");
        const auto index = dir / "index.json", pending = dir / "pending.json";
        if (!fs::exists(index)) {
            loadDocumentIFLOW(project.string());
            fs::copy_file(project, dir / "base.tmp", fs::copy_options::overwrite_existing);
            fs::rename(dir / "base.tmp", dir / "0.iflow");
            log = {{"head", 0},
                   {"version", 0},
                   {"revisions",
                    Json::array({{{"parent", -1}, {"author", "initial"}, {"ops", Json::array()}}})}};
            saveJson(index, log);
        } else {
            log = Json::parse(std::ifstream(index));
        }
        // A crash between the two renames leaves either the previous project
        // or the proposed one. Only finish a publication we can identify.
        if (fs::exists(pending)) {
            Json next = Json::parse(std::ifstream(pending));
            int id = next.at("head");
            if (id >= 0 && size_t(id) < next.at("revisions").size() &&
                identical(project, restoreRevision(dir, next, id))) {
                fs::rename(pending, index);
                log = std::move(next);
            } else if (identical(project, snapshot(log.at("head"))))
                fs::remove(pending);
        }
        if (!identical(project, snapshot(log.at("head"))))
            throw std::runtime_error(
                "Project changed outside history. Copy it to a new name before editing.");
    } catch (...) {
        std::error_code ec;
        fs::remove(dir / "restore.tmp", ec);
        close(lock);
        throw;
    }
}
Session::~Session() {
    std::error_code ec;
    for (auto name : {"restore.tmp", "edit.tmp", "delta.tmp", "checkpoint.tmp"})
        fs::remove(dir / name, ec);
    close(lock);
}
fs::path Session::snapshot(int revision) const { return restoreRevision(dir, log, revision); }
Document Session::read() const { return loadDocumentIFLOW(project.string()); }
Json Session::status() const {
    return {{"head", log.at("head")}, {"version", log.at("version")}};
}
void Session::expect(int version) const {
    if (version != log.at("version"))
        throw std::runtime_error("Stale version. Current version is " + log.at("version").dump());
}

void Session::publish(Json updated) {
    updated["version"] = log.at("version").get<int>() + 1;
    if (updated.at("revisions").size() > log.at("revisions").size()) {
        storeRevision(dir, project, updated);
        fs::rename(dir / "edit.tmp", dir / "live.tmp");
    } else {
        fs::copy_file(snapshot(updated.at("head")), dir / "live.tmp", fs::copy_options::overwrite_existing);
    }
    fs::permissions(dir / "live.tmp", fs::status(project).permissions());
    saveJson(dir / "pending.json", updated);
    fs::rename(dir / "live.tmp", project);
    fs::rename(dir / "pending.json", dir / "index.json");
    log = std::move(updated);
}

Json Session::presence(const Json &request) const {
    auto path = dir / "presence.json";
    auto peers = fs::exists(path) ? Json::parse(std::ifstream(path)) : Json::object();
    auto now = std::time(nullptr);
    for (auto it = peers.begin(); it != peers.end();)
        if (it.value().at("expires") <= now) it = peers.erase(it);
        else ++it;
    if (!request.empty()) {
        auto author = request.at("author").get<std::string>();
        auto intent = request.at("intent").get<std::string>();
        auto ttl = request.value("ttl", Json(120));
        if (author.empty() || author.size() > 256 || intent.size() > 512 ||
            !ttl.is_number_integer() || ttl < 1 || ttl > 86400)
            throw std::runtime_error("Invalid author, intent or TTL");
        if (intent.empty()) peers.erase(author);
        else peers[author] = {{"intent",intent},{"expires",now+ttl.get<int>()},{"head",log.at("head")}};
        if (!intent.empty()) {
            for (auto key : {"point","region"}) if (request.contains(key)) {
                auto coords = request.at(key);
                if (!coords.is_array() || coords.size() != (key == std::string("point") ? 2 : 4))
                    throw std::runtime_error("Invalid cursor or selection");
                for (auto &c : coords)
                    if (!c.is_number_integer() || c < 0 || c > INT_MAX) throw std::runtime_error("Invalid coordinate");
                peers[author][key] = coords;
            }
        }
        saveJson(path,peers);
    }
    return peers;
}

Json Session::reservations() const {
    Json active = Json::array();
    if (fs::exists(dir / "reservations.json")) {
        auto state = Json::parse(std::ifstream(dir / "reservations.json"));
        for (const auto &r : state.at("claims"))
            if (r.at("expires") > std::time(nullptr)) active.push_back(r);
    }
    return active;
}

Json Session::reserve(const std::string &author, const Json &region, int ttl, int release) {
    auto claims = reservations();
    auto path = dir / "reservations.json";
    int next = fs::exists(path) ? Json::parse(std::ifstream(path)).at("next").get<int>() : 1;
    if (author.empty() || author.size() > 256) throw std::runtime_error("Invalid author");
    if (release >= 0) {
        auto it = std::find_if(claims.begin(), claims.end(),
                               [&](auto &c) { return c.at("id") == release && c.at("author") == author; });
        if (it == claims.end()) throw std::runtime_error("No such active reservation for author");
        claims.erase(it);
    } else if (!region.is_null()) {
        auto doc = read();
        if (ttl < 1 || ttl > 86400) throw std::runtime_error("Expected TTL in seconds from 1 to 86400");
        if (region.size() != 4) throw std::runtime_error("Expected x,y,width,height");
        for (auto &n : region)
            if (!n.is_number_integer() || n < 0 || n > INT_MAX) throw std::runtime_error("Invalid region");
        auto [x, y, w, h] = region.get<std::array<int, 4>>();
        if (!w || !h || x > doc.width() - w || y > doc.height() - h)
            throw std::runtime_error("Region outside canvas");
        for (auto &claim : claims) {
            auto [a, b, c, d] = claim.at("region").get<std::array<int, 4>>();
            if (x < a + c && a < x + w && y < b + d && b < y + h && claim["author"] != author)
                throw std::runtime_error("Region reserved by " + claim["author"].get<std::string>());
        }
        claims.push_back(
            {{"id", next++}, {"region", region}, {"author", author}, {"expires", std::time(nullptr) + ttl}});
    } else
        return claims;
    saveJson(path, {{"claims", claims}, {"next", next}});
    return claims;
}

// Compare isolated contributions too. An opaque foreground can conceal a conflicting edit.
void Session::checkReservations(const Document &before, const Document &after,
                                const std::string &author) const {
    for (auto &claim : reservations()) {
        if (before.width() != after.width() || before.height() != after.height())
            throw std::runtime_error("Release reservations before resizing the canvas");
        if (claim["author"] == author) continue;
        auto conflict = [&]() {
            throw std::runtime_error("Region reserved by " + claim["author"].get<std::string>());
        };
        auto region = claim.at("region").get<std::array<int, 4>>();
        auto check = [&](const ImageBuffer &a, const ImageBuffer &b) {
            auto [x, y, w, h] = region;
            for (int j = y; j < y + h; ++j)
                for (int i = x; i < x + w; ++i)
                    if (pixelChanged(a.inBounds(i, j) ? a.getPixel(i, j) : PixelRGBA8(),
                                     b.inBounds(i, j) ? b.getPixel(i, j) : PixelRGBA8()))
                        conflict();
        };
        check(before.composite(), after.composite());
        std::unordered_map<std::string, std::pair<const Layer *, const Layer *>> layers;
        for (auto *n : visibleLayers(before.rootGroup()))
            layers[n->id()].first = &n->asLayer();
        for (auto *n : visibleLayers(after.rootGroup()))
            layers[n->id()].second = &n->asLayer();
        for (auto &entry : layers) {
            auto [a, b] = entry.second;
            check(a ? before.composite(a) : ImageBuffer(), b ? after.composite(b) : ImageBuffer());
        }
    }
}

Json Session::edit(const std::vector<Operation> &ops, const std::string &author) {
    return applyEdit(ops, author, false);
}

namespace {
Json summaries(const Document &doc) {
    Json nodes = Json::object();
    std::function<void(Json)> walk = [&](Json node) {
        if (node.contains("children")) {
            for (const auto &child : node.at("children")) walk(child);
            node.erase("children");
        }
        auto path = node.at("selector").get<std::string>();
        nodes[path] = std::move(node);
    };
    auto info = Json::parse(documentJson(doc));
    walk(info.at("root"));
    return nodes;
}
}

Json Session::applyEdit(const std::vector<Operation> &ops, const std::string &author, bool preview, const Json &parts,
                              const Json &comparison, const Json &work) {
    if (ops.empty()) throw std::runtime_error("Empty edit");
    if (author.empty() || author.size() > 256) throw std::runtime_error("Expected author of 1..256 bytes");
    auto doc = read();
    doc.m_author = author;
    // Branching from an old snapshot must not recycle automatic IDs from another branch.
    doc.m_nextId = std::max(doc.m_nextId, log.value("nextId", std::uint64_t{1}));
    const auto firstId = doc.m_nextId;
    Json changes = Json::array(), anchors = Json::object();
    size_t part = 0;
    for (auto op : ops) {
        if (!parts.is_null() && part < parts.size() && parts.at(part).at("start") == changes.size())
            doc.m_author = parts.at(part++).at("author");
        try {
            if (op.action == "emit" || op.action == "frame" || op.action == "keyframe")
                throw std::runtime_error("Output operations require ops");
            // Resolve positional selectors against the state immediately before each operation.
            for (auto key : {"path", "parent", "source"}) {
                auto it = op.params.find(key);
                if (it != op.params.end() && it->second != "/")
                    it->second = "@" + resolveNodePath(doc, it->second).id();
            }
            doc.m_shapeKey = "r" + std::to_string(log.at("revisions").size()) + "_" + std::to_string(changes.size());
            applyDocumentOperation(doc, op, {});
            syncRules(doc);
            if (op.params.count("index")) {
                auto &group = resolveGroupPath(doc, op.params.count("parent") ? op.params.at("parent") : "/");
                size_t index = std::stoul(op.params.at("index"));
                auto &following = anchors[std::to_string(changes.size())] = Json::array();
                for (size_t i = index + 1; i < group.nodeCount(); ++i)
                    following.push_back(group.node(i).id());
            }
            Json item = op.params;
            item["action"] = op.action;
            changes.push_back(std::move(item));
        } catch (const std::exception &e) {
            throw std::runtime_error(op.location + " (" + op.action + "): " + e.what());
        }
    }
    Json revision = {{"author", author}, {"firstId", firstId},
                     {"anchors", std::move(anchors)}, {"ops", std::move(changes)}};
    if (!parts.is_null()) revision["parts"] = parts;
    if (!work.is_null()) revision["work"] = work;
    if (preview) {
        auto before = read();
        auto result = status();
        result.update(checkRules(doc, true));
        result.update(evaluate(doc, true));
        result["studio"] = studio(doc, revision);
        if (parts.is_null()) checkReservations(before, doc, author);
        else if (!reservations().empty())
            for (const auto &item : parts) checkReservations(before, doc, item.at("author"));
        result["before"] = checkRules(before, false);
        result["impact"] = editFeedback(before, doc, "", !work.is_null());
        result["nodes"] = Json::diff(summaries(before), summaries(doc));
        result["rules"] = doc.rules.empty() ? Json::object() : Json::parse(doc.rules);
        if (!comparison.is_null()) result["comparison"] = compare(doc, comparison, revision);
        return result;
    }
    return commit(doc, std::move(revision));
}

Json Session::commit(Document &doc, Json revision) {
    // A board-only event changes no project bytes. The atomic index rename
    // is its entire publication. Do not generate another delta or three PNGs.
    if (revision.contains("work") && revision.at("ops").empty()) {
        auto next = log;
        auto parent = log.at("head").get<int>();
        auto &revs = next.at("revisions");
        revision.update({{"parent",parent},{"depth",revs.at(parent).value("depth",0)},
                         {"storage","unchanged"},{"bounds",nullptr},{"changed_pixels",0}});
        next["head"] = revs.size();
        next["version"] = log.at("version").get<int>()+1;
        revs.push_back(std::move(revision));
        saveJson(dir / "index.json",next);
        log = std::move(next);
        auto result = status();
        result["feedback"] = {{"changed_pixels",0},{"bounds",nullptr}};
        return result;
    }
    bool painting = !revision.contains("signal") && !revision.contains("memory") && !revision.contains("studio");
    if (revision.contains("removed") || revision.contains("work")) workBoard(revision);
    auto checks = checkRules(doc, painting);
    auto decisions = evaluate(doc, painting || revision.contains("memory"), revision);
    auto board = studio(doc, revision);
    bool share = revision.contains("studio");
    if (!checks.at("repairs").empty()) revision["repairs"] = checks.at("repairs");
    auto next = log;
    int id = next["revisions"].size();
    revision["parent"] = log["head"];
    revision["time"] = std::time(nullptr);
    if (!saveDocumentIFLOW(doc, (dir / "edit.tmp").string())) throw std::runtime_error("Failed saving edit");
    doc = loadDocumentIFLOW((dir / "edit.tmp").string());
    auto before = read();
    if (!revision.contains("parts")) checkReservations(before, doc, revision.at("author"));
    else if (!reservations().empty())
        for (const auto &item : revision.at("parts")) checkReservations(before, doc, item.at("author"));
    // Persist indirect pose changes (link followers and automatic repairs)
    // alongside explicit targets for task invalidation and rebasing.
    if (!doc.rules.empty() || !before.rules.empty()) {
        auto prior = summaries(before);
        auto current = summaries(doc);
        for (auto &item : current.items()) {
            auto &path = item.key();
            if (!prior.contains(path)) continue;
            for (auto field : {"offset","matrix","opacity"})
                if (item.value().at(field) != prior.at(path).at(field)) {
                    revision["affected"].push_back(path);
                    break;
                }
        }
    }
    auto feedback = editFeedback(before, doc, (dir / std::to_string(id)).string());
    revision["changed_pixels"] = feedback.at("changed_pixels");
    revision["bounds"] = feedback.at("bounds");
    next["revisions"].push_back(std::move(revision));
    next["head"] = id;
    next["nextId"] = std::max(doc.m_nextId, log.value("nextId", std::uint64_t{1}));
    publish(std::move(next));
    auto result = status();
    result["feedback"] = std::move(feedback);
    if (!doc.rules.empty()) result.update(checks);
    if (!decisions.at("knowledge").empty()) result.update(decisions);
    if (share) result["studio"] = std::move(board);
    return result;
}
// Rebuild only the active branch. Exclusions are revision IDs, so an author can
// contribute again later. Never re-open files named by an untrusted history log.
Json Session::undoAuthor(const std::string &target, const std::string &author) {
    if (author.empty() || author.size() > 256) throw std::runtime_error("Invalid author");
    const auto &revs = log.at("revisions");
    std::vector<int> branch;
    std::set<int> excluded;
    for (int i = log.at("head"); i > 0;) {
        auto &rev = revs.at(i);
        branch.push_back(i);
        for (int id : rev.value("removed", std::vector<int>{}))
            excluded.insert(id);
        int parent = rev.at("parent");
        if (parent < 0 || parent >= i) throw std::runtime_error("Invalid revision parent");
        i = parent;
    }
    std::reverse(branch.begin(), branch.end());
    std::vector<int> removed;
    for (int i : branch) {
        auto &rev = revs.at(i);
        bool match = rev.at("author") == target;
        if (rev.contains("parts"))
            for (auto &part : rev.at("parts")) match |= part.at("author") == target;
        if (!rev.contains("removed") && match && excluded.insert(i).second)
            removed.push_back(i);
    }
    if (removed.empty()) throw std::runtime_error("No active edits for " + target);
    auto doc = loadDocumentIFLOW(snapshot(revs.at(*excluded.begin()).at("parent")).string());
    for (int i : branch) {
        const auto &rev = revs.at(i);
        if (i < *excluded.begin() || excluded.count(i) || rev.contains("removed")) continue;
        try {
            if (!rev.contains("firstId")) throw std::runtime_error("Legacy edit lacks stable replay IDs");
            doc.m_author = rev.at("author");
            doc.m_nextId = rev.at("firstId");
            size_t position = 0, part = 0;
            for (auto item : rev.at("ops")) {
                if (rev.contains("parts") && part < rev.at("parts").size() &&
                    rev.at("parts").at(part).at("start") == position)
                    doc.m_author = rev.at("parts").at(part++).at("author");
                auto key = std::to_string(position++);
                Operation op;
                op.action = item.at("action");
                item.erase("action");
                op.params = item.get<decltype(op.params)>();
                validateOperation(op);
                // The final imported subtree is already in history. Reuse it without
                // consulting the original file, which may have moved or changed.
                if (op.action == "merge-project" && position == rev.at("ops").size()) {
                    auto saved = loadDocumentIFLOW(snapshot(i).string());
                    const auto &id = op.params.at("id");
                    LayerNode node = resolveNodePath(saved, "@" + id);
                    doc.assignNewIds(node, id, true);
                    auto &parent =
                        resolveGroupPath(doc, op.params.count("parent") ? op.params.at("parent") : "/");
                    parent.insertNode(parent.nodeCount(), std::move(node));
                    continue;
                }
                if (op.params.count("file") || op.params.count("font") || op.params.count("out") ||
                    op.action == "emit" || op.action == "frame" || op.action == "keyframe")
                    throw std::runtime_error("Cannot replay an external resource");
                if (op.params.count("index")) {
                    const auto &following = rev.at("anchors").at(key);
                    auto &group =
                        resolveGroupPath(doc, op.params.count("parent") ? op.params.at("parent") : "/");
                    size_t index = 0;
                    for (size_t j = 0; j < group.nodeCount(); ++j) {
                        const auto &id = group.node(j).id();
                        if (op.action == "move-node" && "@" + id == op.params.at("path")) continue;
                        if (std::find(following.begin(), following.end(), id) != following.end()) break;
                        ++index;
                    }
                    op.params["index"] = std::to_string(index);
                }
                doc.m_shapeKey = "r" + std::to_string(i) + "_" + key;
                applyDocumentOperation(doc, op, {});
                syncRules(doc);
            }
            checkRules(doc, true);
        } catch (const std::exception &e) {
            throw std::runtime_error("Selective undo conflicts with revision " + std::to_string(i) + ": " +
                                     e.what());
        }
    }
    doc.m_nextId = std::max(doc.m_nextId, log.value("nextId", uint64_t{1}));
    return commit(
        doc, {{"author", author}, {"undo_author", target}, {"removed", removed}, {"ops", Json::array()}});
}

Json Session::navigate(const std::string &action, int revision, const std::string &author) {
    int head = log.at("head");
    const auto &revisions = log.at("revisions");
    if (action == "undo")
        revision = revisions.at(head).at("parent");
    else if (action == "redo") {
        for (size_t i = 0; i < revisions.size(); ++i)
            if (revisions[i].at("parent") == head) {
                if (revision != -1)
                    throw std::runtime_error("Multiple branches. Choose a revision with --checkout");
                revision = i;
            }
    } else if (action != "checkout")
        throw std::runtime_error("Expected undo, redo or checkout");
    if (revision < 0) throw std::runtime_error("No revision in that direction");
    if (!reservations().empty())
        checkReservations(read(), loadDocumentIFLOW(snapshot(revision).string()), author);
    auto next = log;
    next["head"] = revision;
    publish(std::move(next));
    return status();
}
void Session::branch(const fs::path &output, int revision) const {
    if (extensionLower(output.string()) != "iflow" || fs::exists(output.string() + ".history"))
        throw std::runtime_error("Choose a new .iflow path");
    fs::copy_file(snapshot(revision), output);
}
void Session::replay(const fs::path &output, int delay) const {
    if (extensionLower(output.string()) != "gif") throw std::runtime_error("Expected .gif output");
    std::vector<int> ids;
    for (int i = log.at("head"); i >= 0; i = log.at("revisions").at(i).at("parent")) {
        if (ids.size() >= log.at("revisions").size()) throw std::runtime_error("Invalid history cycle");
        ids.push_back(i);
    }
    GIFRecorder recorder;
    auto current = read();
    for (auto it = ids.rbegin(); it != ids.rend(); ++it) {
        auto doc = loadDocumentIFLOW(snapshot(*it).string());
        Layer layer;
        layer.image() = doc.composite();
        resizeLayer(layer, current.width(), current.height(), ResizeFilter::Bilinear,
                    {FitMode::Contain, 0.5, 0.5, {}});
        GIFImage frame(current.width(), current.height());
        copyToRasterImage(layer.image(), frame);
        recorder.append(frame, delay);
    }
    if (!recorder.save(output.string(), 0)) throw std::runtime_error("Cannot save replay");
}

int runSession(const std::vector<std::string> &args) {
    if (args.at(1) == "reserve") {
        std::string project, author = "cli";
        Json region = nullptr;
        int ttl = 300, release = -1;
        for (size_t i = 2; i < args.size(); i += 2) {
            if (i + 1 >= args.size()) throw std::runtime_error("Missing reservation argument");
            auto flag = args[i], v = args[i + 1];
            if (flag == "--project")
                project = v;
            else if (flag == "--author")
                author = v;
            else if (flag == "--ttl")
                ttl = parseIntInRange(v, "ttl", 1, 86400);
            else if (flag == "--release")
                release = parseIntInRange(v, "release", 1, INT_MAX);
            else if (flag == "--region")
                for (auto &n : splitByChar(v, ','))
                    region.push_back(parseIntStrict(n, "region"));
            else
                throw std::runtime_error("Unknown option " + flag);
        }
        if (project.empty() || (release >= 0 && !region.is_null()))
            throw std::runtime_error("Expected --project and at most one of --region or --release");
        std::cout << Session(project).reserve(author, region, ttl, release).dump() << "\n";
        return 0;
    }
    const bool editing = args.at(1) == "edit";
    std::string project, author = "cli", action, arg, expect, at, delay = "10";
    for (size_t i = 2; i < args.size(); ++i) {
        auto flag = args[i];
        auto value = [&]() {
            if (++i >= args.size()) throw std::runtime_error("Missing value for " + flag);
            return args[i];
        };
        if (flag == "--project")
            project = value();
        else if (flag == "--expect")
            expect = value();
        else if (flag == "--author")
            author = value();
        else if (editing && (flag == "--op" || flag == "--ops-json" || flag == "--ops-file"))
            value();
        else if (editing && flag == "--stdin")
            continue;
        else if (!editing && flag == "--at")
            at = value();
        else if (!editing && flag == "--delay-cs")
            delay = value();
        else if (!editing && action.empty() &&
                 (flag == "--undo" || flag == "--undo-author" || flag == "--redo" || flag == "--checkout" ||
                  flag == "--branch" || flag == "--animate")) {
            action = flag.substr(2);
            if (action != "undo" && action != "redo") arg = value();
        } else
            throw std::runtime_error("Unknown or conflicting option " + flag);
    }
    if (!at.empty() && action != "branch") throw std::runtime_error("--at requires --branch");
    if (project.empty()) throw std::runtime_error("Expected --project <existing.iflow>");
    auto ops = editing ? gatherOps(args) : std::vector<Operation>{};
    Session s(project);
    if (!expect.empty()) s.expect(parseIntStrict(expect, "version"));
    Json result;
    if (editing)
        result = s.edit(ops, author);
    else if (action == "undo-author")
        result = s.undoAuthor(arg, author);
    else if (action.empty())
        result = s.history();
    else if (action == "animate" || action == "branch") {
        if (action == "animate")
            s.replay(arg, parseIntInRange(delay, "delay", 1, 65535));
        else
            s.branch(arg, at.empty() ? s.history().at("head").get<int>() : parseIntStrict(at, "revision"));
        result = s.status();
    } else
        result = s.navigate(action, action == "checkout" ? parseIntStrict(arg, "revision") : -1, author);
    std::cout << result.dump() << "\n";
    return 0;
}
