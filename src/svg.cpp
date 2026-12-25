#include "svg.h"
#include "cairo_surface.h"
#include <cstdlib>

#include "layer.h"
#include "transform.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace {
std::size_t pixelIndex(int x, int y, int width) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + (c - 'a');
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + (c - 'A');
    }
    return 0;
}

struct XmlNode {
    std::string name;
    std::unordered_map<std::string, std::string> attrs;
    std::vector<XmlNode> children;
    std::size_t insertAt = 0;
    std::unordered_map<std::string,std::size_t> positions;
};

class XmlParser {
public:
    explicit XmlParser(const std::string& text) : m_text(text), m_pos(0) {}

    XmlNode parse() {
        skipProlog();
        skipWhitespace();
        XmlNode root = parseElement();
        return root;
    }

private:
    const std::string& m_text;
    std::size_t m_pos;

    void skipWhitespace() {
        while (m_pos < m_text.size() && std::isspace(static_cast<unsigned char>(m_text[m_pos]))) {
            ++m_pos;
        }
    }

    bool startsWith(const std::string& token) const {
        return m_text.compare(m_pos, token.size(), token) == 0;
    }

    void skipProlog() {
        skipWhitespace();
        if (startsWith("<?xml")) {
            std::size_t end = m_text.find("?>", m_pos);
            if (end == std::string::npos) {
                throw std::runtime_error("Malformed XML prolog");
            }
            m_pos = end + 2;
        }
        while (true) {
            skipWhitespace();
            if (startsWith("<!--")) {
                std::size_t end = m_text.find("-->", m_pos);
                if (end == std::string::npos) {
                    throw std::runtime_error("Unterminated XML comment");
                }
                m_pos = end + 3;
                continue;
            }
            break;
        }
    }

    XmlNode parseElement(int depth = 0) {
        if (depth > 128) throw std::runtime_error("SVG is too deeply nested");
        expect('<');
        if (m_pos < m_text.size() && m_text[m_pos] == '/') {
            throw std::runtime_error("Unexpected closing tag");
        }

        XmlNode node;
        node.name = parseName();
        node.insertAt = m_pos;
        skipWhitespace();
        while (m_pos < m_text.size() && m_text[m_pos] != '>' && m_text[m_pos] != '/') {
            const std::string key = parseName();
            skipWhitespace();
            expect('=');
            skipWhitespace();
            if (!node.positions.emplace(key,m_pos+1).second) throw std::runtime_error("Duplicate SVG attribute");
            const std::string value = parseQuoted();
            node.attrs[key] = value;
            skipWhitespace();
        }

        if (m_pos < m_text.size() && m_text[m_pos] == '/') {
            ++m_pos;
            expect('>');
            return node;
        }

        expect('>');

        while (true) {
            skipWhitespace();
            if (startsWith("<!--")) {
                std::size_t end = m_text.find("-->", m_pos);
                if (end == std::string::npos) {
                    throw std::runtime_error("Unterminated XML comment");
                }
                m_pos = end + 3;
                continue;
            }
            if (startsWith("</")) {
                m_pos += 2;
                const std::string closeName = parseName();
                skipWhitespace();
                expect('>');
                if (closeName != node.name) {
                    throw std::runtime_error("Mismatched XML closing tag");
                }
                break;
            }
            if (m_pos >= m_text.size()) {
                throw std::runtime_error("Unexpected end of XML");
            }
            if (m_text[m_pos] == '<') {
                node.children.push_back(parseElement(depth + 1));
            } else {
                skipText();
            }
        }

        return node;
    }

    void skipText() {
        while (m_pos < m_text.size() && m_text[m_pos] != '<') {
            ++m_pos;
        }
    }

    void expect(char c) {
        if (m_pos >= m_text.size() || m_text[m_pos] != c) {
            throw std::runtime_error("Malformed XML");
        }
        ++m_pos;
    }

