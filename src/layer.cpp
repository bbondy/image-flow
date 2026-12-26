#include "layer.h"
#include "svg.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <unordered_set>

namespace {
constexpr std::size_t kMaxImagePixels = 100000000;
constexpr std::uint32_t kMaxIFLOWStringBytes = 1u << 20;
constexpr std::uint32_t kMaxIFLOWNodes = 1000000;

std::size_t pixelIndex(int x, int y, int width) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
}

std::size_t checkedPixelCount(int width, int height, const char* context) {
    if (width <= 0 || height <= 0) {
        throw std::invalid_argument(std::string(context) + " dimensions must be positive");
    }
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    if (w > std::numeric_limits<std::size_t>::max() / h) {
        throw std::invalid_argument(std::string(context) + " dimensions overflow pixel count");
    }
    const std::size_t pixels = w * h;
    if (pixels > kMaxImagePixels) {
        throw std::invalid_argument(std::string(context) + " exceeds maximum pixel count");
    }
    return pixels;
}

float clamp01(float v) {
    if (v < 0.0f) {
        return 0.0f;
    }
    if (v > 1.0f) {
        return 1.0f;
    }
    return v;
}

float srgbToLinear(float c) {
    if (c <= 0.04045f) {
        return c / 12.92f;
    }
    return std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float linearToSrgb(float c) {
    const float clamped = clamp01(c);
    if (clamped <= 0.0031308f) {
        return clamped * 12.92f;
    }
    return 1.055f * std::pow(clamped, 1.0f / 2.4f) - 0.055f;
}

std::uint8_t toByte(float unit) {
    const float clamped = clamp01(unit);
    return static_cast<std::uint8_t>(std::lround(clamped * 255.0f));
}

float blendChannel(BlendMode mode, float d, float s) {
    switch (mode) {
        case BlendMode::Normal:
            return s;
        case BlendMode::Multiply:
            return d * s;
        case BlendMode::Screen:
            return 1.0f - (1.0f - d) * (1.0f - s);
        case BlendMode::Overlay:
            return d < 0.5f ? (2.0f * d * s) : (1.0f - 2.0f * (1.0f - d) * (1.0f - s));
        case BlendMode::Darken:
            return std::min(d, s);
        case BlendMode::Lighten:
            return std::max(d, s);
        case BlendMode::Add:
            return std::min(1.0f, d + s);
        case BlendMode::Subtract:
            return std::max(0.0f, d - s);
        case BlendMode::Difference:
            return std::abs(d - s);
        case BlendMode::ColorDodge:
            if (s >= 1.0f) {
                return 1.0f;
            }
            return std::min(1.0f, d / std::max(1e-6f, 1.0f - s));
        default:
            return s;
    }
}

float maskWeight(const PixelRGBA8& maskPixel) {
    const float alpha = static_cast<float>(maskPixel.a) / 255.0f;
    const float luma = (static_cast<float>(maskPixel.r) + static_cast<float>(maskPixel.g) + static_cast<float>(maskPixel.b)) / (255.0f * 3.0f);
    return clamp01(alpha * luma);
}

void compositePixel(PixelRGBA8& dst, const PixelRGBA8& src, BlendMode mode, float sourceOpacityScale) {
    const float sa = (static_cast<float>(src.a) / 255.0f) * clamp01(sourceOpacityScale);
    if (sa <= 0.0f) {
        return;
    }

    const float da = static_cast<float>(dst.a) / 255.0f;

    const float sr = srgbToLinear(static_cast<float>(src.r) / 255.0f);
    const float sg = srgbToLinear(static_cast<float>(src.g) / 255.0f);
    const float sb = srgbToLinear(static_cast<float>(src.b) / 255.0f);

    const float dr = srgbToLinear(static_cast<float>(dst.r) / 255.0f);
    const float dg = srgbToLinear(static_cast<float>(dst.g) / 255.0f);
    const float db = srgbToLinear(static_cast<float>(dst.b) / 255.0f);

    const float br = blendChannel(mode, dr, sr);
    const float bg = blendChannel(mode, dg, sg);
    const float bb = blendChannel(mode, db, sb);

    const float outA = sa + da * (1.0f - sa);

    float outR = 0.0f;
    float outG = 0.0f;
    float outB = 0.0f;

    if (outA > 0.0f) {
        const float premR = dr * da * (1.0f - sa) + sr * sa * (1.0f - da) + br * sa * da;
        const float premG = dg * da * (1.0f - sa) + sg * sa * (1.0f - da) + bg * sa * da;
        const float premB = db * da * (1.0f - sa) + sb * sa * (1.0f - da) + bb * sa * da;
        outR = premR / outA;
        outG = premG / outA;
        outB = premB / outA;
    }

    dst = PixelRGBA8(toByte(linearToSrgb(outR)), toByte(linearToSrgb(outG)), toByte(linearToSrgb(outB)), toByte(outA));
}

Transform2D combineTransform(const Transform2D& parent, int offsetX, int offsetY, const Transform2D& local) {
    Transform2D combined = parent;
    combined *= Transform2D::translation(static_cast<double>(offsetX), static_cast<double>(offsetY));
    combined *= local;
    return combined;
}

void compositeLayerOnto(ImageBuffer& out, const Layer& layer, const Transform2D& parentTransform, int x, int y) {
    if (!layer.visible() || layer.opacity() <= 0.0f) {
        return;
    }

    const Transform2D transform = combineTransform(parentTransform, layer.offsetX(), layer.offsetY(), layer.transform());

    const int srcW = layer.image().width();
    const int srcH = layer.image().height();

    double minX = std::numeric_limits<double>::max();
    double minY = std::numeric_limits<double>::max();
    double maxX = std::numeric_limits<double>::lowest();
    double maxY = std::numeric_limits<double>::lowest();

    const std::pair<double, double> corners[4] = {
        transform.apply(0.0, 0.0),
        transform.apply(static_cast<double>(srcW), 0.0),
        transform.apply(0.0, static_cast<double>(srcH)),
        transform.apply(static_cast<double>(srcW), static_cast<double>(srcH))};

    for (const auto& c : corners) {
        minX = std::min(minX, c.first);
        minY = std::min(minY, c.second);
        maxX = std::max(maxX, c.first);
        maxY = std::max(maxY, c.second);
    }

    int startX = static_cast<int>(std::floor(minX));
    int startY = static_cast<int>(std::floor(minY));
    int endX = static_cast<int>(std::ceil(maxX));
    int endY = static_cast<int>(std::ceil(maxY));

    startX = std::max(startX, x);
    startY = std::max(startY, y);
    endX = std::min(endX, x + out.width());
    endY = std::min(endY, y + out.height());

    for (int dy = startY; dy < endY; ++dy) {
        for (int dx = startX; dx < endX; ++dx) {
            const auto srcPos = transform.applyInverse(static_cast<double>(dx) + 0.5, static_cast<double>(dy) + 0.5);
            const int sx = static_cast<int>(std::floor(srcPos.first));
            const int sy = static_cast<int>(std::floor(srcPos.second));
            if (!layer.image().inBounds(sx, sy)) {
                continue;
            }

            const PixelRGBA8& src = layer.image().getPixel(sx, sy);
            PixelRGBA8 dst = out.getPixel(dx - x, dy - y);

            float opacityScale = layer.opacity();
            if (layer.hasMask()) {
                opacityScale *= maskWeight(layer.mask().getPixel(sx, sy));
            }

            compositePixel(dst, src, layer.blendMode(), opacityScale);
            out.setPixel(dx - x, dy - y, dst);
        }
    }
}

void compositeBufferOnto(ImageBuffer& out, const ImageBuffer& src, BlendMode mode, float opacity) {
    for (int y = 0; y < out.height(); ++y) {
        for (int x = 0; x < out.width(); ++x) {
            const PixelRGBA8& p = src.getPixel(x, y);
            PixelRGBA8 dst = out.getPixel(x, y);
            compositePixel(dst, p, mode, opacity);
            out.setPixel(x, y, dst);
        }
    }
}

void compositeNodeOnto(ImageBuffer& out, const LayerNode& node, const Transform2D& parentTransform, const Layer* only, int x = 0, int y = 0) {
    if (node.isLayer()) {
        if (only && &node.asLayer() != only) return;
        compositeLayerOnto(out, node.asLayer(), parentTransform, x, y);
        return;
    }

    const LayerGroup& group = node.asGroup();
    if (!group.visible() || group.opacity() <= 0.0f) {
        return;
    }

    ImageBuffer groupSurface(out.width(), out.height(), PixelRGBA8(0, 0, 0, 0));
    const Transform2D groupTransform = combineTransform(parentTransform, group.offsetX(), group.offsetY(), group.transform());

    for (std::size_t i = 0; i < group.nodeCount(); ++i) {
        compositeNodeOnto(groupSurface, group.node(i), groupTransform, only, x, y);
    }

    compositeBufferOnto(out, groupSurface, group.blendMode(), group.opacity());
}
} // namespace

