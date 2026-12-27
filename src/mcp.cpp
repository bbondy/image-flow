#include "cli_args.h"
#include "cli_json.h"
#include "cli_shared.h"
#include "scene.h"
#include "session.h"
#include "svg_backend.h"
#include <climits>
#include <fstream>
#include <iostream>
#include <sstream>
#include <unistd.h>

namespace {
using Json = nlohmann::json;
Json tool(const char *name, const char *description, Json props, Json required = Json::array()) {
    return {{"name", name},
            {"description", description},
            {"inputSchema",
             {{"type", "object"},
              {"properties", props},
              {"additionalProperties", false},
              {"required", required}}}};
}
Json tools() {
    Json text = {{"type", "string"}}, integer = {{"type", "integer"}, {"minimum", 0}};
    auto tuple = [](int n) {
        return Json{{"type", "array"}, {"minItems", n}, {"maxItems", n}, {"items", {{"type", "integer"}}}};
    };
    Json operation = {{"type", "object"}, {"required", {"action"}}, {"properties", {{"action", text}}}};
    Json shapes = {{"type", "array"},
                   {"minItems", 1},
                   {"description", "Each entry is [tag, RGB or RGBA array, ...]. See schema compact fields."},
                   {"items", {{"type", "array"}, {"minItems", 3}}}};
    Json block = {{"type", "object"},
                  {"required", {"path", "shapes"}},
                  {"additionalProperties", false},
                  {"properties", {{"path", text}, {"shapes", shapes}}}};
    Json offer = {
        {"type", "object"},
        {"required", {"id", "author", "size", "positions"}},
        {"properties",
         {{"id", text},
          {"author", text},
          {"size", tuple(2)},
          {"slot", text},
          {"plane", text},
          {"score", {{"type", "integer"}, {"minimum", 0}, {"maximum", 100}}},
          {"positions", {{"type", "array"}, {"minItems", 1}, {"maxItems", 16}, {"items", tuple(2)}}}}}};
    Json batch = {{"type", "array"}, {"minItems", 1}, {"items", {{"oneOf", {operation, block}}}}};
    return Json::array(
        {tool("schema", "List ops and constraints, or inspect one action.", {{"action", text}}),
         tool("info", "Return version and layer tree with stable selectors.", Json::object()),
         tool("inspect",
              "Measure occupied pixels and bounds in canvas coordinates. Optionally sample a point or return "
              "a PNG thumbnail.",
              {{"path", text},
               {"region", tuple(4)},
               {"point", tuple(2)},
               {"spatial",
                {{"type", "boolean"},
                 {"description", "Include layer hits, overlaps and largest empty rectangle"}}},
               {"thumbnail", {{"type", "boolean"}}},
               {"size", {{"type", "integer"}, {"minimum", 1}, {"maximum", 1024}}}}),
         tool("svg", "Render the current layered project as SVG. Set strict to reject raster fallback.",
              {{"strict", {{"type", "boolean"}}}}),
         tool("edit",
              "Apply one atomic batch of drawing operations. Pass expect from info to reject stale edits. "
              "Returns before, after and diff PNGs. File and animation ops are unavailable.",
              {{"ops", {{"oneOf", {batch, block}}}}, {"author", text}, {"expect", integer}}, {"ops"}),
         tool("reserve", "List claims, reserve a region for ttl seconds, or release a claim by ID.",
              {{"region", tuple(4)},
               {"author", text},
               {"ttl", {{"type", "integer"}, {"minimum", 1}, {"maximum", 86400}}},
               {"release", integer}}),
         tool("team",
              "Use workspace with work.kind board, focus, object, task, claim, delegate, submit, complete, reopen, "
              "comment, subscribe, inbox, propose, revise, review, alternatives, jury, vote, choose, proof, publish, discover, group, escalate, budget or spend. "
              "Pass author and expect for writes. Use workspace with work.kind help for fields. "
              "Use counterfactual with a path and optional ops, watch and thumbnail to compare renders. Use studio to read ideas or submit an event with author and expect. Publish direction with vision, why and ideas (role, pitch and optional box). Claim idea IDs via intend. Observe, signal, remember, recall, preview, trace or plan "
              "offers. Each offer needs id, author, "
              "size and positions. Optional slot groups alternatives, plane separates depths, score is "
              "0..100.",
              {{"action",
                {{"type", "string"},
                 {"enum", {"status", "plan", "trace", "observe", "preview", "signal", "presence", "remember", "recall", "merge", "studio", "workspace", "counterfactual"}}}},
               {"point", tuple(2)},
               {"author", text},
               {"after", integer},
               {"intent", text},
               {"work", {{"type","object"},{"required",{"kind"}}}},
               {"ttl", integer},
               {"ops", {{"oneOf", {batch, block}}}},
               {"region", tuple(4)},
               {"hide", {{"type", "array"}, {"items", text}}},
               {"parts", {{"type", "array"}, {"items", {{"type", "object"}, {"required", {"author", "why", "ops"}}}}}},
               {"apply", {{"type", "boolean"}}},
               {"analyze", {{"type", "boolean"}}},
               {"watch", {{"type", "array"}, {"items", text}, {"maxItems", 32}}},
               {"thumbnail", {{"type", "boolean"}}},
               {"size", integer},
               {"event", {{"type", "object"}, {"required", {"kind"}},
                          {"properties", {{"kind", {{"enum", {"direction", "decline", "retire-idea", "profile", "demand", "intend", "cancel", "offer", "accept", "release", "review"}}}}}}}},
               {"memory", {{"type", "object"}, {"required", {"id", "kind", "why"}}}},
               {"id", text},
               {"path", text},
               {"parameters", {{"type", "object"}}},
               {"signal", {{"type", "object"}, {"required", {"kind"}}}},
               {"offers", {{"type", "array"}, {"minItems", 1}, {"maxItems", 64}, {"items", offer}}},
               {"avoid", {{"type", "array"}, {"items", text}}},
               {"expect", integer}}),
         tool("history", "Read revisions, authors, and operations.", Json::object()),
         tool("navigate",
              "Undo, redo or check out a revision. For undo-author pass target. Supply the current version "
              "as expect.",
              {{"action", {{"type", "string"}, {"enum", {"undo", "redo", "checkout", "undo-author"}}}},
               {"revision", integer},
               {"target", text},
               {"author", text},
               {"expect", integer}},
              {"action", "expect"})});
}

struct Preview {
    std::string dir = (std::filesystem::temp_directory_path() / "iflow-XXXXXX").string();
    Preview() {
        if (!mkdtemp(dir.data())) throw std::runtime_error("Cannot create temporary directory");
    }
    ~Preview() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

int versionNumber(const Json &value) {
    if (!value.is_number_integer() || value < 0 || value > INT_MAX)
        throw std::runtime_error("Expected a nonnegative integer version or revision");
    return value.get<int>();
}

Json callTool(const std::string &project, const std::string &name, const Json &args) {
    if (!args.is_object()) throw std::runtime_error("Expected tool arguments");
    Json result, content = Json::array();
    if (name == "schema")
        result = Json::parse(operationSchema(args.value("action", "")));
    else {
        Session session(project);
        result = session.status();
        if (name == "info")
            result["document"] = Json::parse(documentJson(session.read()));
        else if (name == "svg")
            result["svg"] = documentSVG(session.read(), args.value("strict", false));
        else if (name == "team")
            result = session.team(args);
        else if (name == "history")
            result = session.history();
        else if (name == "reserve") {
            if (args.contains("region") && args.contains("release"))
                throw std::runtime_error("Choose region or release");
            result["reservations"] =
                session.reserve(args.value("author", "mcp"), args.value("region", Json(nullptr)),
                                args.contains("ttl") ? versionNumber(args.at("ttl")) : 300,
                                args.contains("release") ? versionNumber(args.at("release")) : -1);
        } else if (name == "inspect") {
            auto options = args;
            options["reservations"] = session.reservations();
            if (args.contains("against")) throw std::runtime_error("File access is disabled for MCP tools");
            auto doc = session.read();
            if (args.value("thumbnail", false)) {
                Preview tmp;
                auto path = tmp.dir + "/preview.png";
                if (args.value("size", 256) > 1024)
                    throw std::runtime_error("Maximum thumbnail size is 1024");
                result["inspection"] = inspectScene(doc, options, path);
                std::ifstream input(path, std::ios::binary);
                content.push_back({{"type", "image"}, {"mimeType", "image/png"}, {"data", base64(input)}});
            } else
                result["inspection"] = inspectScene(doc, options, "");
        } else if (name == "edit") {
            if (args.contains("expect")) session.expect(versionNumber(args.at("expect")));
            const auto &input = args.at("ops");
            if (!input.is_array() && !input.contains("shapes"))
                throw std::runtime_error("Expected an ops array or a compact shapes block");
            std::istringstream in(input.dump());
            auto ops = readJsonOps(in, "ops");
            for (auto &op : ops)
                if (op.params.count("file") || op.params.count("font") || op.params.count("out"))
                    throw std::runtime_error("File access is disabled for MCP tools");
            result = session.edit(ops, args.value("author", "mcp"));
        } else if (name == "navigate") {
            session.expect(versionNumber(args.at("expect")));
            auto action = args.at("action").get<std::string>();
            if (action == "undo-author")
                result = session.undoAuthor(args.at("target"), args.value("author", "mcp"));
            else
                result =
                    session.navigate(action, action == "checkout" ? versionNumber(args.at("revision")) : -1,
                                     args.value("author", "mcp"));
        } else
            throw std::runtime_error("Unknown tool");
        auto attach = [&](Json &png) {
            content.push_back({{"type","image"},{"mimeType","image/png"},{"data",png}});
            png = content.size()-1;
        };
        if (result.contains("crop")) attach(result.at("crop").at("png"));
        if (result.contains("alternatives"))
            for (auto &option : result.at("alternatives")) attach(option.at("png"));
        if (result.contains("proof"))
            for (auto key : {"before","after","diff"}) attach(result.at("proof").at(key));
        if (result.contains("comparison")) {
            for (auto key : {"with", "without"}) {
                auto &view = result.at("comparison").at(key);
                if (!view.contains("png")) continue;
                content.push_back({{"type", "image"}, {"mimeType", "image/png"}, {"data", view.at("png")}});
                view["png"] = content.size() - 1;
            }
        }
        if (result.contains("feedback") && result["feedback"].contains("before")) {
            for (auto key : {"before", "after", "diff"}) {
                auto &path = result["feedback"][key];
                std::ifstream input(path.get<std::string>(), std::ios::binary);
                path = content.size();
                content.push_back({{"type", "image"}, {"mimeType", "image/png"}, {"data", base64(input)}});
            }
        }
    }
    content.push_back({{"type", "text"}, {"text", result.dump()}});
    return {{"content", content}, {"structuredContent", result}};
}

Json request(const std::string &project, const Json &msg, bool &initialized) {
    const auto method = msg.at("method").get<std::string>();
    auto params = msg.value("params", Json::object());
    if (method == "initialize") {
        auto version = params.value("protocolVersion", "");
        if (version != "2025-06-18" && version != "2025-03-26" && version != "2024-11-05")
            version = "2025-11-25";
        initialized = true;
        return {{"protocolVersion", version},
                {"capabilities", {{"tools", Json::object()}}},
                {"serverInfo", {{"name", "image-flow"}, {"version", "1.0"}}}};
    }
    if (method == "ping") return Json::object();
    if (!initialized) throw std::runtime_error("Initialize before requesting tools");
    if (method == "tools/list") return {{"tools", tools()}};
    if (method != "tools/call") throw std::invalid_argument("Method not found");
    auto name = params.at("name").get<std::string>();
    try {
        return callTool(project, name, params.value("arguments", Json::object()));
    } catch (const std::exception &e) {
        return {{"isError", true}, {"content", Json::array({{{"type", "text"}, {"text", e.what()}}})}};
    }
}
} // namespace

int runMcp(const std::vector<std::string> &args) {
    std::string project, line;
    if (!getFlagValue(args, "--project", project)) throw std::runtime_error("mcp requires --project");
    project = std::filesystem::canonical(project).string();
    bool initialized = false;
    while (std::getline(std::cin, line)) {
        Json reply = {{"jsonrpc", "2.0"}, {"id", nullptr}};
        try {
            auto msg = Json::parse(line);
            if (!msg.is_object() || msg.value("jsonrpc", "") != "2.0" || !msg.contains("method"))
                reply["error"] = {{"code", -32600}, {"message", "Invalid request"}};
            else {
                if (!msg.contains("id")) continue;
                reply["id"] = msg["id"];
                reply["result"] = request(project, msg, initialized);
            }
        } catch (const Json::parse_error &) {
            reply["error"] = {{"code", -32700}, {"message", "Parse error"}};
        } catch (const std::invalid_argument &e) {
            reply["error"] = {{"code", -32601}, {"message", e.what()}};
        } catch (const std::exception &e) {
            reply["error"] = {{"code", -32602}, {"message", e.what()}};
        }
        std::cout << reply.dump(-1, ' ', false, Json::error_handler_t::replace) << std::endl;
    }
    return 0;
}