    std::string parseName() {
        if (m_pos >= m_text.size() || !(std::isalpha(static_cast<unsigned char>(m_text[m_pos])) || m_text[m_pos] == '_')) {
            throw std::runtime_error("Expected XML name");
        }
        std::size_t start = m_pos++;
        while (m_pos < m_text.size()) {
            const char c = m_text[m_pos];
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == ':') {
                ++m_pos;
            } else {
                break;
            }
        }
        return m_text.substr(start, m_pos - start);
    }

    std::string parseQuoted() {
        if (m_pos >= m_text.size() || (m_text[m_pos] != '"' && m_text[m_pos] != '\'')) {
            throw std::runtime_error("Expected quoted XML attribute");
        }
        const char quote = m_text[m_pos++];
        std::size_t start = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] != quote) {
            ++m_pos;
        }
        if (m_pos >= m_text.size()) {
            throw std::runtime_error("Unterminated XML attribute");
        }
        std::string value = m_text.substr(start, m_pos - start);
        ++m_pos;
        return value;
    }
};

bool parseIntAttr(const std::unordered_map<std::string, std::string>& attrs, const std::string& name, int& out) {
    auto it = attrs.find(name);
    if (it == attrs.end()) {
        return false;
    }
    const std::string& value = it->second;
    if (value.empty()) {
        return false;
    }
    std::size_t i = 0;
    while (i < value.size() && std::isdigit(static_cast<unsigned char>(value[i]))) {
        ++i;
    }
    if (i == 0) {
        return false;
    }
    out = std::stoi(value.substr(0, i));
    return true;
}

bool parseViewBox(const std::unordered_map<std::string, std::string>& attrs, double& outMinX, double& outMinY, double& outW, double& outH) {
    auto it = attrs.find("viewBox");
    if (it == attrs.end()) {
        return false;
    }
    std::stringstream ss(it->second);
    double values[4] = {0.0, 0.0, 0.0, 0.0};
    int idx = 0;
    while (idx < 4) {
        if (!(ss >> values[idx])) {
            return false;
        }
        ++idx;
    }
    if (values[2] <= 0.0 || values[3] <= 0.0) {
        return false;
    }
    outMinX = values[0];
    outMinY = values[1];
    outW = values[2];
    outH = values[3];
    return true;
}

std::vector<double> parseTransformArgs(const std::string& payload) {
    std::string normalized = payload;
    std::replace(normalized.begin(), normalized.end(), ',', ' ');
    std::stringstream ss(normalized);
    std::vector<double> values;
    double v = 0.0;
    while (ss >> v) {
        values.push_back(v);
    }
    return values;
}

Transform2D parseTransform(const std::unordered_map<std::string, std::string>& attrs) {
    auto it = attrs.find("transform");
    if (it == attrs.end()) {
        return Transform2D::identity();
    }

    const std::string& value = it->second;
    std::size_t pos = 0;
    Transform2D total = Transform2D::identity();

    while (pos < value.size()) {
        while (pos < value.size() && std::isspace(static_cast<unsigned char>(value[pos]))) {
            ++pos;
        }
        if (pos >= value.size()) {
            break;
        }
        std::size_t nameStart = pos;
        while (pos < value.size() && std::isalpha(static_cast<unsigned char>(value[pos]))) {
            ++pos;
        }
        if (nameStart == pos) {
            break;
        }
        const std::string name = value.substr(nameStart, pos - nameStart);
        while (pos < value.size() && std::isspace(static_cast<unsigned char>(value[pos]))) {
            ++pos;
        }
        if (pos >= value.size() || value[pos] != '(') {
            break;
        }
        ++pos;
        std::size_t end = value.find(')', pos);
        if (end == std::string::npos) {
            break;
        }
        const std::string payload = value.substr(pos, end - pos);
        pos = end + 1;

        const std::vector<double> args = parseTransformArgs(payload);
        if (name == "translate" && !args.empty()) {
            const double dx = args[0];
            const double dy = args.size() > 1 ? args[1] : 0.0;
            Transform2D op = Transform2D::translation(dx, dy);
            total *= op;
        } else if (name == "rotate" && !args.empty()) {
            const double angle = args[0];
            if (args.size() >= 3) {
                Transform2D op = Transform2D::rotationRadians(angle * 3.14159265358979323846 / 180.0, args[1], args[2]);
                total *= op;
            } else {
                Transform2D op = Transform2D::rotationRadians(angle * 3.14159265358979323846 / 180.0);
                total *= op;
            }
        } else if (name == "scale" && !args.empty()) {
            total *= Transform2D::scaling(args[0], args.size() > 1 ? args[1] : args[0]);
        } else if (name == "matrix" && args.size() == 6) {
            total *= Transform2D::fromMatrix(args[0], args[1], args[2], args[3], args[4], args[5]);
        } else {
            throw std::runtime_error("Unsupported SVG transform: " + name);
        }
    }

    return total;
}