ImageBuffer::ImageBuffer() : m_width(0), m_height(0) {}

ImageBuffer::ImageBuffer(int width, int height, const PixelRGBA8& fill) : m_width(width), m_height(height) {
    const std::size_t pixels = checkedPixelCount(width, height, "ImageBuffer");
    m_pixels.assign(pixels, fill);
}

int ImageBuffer::width() const {
    return m_width;
}

int ImageBuffer::height() const {
    return m_height;
}

bool ImageBuffer::inBounds(int x, int y) const {
    return x >= 0 && x < m_width && y >= 0 && y < m_height;
}

const PixelRGBA8& ImageBuffer::getPixel(int x, int y) const {
    if (!inBounds(x, y)) {
        throw std::out_of_range("ImageBuffer pixel out of bounds");
    }
    return m_pixels[pixelIndex(x, y, m_width)];
}

bool ImageBuffer::trySetPixel(int x, int y, const PixelRGBA8& pixel) {
    if (!inBounds(x, y)) {
        return false;
    }
    m_pixels[pixelIndex(x, y, m_width)] = pixel;
    return true;
}

void ImageBuffer::setPixel(int x, int y, const PixelRGBA8& pixel) {
    if (!trySetPixel(x, y, pixel)) {
        throw std::out_of_range("ImageBuffer pixel out of bounds");
    }
}

