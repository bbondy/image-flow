#include "jpg.h"

#include <turbojpeg.h>

#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <stdexcept>

namespace {
using Codec = std::unique_ptr<void, decltype(&tjDestroy)>;
static_assert(sizeof(Color) == 3, "TurboJPEG expects packed RGB pixels");
constexpr std::size_t kMaxImagePixels = 100000000;

void validateJPGDimensions(int width, int height) {
    if (width <= 0 || height <= 0) {
        throw std::runtime_error("Invalid JPEG dimensions");
    }
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    if (w > std::numeric_limits<std::size_t>::max() / h || (w * h) > kMaxImagePixels) {
        throw std::runtime_error("Unsupported JPEG dimensions");
    }
}

std::size_t pixelIndex(int x, int y, int width) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
}
} // namespace

JPGImage::JPGImage() : m_width(0), m_height(0) {}

JPGImage::JPGImage(int width, int height, const Color& fill)
    : m_width(width), m_height(height), m_pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), fill) {
    if (width <= 0 || height <= 0) {
        throw std::invalid_argument("Image dimensions must be positive");
    }
}

int JPGImage::width() const {
    return m_width;
}

int JPGImage::height() const {
    return m_height;
}

bool JPGImage::inBounds(int x, int y) const {
    return x >= 0 && x < m_width && y >= 0 && y < m_height;
}

const Color& JPGImage::getPixel(int x, int y) const {
    if (!inBounds(x, y)) {
        throw std::out_of_range("Pixel out of bounds");
    }
    return m_pixels[pixelIndex(x, y, m_width)];
}

void JPGImage::setPixel(int x, int y, const Color& color) {
    if (!inBounds(x, y)) {
        return;
    }
    m_pixels[pixelIndex(x, y, m_width)] = color;
}

bool JPGImage::save(const std::string& filename) const {
    if (m_pixels.empty()) return false;
    Codec encoder(tjInitCompress(), tjDestroy);
    if (!encoder) return false;
    unsigned char* data = nullptr;
    unsigned long size = 0;
    const int result = tjCompress2(encoder.get(), reinterpret_cast<const unsigned char*>(m_pixels.data()),
                                   m_width, 0, m_height, TJPF_RGB, &data, &size, TJSAMP_444, 90, 0);
    std::unique_ptr<unsigned char, decltype(&tjFree)> buffer(data, tjFree);
    if (result != 0) return false;
    std::ofstream output(filename, std::ios::binary);
    output.write(reinterpret_cast<const char*>(buffer.get()), size);
    output.close();
    return output.good();
}

JPGImage JPGImage::load(const std::string& filename) {
    std::ifstream input(filename, std::ios::binary);
    if (!input) throw std::runtime_error("Cannot open JPEG: " + filename);
    std::vector<unsigned char> bytes(std::istreambuf_iterator<char>(input), {});
    Codec decoder(tjInitDecompress(), tjDestroy);
    if (!decoder) throw std::runtime_error("Cannot initialize JPEG decoder");
    int width, height, subsampling, colorSpace;
    if (tjDecompressHeader3(decoder.get(), bytes.data(), bytes.size(), &width, &height,
                            &subsampling, &colorSpace) != 0)
        throw std::runtime_error("Invalid JPEG header: " + filename);
    validateJPGDimensions(width, height);
    JPGImage image(width, height);
    if (tjDecompress2(decoder.get(), bytes.data(), bytes.size(),
                      reinterpret_cast<unsigned char*>(image.m_pixels.data()),
                      width, 0, height, TJPF_RGB, TJFLAG_STOPONWARNING) != 0)
        throw std::runtime_error("Failed decoding JPEG: " + std::string(tjGetErrorStr2(decoder.get())));
    return image;
}
