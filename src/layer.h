#ifndef LAYER_H
#define LAYER_H

#include "image.h"
#include "transform.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

enum class BlendMode {
    Normal,
    Multiply,
    Screen,
    Overlay,
    Darken,
    Lighten,
    Add,
    Subtract,
    Difference,
    ColorDodge
};

struct PixelRGBA8 {
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
    std::uint8_t a;

    PixelRGBA8() : r(0), g(0), b(0), a(0) {}
    PixelRGBA8(std::uint8_t red, std::uint8_t green, std::uint8_t blue, std::uint8_t alpha)
        : r(red), g(green), b(blue), a(alpha) {}
};

class ImageBuffer {
public:
    ImageBuffer();
    ImageBuffer(int width, int height, const PixelRGBA8& fill = PixelRGBA8(0, 0, 0, 0));

    int width() const;
    int height() const;

    bool inBounds(int x, int y) const;
    const PixelRGBA8& getPixel(int x, int y) const;
    bool trySetPixel(int x, int y, const PixelRGBA8& pixel);
    void setPixel(int x, int y, const PixelRGBA8& pixel);
    void fill(const PixelRGBA8& pixel);
    void paint(int x, int y, PixelRGBA8 color, std::uint8_t coverage);

private:
    int m_width;
    int m_height;
    std::vector<PixelRGBA8> m_pixels;
};

class Layer : public Transformable {
public:
    Layer();
    Layer(const std::string& name, int width, int height, const PixelRGBA8& fill = PixelRGBA8(0, 0, 0, 0));

    const std::string& name() const;
    void setName(const std::string& name);

    bool visible() const;
    void setVisible(bool visible);

    float opacity() const;
    void setOpacity(float opacity);

    BlendMode blendMode() const;
    void setBlendMode(BlendMode mode);

    int offsetX() const;
    int offsetY() const;
    void setOffset(int x, int y);

    float pixelAlpha(int x, int y) const;
    bool hasMask() const;
    ImageBuffer& ensureMask(const PixelRGBA8& fill = PixelRGBA8(255, 255, 255, 255));
    void enableMask(const PixelRGBA8& fill = PixelRGBA8(255, 255, 255, 255));
    void clearMask();
    ImageBuffer& maskOrThrow();
    const ImageBuffer& maskOrThrow() const;
    ImageBuffer& mask();
    const ImageBuffer& mask() const;

    // Retained drawing commands for SVG export, invalidated by pixel writes.
    std::string drawing;
    void setSVG(const std::string& source, int width = 0, int height = 0, std::uint8_t alpha = 255);
    const std::string& svgSource() const { return m_svg; }
    std::uint8_t svgAlpha() const { return m_svgAlpha; }
    int width() const { return m_svg.empty() ? m_image.width() : m_svgWidth; }
    int height() const { return m_svg.empty() ? m_image.height() : m_svgHeight; }
    ImageBuffer& image();
    const ImageBuffer& image() const;
    void setImageFromRaster(const RasterImage& source, std::uint8_t alpha = 255);

private:
    std::string m_name;
    bool m_visible;
    float m_opacity;
    BlendMode m_blendMode;
    int m_offsetX;
    int m_offsetY;
    mutable ImageBuffer m_image;
    std::string m_svg;
    int m_svgWidth = 0, m_svgHeight = 0;
    std::uint8_t m_svgAlpha = 255;
    bool m_hasMask;
    ImageBuffer m_mask;
};

class LayerGroup;

class LayerNode {
public:
    enum class Kind {
        Layer,
        Group
    };

    explicit LayerNode(const Layer& layer, const std::string& id = {}, const std::string& creator = "initial");
    explicit LayerNode(const LayerGroup& group, const std::string& id = {}, const std::string& creator = "initial");
    LayerNode(const LayerNode& other);
    LayerNode& operator=(const LayerNode& other);
    LayerNode(LayerNode&& other) noexcept;
    LayerNode& operator=(LayerNode&& other) noexcept;
    ~LayerNode();

    const std::string& id() const { return m_id; }
    const std::string& creator() const { return m_creator; }
    Kind kind() const;
    bool isLayer() const;
    bool isGroup() const;

    Layer& asLayer();
    const Layer& asLayer() const;

    LayerGroup& asGroup();
    const LayerGroup& asGroup() const;

private:
    friend class Document;
    std::string m_id, m_creator;
    Kind m_kind;
    Layer m_layer;
    std::unique_ptr<LayerGroup> m_group;
};

class LayerGroup : public Transformable {
public:
    LayerGroup();
    explicit LayerGroup(const std::string& name);

    const std::string& name() const;
    void setName(const std::string& name);

    bool visible() const;
    void setVisible(bool visible);

    float opacity() const;
    void setOpacity(float opacity);

    BlendMode blendMode() const;
    void setBlendMode(BlendMode mode);

    int offsetX() const;
    int offsetY() const;
    void setOffset(int x, int y);

    Layer& addLayer(const Layer& layer);
    LayerGroup& addGroup(const LayerGroup& group);

    void insertNode(std::size_t index, LayerNode node);
    LayerNode extractNode(std::size_t index);
    void removeNode(std::size_t index);
    std::size_t nodeCount() const;
    LayerNode& node(std::size_t index);
    const LayerNode& node(std::size_t index) const;

    std::size_t layerCount() const;
    Layer& layer(std::size_t index);
    const Layer& layer(std::size_t index) const;

private:
    std::string m_name;
    bool m_visible;
    float m_opacity;
    BlendMode m_blendMode;
    int m_offsetX;
    int m_offsetY;
    std::vector<LayerNode> m_nodes;
};

class Document {
public:
    Document(int width, int height);

    int width() const;
    int height() const;

    Layer& addLayer(const Layer& layer);
    LayerGroup& addGroup(const LayerGroup& group);

    std::size_t nodeCount() const;
    LayerNode& node(std::size_t index);
    const LayerNode& node(std::size_t index) const;

    std::size_t layerCount() const;
    Layer& layer(std::size_t index);
    const Layer& layer(std::size_t index) const;

    LayerGroup& rootGroup();
    const LayerGroup& rootGroup() const;

    ImageBuffer composite(const Layer* only = nullptr, std::size_t first = 0) const;
    ImageBuffer compositeRegion(int x, int y, int w, int h, const Layer* only = nullptr) const;
    // Serialized, versioned with the layer tree so branches retain their rules.
    std::string rules;
    const std::string& shapeKey() const { return m_shapeKey; }
    const std::string& author() const { return m_author; }
    void resizeCanvas(int width, int height);

    // New subtrees get fresh identities. Moves preserve their existing identities.
    void assignNewIds(LayerNode& node, const std::string& id = {}, bool preserveDescendantCreators = false);
    std::vector<std::size_t> pathForId(const std::string& id) const;

private:
    int m_width;
    int m_height;
    LayerGroup m_root;
    std::uint64_t m_nextId = 1;
    std::string m_shapeKey;
    std::string m_author = "initial";
    friend class Session;
    friend bool saveDocumentIFLOW(const Document&, const std::string&);
    friend Document loadDocumentIFLOW(const std::string&);
};

bool validNodeId(const std::string& id, bool allowGenerated = true);
ImageBuffer fromRasterImage(const RasterImage& source, std::uint8_t alpha = 255);
void copyToRasterImage(const ImageBuffer& source, RasterImage& destination);
bool saveDocumentIFLOW(const Document& document, const std::string& path);
Document loadDocumentIFLOW(const std::string& path);

#endif