struct PreserveAspectRatio {
    bool valid = false;
    bool none = false;
    bool slice = false;
    double alignX = 0.5;
    double alignY = 0.5;
};

PreserveAspectRatio parsePreserveAspectRatio(const std::unordered_map<std::string, std::string>& attrs) {
    PreserveAspectRatio par;
    auto it = attrs.find("preserveAspectRatio");
    if (it == attrs.end()) {
        par.valid = true;
        return par;
    }

    std::stringstream ss(it->second);
    std::string token;
    if (!(ss >> token)) {
        par.valid = false;
        return par;
    }
    if (token == "none") {
        par.valid = true;
        par.none = true;
        return par;
    }

    if (token == "xMinYMin") {
        par.alignX = 0.0;
        par.alignY = 0.0;
    } else if (token == "xMidYMin") {
        par.alignX = 0.5;
        par.alignY = 0.0;
    } else if (token == "xMaxYMin") {
        par.alignX = 1.0;
        par.alignY = 0.0;
    } else if (token == "xMinYMid") {
        par.alignX = 0.0;
        par.alignY = 0.5;
    } else if (token == "xMidYMid") {
        par.alignX = 0.5;
        par.alignY = 0.5;
    } else if (token == "xMaxYMid") {
        par.alignX = 1.0;
        par.alignY = 0.5;
    } else if (token == "xMinYMax") {
        par.alignX = 0.0;
        par.alignY = 1.0;
    } else if (token == "xMidYMax") {
        par.alignX = 0.5;
        par.alignY = 1.0;
    } else if (token == "xMaxYMax") {
        par.alignX = 1.0;
        par.alignY = 1.0;
    } else {
        par.valid = false;
        return par;
    }

    std::string mode;
    if (ss >> mode) {
        par.slice = (mode == "slice");
    }
    par.valid = true;
    return par;
}

bool parseColorAttr(const std::unordered_map<std::string, std::string>& attrs, Color& out) {
    auto it = attrs.find("fill");
    if (it == attrs.end()) {
        return false;
    }
    const std::string& value = it->second;
    static const std::unordered_map<std::string, Color> colors = {
        {"black", {0,0,0}}, {"white", {255,255,255}}, {"red", {255,0,0}},
        {"green", {0,128,0}}, {"blue", {0,0,255}}, {"yellow", {255,255,0}}, {"gray", {128,128,128}}
    };
    if (colors.count(value)) {
        out = colors.at(value);
        return true;
    }
    if (value.size() == 4 && value[0] == '#') {
        out = Color(hexValue(value[1])*17, hexValue(value[2])*17, hexValue(value[3])*17);
        return true;
    }
    if (value.compare(0, 4, "rgb(") == 0) {
        std::size_t start = 4;
        std::size_t end = value.find(')', start);
        if (end == std::string::npos) {
            return false;
        }
        const std::string payload = value.substr(start, end - start);
        std::stringstream ss(payload);
        std::string token;
        int values[3] = {0, 0, 0};
        int idx = 0;
        while (std::getline(ss, token, ',') && idx < 3) {
            values[idx++] = std::stoi(token);
        }
        if (idx != 3) {
            return false;
        }
        out = Color(static_cast<std::uint8_t>(values[0]),
                    static_cast<std::uint8_t>(values[1]),
                    static_cast<std::uint8_t>(values[2]));
        return true;
    }
    if (!value.empty() && value[0] == '#' && value.size() >= 7) {
        const int r = (hexValue(value[1]) << 4) + hexValue(value[2]);
        const int g = (hexValue(value[3]) << 4) + hexValue(value[4]);
        const int b = (hexValue(value[5]) << 4) + hexValue(value[6]);
        out = Color(static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g), static_cast<std::uint8_t>(b));
        return true;
    }
    return false;
}
} // namespace

