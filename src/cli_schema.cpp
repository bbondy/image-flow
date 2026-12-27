#include "cli_ops_core.h"
#include "paint.h"
#include "shapes.h"
#include "cli_parse.h"
#include "cli_shared.h"

#include <algorithm>
#include <climits>
#include <nlohmann/json.hpp>
#include <cmath>
#include <limits>
#include <sstream>
#include <stdexcept>

namespace {
// Parameters without '=' are required. Defaults are shown for fixed values.
const std::string transform = "path matrix:matrix= translate:pair= scale:scale=1 skew:pair= rotate:num=0 pivot:pair=0,0";
const std::string instance = "id parent=/ offset:xy= rotate:num=0 scale:scale=1 opacity:unit= tint:color=";
const std::string properties = "path name= opacity:unit= visible:bool= offset:xy= blend:blend=";
const std::string draw = "path rgba:color target:image|mask=image mask_fill:color= ";
const std::string stroke = draw + "stroke_width:positive=1 cap:butt|round|square=butt join:miter|round|bevel=miter "
                                  "miter_limit:num=10 antialias:bool=false ";
const std::string blend = "normal|multiply|screen|overlay|darken|lighten|add|subtract|difference|color-dodge|colordodge";
const std::unordered_map<std::string, std::string> schemas = {
    {"modify-shape", "path sid set:object"}, {"delete-shape", "path sid"},
    {"protect", "path minimum:unit mode:strict|repair|report=strict axis:x|y=x distance:positive=64"},
    {"unprotect", "path"},
    {"attach", "path source at:pair=0.5,0.5 anchor:pair=0.5,0.5 gap:xy=0,0"},
    {"link", "path source factor:pair=1,1 light:num=0 opacity:num=0"},
    {"unlink", "path"},
    {"assign", "path agent role"},
    {"unassign", "path"},
    {"instance", "path " + instance},
    {"merge-project", "file " + instance},
    {"trim-canvas", "padding:int=0"},
    {"fit-canvas", "width:positive height:positive padding:int=0"},
    {"keyframe", "path frames:positive translate:pair=0,0 rotate:num=0 pivot:pair=0,0 scale:scale=1 opacity:unit= ease:linear|in|out|in-out=linear delay_cs:delay="},
    {"duplicate-node", "path parent=/ index:int= id="},
    {"move-node", "path parent=/ index:int="},
    {"delete-node", "path"},
    {"add-layer", "id= name=Layer width:positive= height:positive= fill:rgba= parent=/"},
    {"add-group", "id= name=Group parent=/"},
    {"add-grid-layers", "parent=/ name_prefix=Tile rows:positive=1 cols:positive=1 border:int=0 start_x:int=0 start_y:int=0 tile_width:positive= tile_height:positive= opacity:unit=1 blend:blend=normal fill:rgba= fills:colors= blends:blends="},
    {"set-layer", properties}, {"set-group", properties},
    {"set-transform", transform}, {"concat-transform", transform}, {"clear-transform", "path"},
    {"set-svg", "path element attribute value"},
    {"import-image", "path file alpha:byte=255 width:positive= height:positive="},
    {"resize-layer", "path width:positive height:positive filter:nearest|bilinear|box|boxaverage|box_average=bilinear "
                     "fit_mode:stretch|contain|cover=stretch anchor:center|top|bottom|left|right=center background:color="},
    {"fill-layer", "path rgba:rgba"}, {"mask-clear", "path"}, {"mask-enable", "path fill:rgba="},
    {"set-pixel", "path x:int y:int rgba:rgba"}, {"mask-set-pixel", "path x:int y:int rgba:rgba"},
    {"draw-brush", draw + "points:samples pressure:pressure=1 thickness:gamma=2.1 texture:unit=1 brush:pencil|ink|watercolor|charcoal|stipple=pencil"},
    {"draw-path", "path d fill:color= stroke:color= stroke_width:gamma=1 dash:dash= dash_offset:num=0 "
                  "cap:butt|round|square=butt join:miter|round|bevel=miter antialias:bool=true clip= "
                  "pattern:dots|stripes= spacing:positive=12 ink:color=0,0,0,255 target:image|mask=image mask_fill:color= "
                  "stops:stops= type:linear|radial=linear from_point:pair= to_point:pair= center:pair= radius:gamma="},
    {"drop-shadow", "path offset:xy=4,4 radius:int=5 rgba:color=0,0,0,128"},
    {"gradient-layer", "path stops:stops= type:linear|radial=linear from:color= to:color= from_point:pair= to_point:pair= center:pair= radius:num="},
    {"checker-layer", "path cell:positive=32 cell_width:positive= cell_height:positive= a:color= b:color= offset_x:int=0 offset_y:int=0"},
    {"noise-layer", "path amount:num=0.2 seed:seed=1337 monochrome:bool=false affect_alpha:bool=false"},
    {"fractal-noise", "path scale:num=64 octaves:positive=5 lacunarity:num=2 gain:num=0.5 amount:num=0.2 seed:seed=1337 monochrome:bool=true"},
    {"apply-effect", "path effect:grayscale|sepia|invert|threshold strength:num=1 preserve_alpha:bool=true threshold:byte=128 lo:color= hi:color="},
    {"gaussian-blur", "path radius:int=3 sigma:num=0"},
    {"edge-detect", "path method:sobel|canny=sobel keep_alpha:bool=true low:int=40 high:int=90"},
    {"morphology", "path op:erode|dilate=dilate radius:positive=1 iterations:positive=1"},
    {"gamma", "path value:gamma=1 gamma:gamma="},
    {"levels", "path in_black:byte=0 in_white:byte=255 gamma:gamma=1 out_black:byte=0 out_white:byte=255"},
    {"curves", "path rgb:points= r:points= g:points= b:points="},
    {"hatch", "path spacing:positive=8 line_width:positive=1 ink:color= opacity:unit=0.9 preserve_highlights:bool=true"},
    {"pencil-strokes", "path spacing:positive=8 length:positive=14 thickness:positive=1 angle:num=28 angle_jitter:num=26 jitter:int=2 ink:color= opacity:unit=0.22 min_darkness:unit=0.15 seed:seed=1337"},
    {"replace-color", "path from:color to:color tolerance:num=36 softness:num=24 preserve_luma:bool=true"},
    {"channel-mix", "path rr:num=1 rg:num=0 rb:num=0 gr:num=0 gg:num=1 gb:num=0 br:num=0 bg:num=0 bb:num=1 min:num=0 max:num=255"},
    {"draw-text", draw + "text font size:font_size x:int y:int align:left|center|right=left"},
    {"draw-fill", draw},
    {"draw-line", stroke + "x0:int y0:int x1:int y1:int"},
    {"draw-rect", draw + "x:int y:int width:positive height:positive"},
    {"draw-fill-rect", draw + "x:int y:int width:positive height:positive"},
    {"draw-round-rect", draw + "x:int y:int width:positive height:positive radius:int"},
    {"draw-fill-round-rect", draw + "x:int y:int width:positive height:positive radius:int"},
    {"draw-ellipse", draw + "cx:int cy:int rx:int ry:int"},
    {"draw-fill-ellipse", draw + "cx:int cy:int rx:int ry:int"},
    {"draw-polyline", stroke + "points:points"},
    {"draw-polygon", stroke + "points:polygon"},
    {"draw-fill-polygon", draw + "points:polygon"},
    {"draw-flood-fill", draw + "x:int y:int tolerance:int=0"},
    {"draw-circle", draw + "cx:int cy:int radius:int"},
    {"draw-fill-circle", draw + "cx:int cy:int radius:int"},
    {"draw-arc", draw + "cx:int cy:int radius:int start_deg:num= end_deg:num= start_rad:num= end_rad:num= counterclockwise:bool=false"},
    {"draw-quadratic-bezier", stroke + "x0:num y0:num cx:num cy:num x1:num y1:num"},
    {"draw-bezier", stroke + "x0:num y0:num cx1:num cy1:num cx2:num cy2:num x1:num y1:num"},
    {"frame", "delay_cs:delay=10"},
    {"emit", "file= out="}
};

const std::string& schema(const std::string& action) {
    auto it = schemas.find(action);
    if (it == schemas.end()) throw std::runtime_error("Unknown action: " + action);
    return it->second;
}

void validate(const std::string& key, const std::string& type, const std::string& value) {
    auto invalid = [&]() { throw std::runtime_error("Invalid " + key + "=" + value + " (expected " + type + ")"); };
    if (value.empty()) invalid();
    if (key == "sid" && !validNodeId(value)) invalid();
    if (key == "id") {
        if (!validNodeId(value, false)) throw std::runtime_error("Invalid node ID: " + value);
    } else if (type == "int") parseIntStrict(value, key);
    else if (type == "delay") parseIntInRange(value, key, 1, 65535);
    else if (type == "font_size") parseIntInRange(value, key, 1, 4096);
    else if (type == "positive") parseIntInRange(value, key, 1, std::numeric_limits<int>::max());
    else if (type == "byte") parseByte(value, key);
    else if (type == "bool") parseBoolFlag(value);
    else if (type == "seed") {
        if (value.find_first_not_of("0123456789") != std::string::npos || std::stoull(value) > UINT32_MAX) invalid();
    } else if (type == "num" || type == "gamma" || type == "unit") {
        const auto n = parseDoubleStrict(value, key);
        if (std::abs(n) > std::numeric_limits<float>::max() || (type == "unit" && (n < 0 || n > 1)) ||
            (type == "gamma" && n <= 0)) invalid();
    } else if (type == "color" || type == "rgba") parseRGBA(value, type == "color");
    else if (type == "xy") parseIntPair(value);
    else if (type == "pair") parseDoublePair(value);
    else if (type == "points" || type == "polygon") parseDrawPoints(value, type == "polygon" ? 3 : 2, key);
    else if (type == "colors" || type == "blends") {
        for (auto& part : splitByChar(value, ';')) validate(key, type == "colors" ? "rgba" : "blend", part);
    } else if (type == "matrix" || type == "scale") {
        auto parts = splitByChar(value, ',');
        if (type == "matrix" ? parts.size() != 6 : parts.empty() || parts.size() > 2) invalid();
        for (auto& part : parts) parseDoubleStrict(part, key);
    } else if (type == "blend" || type.find('|') != std::string::npos) {
        const auto options = splitByChar(type == "blend" ? blend : type, '|');
        if (std::find(options.begin(), options.end(), toLower(value)) == options.end()) invalid();
    } else if (key == "path" || key == "parent" || key == "source") {
        if (value.front() == '@' && validNodeId(value.substr(1))) return;
        if (value.front() != '/') throw std::runtime_error("Expected numeric path or @id for " + key);
        if (value != "/") {
            if (value.back() == '/') invalid();
            for (auto& part : splitByChar(value.substr(1), '/')) {
                if (parseIntStrict(part, key) < 0) invalid();
            }
        }
    }
}
} // namespace