void ImageBuffer::paint(int x, int y, PixelRGBA8 color, std::uint8_t coverage) {
    if (coverage && inBounds(x, y))
        compositePixel(m_pixels[pixelIndex(x, y, m_width)], color, BlendMode::Normal, coverage / 255.f);
}

void ImageBuffer::fill(const PixelRGBA8& pixel) {
    std::fill(m_pixels.begin(), m_pixels.end(), pixel);
}

Layer::Layer()
    : m_name("Layer"),
      m_visible(true),
      m_opacity(1.0f),
      m_blendMode(BlendMode::Normal),
      m_offsetX(0),
      m_offsetY(0),
      m_hasMask(false) {}

Layer::Layer(const std::string& name, int width, int height, const PixelRGBA8& fill)
    : m_name(name),
      m_visible(true),
      m_opacity(1.0f),
      m_blendMode(BlendMode::Normal),
      m_offsetX(0),
      m_offsetY(0),
      m_image(width, height, fill),
      m_hasMask(false) {}

const std::string& Layer::name() const {
    return m_name;
}

void Layer::setName(const std::string& name) {
    m_name = name;
}

bool Layer::visible() const {
    return m_visible;
}

void Layer::setVisible(bool visible) {
    m_visible = visible;
}

float Layer::opacity() const {
    return m_opacity;
}

void Layer::setOpacity(float opacity) {
    m_opacity = clamp01(opacity);
}

BlendMode Layer::blendMode() const {
    return m_blendMode;
}

void Layer::setBlendMode(BlendMode mode) {
    m_blendMode = mode;
}

int Layer::offsetX() const {
    return m_offsetX;
}

int Layer::offsetY() const {
    return m_offsetY;
}

void Layer::setOffset(int x, int y) {
    m_offsetX = x;
    m_offsetY = y;
}

float Layer::pixelAlpha(int x, int y) const {
    if (!visible()) return 0;
    float alpha = image().getPixel(x, y).a * opacity();
    return hasMask() ? alpha * maskWeight(mask().getPixel(x, y)) : alpha;
}

bool Layer::hasMask() const {
    return m_hasMask;
}

ImageBuffer& Layer::ensureMask(const PixelRGBA8& fill) {
    if (!m_hasMask) {
        m_mask = ImageBuffer(width(), height(), fill);
        m_hasMask = true;
    }
    return m_mask;
}

void Layer::enableMask(const PixelRGBA8& fill) {
    m_mask = ImageBuffer(width(), height(), fill);
    m_hasMask = true;
}

ImageBuffer& Layer::maskOrThrow() {
    if (!m_hasMask) {
        throw std::logic_error("Layer mask is not enabled");
    }
    return m_mask;
}

const ImageBuffer& Layer::maskOrThrow() const {
    if (!m_hasMask) {
        throw std::logic_error("Layer mask is not enabled");
    }
    return m_mask;
}

void Layer::clearMask() {
    m_mask = ImageBuffer();
    m_hasMask = false;
}

ImageBuffer& Layer::mask() {
    return maskOrThrow();
}

const ImageBuffer& Layer::mask() const {
    return maskOrThrow();
}

void Layer::setSVG(const std::string& source, int width, int height, std::uint8_t alpha) {
    if (source.size() > kMaxIFLOWStringBytes) throw std::runtime_error("SVG source exceeds 1 MiB");
    auto size = validateSVG(source,width,height);
    if (size.first != this->width() || size.second != this->height()) clearMask();
    drawing.clear();
    m_svg = source;
    m_svgWidth = size.first;
    m_svgHeight = size.second;
    m_svgAlpha = alpha;
    m_image = {};
}

ImageBuffer& Layer::image() {
    drawing.clear();
    if (!m_svg.empty()) {
        static_cast<const Layer&>(*this).image();
        m_svg.clear();
    }
    return m_image;
}

const ImageBuffer& Layer::image() const {
    if (!m_svg.empty() && !m_image.width()) {
        Layer rendered("",width(),height());
        copyToLayer(SVGImage::render(m_svg,width(),height()),rendered,m_svgAlpha);
        m_image = std::move(rendered.m_image);
    }
    return m_image;
}

