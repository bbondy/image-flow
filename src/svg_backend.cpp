#include "svg_backend.h"
#include "cairo_surface.h"
#include "cli_ops_core.h"
#include "cli_parse.h"
#include "cli_shared.h"
#include "svg.h"
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace {
using Json = nlohmann::json;
using Params = decltype(Operation::params);
std::string option(const Params &p, const std::string &k, const std::string &d) {
    return p.count(k) ? p.at(k) : d;
}
void paint(std::ostream &out, const std::string &key, PixelRGBA8 c) {
    out << ' ' << key << "=\"rgb(" << int(c.r) << ',' << int(c.g) << ',' << int(c.b) << ")\"";
    if (c.a != 255) out << ' ' << key << "-opacity=\"" << c.a / 255. << "\"";
}
void gradient(std::ostream &out, const Params &p, const Layer &l, const std::string &id) {
    bool radial = toLower(option(p, "type", "linear")) == "radial";
    auto tag = radial ? "radialGradient" : "linearGradient";
    out << "<defs><" << tag << " id=\"" << id << "\" gradientUnits=\"userSpaceOnUse\"";
    if (radial) {
        auto [cx, cy] = p.count("center") ? parseDoublePair(p.at("center"))
                                          : std::make_pair(l.width() / 2., l.height() / 2.);
        double r = p.count("radius") ? std::stod(p.at("radius")) : std::min(l.width(), l.height()) / 2.;
        out << " cx=\"" << cx << "\" cy=\"" << cy << "\" r=\"" << r << "\"";
    } else {
        auto [x, y] = parseDoublePair(option(p, "from_point", "0,0"));
        double inset = p.count("stops") ? 0 : 1;
        auto [u, v] = p.count("to_point") ? parseDoublePair(p.at("to_point"))
                                          : std::make_pair(l.width() - inset, l.height() - inset);
        out << " x1=\"" << x << "\" y1=\"" << y << "\" x2=\"" << u << "\" y2=\"" << v << "\"";
    }
    out << ">";
    auto stops =
        option(p, "stops", "0," + option(p, "from", "0,0,0") + ";1," + option(p, "to", "255,255,255"));
    for (auto &s : splitByChar(stops, ';')) {
        auto comma = s.find(',');
        out << "<stop offset=\"" << std::stod(s.substr(0, comma)) << "\"";
        auto c = parseRGBA(s.substr(comma + 1), true);
        out << " stop-color=\"rgb(" << int(c.r) << "," << int(c.g) << "," << int(c.b) << ")\" stop-opacity=\""
            << c.a / 255. << "\"/>";
    }
    out << "</" << tag << "></defs>\n";
}

void shape(std::ostream &out, const Layer &l, const Operation &op, const std::string &id) {
    auto &p = op.params;
    auto &a = op.action;
    bool full = a == "gradient-layer" || a == "fill-layer" || a == "draw-fill";
    bool filled = full || a.find("draw-fill-") == 0;
    bool grad = a == "gradient-layer" || p.count("stops");
    if (grad) gradient(out, p, l, id);
    auto attr = [&](const std::string &name, const std::string &key) {
        out << ' ' << name << "=\"" << svgEscape(p.at(key)) << "\"";
    };
    if (p.count("clip")) {
        out << "<defs><clipPath id=\"clip-" << id << "\"><path";
        attr("d", "clip");
        out << "/></clipPath></defs>";
    }
    auto name = a.substr(filled && !full ? 10 : 5);
    if (full) {
        if (!grad && !parseRGBA(p.at("rgba"), true).a) return;
        out << "<rect width=\"" << l.width() << "\" height=\"" << l.height() << "\"";
    } else if (a == "draw-path") {
        out << "<path";
        attr("d", "d");
    } else if (name == "rect" || name == "round-rect") {
        out << "<rect";
        for (auto k : {"x", "y", "width", "height"})
            attr(k, k);
        if (name == "round-rect") attr("rx", "radius");
    } else if (name == "circle" || name == "ellipse") {
        out << "<" << name;
        attr("cx", "cx");
        attr("cy", "cy");
        if (name == "circle")
            attr("r", "radius");
        else {
            attr("rx", "rx");
            attr("ry", "ry");
        }
    } else if (name == "polygon" || name == "polyline") {
        auto points = p.at("points");
        std::replace(points.begin(), points.end(), ';', ' ');
        out << "<" << name << " points=\"" << svgEscape(points) << "\"";
    } else if (name == "line") {
        out << "<line";
        attr("x1", "x0");
        attr("y1", "y0");
        attr("x2", "x1");
        attr("y2", "y1");
    } else if (name == "bezier" || name == "quadratic-bezier") {
        auto point = [&](std::string u, std::string v) {
            out << std::stod(p.at(u)) << ' ' << std::stod(p.at(v)) << ' ';
        };
        out << "<path d=\"M";
        point("x0", "y0");
        if (name == "bezier") {
            out << "C";
            point("cx1", "cy1");
            point("cx2", "cy2");
        } else {
            out << "Q";
            point("cx", "cy");
        }
        point("x1", "y1");
        out << "\"";
    } else
        throw std::runtime_error("Unsupported drawing in IFLOW");
    if (grad)
        out << " fill=\"url(#" << id << ")\"";
    else if (filled || p.count("fill"))
        paint(out, "fill", parseRGBA(p.at(filled ? "rgba" : "fill"), true));
    else
        out << " fill=\"none\"";
    if (p.count("stroke") || (!filled && a != "draw-path")) {
        paint(out, "stroke", parseRGBA(p.at(a == "draw-path" ? "stroke" : "rgba"), true));
        for (auto [k, v] : std::map<std::string, std::string>{{"stroke_width", "stroke-width"},
                                                              {"cap", "stroke-linecap"},
                                                              {"join", "stroke-linejoin"},
                                                              {"dash", "stroke-dasharray"},
                                                              {"dash_offset", "stroke-dashoffset"},
                                                              {"miter_limit", "stroke-miterlimit"}})
            if (p.count(k)) attr(v, k);
    }
    if (p.count("clip")) out << " clip-path=\"url(#clip-" << id << ")\"";
    out << "/>\n";
}

// Embed a single PNG for a painted layer. Other layers remain independent.
void raster(std::ostream &out, const ImageBuffer &image, const Layer *mask = nullptr) {
    int w = image.width(), h = image.height();
    CairoSurface surface(CAIRO_FORMAT_ARGB32, w, h);
    auto *raw = cairo_get_target(surface.get());
    cairo_surface_flush(raw);
    auto *data = cairo_image_surface_get_data(raw);
    for (int y = 0; y < h; ++y) {
        auto row = reinterpret_cast<uint32_t *>(data + y * cairo_image_surface_get_stride(raw));
        for (int x = 0; x < w; ++x) {
            auto c = image.getPixel(x, y);
            unsigned a = c.a;
            if (mask) {
                auto m = mask->mask().getPixel(x, y);
                a = std::lround(a * (m.a / 255.) * (m.r + m.g + m.b) / 765.);
            }
            auto pm = [&](unsigned v) { return (a * v + 127) / 255; };
            row[x] = (a << 24) | (pm(c.r) << 16) | (pm(c.g) << 8) | pm(c.b);
        }
    }
    cairo_surface_mark_dirty(raw);
    std::stringstream bytes;
    auto write = [](void *ctx, const unsigned char *block, unsigned len) {
        auto &stream = *static_cast<std::stringstream *>(ctx);
        stream.write(reinterpret_cast<const char *>(block), len);
        return stream ? CAIRO_STATUS_SUCCESS : CAIRO_STATUS_WRITE_ERROR;
    };
    if (cairo_surface_write_to_png_stream(raw, write, &bytes) != CAIRO_STATUS_SUCCESS)
        throw std::runtime_error("Cannot embed PNG in SVG");
    out << "<image width=\"" << w << "\" height=\"" << h << "\" href=\"data:image/png;base64,"
        << base64(bytes) << "\"/>\n";
}

bool needsComposite(const LayerGroup &group) {
    for (size_t i = 0; i < group.nodeCount(); ++i) {
        const auto &n = group.node(i);
        auto mode = n.isGroup() ? n.asGroup().blendMode() : n.asLayer().blendMode();
        if (mode == BlendMode::Add || mode == BlendMode::Subtract ||
            (n.isGroup() && needsComposite(n.asGroup())))
            return true;
    }
    return false;
}

void writeGroup(std::ostream &out, const LayerGroup &group, bool strict) {
    for (size_t i = 0; i < group.nodeCount(); ++i) {
        const auto &n = group.node(i);
        const auto id = n.id();
        auto begin = [&](const auto &obj) {
            auto &t = obj.transform();
            out << "<g id=\"layer-" << id << "\" data-id=\"" << id << "\" data-name=\""
                << svgEscape(obj.name()) << "\" data-creator=\"" << svgEscape(n.creator())
                << "\" transform=\"matrix(" << t.a() << " " << t.b() << " " << t.c() << " " << t.d() << " "
                << t.tx() + obj.offsetX() << " " << t.ty() + obj.offsetY() << ")\"";
            if (!obj.visible()) out << " display=\"none\"";
            if (obj.opacity() != 1) out << " opacity=\"" << obj.opacity() << "\"";
            if (obj.blendMode() != BlendMode::Normal)
                out << " style=\"mix-blend-mode:" << blendModeName(obj.blendMode()) << "\"";
            out << ">\n";
        };
        if (n.isGroup()) {
            begin(n.asGroup());
            writeGroup(out, n.asGroup(), strict);
        } else {
            const auto &layer = n.asLayer();
            begin(layer);
            out << "<svg width=\"" << layer.width() << "\" height=\"" << layer.height()
                << "\" overflow=\"hidden\">\n";
            if (layer.hasMask() || (layer.svgSource().empty() && layer.drawing.empty())) {
                if (strict) throw std::runtime_error("Raster fallback required for @" + id);
                raster(out, layer.image(), layer.hasMask() ? &layer : nullptr);
            } else if (!layer.svgSource().empty()) {
                out << svgGeometry(layer, "import-" + std::to_string(id.size()) + "-" + id + "-");
            } else {
                std::istringstream lines(layer.drawing);
                std::string line;
                int index = 0;
                while (std::getline(lines, line)) {
                    auto entry = Json::parse(line);
                    Operation op;
                    op.action = entry.at("action");
                    entry.erase("action");
                    op.params = entry.get<Params>();
                    op.params["path"] = "@" + id;
                    validateOperation(op);
                    shape(out, layer, op, "paint-" + id + "-" + std::to_string(++index));
                }
            }
            out << "</svg>\n";
        }
        out << "</g>\n";
    }
}
} // namespace

std::string documentSVG(const Document &doc, bool strict) {
    std::ostringstream out;
    out << std::setprecision(12) << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << doc.width()
        << "\" height=\"" << doc.height() << "\" viewBox=\"0 0 " << doc.width() << " " << doc.height()
        << "\">\n";
    if (needsComposite(doc.rootGroup())) {
        if (strict) throw std::runtime_error("Add/subtract blending requires a composite fallback");
        raster(out, doc.composite());
    } else
        writeGroup(out, doc.rootGroup(), strict);
    out << "</svg>\n";
    return out.str();
}

bool saveRendering(const Document &doc, const std::string &path, bool strict) {
    if (extensionLower(path) != "svg") return saveCompositeByExtension(doc.composite(), path);
    auto svg = documentSVG(doc, strict);
    std::ofstream output(path);
    output << svg;
    output.close();
    return output.good();
}
