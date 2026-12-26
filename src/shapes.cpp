#include "shapes.h"
#include "cli_json.h"
#include "cli_ops_resolve.h"
#include <nlohmann/json.hpp>
#include <set>
#include <sstream>

using Json = nlohmann::json;

bool retainedPrimitive(const std::string &action) {
    static const std::set<std::string> names = {
        "draw-path",         "draw-line",         "draw-polyline",
        "draw-polygon",      "draw-fill-polygon", "draw-rect",
        "draw-fill-rect",    "draw-round-rect",   "draw-fill-round-rect",
        "draw-circle",       "draw-fill-circle",  "draw-ellipse",
        "draw-fill-ellipse", "draw-bezier",       "draw-quadratic-bezier"};
    return names.count(action);
}

// v7 already stores the complete drawing stream. Give old unnamed primitives
// stable selectors before changing the stream. The first record is its base fill.
Json drawingCommands(const Layer &layer) {
    Json result = Json::array();
    std::istringstream in(layer.drawing);
    std::set<std::string> names;
    for (std::string line; std::getline(in, line);) {
        auto entry = Json::parse(line);
        if (result.empty()) {
            auto a = entry.at("action");
            if (a != "fill-layer" && a != "gradient-layer" && a != "draw-fill")
                throw std::runtime_error("Missing base fill");
        } else {
            if (!retainedPrimitive(entry.at("action"))) throw std::runtime_error("Invalid primitive");
            if (!entry.contains("sid")) entry["sid"] = std::to_string(result.size());
            if (!names.insert(entry.at("sid")).second) throw std::runtime_error("Duplicate shape ID");
        }
        result.push_back(std::move(entry));
    }
    return result;
}

void changeShape(Document &doc, const Operation &operation) {
    auto path = operation.params.at("path");
    auto &layer = resolveLayerPath(doc, path);
    auto commands = drawingCommands(layer);
    auto id = operation.params.at("sid");
    auto it = std::find_if(commands.begin(), commands.end(), [&](auto &v) { return v.value("sid", "") == id; });
    if (it == commands.end()) throw std::runtime_error("Unknown retained shape " + id);
    if (operation.action == "delete-shape") commands.erase(it);
    else {
        auto patch = Json::parse(operation.params.at("set"));
        if (!patch.is_object() || patch.empty()) throw std::runtime_error("Expected shape parameters");
        for (auto key : {"action", "sid", "path", "target", "pattern", "creator", "editor"})
            if (patch.contains(key)) throw std::runtime_error("Cannot change shape identity or target");
        it->update(patch);
        (*it)["editor"] = doc.author();
    }
    // Revalidate untrusted retained data and only replay self-contained drawing ops.
    std::string stream;
    for (auto v : commands) {
        std::string creator = v.value("creator", ""), editor = v.value("editor", "");
        v.erase("creator");
        v.erase("editor");
        auto sid = v.value("sid", "");
        v.erase("sid");
        v["path"] = path;
        std::istringstream input(Json::array({v}).dump());
        auto ops = readJsonOps(input, "shape");
        if (ops.size() != 1 || ops[0].action != v.at("action") || v.contains("pattern") ||
            v.value("target", "image") != "image")
            throw std::runtime_error("Invalid retained command");
        auto &op = ops.front();
        replayDrawingCommand(doc, op);
        Json saved = op.params;
        saved.erase("path");
        saved["action"] = op.action;
        if (!sid.empty()) saved["sid"] = sid;
        if (!creator.empty()) saved["creator"] = creator;
        if (!editor.empty()) saved["editor"] = editor;
        stream += saved.dump() + "\n";
    }
    if (stream.size() > (1u << 20)) throw std::runtime_error("Drawing exceeds IFLOW field limit");
    layer.drawing = std::move(stream);
}