LayerNode::LayerNode(const Layer& layer, const std::string& id, const std::string& creator) : m_id(id), m_creator(creator), m_kind(Kind::Layer), m_layer(layer) {}

LayerNode::LayerNode(const LayerGroup& group, const std::string& id, const std::string& creator)
    : m_id(id), m_creator(creator), m_kind(Kind::Group),
      m_group(std::make_unique<LayerGroup>(group)) {}

LayerNode::LayerNode(const LayerNode& other) : m_id(other.m_id), m_creator(other.m_creator), m_kind(other.m_kind), m_layer(other.m_layer) {
    if (other.m_group) {
        m_group = std::make_unique<LayerGroup>(*other.m_group);
    }
}

LayerNode& LayerNode::operator=(const LayerNode& other) {
    if (this == &other) {
        return *this;
    }

    m_id = other.m_id;
    m_creator = other.m_creator;
    m_kind = other.m_kind;
    m_layer = other.m_layer;
    if (other.m_group) {
        m_group = std::make_unique<LayerGroup>(*other.m_group);
    } else {
        m_group.reset();
    }

    return *this;
}

LayerNode::LayerNode(LayerNode&& other) noexcept = default;

LayerNode& LayerNode::operator=(LayerNode&& other) noexcept = default;

LayerNode::~LayerNode() = default;

LayerNode::Kind LayerNode::kind() const {
    return m_kind;
}

bool LayerNode::isLayer() const {
    return m_kind == Kind::Layer;
}

bool LayerNode::isGroup() const {
    return m_kind == Kind::Group;
}

Layer& LayerNode::asLayer() {
    if (!isLayer()) {
        throw std::logic_error("LayerNode is not a layer");
    }
    return m_layer;
}

const Layer& LayerNode::asLayer() const {
    if (!isLayer()) {
        throw std::logic_error("LayerNode is not a layer");
    }
    return m_layer;
}

LayerGroup& LayerNode::asGroup() {
    if (!isGroup() || !m_group) {
        throw std::logic_error("LayerNode is not a group");
    }
    return *m_group;
}

const LayerGroup& LayerNode::asGroup() const {
    if (!isGroup() || !m_group) {
        throw std::logic_error("LayerNode is not a group");
    }
    return *m_group;
}

LayerGroup::LayerGroup()
    : m_name("Group"),
      m_visible(true),
      m_opacity(1.0f),
      m_blendMode(BlendMode::Normal),
      m_offsetX(0),
      m_offsetY(0) {}

LayerGroup::LayerGroup(const std::string& name)
    : m_name(name),
      m_visible(true),
      m_opacity(1.0f),
      m_blendMode(BlendMode::Normal),
      m_offsetX(0),
      m_offsetY(0) {}

const std::string& LayerGroup::name() const {
    return m_name;
}

void LayerGroup::setName(const std::string& name) {
    m_name = name;
}

bool LayerGroup::visible() const {
    return m_visible;
}

void LayerGroup::setVisible(bool visible) {
    m_visible = visible;
}

float LayerGroup::opacity() const {
    return m_opacity;
}

void LayerGroup::setOpacity(float opacity) {
    m_opacity = clamp01(opacity);
}

BlendMode LayerGroup::blendMode() const {
    return m_blendMode;
}

void LayerGroup::setBlendMode(BlendMode mode) {
    m_blendMode = mode;
}

int LayerGroup::offsetX() const {
    return m_offsetX;
}

int LayerGroup::offsetY() const {
    return m_offsetY;
}

void LayerGroup::setOffset(int x, int y) {
    m_offsetX = x;
    m_offsetY = y;
}

Layer& LayerGroup::addLayer(const Layer& layer) {
    m_nodes.emplace_back(layer);
    return m_nodes.back().asLayer();
}

LayerGroup& LayerGroup::addGroup(const LayerGroup& group) {
    m_nodes.emplace_back(group);
    return m_nodes.back().asGroup();
}

void LayerGroup::insertNode(std::size_t index, LayerNode node) {
    if (index > m_nodes.size()) throw std::out_of_range("Invalid insertion index");
    m_nodes.insert(m_nodes.begin() + index, std::move(node));
}

LayerNode LayerGroup::extractNode(std::size_t index) {
    LayerNode result = std::move(m_nodes.at(index));
    m_nodes.erase(m_nodes.begin() + index);
    return result;
}

void LayerGroup::removeNode(std::size_t index) {
    extractNode(index);
}

std::size_t LayerGroup::nodeCount() const {
    return m_nodes.size();
}

LayerNode& LayerGroup::node(std::size_t index) {
    return m_nodes.at(index);
}

const LayerNode& LayerGroup::node(std::size_t index) const {
    return m_nodes.at(index);
}

std::size_t LayerGroup::layerCount() const {
    std::size_t count = 0;
    for (const LayerNode& nodeRef : m_nodes) {
        if (nodeRef.isLayer()) {
            ++count;
        }
    }
    return count;
}