SVGImage::SVGImage() : m_width(0), m_height(0) {}

SVGImage::SVGImage(int width, int height, const Color& fill)
    : m_width(width), m_height(height), m_pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), fill) {
    if (width <= 0 || height <= 0) {
        throw std::invalid_argument("Image dimensions must be positive");
    }
}

int SVGImage::width() const {
    return m_width;
}

int SVGImage::height() const {
    return m_height;
}

bool SVGImage::inBounds(int x, int y) const {
    return x >= 0 && x < m_width && y >= 0 && y < m_height;
}

const Color& SVGImage::getPixel(int x, int y) const {
    if (!inBounds(x, y)) {
        throw std::out_of_range("Pixel out of bounds");
    }
    return m_pixels[pixelIndex(x, y, m_width)];
}

void SVGImage::setPixel(int x, int y, const Color& color) {
    if (!inBounds(x, y)) {
        return;
    }
    m_pixels[pixelIndex(x, y, m_width)] = color;
}

std::uint8_t SVGImage::alphaAt(int x, int y) const {
    return m_alpha.empty() ? 255 : m_alpha.at(pixelIndex(x, y, m_width));
}

void SVGImage::setAlpha(int x, int y, std::uint8_t alpha) {
    if (m_alpha.empty()) m_alpha.resize(m_pixels.size(), 255);
    m_alpha.at(pixelIndex(x, y, m_width)) = alpha;
}

bool SVGImage::save(const std::string& filename) const {
    if (m_width <= 0 || m_height <= 0) {
        return false;
    }

    std::ofstream out(filename);
    if (!out) {
        return false;
    }

    const Color background = m_pixels.empty() ? Color(255, 255, 255) : m_pixels.front();

    out << "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"" << m_width
        << "\" height=\"" << m_height << "\" viewBox=\"0 0 " << m_width << " " << m_height << "\">\n";
    out << "  <rect width=\"" << m_width << "\" height=\"" << m_height
        << "\" fill=\"rgb(" << static_cast<int>(background.r) << "," << static_cast<int>(background.g) << ","
        << static_cast<int>(background.b) << ")\"/>\n";

    for (int y = 0; y < m_height; ++y) {
        for (int x = 0; x < m_width; ++x) {
            const Color& px = m_pixels[pixelIndex(x, y, m_width)];
            if (px.r == background.r && px.g == background.g && px.b == background.b) {
                continue;
            }
            out << "  <rect x=\"" << x << "\" y=\"" << y << "\" width=\"1\" height=\"1\" fill=\"rgb("
                << static_cast<int>(px.r) << "," << static_cast<int>(px.g) << "," << static_cast<int>(px.b)
                << ")\"/>\n";
        }
    }

    out << "</svg>\n";
    return static_cast<bool>(out);
}

namespace {
double svgNumber(const std::string& value) {
    std::size_t used;
    double n = std::stod(value, &used);
    if (!std::isfinite(n) || (used != value.size() && value.substr(used) != "px"))
        throw std::runtime_error("Invalid SVG number " + value);
    return n;
}

} // namespace