const std::vector<CompactShape>& compactShapes() {
    static const std::vector<CompactShape> shapes = {
        {"rect", "draw-fill-rect", {"rgba", "x", "y", "width", "height"}},
        {"round-rect", "draw-fill-round-rect", {"rgba", "x", "y", "width", "height", "radius"}},
        {"ellipse", "draw-fill-ellipse", {"rgba", "cx", "cy", "rx", "ry"}},
        {"circle", "draw-fill-circle", {"rgba", "cx", "cy", "radius"}},
        {"poly", "draw-fill-polygon", {"rgba", "points"}},
        {"line", "draw-line", {"rgba", "x0", "y0", "x1", "y1"}},
        {"polyline", "draw-polyline", {"rgba", "points"}},
        {"path", "draw-path", {"d", "options"}},
        {"brush", "draw-brush", {"rgba", "points", "options"}},
    };
    return shapes;
}

std::string operationHelp(const std::string& action) {
    auto help = action + " " + schema(action) + (retainedPrimitive(action) ? " sid=" : "") + "\nUse key=value. Parameters marked with = are optional.";
    for (const auto& shape : compactShapes()) {
        if (shape.action != action) continue;
        help += "\nCompact shapes entry: [\"" + shape.tag + "\"";
        for (const auto& field : shape.fields) help += ", " + field;
        help += "]";
    }
    return help;
}