Layer& LayerGroup::layer(std::size_t index) {
    std::size_t current = 0;
    for (LayerNode& nodeRef : m_nodes) {
        if (!nodeRef.isLayer()) {
            continue;
        }
        if (current == index) {
            return nodeRef.asLayer();
        }
        ++current;
    }
    throw std::out_of_range("LayerGroup layer index out of range");
}

const Layer& LayerGroup::layer(std::size_t index) const {
    std::size_t current = 0;
    for (const LayerNode& nodeRef : m_nodes) {
        if (!nodeRef.isLayer()) {
            continue;
        }
        if (current == index) {
            return nodeRef.asLayer();
        }
        ++current;
    }
    throw std::out_of_range("LayerGroup layer index out of range");
}

namespace {
bool findId(const LayerGroup& group, const std::string& id, std::vector<std::size_t>& path) {
    for (std::size_t i = 0; i < group.nodeCount(); ++i) {
        path.push_back(i);
        const auto& node = group.node(i);
        if (node.id() == id || (node.isGroup() && findId(node.asGroup(), id, path))) return true;
        path.pop_back();
    }
    return false;
}

std::string generateId(std::uint64_t& next) {
    if (next == UINT64_MAX) throw std::runtime_error("Node ID space exhausted");
    return std::to_string(next++);
}
} // namespace

bool validNodeId(const std::string& id, bool allowGenerated) {
    if (id.empty() || id.size() > 128) return false;
    if (id.front() >= '0' && id.front() <= '9')
        return allowGenerated && id.front() != '0' && id.find_first_not_of("0123456789") == std::string::npos;
    const std::string letters = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_";
    return letters.find(id.front()) != std::string::npos &&
           id.find_first_not_of(letters + "0123456789-.") == std::string::npos;
}

std::vector<std::size_t> Document::pathForId(const std::string& id) const {
    std::vector<std::size_t> path;
    if (!findId(m_root, id, path)) throw std::runtime_error("Unknown node ID: @" + id);
    return path;
}

void Document::assignNewIds(LayerNode& node, const std::string& id, bool preserveDescendantCreators) {
    if (!id.empty()) {
        std::vector<std::size_t> path;
        if (!validNodeId(id, false)) throw std::runtime_error("Invalid node ID: " + id);
        if (findId(m_root, id, path)) throw std::runtime_error("Duplicate node ID: " + id);
    }
    node.m_creator = m_author;
    node.m_id = id.empty() ? generateId(m_nextId) : id;
    if (node.isGroup()) {
        auto& group = node.asGroup();
        for (std::size_t i = 0; i < group.nodeCount(); ++i) {
            auto& child = group.node(i);
            const auto original = child.creator();
            assignNewIds(child, {}, preserveDescendantCreators);
            if (preserveDescendantCreators) child.m_creator = original;
        }
    }
}

Document::Document(int width, int height) : m_width(width), m_height(height), m_root("Root") {
    if (width <= 0 || height <= 0) {
        throw std::invalid_argument("Document dimensions must be positive");
    }
}

int Document::width() const {
    return m_width;
}

int Document::height() const {
    return m_height;
}

Layer& Document::addLayer(const Layer& layer) {
    auto& result = m_root.addLayer(layer);
    assignNewIds(m_root.node(nodeCount() - 1));
    return result;
}

LayerGroup& Document::addGroup(const LayerGroup& group) {
    auto& result = m_root.addGroup(group);
    assignNewIds(m_root.node(nodeCount() - 1));
    return result;
}

std::size_t Document::nodeCount() const {
    return m_root.nodeCount();
}

LayerNode& Document::node(std::size_t index) {
    return m_root.node(index);
}

const LayerNode& Document::node(std::size_t index) const {
    return m_root.node(index);
}

std::size_t Document::layerCount() const {
    return m_root.layerCount();
}

Layer& Document::layer(std::size_t index) {
    return m_root.layer(index);
}

const Layer& Document::layer(std::size_t index) const {
    return m_root.layer(index);
}

LayerGroup& Document::rootGroup() {
    return m_root;
}

const LayerGroup& Document::rootGroup() const {
    return m_root;
}

void Document::resizeCanvas(int width, int height) {
    checkedPixelCount(width, height, "canvas");
    m_width = width;
    m_height = height;
}

ImageBuffer Document::compositeRegion(int x, int y, int w, int h, const Layer* only) const {
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x > m_width - w || y > m_height - h)
        throw std::runtime_error("Region outside canvas");
    ImageBuffer out(w, h);
    for (std::size_t i = 0; i < m_root.nodeCount(); ++i)
        compositeNodeOnto(out, m_root.node(i), Transform2D::identity(), only, x, y);
    return out;
}