void svgPath(cairo_t* cr, const std::string& data) {
    const char* p = data.c_str();
    auto skip = [&]() { while (*p == ',' || std::isspace(static_cast<unsigned char>(*p))) ++p; };
    auto read = [&]() {
        skip();
        char* end;
        double n = std::strtod(p, &end);
        if (p == end || !std::isfinite(n)) throw std::runtime_error("Invalid SVG path coordinate");
        p = end;
        return n;
    };
    char command = 0;
    for (;;) {
        skip();
        if (!*p) return;
        if (std::isalpha(static_cast<unsigned char>(*p))) command = *p++;
        if (!command) throw std::runtime_error("Missing SVG path command");
        double x, y;
        cairo_get_current_point(cr, &x, &y);
        const bool relative = command >= 'a';
        auto nextX = [&] { return read() + (relative ? x : 0); };
        auto nextY = [&] { return read() + (relative ? y : 0); };
        switch (std::toupper(command)) {
            case 'M': {
                double u = nextX(), v = nextY();
                cairo_move_to(cr, u, v);
                command = relative ? 'l' : 'L';
                break;
            }
            case 'L': {
                double u = nextX(), v = nextY();
                cairo_line_to(cr, u, v);
                break;
            }
            case 'H': cairo_line_to(cr, nextX(), y); break;
            case 'V': cairo_line_to(cr, x, nextY()); break;
            case 'C': {
                double a = nextX(), b = nextY(), c = nextX(), d = nextY(), u = nextX(), v = nextY();
                cairo_curve_to(cr, a, b, c, d, u, v);
                break;
            }
            case 'Q': {
                double a = nextX(), b = nextY(), u = nextX(), v = nextY();
                cairo_curve_to(cr, (x + 2*a)/3, (y + 2*b)/3, (u + 2*a)/3, (v + 2*b)/3, u, v);
                break;
            }
            case 'Z': cairo_close_path(cr); command = 0; break;
            default: throw std::runtime_error(std::string("Unsupported SVG path command: ") + command);
        }
    }
}

namespace {
} // namespace

std::string readSVGSource(const std::string& filename) {
    std::ifstream in(filename);
    if (!in) {
        throw std::runtime_error("Cannot open SVG file: " + filename);
    }

    std::ostringstream buffer;
    buffer << in.rdbuf();
    return buffer.str();
}