Operation parseOperation(const std::string& spec) {
    const auto tokens = tokenizeOpSpec(spec);
    if (tokens.empty()) throw std::runtime_error("Empty operation");
    Operation op{tokens.front(), {}};
    auto& kv = op.params;
    for (std::size_t i = 1; i < tokens.size(); ++i) {
        auto pos = tokens[i].find('=');
        if (pos == std::string::npos || !pos || pos + 1 == tokens[i].size())
            throw std::runtime_error("Expected key=value, got " + tokens[i]);
        const auto key = tokens[i].substr(0, pos);
        if (!kv.emplace(key, tokens[i].substr(pos + 1)).second)
            throw std::runtime_error("Duplicate key: " + key);
    }
    validateOperation(op);
    return op;
}

namespace {
struct Field {
    std::string name, type;
    bool required;
    std::string fallback;
};

const std::vector<Field>& fieldsFor(const std::string& action) {
    static const auto fields = [] {
        std::unordered_map<std::string, std::vector<Field>> result;
        for (const auto& [name, spec] : schemas) {
            auto& params = result[name];
            if (retainedPrimitive(name)) params.push_back({"sid", "", false, ""});
            std::istringstream input(spec);
            std::string field;
            while (input >> field) {
                const auto eq = field.find('=');
                const auto colon = field.find(':');
                params.push_back({field.substr(0, std::min(eq, colon)),
                                  colon == std::string::npos ? "" : field.substr(colon + 1, eq - colon - 1),
                                  eq == std::string::npos, eq == std::string::npos ? "" : field.substr(eq + 1)});
            }
        }
        return result;
    }();
    auto found = fields.find(action);
    if (found == fields.end()) throw std::runtime_error("Unknown action: " + action);
    return found->second;
}
} // namespace

