#include "paint.h"
#include "cairo_surface.h"
#include "cli_ops_effects.h"
#include "cli_ops_resolve.h"
#include "cli_parse.h"
#include "cli_shared.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace {
using Params = std::unordered_map<std::string, std::string>;
std::string get(const Params &p, const char *key, const char *fallback) {
    return p.count(key) ? p.at(key) : fallback;
}

std::vector<double> list(const std::string &value, double low, double high) {
    std::vector<double> result;
    for (auto &part : splitByChar(value, ',')) {
        double n = parseDoubleStrict(part, "list");
        if (n < low || n > high) throw std::runtime_error("Number outside allowed range: " + part);
        result.push_back(n);
    }
    if (result.empty() || value.back() == ',') throw std::runtime_error("Expected a nonempty numeric list");
    return result;
}

struct Stop {
    double pos;
    PixelRGBA8 color;
};
std::vector<Stop> stops(const std::string &value) {
    std::vector<Stop> result;
    for (auto &part : splitByChar(value, ';')) {
        auto comma = part.find(',');
        if (comma == std::string::npos) throw std::runtime_error("Expected offset,r,g,b,a");
        double t = parseDoubleStrict(part.substr(0, comma), "stop");
        if (t < 0 || t > 1 || (!result.empty() && t <= result.back().pos))
            throw std::runtime_error("Gradient offsets must increase within [0,1]");
        result.push_back({t, parseRGBA(part.substr(comma + 1), true)});
    }
    if (result.size() < 2) throw std::runtime_error("Expected at least two stops");
    return result;
}

void setColor(cairo_t *cr, PixelRGBA8 c) {
    cairo_set_source_rgba(cr, c.r / 255., c.g / 255., c.b / 255., c.a / 255.);
}

void vectorPaint(const Params &p, ImageBuffer &target) {
    CairoSurface surface(CAIRO_FORMAT_ARGB32, target.width(), target.height());
    auto *cr = surface.get();
    if (!parseBoolFlag(get(p, "antialias", "true"))) cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    if (p.count("clip")) {
        svgPath(cr, p.at("clip"));
        cairo_clip(cr);
    }
    if (p.count("d"))
        svgPath(cr, p.at("d"));
    else
        cairo_rectangle(cr, 0, 0, target.width(), target.height());
    // Restrict readback to the ink extent. Keep the original coordinate
    // system for gradients, clipping and Cairo antialiasing.
    double left, top, right, bottom;
    cairo_path_extents(cr, &left, &top, &right, &bottom);
    if (p.count("stops")) {
        auto a = parseDoublePair(get(p, "from_point", "0,0"));
        auto b = p.count("to_point") ? parseDoublePair(p.at("to_point"))
                                     : std::make_pair(double(target.width()), double(target.height()));
        const bool radial = toLower(get(p, "type", "linear")) == "radial";
        auto center = p.count("center") ? parseDoublePair(p.at("center"))
                                        : std::make_pair(target.width() / 2., target.height() / 2.);
        double radius =
            p.count("radius") ? std::stod(p.at("radius")) : std::min(target.width(), target.height()) / 2.;
        std::unique_ptr<cairo_pattern_t, decltype(&cairo_pattern_destroy)> gradient(
            radial ? cairo_pattern_create_radial(center.first, center.second, 0, center.first, center.second,
                                                 radius)
                   : cairo_pattern_create_linear(a.first, a.second, b.first, b.second),
            cairo_pattern_destroy);
        for (auto [t, c] : stops(p.at("stops")))
            cairo_pattern_add_color_stop_rgba(gradient.get(), t, c.r / 255., c.g / 255., c.b / 255.,
                                              c.a / 255.);
        cairo_set_source(cr, gradient.get());
        cairo_fill_preserve(cr);
    } else if (p.count("fill")) {
        setColor(cr, parseRGBA(p.at("fill"), true));
        cairo_fill_preserve(cr);
    }
    if (p.count("pattern")) {
        int size = std::stoi(get(p, "spacing", "12"));
        CairoSurface tile(CAIRO_FORMAT_ARGB32, size, size);
        auto *pen = tile.get();
        setColor(pen, parseRGBA(get(p, "ink", "0,0,0,255"), true));
        if (toLower(p.at("pattern")) == "dots") {
            cairo_arc(pen, size / 2., size / 2., size / 6., 0, 6.28318530718);
            cairo_fill(pen);
        } else {
            for (int i : {-size, 0, size}) {
                cairo_move_to(pen, i, size);
                cairo_line_to(pen, i + size, 0);
            }
            cairo_set_line_width(pen, std::max(1., size / 6.));
            cairo_stroke(pen);
        }
        cairo_set_source_surface(cr, cairo_get_target(pen), 0, 0);
        cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_REPEAT);
        cairo_fill_preserve(cr);
    }
    if (p.count("stroke")) {
        setColor(cr, parseRGBA(p.at("stroke"), true));
        cairo_set_line_width(cr, std::stod(get(p, "stroke_width", "1")));
        const auto cap = toLower(get(p, "cap", "butt")), join = toLower(get(p, "join", "miter"));
        cairo_set_line_cap(cr, cap == "round"    ? CAIRO_LINE_CAP_ROUND
                               : cap == "square" ? CAIRO_LINE_CAP_SQUARE
                                                 : CAIRO_LINE_CAP_BUTT);
        cairo_set_line_join(cr, join == "round"   ? CAIRO_LINE_JOIN_ROUND
                                : join == "bevel" ? CAIRO_LINE_JOIN_BEVEL
                                                  : CAIRO_LINE_JOIN_MITER);
        if (p.count("dash")) {
            auto dash = list(p.at("dash"), 0.01, 100000);
            cairo_set_dash(cr, dash.data(), dash.size(), std::stod(get(p, "dash_offset", "0")));
        }
        double x0, y0, x1, y1;
        cairo_stroke_extents(cr, &x0, &y0, &x1, &y1);
        left = std::min(left, x0);
        top = std::min(top, y0);
        right = std::max(right, x1);
        bottom = std::max(bottom, y1);
        cairo_stroke(cr);
    }
    surface.check();
    const int x0 = std::clamp(std::floor(left)-1, 0., double(target.width()));
    const int x1 = std::clamp(std::ceil(right)+1, 0., double(target.width()));
    const int y0 = std::clamp(std::floor(top)-1, 0., double(target.height()));
    const int y1 = std::clamp(std::ceil(bottom)+1, 0., double(target.height()));
    for (int y = y0; y < y1; ++y) {
        auto *row = surface.row(y);
        for (int x = x0; x < x1; ++x) {
            std::uint32_t v;
            std::memcpy(&v, row + 4 * x, 4);
            unsigned alpha = v >> 24;
            if (!alpha) continue;
            auto channel = [&](int shift) { return (((v >> shift) & 255) * 255 + alpha / 2) / alpha; };
            target.paint(x, y,
                         {static_cast<uint8_t>(channel(16)), static_cast<uint8_t>(channel(8)),
                          static_cast<uint8_t>(channel(0)), static_cast<uint8_t>(alpha)},
                         255);
        }
    }
}
float hashNoise2D(int x, int y) {
    std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= (h >> 16);
    return static_cast<float>(h & 0xFFFFu) / 65535.0f;
}