namespace {
SVGImage loadSVGImpl(const std::string& content, int forcedWidth, int forcedHeight, bool useForcedSize,
                     std::pair<int,int>* dimensions = nullptr) {

    XmlParser parser(content);
    XmlNode root = parser.parse();
    if (root.name != "svg") {
        throw std::runtime_error("Root element is not svg");
    }
    int width = 0;
    int height = 0;
    double viewMinX = 0.0;
    double viewMinY = 0.0;
    double viewW = 0.0;
    double viewH = 0.0;
    bool hasViewBox = parseViewBox(root.attrs, viewMinX, viewMinY, viewW, viewH);
    if (useForcedSize) {
        if (forcedWidth <= 0 || forcedHeight <= 0) {
            throw std::runtime_error("Invalid forced raster size");
        }
        int naturalWidth, naturalHeight;
        if (!hasViewBox && parseIntAttr(root.attrs, "width", naturalWidth) &&
            parseIntAttr(root.attrs, "height", naturalHeight) && naturalWidth > 0 && naturalHeight > 0) {
            viewW = naturalWidth;
            viewH = naturalHeight;
            hasViewBox = true;
        }
        width = forcedWidth;
        height = forcedHeight;
    } else {
        const bool hasWidth = parseIntAttr(root.attrs, "width", width);
        const bool hasHeight = parseIntAttr(root.attrs, "height", height);
        if (!hasWidth || !hasHeight) {
            if (hasViewBox) {
                if (!hasWidth) {
                    width = static_cast<int>(std::lround(viewW));
                }
                if (!hasHeight) {
                    height = static_cast<int>(std::lround(viewH));
                }
            }
        }
        if (width <= 0 || height <= 0) {
            throw std::runtime_error("Invalid SVG dimensions (missing width/height or viewBox)");
        }
    }

    if (static_cast<std::uint64_t>(width) * height > 100000000)
        throw std::runtime_error("SVG exceeds maximum pixel count");
    if (dimensions) *dimensions = {width,height};

    PreserveAspectRatio par = parsePreserveAspectRatio(root.attrs);
    if (hasViewBox && !par.valid) {
        throw std::runtime_error("Invalid preserveAspectRatio");
    }
    if (!hasViewBox) {
        par.none = true;
    }

    double scaleX = 1.0;
    double scaleY = 1.0;
    double alignOffsetX = 0.0;
    double alignOffsetY = 0.0;

    if (hasViewBox) {
        const double sx = static_cast<double>(width) / viewW;
        const double sy = static_cast<double>(height) / viewH;
        if (par.none) {
            scaleX = sx;
            scaleY = sy;
        } else {
            const double scale = par.slice ? std::max(sx, sy) : std::min(sx, sy);
            scaleX = scale;
            scaleY = scale;
            const double contentW = viewW * scale;
            const double contentH = viewH * scale;
            alignOffsetX = (static_cast<double>(width) - contentW) * par.alignX;
            alignOffsetY = (static_cast<double>(height) - contentH) * par.alignY;
        }
    }

    Transform2D viewTransform = Transform2D::identity();
    if (hasViewBox) {
        viewTransform = Transform2D::translation(-viewMinX, -viewMinY);
        Transform2D scale = Transform2D::fromMatrix(scaleX, 0.0, 0.0, scaleY, alignOffsetX, alignOffsetY);
        viewTransform = scale * viewTransform;
    }

    // Validate paths and styles on an empty surface without allocating a raster.
    CairoSurface surface(CAIRO_FORMAT_ARGB32, dimensions ? 0 : width, dimensions ? 0 : height);
    auto* cr = surface.get();
    auto transform = [&](const Transform2D& t) {
        cairo_matrix_t matrix{t.a(), t.b(), t.c(), t.d(), t.tx(), t.ty()};
        cairo_transform(cr, &matrix);
    };
    transform(viewTransform);
    using Attributes = std::unordered_map<std::string, std::string>;
    std::function<void(const XmlNode&, Attributes)> visit = [&](const XmlNode& node, Attributes style) {
        const auto& tag = node.name;
        if (tag == "title" || tag == "desc" || tag == "metadata" || tag == "defs") return;
        if (node.attrs.count("style") || node.attrs.count("class"))
            throw std::runtime_error("Unsupported SVG CSS. Use presentation attributes.");
        cairo_save(cr);
        transform(parseTransform(node.attrs));
        for (const auto& [key, value] : node.attrs) {
            if (key == "fill" || key == "stroke" || key == "stroke-width" ||
                key == "fill-opacity" || key == "stroke-opacity" || key == "fill-rule")
                style[key] = value;
        }
        auto number = [&](const std::string& key, double fallback = 0.) {
            return node.attrs.count(key) ? svgNumber(node.attrs.at(key)) : fallback;
        };
        const double opacity = number("opacity", 1);
        if (opacity < 1) cairo_push_group(cr);
        if (tag == "svg" || tag == "g") {
            for (const auto& child : node.children) visit(child, style);
        } else {
            cairo_new_path(cr);
            if (tag == "rect") {
                cairo_rectangle(cr, number("x"), number("y"), number("width"), number("height"));
            } else if (tag == "circle" || tag == "ellipse") {
                const double rx = number(tag == "circle" ? "r" : "rx");
                const double ry = number(tag == "circle" ? "r" : "ry");
                if (rx > 0 && ry > 0) {
                    cairo_save(cr);
                    cairo_translate(cr, number("cx"), number("cy"));
                    cairo_scale(cr, rx, ry);
                    cairo_arc(cr, 0, 0, 1, 0, 2 * std::acos(-1.));
                    cairo_restore(cr);
                }
            } else if (tag == "line") {
                cairo_move_to(cr, number("x1"), number("y1"));
                cairo_line_to(cr, number("x2"), number("y2"));
            } else if (tag == "polygon" || tag == "polyline" || tag == "path") {
                const std::string key = tag == "path" ? "d" : "points";
                if (!node.attrs.count(key)) throw std::runtime_error("Missing SVG " + key);
                svgPath(cr, (tag == "path" ? "" : "M") + node.attrs.at(key));
                if (tag == "polygon") cairo_close_path(cr);
            } else {
                throw std::runtime_error("Unsupported SVG element: " + tag);
            }

            cairo_set_fill_rule(cr, style["fill-rule"] == "evenodd" ? CAIRO_FILL_RULE_EVEN_ODD : CAIRO_FILL_RULE_WINDING);
            for (std::string key : {"fill", "stroke"}) {
                const auto& value = style.at(key);
                if (value == "none") continue;
                Color color;
                if (!parseColorAttr({{"fill", value}}, color)) throw std::runtime_error("Unsupported SVG paint: " + value);
                cairo_set_source_rgba(cr, color.r / 255., color.g / 255., color.b / 255., svgNumber(style.at(key + "-opacity")));
                if (key == "fill") cairo_fill_preserve(cr);
                else {
                    cairo_set_line_width(cr, svgNumber(style.at("stroke-width")));
                    cairo_stroke(cr);
                }
            }
        }
        if (opacity < 1) {
            cairo_pop_group_to_source(cr);
            cairo_paint_with_alpha(cr, opacity);
        }
        cairo_restore(cr);
    };
    visit(root, {{"fill", "black"}, {"stroke", "none"}, {"stroke-width", "1"},
                 {"fill-opacity", "1"}, {"stroke-opacity", "1"}});
    surface.check();
    if (dimensions) return SVGImage();
    SVGImage image(width, height, Color(255, 255, 255));
    for (int y = 0; y < height; ++y) {
        const auto* row = reinterpret_cast<const std::uint32_t*>(surface.row(y));
        for (int x = 0; x < width; ++x) {
            const auto pixel = row[x];
            const unsigned a = pixel >> 24;
            auto channel = [&](int shift) {
                return a ? std::min(255u, (((pixel >> shift) & 255) * 255 + a / 2) / a) : 255u;
            };
            image.setPixel(x, y, Color(channel(16), channel(8), channel(0)));
            image.setAlpha(x, y, a);
        }
    }

    return image;
}
} // namespace