std::string parameterType(const std::string& action, const std::string& key) {
    for (const auto& param : fieldsFor(action)) {
        if (param.name == key) return param.type;
    }
    throw std::runtime_error("Unknown key " + key + " for " + action);
}

void validateOperation(const Operation& op) {
    const auto& kv = op.params;
    std::vector<std::string> names;
    std::string missing;
    for (const auto& param : fieldsFor(op.action)) {
        names.push_back(param.name);
        if (kv.count(param.name)) validate(param.name, param.type, kv.at(param.name));
        else if (param.required) missing = param.name;
    }
    for (const auto& [key, _] : kv) {
        if (std::find(names.begin(), names.end(), key) != names.end()) continue;
        std::string hint;
        for (const auto& name : names) {
            if (name.size() == key.size() && std::is_permutation(name.begin(), name.end(), key.begin())) {
                hint = " Did you mean " + name + "?";
                break;
            }
        }
        throw std::runtime_error("Unknown key " + key + " for " + op.action + "." + hint);
    }
    if (retainedPrimitive(op.action) && kv.count("sid") && !validNodeId(kv.at("sid"),false))
        throw std::runtime_error("Choose a non-numeric shape ID");
    if (!missing.empty()) throw std::runtime_error(op.action + " requires " + missing);
    if (kv.count("index")) parseIntInRange(kv.at("index"), "index", 0, INT_MAX);
    if (kv.count("padding")) parseIntInRange(kv.at("padding"),"padding",0,1000000);
    if (kv.count("frames")) parseIntInRange(kv.at("frames"),"frames",1,10000);
    if (op.action == "attach") {
        for (auto key : {"at", "anchor"}) if (kv.count(key)) {
            auto [u,v] = parseDoublePair(kv.at(key));
            if (u < 0 || v < 0 || u > 1 || v > 1)
                throw std::runtime_error("Attachment coordinates must be in [0,1]");
        }
    }
    if (op.action == "protect" && kv.count("distance")) parseIntInRange(kv.at("distance"), "distance", 1, 1024);
    if (op.action == "assign" && kv.at("agent").size() > 256) throw std::runtime_error("Invalid agent");
    checkPaint(op);
    if (op.action == "drop-shadow" && kv.count("radius")) parseIntInRange(kv.at("radius"),"radius",0,256);
    if (op.action == "emit" && kv.count("file") + kv.count("out") != 1)
        throw std::runtime_error("emit requires either file or out");
    if (op.action == "draw-arc" && !((kv.count("start_rad") && kv.count("end_rad")) ||
                                     (kv.count("start_deg") && kv.count("end_deg"))))
        throw std::runtime_error("draw-arc requires matching start/end angles");
}