ImageBuffer Document::composite(const Layer* only, std::size_t first) const {
    ImageBuffer out(m_width, m_height, PixelRGBA8(0, 0, 0, 0));

    for (std::size_t i = first; i < m_root.nodeCount(); ++i) {
        compositeNodeOnto(out, m_root.node(i), Transform2D::identity(), only);
    }

    return out;
}

ImageBuffer fromRasterImage(const RasterImage& source, std::uint8_t alpha) {
    ImageBuffer out(source.width(), source.height(), PixelRGBA8(0, 0, 0, alpha));
    for (int y = 0; y < source.height(); ++y) {
        for (int x = 0; x < source.width(); ++x) {
            const Color& c = source.getPixel(x, y);
            out.setPixel(x, y, PixelRGBA8(c.r, c.g, c.b, (source.alphaAt(x, y) * alpha + 127) / 255));
        }
    }
    return out;
}

void copyToRasterImage(const ImageBuffer& source, RasterImage& destination) {
    if (source.width() != destination.width() || source.height() != destination.height()) {
        throw std::invalid_argument("copyToRasterImage dimensions must match");
    }

    for (int y = 0; y < source.height(); ++y) {
        for (int x = 0; x < source.width(); ++x) {
            const PixelRGBA8& p = source.getPixel(x, y);
            destination.setPixel(x, y, Color(p.r, p.g, p.b));
            destination.setAlpha(x, y, p.a);
        }
    }
}

void Layer::setImageFromRaster(const RasterImage& source, std::uint8_t alpha) {
    drawing.clear();
    m_svg.clear();
    m_image = fromRasterImage(source, alpha);
    m_hasMask = false;
    m_mask = ImageBuffer();
}

namespace {
constexpr char kIFLOWMagic[8] = {'I', 'F', 'L', 'O', 'W', '0', '1', '\0'};
constexpr std::uint32_t kIFLOWVersion = 7;

template <typename T>
void writeBinary(std::ostream& out, const T& value) {
    out.write(reinterpret_cast<const char*>(&value), sizeof(T));
    if (!out.good()) {
        throw std::runtime_error("Failed writing IFLOW binary payload");
    }
}

template <typename T>
T readBinary(std::istream& in) {
    T value{};
    in.read(reinterpret_cast<char*>(&value), sizeof(T));
    if (!in.good()) {
        throw std::runtime_error("Failed reading IFLOW binary payload");
    }
    return value;
}

std::int32_t blendModeToInt(BlendMode mode) {
    return static_cast<std::int32_t>(mode);
}

BlendMode intToBlendMode(std::int32_t value) {
    if (value < static_cast<std::int32_t>(BlendMode::Normal) ||
        value > static_cast<std::int32_t>(BlendMode::ColorDodge)) {
        throw std::runtime_error("Invalid IFLOW blend mode value");
    }
    return static_cast<BlendMode>(value);
}

void writeString(std::ostream& out, const std::string& value) {
    const std::uint32_t length = static_cast<std::uint32_t>(value.size());
    writeBinary(out, length);
    out.write(value.data(), static_cast<std::streamsize>(length));
    if (!out.good()) {
        throw std::runtime_error("Failed writing IFLOW string");
    }
}

std::string readString(std::istream& in) {
    const std::uint32_t length = readBinary<std::uint32_t>(in);
    if (length > kMaxIFLOWStringBytes) {
        throw std::runtime_error("IFLOW string too large");
    }
    std::string value(length, '\0');
    if (length > 0) {
        in.read(value.data(), static_cast<std::streamsize>(length));
        if (!in.good()) {
            throw std::runtime_error("Failed reading IFLOW string");
        }
    }
    return value;
}

void writeImageBuffer(std::ostream& out, const ImageBuffer& image) {
    writeBinary(out, static_cast<std::int32_t>(image.width()));
    writeBinary(out, static_cast<std::int32_t>(image.height()));

    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const PixelRGBA8& p = image.getPixel(x, y);
            out.put(static_cast<char>(p.r));
            out.put(static_cast<char>(p.g));
            out.put(static_cast<char>(p.b));
            out.put(static_cast<char>(p.a));
        }
    }

    if (!out.good()) {
        throw std::runtime_error("Failed writing IFLOW image buffer");
    }
}

ImageBuffer readImageBuffer(std::istream& in) {
    const std::int32_t width = readBinary<std::int32_t>(in);
    const std::int32_t height = readBinary<std::int32_t>(in);
    checkedPixelCount(width, height, "IFLOW image");

    ImageBuffer image(width, height, PixelRGBA8(0, 0, 0, 0));
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto r = static_cast<std::uint8_t>(in.get());
            const auto g = static_cast<std::uint8_t>(in.get());
            const auto b = static_cast<std::uint8_t>(in.get());
            const auto a = static_cast<std::uint8_t>(in.get());
            if (!in.good()) {
                throw std::runtime_error("Failed reading IFLOW image pixels");
            }
            image.setPixel(x, y, PixelRGBA8(r, g, b, a));
        }
    }
    return image;
}