SVGImage SVGImage::load(const std::string& filename) {
    return loadSVGImpl(readSVGSource(filename), 0, 0, false);
}

SVGImage SVGImage::load(const std::string& filename, int rasterWidth, int rasterHeight) {
    return render(readSVGSource(filename), rasterWidth, rasterHeight);
}

SVGImage SVGImage::render(const std::string& source, int width, int height) {
    return loadSVGImpl(source, width, height, true);
}

std::pair<int,int> validateSVG(const std::string& source, int width, int height) {
    std::pair<int,int> size;
    loadSVGImpl(source,width,height,width || height,&size);
    return size;
}

namespace {
template<class Visitor>
void visitIds(const XmlNode& node, const Visitor& visit) {
    if (node.attrs.count("id")) visit(node);
    for (const auto& child : node.children) visitIds(child,visit);
}
}

std::vector<SVGElement> svgElements(const std::string& source) {
    std::vector<SVGElement> elements;
    visitIds(XmlParser(source).parse(), [&](const XmlNode& node) {
        elements.push_back({node.name,node.attrs});
    });
    return elements;
}

std::string editSVG(const std::string& source,const std::string& id,
                    const std::string& attribute,const std::string& value) {
    static const std::unordered_set<std::string> allowed = {
        "fill","stroke","opacity","stroke-width","fill-opacity","stroke-opacity","fill-rule",
        "transform","x","y","x1","x2","y1","y2","cx","cy","r","rx","ry","width","height","d","points"
    };
    if (!allowed.count(attribute) || value.find_first_of("<>&\"'") != std::string::npos)
        throw std::runtime_error("Invalid SVG attribute or value");
    auto root = XmlParser(source).parse();
    const XmlNode* target = nullptr;
    visitIds(root, [&](const XmlNode& node) {
        if (node.attrs.at("id") != id) return;
        if (target) throw std::runtime_error("Ambiguous SVG ID: " + id);
        target = &node;
    });
    if (!target) throw std::runtime_error("Unknown SVG ID: " + id);
    // Patch just this value. Preserve original whitespace, metadata and untouched XML.
    auto result = source;
    if (target->attrs.count(attribute))
        result.replace(target->positions.at(attribute), target->attrs.at(attribute).size(), value);
    else
        result.insert(target->insertAt, " " + attribute + "=\"" + value + "\"");
    return result;
}

