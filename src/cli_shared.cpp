#include "cairo_surface.h"
#include <sstream>
#include "cli_shared.h"

#include "svg.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {
void copyBufferToImage(const ImageBuffer& source, Image& destination) {
    if (source.width() != destination.width() || source.height() != destination.height()) {
        throw std::invalid_argument("copyBufferToImage dimensions must match");
    }
    for (int y = 0; y < source.height(); ++y) {
        for (int x = 0; x < source.width(); ++x) {
            const PixelRGBA8& p = source.getPixel(x, y);
            destination.setPixel(x, y, Color(p.r, p.g, p.b));
        }
    }
}

} // namespace

std::string base64(std::istream &input) {
    static constexpr char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string output;
    unsigned value = 0;
    int bits = 0;
    for (int c = input.get(); c != EOF; c = input.get()) {
        value = (value << 8) | unsigned(c);
        bits += 8;
        while (bits >= 6) {
            bits -= 6;
            output += digits[(value >> bits) & 63];
        }
    }
    if (bits) output += digits[(value << (6 - bits)) & 63];
    while (output.size() % 4)
        output += '=';
    return output;
}

const char* blendModeName(BlendMode mode) {
    switch (mode) {
        case BlendMode::Normal:
            return "normal";
        case BlendMode::Multiply:
            return "multiply";
        case BlendMode::Screen:
            return "screen";
        case BlendMode::Overlay:
            return "overlay";
        case BlendMode::Darken:
            return "darken";
        case BlendMode::Lighten:
            return "lighten";
        case BlendMode::Add:
            return "add";
        case BlendMode::Subtract:
            return "subtract";
        case BlendMode::Difference:
            return "difference";
        case BlendMode::ColorDodge:
            return "color-dodge";
        default:
            return "unknown";
    }
}

std::string toLower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string extensionLower(const std::string& path) {
    const std::filesystem::path p(path);
    std::string ext = p.extension().string();
    if (!ext.empty() && ext[0] == '.') {
        ext.erase(0, 1);
    }
    return toLower(ext);
}

bool saveCompositeByExtension(const ImageBuffer& composite, const std::string& outPath) {
    const std::string ext = extensionLower(outPath);

    if (ext == "png") {
        PNGImage out(composite.width(), composite.height(), Color(0, 0, 0));
        copyToRasterImage(composite, out);
        return out.save(outPath);
    }
    if (ext == "bmp") {
        BMPImage out(composite.width(), composite.height(), Color(0, 0, 0));
        copyToRasterImage(composite, out);
        return out.save(outPath);
    }
    if (ext == "jpg" || ext == "jpeg") {
        JPGImage out(composite.width(), composite.height(), Color(0, 0, 0));
        copyToRasterImage(composite, out);
        return out.save(outPath);
    }
    if (ext == "gif") {
        GIFImage out(composite.width(), composite.height(), Color(0, 0, 0));
        copyToRasterImage(composite, out);
        return out.save(outPath);
    }
    if (ext == "webp") {
        if (!WEBPImage::isToolingAvailable()) {
            throw std::runtime_error("WebP tooling unavailable (install cwebp and dwebp)");
        }
        WEBPImage out(composite.width(), composite.height(), Color(0, 0, 0));
        copyToRasterImage(composite, out);
        return out.save(outPath);
    }
    if (ext == "svg") {
        SVGImage out(composite.width(), composite.height(), Color(0, 0, 0));
        copyBufferToImage(composite, out);
        return out.save(outPath);
    }

    throw std::runtime_error("Unsupported output extension: " + ext);
}

RasterImage* loadImageByExtension(const std::string& imagePath, BMPImage& bmp, PNGImage& png, JPGImage& jpg, GIFImage& gif, WEBPImage& webp) {
    const std::string ext = extensionLower(imagePath);
    if (ext == "bmp") {
        bmp = BMPImage::load(imagePath);
        return &bmp;
    }
    if (ext == "png") {
        png = PNGImage::load(imagePath);
        return &png;
    }
    if (ext == "jpg" || ext == "jpeg") {
        jpg = JPGImage::load(imagePath);
        return &jpg;
    }
    if (ext == "gif") {
        gif = GIFImage::load(imagePath);
        return &gif;
    }
    if (ext == "webp") {
        if (!WEBPImage::isToolingAvailable()) {
            throw std::runtime_error("WebP tooling unavailable (install cwebp and dwebp)");
        }
        webp = WEBPImage::load(imagePath);
        return &webp;
    }
    throw std::runtime_error("Unsupported image format for --from-image: " + imagePath);
}

void printGroupInfo(const LayerGroup& group, const std::string& indent, const std::string& path, const std::string& id) {
    std::cout << indent << (path.empty() ? "/" : path) << " Group '" << group.name() << "'"
              << (id.empty() ? "" : " @" + id)
              << " nodes=" << group.nodeCount()
              << " visible=" << (group.visible() ? "true" : "false")
              << " opacity=" << group.opacity()
              << " blendMode=" << blendModeName(group.blendMode())
              << " offset=(" << group.offsetX() << "," << group.offsetY() << ")\n";

    for (std::size_t i = 0; i < group.nodeCount(); ++i) {
        const LayerNode& node = group.node(i);
        const auto childPath = path + "/" + std::to_string(i);
        if (node.isGroup()) {
            printGroupInfo(node.asGroup(), indent + "  ", childPath, node.id());
            continue;
        }
        const Layer& layer = node.asLayer();
        std::cout << indent << "  " << childPath << " Layer '" << layer.name() << "'"
                  << " @" << node.id() << " size=" << layer.width() << "x" << layer.height()
                  << " visible=" << (layer.visible() ? "true" : "false")
                  << " opacity=" << layer.opacity()
                  << " blendMode=" << blendModeName(layer.blendMode())
                  << " offset=(" << layer.offsetX() << "," << layer.offsetY() << ")"
                  << " mask=" << (layer.hasMask() ? "true" : "false") << "\n";
    }
}

std::string pngBase64(const ImageBuffer &image, const Layer *mask) {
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
    return base64(bytes);
}