void writeLayer(std::ostream& out, const Layer& layer) {
    writeString(out, layer.name());
    writeBinary(out, static_cast<std::uint8_t>(layer.visible() ? 1 : 0));
    writeBinary(out, layer.opacity());
    writeBinary(out, blendModeToInt(layer.blendMode()));
    writeBinary(out, static_cast<std::int32_t>(layer.offsetX()));
    writeBinary(out, static_cast<std::int32_t>(layer.offsetY()));
    writeBinary(out, static_cast<float>(layer.transform().a()));
    writeBinary(out, static_cast<float>(layer.transform().b()));
    writeBinary(out, static_cast<float>(layer.transform().c()));
    writeBinary(out, static_cast<float>(layer.transform().d()));
    writeBinary(out, static_cast<float>(layer.transform().tx()));
    writeBinary(out, static_cast<float>(layer.transform().ty()));
    writeString(out, layer.drawing);
    writeString(out,layer.svgSource());
    if (layer.svgSource().empty()) {
        writeImageBuffer(out, layer.image());
    } else {
        writeBinary(out,static_cast<std::int32_t>(layer.width()));
        writeBinary(out,static_cast<std::int32_t>(layer.height()));
        writeBinary(out,layer.svgAlpha());
    }
    writeBinary(out, static_cast<std::uint8_t>(layer.hasMask() ? 1 : 0));
    if (layer.hasMask()) {
        writeImageBuffer(out, layer.mask());
    }
}

Layer readLayer(std::istream& in, std::uint32_t version) {
    const std::string name = readString(in);
    const bool visible = readBinary<std::uint8_t>(in) != 0;
    const float opacity = readBinary<float>(in);
    const BlendMode blendMode = intToBlendMode(readBinary<std::int32_t>(in));
    const int offsetX = readBinary<std::int32_t>(in);
    const int offsetY = readBinary<std::int32_t>(in);
    Transform2D transform;
    if (version >= 2) {
        const double a = readBinary<float>(in);
        const double b = readBinary<float>(in);
        const double c = readBinary<float>(in);
        const double d = readBinary<float>(in);
        const double tx = readBinary<float>(in);
        const double ty = readBinary<float>(in);
        transform = Transform2D::fromMatrix(a, b, c, d, tx, ty);
    }
    auto drawing = version >= 7 ? readString(in) : "";
    const auto svg = version >= 5 ? readString(in) : "";
    Layer layer;
    layer.setName(name);
    if (svg.empty()) {
        layer.image() = readImageBuffer(in);
    } else {
        const int w = readBinary<std::int32_t>(in);
        const int h = readBinary<std::int32_t>(in);
        checkedPixelCount(w,h,"SVG layer");
        layer.setSVG(svg,w,h,readBinary<std::uint8_t>(in));
    }
    const bool hasMask = readBinary<std::uint8_t>(in) != 0;
    layer.setVisible(visible);
    layer.setOpacity(opacity);
    layer.setBlendMode(blendMode);
    layer.setOffset(offsetX, offsetY);
    layer.transform() = transform;

    if (hasMask) {
        ImageBuffer mask = readImageBuffer(in);
        if (mask.width() != layer.width() || mask.height() != layer.height()) {
            throw std::runtime_error("IFLOW layer mask dimensions do not match layer image");
        }
        layer.enableMask();
        layer.mask() = mask;
    }

    layer.drawing = std::move(drawing);
    return layer;
}

// Numeric IDs are allocated monotonically, including when upgrading old files
// and when serializing nodes built directly with LayerGroup's low-level API.
struct NodeIds {
    std::uint64_t next = 1;
    std::unordered_set<std::string> seen;

    void record(const std::string& id) {
        if (!validNodeId(id) || !seen.insert(id).second)
            throw std::runtime_error("Invalid or duplicate IFLOW node ID: " + id);
        if (id.front() >= '0' && id.front() <= '9') {
            const std::uint64_t number = std::stoull(id);
            if (number == UINT64_MAX) throw std::runtime_error("Invalid IFLOW numeric ID");
            next = std::max(next, number + 1);
        }
    }
};