std::string operationSchema(const std::string &action) {
    using Json = nlohmann::json;
    Json result = Json::object();
    if (!action.empty()) schema(action);
    for (const auto &[name, spec] : schemas) {
        if (!action.empty() && name != action) continue;
        auto &parameters = result[name]["parameters"] = Json::object();
        for (const auto &field : fieldsFor(name)) {
            auto type = field.type;
            if (type.empty())
                type = field.name == "path" || field.name == "parent" || field.name == "source" ? "selector"
                       : field.name == "id"                           ? "id"
                                                                      : "string";
            Json p = {{"type", type}, {"required", field.required}};
            if (!field.fallback.empty()) {
                const auto& value = field.fallback;
                if (type=="bool") p["default"] = parseBoolFlag(value);
                else if (type=="int" || type=="positive" || type=="delay" || type=="seed" || type=="byte")
                    p["default"] = std::stoll(value);
                else if (type=="unit" || type=="num" || type=="gamma" || type=="scale" || type=="pressure")
                    p["default"] = std::stod(value);
                else if (type=="xy" || type=="pair" || type=="color" || type=="rgba") {
                    for (const auto& part:splitByChar(value,',')) p["default"].push_back(Json::parse(part));
                } else p["default"] = value;
            }
            if (type == "blend" || type.find('|') != std::string::npos) {
                p["type"] = "enum";
                p["values"] = splitByChar(type == "blend" ? blend : type, '|');
            }
            if (type == "id") p["pattern"] = "^[A-Za-z_][A-Za-z0-9_.-]{0,127}$";
            if (type == "selector")
                p["pattern"] = "^(/([0-9]+(/([0-9]+))*)?|@([1-9][0-9]*|[A-Za-z_][A-Za-z0-9_.-]{0,127}))$";
            if (type == "positive" || type == "int") {
                p["min"] = type == "positive" ? 1 : INT_MIN;
                p["max"] = INT_MAX;
            }
            if (type == "gamma") p["exclusiveMin"] = 0;
            if (type == "delay" || type == "font_size") {
                p["min"] = 1;
                p["max"] = type == "delay" ? 65535 : 4096;
            }
            if (type == "unit" || type == "byte" || type == "seed") {
                p["min"] = 0;
                p["max"] = type == "unit" ? 1u : type == "byte" ? 255u : UINT32_MAX;
            }
            if (type == "rgba" || type == "color") {
                p["items"] = "byte";
                p["minItems"] = type == "rgba" ? 4 : 3;
                p["maxItems"] = 4;
            }
            if (type == "matrix" || type == "pair" || type == "xy" || type == "scale") {
                p["items"] = type == "xy" ? "int" : "num";
                p["maxItems"] = type == "matrix" ? 6 : 2;
                p["minItems"] = type == "scale" ? 1 : p["maxItems"].get<int>();
            }
            if (type == "points" || type == "polygon" || type == "samples" || type == "stops" ||
                type == "colors" || type == "blends") {
                p["minItems"] = type == "polygon" ? 3 : type == "points" || type == "stops" ? 2 : 1;
                p["items"] = type == "samples"  ? "pair"
                             : type == "stops"  ? "offset [0,1] increasing followed by RGB(A)"
                             : type == "colors" ? "rgba"
                             : type == "blends" ? "blend"
                                                : "xy";
            }
            if (type == "pressure" || type == "dash") {
                p["minItems"] = 1;
                p["items"] = "num";
                p["itemMin"] = type == "pressure" ? 0. : .01;
                p["itemMax"] = type == "pressure" ? 1 : 100000;
            }
            if (field.name=="index") p["min"]=0;
            if (field.name == "frames") p["max"] = 10000;
            if (field.name == "padding") {
                p["min"] = 0;
                p["max"] = 1000000;
            }
            if (name == "drop-shadow" && field.name == "radius") {
                p["min"] = 0;
                p["max"] = 256;
            }
            if (name == "protect" && field.name == "distance") p["max"] = 1024;
            if (name == "assign" && field.name == "agent") p["maxBytes"] = 256;
            if (name == "draw-path" && field.name == "spacing") p["max"] = 4096;
            if (field.name == "thickness") {
                p["min"] = .01;
                p["max"] = 4096;
            }
            parameters[field.name] = p;
        }
        if (name == "emit") result[name]["exactlyOne"] = {"file", "out"};
        if (name == "draw-arc") result[name]["anyOf"] = {{"start_deg", "end_deg"}, {"start_rad", "end_rad"}};
        if (name == "draw-path") {
            result[name]["anyOf"] = {{"fill"}, {"stroke"}, {"stops"}, {"pattern"}};
            result[name]["exclusive"] = {"fill", "stops"};
        }
        if (name == "gradient-layer") result[name]["incompatible"] = {{"stops", "from"}, {"stops", "to"}};
        if (name == "draw-brush") result[name]["pressureCount"] = "1 or number of points";
    }
    for (const auto& shape : compactShapes()) {
        if (!result.contains(shape.action)) continue;
        auto& entry = result[shape.action]["compact"] = Json::array({shape.tag});
        for (const auto& field : shape.fields) entry.push_back(field);
    }
    return result.dump();
}