float paperTooth(int x, int y) {
    const float fine = hashNoise2D(x, y);
    const float coarse = hashNoise2D(x >> 1, y >> 1);
    return 0.75f + 0.25f * (0.65f * fine + 0.35f * coarse);
}

float smoothstep(float edge0, float edge1, float x) {
    if (edge0 == edge1) {
        return x >= edge1 ? 1.0f : 0.0f;
    }
    const float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

using Points = std::vector<std::pair<double, double>>;
Points brushPoints(const Params &p) {
    Points points;
    for (auto &part : splitByChar(p.at("points"), ';')) {
        auto [x, y] = parseDoublePair(part);
        if (std::abs(x) > 1e7 || std::abs(y) > 1e7) throw std::runtime_error("Brush point out of range");
        points.emplace_back(x, y);
    }
    if (points.empty()) throw std::runtime_error("Expected brush points");
    return points;
}

// Accumulate the strongest deposit across overlapping segments so joins don't darken.
void brush(const Params &p, ImageBuffer &target) {
    auto points = brushPoints(p);
    auto pressure = list(get(p, "pressure", "1"), 0, 1);
    if (pressure.size() == 1) pressure.resize(points.size(), pressure[0]);
    auto color = parseRGBA(p.at("rgba"), true);
    double radius = std::stod(get(p, "thickness", "2.1")) / 2;
    double texture = std::stod(get(p, "texture", "1"));
    const auto style = toLower(get(p, "brush", "pencil"));
    const int w = target.width(), h = target.height();
    std::vector<float> coverage(static_cast<size_t>(w) * h);
    int pad = static_cast<int>(std::ceil(radius)) + 2;
    for (size_t i = 0; i < std::max<size_t>(1, points.size() - 1); ++i) {
        auto j = std::min(i + 1, points.size() - 1);
        auto [x0, y0] = points[i];
        auto [x1, y1] = points[j];
        double dx = x1 - x0, dy = y1 - y0, len = dx * dx + dy * dy;
        for (int y = std::max(0, int(std::min(y0, y1)) - pad);
             y <= std::min(h - 1, int(std::max(y0, y1)) + pad); ++y) {
            for (int x = std::max(0, int(std::min(x0, x1)) - pad);
                 x <= std::min(w - 1, int(std::max(x0, x1)) + pad); ++x) {
                double t =
                    len > 1e-8 ? std::clamp(((x + .5 - x0) * dx + (y + .5 - y0) * dy) / len, 0., 1.) : 0;
                double force = pressure[i] + t * (pressure[j] - pressure[i]);
                double r = radius * std::sqrt(force);
                double d = std::hypot(x + .5 - x0 - t * dx, y + .5 - y0 - t * dy);
                float cov = force * (1 - smoothstep(std::max(0., r - .65), r + .75, d));
                if (cov <= 0) continue;
                float noise = hashNoise2D(x, y);
                if (style == "pencil") cov *= .84 * (1 - texture * (1 - paperTooth(x, y)));
                if (style == "charcoal") cov *= 1 - texture * (.75 * noise + .25 * hashNoise2D(x / 3, y / 3));
                if (style == "watercolor")
                    cov *= (.26 + .42 * smoothstep(.62 * r, r, d)) * (1 - .35 * texture * noise);
                if (style == "stipple" && noise < .78 * texture) continue;
                auto &sample = coverage[y * w + x];
                sample = std::max(sample, cov);
            }
        }
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if (coverage[y * w + x] > 0) target.paint(x, y, color, std::lround(coverage[y * w + x] * 255));
}
} // namespace

void checkPaint(const Operation &op) {
    const auto &p = op.params;
    if (op.action == "draw-brush") {
        auto count = list(get(p, "pressure", "1"), 0, 1).size();
        auto n = brushPoints(p).size();
        if (count != 1 && count != n) throw std::runtime_error("Expected one pressure or one per point");
        list(get(p, "thickness", "2.1"), .01, 4096);
    }
    if (op.action == "draw-path") {
        if (!p.count("stroke") && !p.count("fill") && !p.count("stops") && !p.count("pattern"))
            throw std::runtime_error("draw-path needs stroke, fill, stops or pattern");
        if (p.count("fill") && p.count("stops")) throw std::runtime_error("Choose fill or stops");
        if (p.count("dash")) list(p.at("dash"), .01, 100000);
        if (p.count("spacing")) parseIntInRange(p.at("spacing"), "spacing", 1, 4096);
        CairoSurface test(CAIRO_FORMAT_A8, 1, 1);
        for (auto key : {"d", "clip"})
            if (p.count(key)) {
                cairo_new_path(test.get());
                svgPath(test.get(), p.at(key));
                test.check();
            }
    }
    if (p.count("stops")) {
        stops(p.at("stops"));
        if (p.count("from") || p.count("to")) throw std::runtime_error("Choose stops or from/to");
        if (p.count("radius") && std::stod(p.at("radius")) <= 0)
            throw std::runtime_error("Expected positive radius");
    }
}

bool applyPaint(Document &document, const Operation &op) {
    auto &p = op.params;
    if (op.action != "draw-path" && op.action != "draw-brush" && op.action != "drop-shadow" &&
        !(op.action == "gradient-layer" && p.count("stops")))
        return false;
    auto &layer = resolveLayerPath(document, p.at("path"));
    auto &target = resolveDrawTargetBuffer(layer, p);
    if (op.action == "draw-brush")
        brush(p, target);
    else if (op.action == "drop-shadow") {
        auto [dx, dy] = parseIntPair(get(p, "offset", "4,4"));
        auto color = parseRGBA(get(p, "rgba", "0,0,0,128"), true);
        ImageBuffer shadow(target.width(), target.height());
        for (int y = 0; y < target.height(); ++y)
            for (int x = 0; x < target.width(); ++x) {
                long long u = static_cast<long long>(x) + dx, v = static_cast<long long>(y) + dy;
                if (u >= 0 && u < target.width() && v >= 0 && v < target.height())
                    shadow.paint(u, v, color, target.getPixel(x, y).a);
            }
        blurShadow(shadow, parseIntInRange(get(p, "radius", "5"), "radius", 0, 256));
        for (int y = 0; y < target.height(); ++y)
            for (int x = 0; x < target.width(); ++x) {
                auto c = color;
                c.a = shadow.getPixel(x, y).a;
                shadow.setPixel(x, y, c);
                shadow.paint(x, y, target.getPixel(x, y), 255);
            }
        target = std::move(shadow);
    } else {
        if (op.action == "gradient-layer") target.fill({});
        vectorPaint(p, target);
    }
    return true;
}
