#include "cli_json.h"
#include "svg.h"
#include "cli_shared.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <stdexcept>
#include <unordered_set>

namespace {
using Json = nlohmann::json;

Json parseJson(std::istream& input) {
    // A duplicate action or path must not silently replace an earlier one.
    std::vector<std::unordered_set<std::string>> keys;
    return Json::parse(input, [&](int depth, Json::parse_event_t event, Json& value) {
        if (depth > 12) throw std::runtime_error("JSON is too deeply nested");
        if (event == Json::parse_event_t::object_start) keys.emplace_back();
        if (event == Json::parse_event_t::object_end) keys.pop_back();
        if (event == Json::parse_event_t::key && !keys.back().insert(value.get<std::string>()).second)
            throw std::runtime_error("Duplicate JSON key: " + value.get<std::string>());
        return true;
    });
}

std::string stringValue(const Json& value) {
    if (!value.is_string()) throw std::runtime_error("Expected a string");
    const auto& text = value.get_ref<const std::string&>();
    if (text.find('\0') != std::string::npos) throw std::runtime_error("Unexpected null character");
    return text;
}

std::string numbers(const Json& value) {
    if (!value.is_array() || value.empty()) throw std::runtime_error("Expected a numeric array");
    std::string result;
    for (const auto& n : value) {
        if (!n.is_number()) throw std::runtime_error("Expected a number");
        if (!result.empty()) result += ',';
        result += n.dump();
    }
    return result;
}

// Convert structured values directly to the existing schema's parameter values.
// No quoting, tokenization or shell interpolation is involved.
std::string parameter(const Json& value, const std::string& type) {
    if (value.is_string()) return stringValue(value);
    if (value.is_object() && type == "object") return value.dump();
    if (value.is_boolean() && type == "bool") return value.dump();
    if (value.is_number() && (type == "int" || type == "positive" || type == "num" ||
                              type == "unit" || type == "gamma" || type == "byte" ||
                              type == "seed" || type == "delay" || type == "font_size" ||
                              type == "pressure" || type == "scale")) return value.dump();
    if (type == "rgba" || type == "color" || type == "xy" || type == "pair" ||
        type == "dash" || type == "pressure" || type == "matrix" || type == "scale") return numbers(value);
    if (value.is_array() && (type == "samples" || type == "stops" || type == "points" || type == "polygon" || type == "colors" || type == "blends")) {
        std::string result;
        for (const auto& item : value) {
            if (!result.empty()) result += ';';
            if (type == "blends") {
                const auto blend = stringValue(item);
                if (blend.empty() || blend.find(';') != std::string::npos)
                    throw std::runtime_error("Expected a blend mode");
                result += blend;
            } else {
                result += numbers(item);
            }
        }
        return result;
    }
    throw std::runtime_error("Unexpected JSON value type");
}

Operation jsonOperation(const Json& item, const std::string& location) {
    if (!item.is_object() || !item.contains("action"))
        throw std::runtime_error("Expected an object with an action");
    Operation op{stringValue(item.at("action")), {}, location};
    for (auto it = item.begin(); it != item.end(); ++it) {
        if (it.key() == "action") continue;
        try {
            op.params.emplace(it.key(), parameter(it.value(), parameterType(op.action, it.key())));
        } catch (const std::exception& error) {
            throw std::runtime_error(it.key() + ": " + error.what());
        }
    }
    validateOperation(op);
    return op;
}

// Expand before execution so preflight, history, animation and undo see ordinary draw operations.
Operation compactOperation(const Json& shape, const Json& path, const std::string& location) {
    if (!shape.is_array() || shape.empty() || !shape[0].is_string())
        throw std::runtime_error("Expected [shape name, color, ...]");
    const auto& formats = compactShapes();
    const auto& tag = shape[0].get_ref<const std::string&>();
    const auto spec = std::find_if(formats.begin(), formats.end(),
                                   [&](const CompactShape& format) { return format.tag == tag; });
    if (spec == formats.end()) throw std::runtime_error("Unknown compact shape: " + tag);
    if (shape.size() != spec->fields.size() + 1)
        throw std::runtime_error(tag + " expects " + std::to_string(spec->fields.size()) + " arguments");

    Json item = {{"action", spec->action}, {"path", path}};
    for (size_t i = 0; i < spec->fields.size(); ++i) {
        const auto& field = spec->fields[i];
        const auto& value = shape[i + 1];
        if (field == "options") {
            if (!value.is_object()) throw std::runtime_error("Expected drawing options");
            for (auto it = value.begin(); it != value.end(); ++it) {
                // The enclosing block owns the layer. Preserve positional arguments
                // and delegate style validation to the full operation schema.
                if (item.contains(it.key()) || it.key() == "target" || it.key() == "mask_fill")
                    throw std::runtime_error("Cannot override " + it.key() + " in compact drawing options");
                item[it.key()] = it.value();
            }
            continue;
        }
        if (field == "d") {
            if (!value.is_string()) throw std::runtime_error("Expected path data");
        } else if (field == "rgba" || field == "points") {
            if (!value.is_array()) throw std::runtime_error("Expected an array for " + field);
        } else if (!value.is_number_integer()) {
            throw std::runtime_error("Expected an integer for " + field);
        }
        item[field] = value;
    }
    return jsonOperation(item, location);
}

void appendShapes(const Json& block, const std::string& location, std::vector<Operation>& ops) {
    if (block.size() != 2 || !block.contains("path") || !block.at("path").is_string())
        throw std::runtime_error(location + ": expected only a layer path and shapes");
    const auto& shapes = block.at("shapes");
    if (!shapes.is_array() || shapes.empty())
        throw std::runtime_error(location + ".shapes: expected a nonempty array");
    for (size_t i = 0; i < shapes.size(); ++i) {
        const auto where = location + ".shapes[" + std::to_string(i) + "]";
        try {
            ops.push_back(compactOperation(shapes[i], block.at("path"), where));
        } catch (const std::exception& error) {
            throw std::runtime_error(where + ": " + error.what());
        }
    }
}

template<class T>
Json properties(const T& node, const std::string& path, const std::string& id) {
    const auto& t = node.transform();
    return {{"id", id.empty() ? Json(nullptr) : Json(id)}, {"path", path.empty() ? "/" : path},
            {"selector", id.empty() ? "/" : "@" + id}, {"name", node.name()},
            {"visible", node.visible()}, {"opacity", node.opacity()}, {"blend", blendModeName(node.blendMode())},
            {"offset", {node.offsetX(), node.offsetY()}}, {"matrix", {t.a(), t.b(), t.c(), t.d(), t.tx(), t.ty()}}};
}

Json groupJson(const LayerGroup& group, const std::string& path, const std::string& id) {
    auto result = properties(group, path, id);
    result["type"] = "group";
    auto& children = result["children"] = Json::array();
    for (std::size_t i = 0; i < group.nodeCount(); ++i) {
        const auto& node = group.node(i);
        const auto childPath = path + "/" + std::to_string(i);
        if (node.isGroup()) {
            children.push_back(groupJson(node.asGroup(), childPath, node.id()));
        } else {
            const auto& layer = node.asLayer();
            auto child = properties(layer, childPath, node.id());
            child["type"] = "layer";
            child["width"] = layer.width();
            child["height"] = layer.height();
            if (!layer.svgSource().empty()) {
                auto& elements = child["svg_elements"] = Json::array();
                for (const auto& e : svgElements(layer.svgSource()))
                    elements.push_back({{"id",e.attributes.at("id")},{"tag",e.tag},{"attributes",e.attributes}});
            }
            child["has_mask"] = layer.hasMask();
            child["content"] = !layer.svgSource().empty() ? "svg" : layer.drawing.empty() ? "raster" : "drawing";
            children.push_back(std::move(child));
        }
        children.back()["creator"] = node.creator();
    }
    return result;
}
} // namespace

