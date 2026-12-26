#include "cli_json.h"
#include "cli_ops_resolve.h"
#include "rules.h"
#include "session.h"
#include <set>
#include <sstream>

using Json = nlohmann::json;

namespace {
std::string requiredText(const Json &obj, const char *key) {
    auto s = obj.at(key).get<std::string>();
    if (s.empty()) throw std::runtime_error(std::string("Missing ") + key);
    return s;
}
void stable(const std::string &s) {
    if (s.size() < 2 || s.front() != '@') throw std::runtime_error("Use a stable @id for memory");
}
Json expand(const Json &recipe, const std::string &path, const Json &args) {
    stable(path);
    auto values = recipe.at("parameters");
    if (!values.is_object() || !args.is_object()) throw std::runtime_error("Expected parameters object");
    for (auto &entry : args.items())
        values.at(entry.key()) = entry.value();
    auto shapes = recipe.at("shapes");
    if (!shapes.is_array() || shapes.empty()) throw std::runtime_error("Expected shapes");
    // Only substitute whole values. Parameters cannot supply operations or paths.
    std::function<void(Json &)> fill = [&](Json &v) {
        if (v.is_array()) {
            for (auto &item : v)
                fill(item);
        } else if (v.is_string() && v.get<std::string>().find('$') == 0)
            v = values.at(v.get<std::string>().substr(1));
    };
    fill(shapes);
    Json block = {{"path", path}, {"shapes", shapes}};
    std::istringstream input(block.dump());
    readJsonOps(input, "technique");
    return block;
}
double fraction(const Json &v) {
    if (!v.is_number() || v < 0 || v > 1) throw std::runtime_error("Expected fraction in 0..1");
    return v.get<double>();
}
Json checkDecision(Document &doc, const Json &c) {
    auto path = requiredText(c, "path");
    stable(path);
    auto type = requiredText(c, "type");
    if (type == "absent") {
        bool absent = false;
        try {
            doc.pathForId(path.substr(1));
        } catch (const std::runtime_error &) {
            absent = true;
        }
        return {{"pass", absent}};
    }
    if (type == "visibility") {
        double value = visibilityOf(doc, path);
        return {{"pass", value >= fraction(c.at("minimum"))}, {"visible", value}};
    }
    if (type != "avoid_rgb") throw std::runtime_error("Unknown decision check");
    const auto &lo = c.at("low"), &hi = c.at("high");
    if (!lo.is_array() || !hi.is_array() || lo.size() != 3 || hi.size() != 3)
        throw std::runtime_error("Expected RGB triplets");
    for (int i = 0; i < 3; ++i)
        if (!lo.at(i).is_number_integer() || !hi.at(i).is_number_integer() || lo.at(i) < 0 ||
            hi.at(i) > 255 || lo.at(i) > hi.at(i))
            throw std::runtime_error("Invalid RGB range");
    const auto &im = static_cast<const Layer &>(resolveLayerPath(doc, path)).image();
    auto a = lo.get<std::array<int, 3>>(), b = hi.get<std::array<int, 3>>();
    double ink = 0, hits = 0;
    for (int y = 0; y < im.height(); ++y)
        for (int x = 0; x < im.width(); ++x) {
            auto p = im.getPixel(x, y);
            ink += p.a;
            if (p.r >= a[0] && p.r <= b[0] && p.g >= a[1] && p.g <= b[1] && p.b >= a[2] && p.b <= b[2])
                hits += p.a;
        }
    double value = ink ? hits / ink : 0;
    return {{"pass", value <= fraction(c.at("maximum"))}, {"fraction", value}};
}
} // namespace

// Resolve newest active definitions on this ancestry, including pending selective undo.
Json Session::knowledge(const Json &pending) const {
    std::set<int> removed;
    std::set<std::string> seen;
    Json result = Json::object();
    auto visit = [&](const Json &rev, int i) {
        if (rev.contains("removed"))
            for (int r : rev.at("removed"))
                removed.insert(r);
        if (!rev.contains("memory") || removed.count(i)) return;
        const auto &entry = rev.at("memory");
        auto id = requiredText(entry, "id");
        if (!seen.insert(id).second || entry.at("kind") == "retire") return;
        result[id] = entry;
        result[id].update({{"revision", i}, {"author", rev.at("author")}});
    };
    if (!pending.is_null()) visit(pending, log.at("revisions").size());
    for (int i = log.at("head"); i > 0;) {
        const auto &rev = log.at("revisions").at(i);
        visit(rev, i);
        int parent = rev.at("parent");
        if (parent < 0 || parent >= i) throw std::runtime_error("Invalid revision parent");
        i = parent;
    }
    return result;
}
Json Session::evaluate(Document &doc, bool enforce, const Json &pending) const {
    auto entries = knowledge(pending);
    Json checks = Json::object();
    for (auto &entry : entries.items()) {
        auto &note = entry.value();
        if (!note.contains("check")) continue;
        auto &r = checks[entry.key()];
        try {
            r = checkDecision(doc, note.at("check"));
        } catch (const std::exception &e) {
            throw std::runtime_error("Decision " + entry.key() + ": " + e.what());
        }
        if (enforce && !r.at("pass").get<bool>())
            throw std::runtime_error("Decision " + entry.key() + ": " + requiredText(note, "why") + " " +
                                     r.dump());
    }
    return {{"knowledge", std::move(entries)}, {"checks", std::move(checks)}};
}
Json Session::remember(Document &doc, const Json &request) {
    if (!request.contains("expect")) throw std::runtime_error("Supply expect for shared memory");
    const auto &note = request.at("memory");
    auto author = requiredText(request, "author");
    auto id = requiredText(note, "id"), kind = requiredText(note, "kind");
    requiredText(note, "why");
    if (author.size() > 256 || id.size() > 128 || note.dump().size() > 32768)
        throw std::runtime_error("Memory too large");
    if (kind == "technique") {
        requiredText(note, "limits");
        expand(note, "@example", Json::object());
    } else if (kind == "retire") {
        if (!knowledge().contains(id)) throw std::runtime_error("Unknown memory");
    } else if (kind != "decision")
        throw std::runtime_error("Unknown memory kind");
    return commit(doc,
                  {{"author", author}, {"ops", Json::array()}, {"firstId", doc.m_nextId}, {"memory", note}});
}
Json Session::recall(const Json &request) const {
    auto entries = knowledge();
    auto &recipe = entries.at(requiredText(request, "id"));
    if (recipe.at("kind") != "technique") throw std::runtime_error("Expected a drawing technique");
    auto result = status();
    result["ops"] =
        expand(recipe, requiredText(request, "path"), request.value("parameters", Json::object()));
    result["source"] = recipe;
    return result;
}