void copyToRasterImage(const SVGImage& source, RasterImage& destination) {
    if (source.width() != destination.width() || source.height() != destination.height()) {
        throw std::invalid_argument("copyToRasterImage(SVGImage, RasterImage) dimensions must match");
    }

    for (int y = 0; y < source.height(); ++y) {
        for (int x = 0; x < source.width(); ++x) {
            destination.setPixel(x, y, source.getPixel(x, y));
            destination.setAlpha(x, y, source.alphaAt(x, y));
        }
    }
}

void copyToLayer(const SVGImage& source, Layer& destination, std::uint8_t alpha) {
    if (source.width() != destination.image().width() || source.height() != destination.image().height()) {
        throw std::invalid_argument("copyToLayer(SVGImage, Layer) dimensions must match");
    }

    for (int y = 0; y < source.height(); ++y) {
        for (int x = 0; x < source.width(); ++x) {
            const Color& p = source.getPixel(x, y);
            destination.image().setPixel(x, y, PixelRGBA8(p.r, p.g, p.b, (source.alphaAt(x, y) * alpha + 127) / 255));
        }
    }
}

void rasterizeSVGFileToRaster(const std::string& filename, RasterImage& destination) {
    const SVGImage source = SVGImage::load(filename, destination.width(), destination.height());
    copyToRasterImage(source, destination);
}

void rasterizeSVGFileToLayer(const std::string& filename, Layer& destination, std::uint8_t alpha) {
    const SVGImage source = SVGImage::load(filename, destination.image().width(), destination.image().height());
    copyToLayer(source, destination, alpha);
}

std::string svgEscape(const std::string& text) {
    std::string result;
    for (unsigned char c : text) {
        switch (c) {
        case '&': result += "&amp;"; break;
        case '"': result += "&quot;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        default: result += c < 32 ? ' ' : char(c);
        }
    }
    return result;
}

// Rebuild only the static subset consumed by the importer. Never splice the
// input XML (including scriptable attributes or external references) into a page.
std::string svgGeometry(const Layer& layer, const std::string& prefix) {
    auto root = XmlParser(layer.svgSource()).parse();
    if (!root.attrs.count("viewBox")) {
        int w, h;
        if (parseIntAttr(root.attrs, "width", w) && parseIntAttr(root.attrs, "height", h))
            root.attrs["viewBox"] = "0 0 " + std::to_string(w) + " " + std::to_string(h);
    }
    root.attrs["width"] = std::to_string(layer.width());
    root.attrs["height"] = std::to_string(layer.height());
    static const std::unordered_set<std::string> tags = {
        "svg","g","path","rect","circle","ellipse","line","polyline","polygon"};
    static const std::unordered_set<std::string> fields = {
        "id","width","height","viewBox","preserveAspectRatio","transform","opacity",
        "fill","fill-rule","fill-opacity","stroke","stroke-width","stroke-opacity",
        "d","x","y","cx","cy","r","rx","ry","x1","x2","y1","y2","points"};
    std::ostringstream out;
    out << "<g opacity=\"" << layer.svgAlpha()/255. << "\">";
    std::function<void(const XmlNode&)> visit = [&](const XmlNode& n) {
        if (!tags.count(n.name)) return;
        out << '<' << n.name;
        for (const auto& [key,raw] : n.attrs) {
            if (!fields.count(key)) continue;
            auto value = raw;
            if (key == "id") value = prefix + raw;
            if ((key == "fill" || key == "stroke") && raw != "none") {
                Color c;
                if (!parseColorAttr({{"fill",raw}},c)) continue;
                value = "rgb(" + std::to_string(c.r) + "," + std::to_string(c.g) + "," + std::to_string(c.b) + ")";
            }
            out << ' ' << key << "=\"" << svgEscape(value) << "\"";
        }
        out << '>';
        for (const auto& child : n.children) visit(child);
        out << "</" << n.name << '>';
    };
    visit(root);
    out << "</g>";
    return out.str();
}