void writeGroup(std::ostream& out, const LayerGroup& group, NodeIds& ids) {
    writeString(out, group.name());
    writeBinary(out, static_cast<std::uint8_t>(group.visible() ? 1 : 0));
    writeBinary(out, group.opacity());
    writeBinary(out, blendModeToInt(group.blendMode()));
    writeBinary(out, static_cast<std::int32_t>(group.offsetX()));
    writeBinary(out, static_cast<std::int32_t>(group.offsetY()));
    writeBinary(out, static_cast<float>(group.transform().a()));
    writeBinary(out, static_cast<float>(group.transform().b()));
    writeBinary(out, static_cast<float>(group.transform().c()));
    writeBinary(out, static_cast<float>(group.transform().d()));
    writeBinary(out, static_cast<float>(group.transform().tx()));
    writeBinary(out, static_cast<float>(group.transform().ty()));
    writeBinary(out, static_cast<std::uint32_t>(group.nodeCount()));

    for (std::size_t i = 0; i < group.nodeCount(); ++i) {
        const LayerNode& node = group.node(i);
        const auto id = node.id().empty() ? generateId(ids.next) : node.id();
        ids.record(id);
        writeString(out, id);
        writeString(out, node.creator());
        if (node.isLayer()) {
            writeBinary(out, static_cast<std::uint8_t>(0));
            writeLayer(out, node.asLayer());
        } else {
            writeBinary(out, static_cast<std::uint8_t>(1));
            writeGroup(out, node.asGroup(), ids);
        }
    }
}

LayerGroup readGroup(std::istream& in, std::uint32_t version, NodeIds& ids) {
    LayerGroup group(readString(in));
    group.setVisible(readBinary<std::uint8_t>(in) != 0);
    group.setOpacity(readBinary<float>(in));
    group.setBlendMode(intToBlendMode(readBinary<std::int32_t>(in)));
    const auto offsetX = readBinary<std::int32_t>(in);
    group.setOffset(offsetX, readBinary<std::int32_t>(in));
    if (version >= 2) {
        const double a = readBinary<float>(in);
        const double b = readBinary<float>(in);
        const double c = readBinary<float>(in);
        const double d = readBinary<float>(in);
        const double tx = readBinary<float>(in);
        const double ty = readBinary<float>(in);
        group.transform() = Transform2D::fromMatrix(a, b, c, d, tx, ty);
    }

    const std::uint32_t nodeCount = readBinary<std::uint32_t>(in);
    if (nodeCount > kMaxIFLOWNodes) {
        throw std::runtime_error("IFLOW group has too many nodes");
    }
    for (std::uint32_t i = 0; i < nodeCount; ++i) {
        const auto id = version >= 3 ? readString(in) : generateId(ids.next);
        ids.record(id);
        const auto creator = version >= 4 ? readString(in) : "initial";
        const std::uint8_t nodeType = readBinary<std::uint8_t>(in);
        if (nodeType == 0) {
            group.insertNode(i, LayerNode(readLayer(in, version), id, creator));
        } else if (nodeType == 1) {
            group.insertNode(i, LayerNode(readGroup(in, version, ids), id, creator));
        } else {
            throw std::runtime_error("Invalid IFLOW node type");
        }
    }

    return group;
}
} // namespace

bool saveDocumentIFLOW(const Document& document, const std::string& path) {
    if (std::filesystem::exists(std::filesystem::weakly_canonical(path).string() + ".history/index.json")) {
        throw std::runtime_error("Use edit --project for a project with history, or save to a new path");
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) {
        return false;
    }

    try {
        out.write(kIFLOWMagic, sizeof(kIFLOWMagic));
        writeBinary(out, kIFLOWVersion);
        writeBinary(out, static_cast<std::int32_t>(document.width()));
        writeBinary(out, static_cast<std::int32_t>(document.height()));
        NodeIds ids;
        ids.next = document.m_nextId;
        writeGroup(out, document.rootGroup(), ids);
        writeBinary(out, ids.next);
        if (document.rules.size() > kMaxIFLOWStringBytes) throw std::runtime_error("Project rules too large");
        writeString(out, document.rules);
    } catch (const std::exception& ex) {
        std::cerr << "saveDocumentIFLOW failed for '" << path << "': " << ex.what() << "\n";
        return false;
    }

    out.close();
    return out.good();
}

Document loadDocumentIFLOW(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        throw std::runtime_error("Failed to open IFLOW file");
    }

    char magic[sizeof(kIFLOWMagic)] = {};
    in.read(magic, sizeof(magic));
    if (!in.good()) {
        throw std::runtime_error("Failed to read IFLOW header");
    }
    for (std::size_t i = 0; i < sizeof(kIFLOWMagic); ++i) {
        if (magic[i] != kIFLOWMagic[i]) {
            throw std::runtime_error("Invalid IFLOW magic");
        }
    }

    const std::uint32_t version = readBinary<std::uint32_t>(in);
    if (version < 1 || version > kIFLOWVersion) {
        throw std::runtime_error("Unsupported IFLOW version");
    }

    const std::int32_t width = readBinary<std::int32_t>(in);
    const std::int32_t height = readBinary<std::int32_t>(in);
    checkedPixelCount(width, height, "IFLOW document");

    Document document(width, height);
    NodeIds ids;
    document.rootGroup() = readGroup(in, version, ids);
    document.m_nextId = version >= 3 ? readBinary<std::uint64_t>(in) : ids.next;
    if (version >= 6) document.rules = readString(in);
    if (document.m_nextId < ids.next) throw std::runtime_error("Invalid IFLOW next node ID");
    return document;
}