std::vector<Operation> readJsonOps(std::istream& input, const std::string& source) {
    Json data;
    try {
        data = parseJson(input);
    } catch (const std::exception& error) {
        throw std::runtime_error(source + ": " + error.what());
    }
    // Import the original collaborative pencil recordings as ordinary editable operations.
    if (data.is_object() && data.size()==1 && data.contains("strokes")) {
        const auto& strokes=data.at("strokes");
        if (!strokes.is_array() || strokes.empty()) throw std::runtime_error(source+": expected strokes");
        Json converted=Json::array({{{"action","add-layer"},{"id","paper"},{"fill",{250,248,239,255}}},
                                   {{"action","add-layer"},{"id","sketch"}}});
        for (const auto& stroke : strokes) {
            const auto kind=stroke.at("kind").get<std::string>();
            if (kind!="line" && kind!="light" && kind!="shade") throw std::runtime_error(source+": unknown stroke kind");
            converted.push_back({{"action","draw-brush"},{"path","@sketch"},{"points",stroke.at("points")},
                                 {"thickness",kind=="light"?1.44:kind=="shade"?2.3:2.1},
                                 {"rgba",{36,35,32,kind=="light"?146:kind=="shade"?82:255}}});
        }
        data=std::move(converted);
    }
    std::vector<Operation> ops;
    if (data.is_object() && data.contains("shapes")) {
        appendShapes(data, source, ops);
        return ops;
    }
    if (!data.is_array() || data.empty())
        throw std::runtime_error(source + ": expected an operation array or a compact shapes block");
    for (std::size_t i = 0; i < data.size(); ++i) {
        const auto location = source + "[" + std::to_string(i) + "]";
        if (data[i].contains("shapes")) {
            appendShapes(data[i], location, ops);
            continue;
        }
        try {
            ops.push_back(jsonOperation(data[i], location));
        } catch (const std::exception& error) {
            throw std::runtime_error(location + ": " + error.what());
        }
    }
    return ops;
}

std::string documentJson(const Document& document) {
    Json result{{"width", document.width()}, {"height", document.height()},
                {"root", groupJson(document.rootGroup(), "", "")}};
    if (!document.rules.empty()) result["rules"] = Json::parse(document.rules);
    return result.dump();
}
