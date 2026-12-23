#include "png.h"

#include <algorithm>
#include <zlib.h>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr std::uint8_t kPNGSignature[8] = {137, 80, 78, 71, 13, 10, 26, 10};
constexpr std::size_t kMaxImagePixels = 100000000;

std::size_t pixelIndex(int x, int y, int width) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
}

void validatePNGDimensions(int width, int height) {
    if (width <= 0 || height <= 0) {
        throw std::runtime_error("Invalid PNG dimensions");
    }
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    if (w > std::numeric_limits<std::size_t>::max() / h || (w * h) > kMaxImagePixels) {
        throw std::runtime_error("Unsupported PNG dimensions");
    }
}

std::uint32_t readU32BE(const std::vector<std::uint8_t>& bytes, std::size_t offset) {
    return (static_cast<std::uint32_t>(bytes[offset]) << 24) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 16) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 8) |
           static_cast<std::uint32_t>(bytes[offset + 3]);
}

void writeU32BE(std::vector<std::uint8_t>& out, std::uint32_t value) {
    out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void appendChunk(std::vector<std::uint8_t>& out, const char type[4], const std::vector<std::uint8_t>& data) {
    writeU32BE(out, static_cast<std::uint32_t>(data.size()));
    const std::size_t chunkStart = out.size();
    out.push_back(static_cast<std::uint8_t>(type[0]));
    out.push_back(static_cast<std::uint8_t>(type[1]));
    out.push_back(static_cast<std::uint8_t>(type[2]));
    out.push_back(static_cast<std::uint8_t>(type[3]));
    out.insert(out.end(), data.begin(), data.end());
    const std::uint32_t crc = crc32_z(0, out.data() + chunkStart, 4 + data.size());
    writeU32BE(out, crc);
}

std::uint8_t paethPredictor(std::uint8_t a, std::uint8_t b, std::uint8_t c) {
    const int p = static_cast<int>(a) + static_cast<int>(b) - static_cast<int>(c);
    const int pa = (p > static_cast<int>(a)) ? (p - static_cast<int>(a)) : (static_cast<int>(a) - p);
    const int pb = (p > static_cast<int>(b)) ? (p - static_cast<int>(b)) : (static_cast<int>(b) - p);
    const int pc = (p > static_cast<int>(c)) ? (p - static_cast<int>(c)) : (static_cast<int>(c) - p);

    if (pa <= pb && pa <= pc) {
        return a;
    }
    if (pb <= pc) {
        return b;
    }
    return c;
}

std::vector<std::uint8_t> unfilterScanlines(const std::vector<std::uint8_t>& filtered, int width, int height, int bpp) {
    const std::size_t rowBytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(bpp);
    const std::size_t expected = static_cast<std::size_t>(height) * (1 + rowBytes);
    if (filtered.size() != expected) {
        throw std::runtime_error("Unexpected PNG scanline size");
    }

    std::vector<std::uint8_t> out(static_cast<std::size_t>(height) * rowBytes);
    std::vector<std::uint8_t> prevRow(rowBytes, 0);
    std::vector<std::uint8_t> curRow(rowBytes, 0);

    std::size_t src = 0;
    std::size_t dst = 0;
    for (int y = 0; y < height; ++y) {
        const std::uint8_t filter = filtered[src++];
        for (std::size_t x = 0; x < rowBytes; ++x) {
            const std::uint8_t raw = filtered[src++];
            const std::uint8_t a = (x >= static_cast<std::size_t>(bpp)) ? curRow[x - bpp] : 0;
            const std::uint8_t b = prevRow[x];
            const std::uint8_t c = (x >= static_cast<std::size_t>(bpp)) ? prevRow[x - bpp] : 0;

            std::uint8_t recon = 0;
            switch (filter) {
                case 0:
                    recon = raw;
                    break;
                case 1:
                    recon = static_cast<std::uint8_t>(raw + a);
                    break;
                case 2:
                    recon = static_cast<std::uint8_t>(raw + b);
                    break;
                case 3:
                    recon = static_cast<std::uint8_t>(raw + static_cast<std::uint8_t>((static_cast<int>(a) + static_cast<int>(b)) / 2));
                    break;
                case 4:
                    recon = static_cast<std::uint8_t>(raw + paethPredictor(a, b, c));
                    break;
                default:
                    throw std::runtime_error("Unsupported PNG filter type");
            }
            curRow[x] = recon;
        }

        for (std::size_t x = 0; x < rowBytes; ++x) {
            out[dst++] = curRow[x];
        }
        prevRow.swap(curRow);
    }

    return out;
}
} // namespace

PNGImage::PNGImage() : m_width(0), m_height(0) {}

PNGImage::PNGImage(int width, int height, const Color& fill)
    : m_width(width), m_height(height) {
    validatePNGDimensions(width, height);
    m_pixels.assign(static_cast<std::size_t>(width) * height, fill);
}

std::uint8_t PNGImage::alphaAt(int x, int y) const {
    if (!inBounds(x, y)) throw std::out_of_range("Pixel out of bounds");
    return m_alpha.empty() ? 255 : m_alpha[pixelIndex(x, y, m_width)];
}

void PNGImage::setAlpha(int x, int y, std::uint8_t alpha) {
    if (!inBounds(x, y)) return;
    if (m_alpha.empty()) {
        if (alpha == 255) return;
        m_alpha.resize(m_pixels.size(), 255);
    }
    m_alpha[pixelIndex(x, y, m_width)] = alpha;
}

int PNGImage::width() const {
    return m_width;
}

int PNGImage::height() const {
    return m_height;
}

bool PNGImage::inBounds(int x, int y) const {
    return x >= 0 && x < m_width && y >= 0 && y < m_height;
}

const Color& PNGImage::getPixel(int x, int y) const {
    if (!inBounds(x, y)) {
        throw std::out_of_range("Pixel out of bounds");
    }
    return m_pixels[pixelIndex(x, y, m_width)];
}

void PNGImage::setPixel(int x, int y, const Color& color) {
    if (!inBounds(x, y)) {
        return;
    }
    m_pixels[pixelIndex(x, y, m_width)] = color;
}

bool PNGImage::save(const std::string& filename) const {
    if (m_width <= 0 || m_height <= 0) {
        return false;
    }

    std::vector<std::uint8_t> file;
    file.insert(file.end(), kPNGSignature, kPNGSignature + 8);

    std::vector<std::uint8_t> ihdr;
    ihdr.reserve(13);
    writeU32BE(ihdr, static_cast<std::uint32_t>(m_width));
    writeU32BE(ihdr, static_cast<std::uint32_t>(m_height));
    ihdr.push_back(8); // bit depth
    ihdr.push_back(m_alpha.empty() ? 2 : 6);
    ihdr.push_back(0); // compression
    ihdr.push_back(0); // filter
    ihdr.push_back(0); // interlace
    appendChunk(file, "IHDR", ihdr);

    std::vector<std::uint8_t> raw;
    const std::size_t rowBytes = static_cast<std::size_t>(m_width) * (m_alpha.empty() ? 3 : 4);
    raw.reserve(static_cast<std::size_t>(m_height) * (1 + rowBytes));

    for (int y = 0; y < m_height; ++y) {
        raw.push_back(0); // filter type 0
        for (int x = 0; x < m_width; ++x) {
            const Color& px = m_pixels[pixelIndex(x, y, m_width)];
            raw.push_back(px.r);
            raw.push_back(px.g);
            raw.push_back(px.b);
            if (!m_alpha.empty()) raw.push_back(alphaAt(x, y));
        }
    }

    uLongf size = compressBound(raw.size());
    std::vector<std::uint8_t> compressed(size);
    if (compress(compressed.data(), &size, raw.data(), raw.size()) != Z_OK) return false;
    compressed.resize(size);
    appendChunk(file, "IDAT", compressed);
    appendChunk(file, "IEND", {});

    std::ofstream out(filename, std::ios::binary);
    if (!out) {
        return false;
    }
    out.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    return static_cast<bool>(out);
}

PNGImage PNGImage::load(const std::string& filename) {
    std::ifstream in(filename, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot open PNG file: " + filename);
    }

    std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() < 8 || !std::equal(kPNGSignature, kPNGSignature + 8, bytes.begin())) {
        throw std::runtime_error("Not a PNG file");
    }

    std::size_t pos = 8;
    int width = 0;
    int height = 0;
    int bitDepth = 0;
    int colorType = -1;
    int interlace = 0;
    bool gotIHDR = false;
    bool gotIEND = false;
    std::vector<std::uint8_t> idat;

    while (pos + 12 <= bytes.size()) {
        const std::uint32_t length = readU32BE(bytes, pos);
        pos += 4;

        if (pos + 4 + static_cast<std::size_t>(length) + 4 > bytes.size()) {
            throw std::runtime_error("Corrupt PNG chunk length");
        }

        const std::size_t chunkStart = pos;
        const char type[5] = {
            static_cast<char>(bytes[pos]),
            static_cast<char>(bytes[pos + 1]),
            static_cast<char>(bytes[pos + 2]),
            static_cast<char>(bytes[pos + 3]),
            '\0'};
        pos += 4;

        const std::uint8_t* dataPtr = bytes.data() + pos;
        const std::size_t dataSize = length;

        const std::uint32_t expectedCRC = readU32BE(bytes, pos + dataSize);
        const std::uint32_t actualCRC = crc32_z(0, bytes.data() + chunkStart, 4 + dataSize);
        if (expectedCRC != actualCRC) {
            throw std::runtime_error("PNG CRC mismatch");
        }

        if (std::string(type) == "IHDR") {
            if (length != 13) {
                throw std::runtime_error("Invalid IHDR size");
            }
            width = static_cast<int>(readU32BE(bytes, pos));
            height = static_cast<int>(readU32BE(bytes, pos + 4));
            bitDepth = bytes[pos + 8];
            colorType = bytes[pos + 9];
            const std::uint8_t compression = bytes[pos + 10];
            const std::uint8_t filterMethod = bytes[pos + 11];
            interlace = bytes[pos + 12];

            validatePNGDimensions(width, height);
            if (bitDepth != 8 || (colorType != 2 && colorType != 6)) {
                throw std::runtime_error("Only 8-bit per channel RGB or RGBA PNG is supported");
            }
            if (compression != 0 || filterMethod != 0 || interlace != 0) {
                throw std::runtime_error("Unsupported PNG compression/filter/interlace");
            }
            gotIHDR = true;
        } else if (std::string(type) == "IDAT") {
            idat.insert(idat.end(), dataPtr, dataPtr + dataSize);
        } else if (std::string(type) == "IEND") {
            gotIEND = true;
            pos += dataSize + 4;
            break;
        }

        pos += dataSize + 4;
    }

    if (!gotIHDR || !gotIEND) {
        throw std::runtime_error("PNG missing IHDR or IEND");
    }
    if (idat.empty()) {
        throw std::runtime_error("PNG missing IDAT");
    }

    const int stride = colorType == 6 ? 4 : 3;
    const std::size_t expected = (static_cast<std::size_t>(width) * stride + 1) * height;
    std::vector<std::uint8_t> filtered(expected);
    uLongf size = expected;
    uLong inputSize = idat.size();
    if (uncompress2(filtered.data(), &size, idat.data(), &inputSize) != Z_OK ||
        size != expected || inputSize != idat.size()) {
        throw std::runtime_error("Invalid PNG compressed data or scanline size");
    }
    auto raw = unfilterScanlines(filtered, width, height, stride);

    PNGImage image(width, height, Color(0, 0, 0));
    std::size_t i = 0;
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            image.setPixel(x, y, Color(raw[i], raw[i + 1], raw[i + 2]));
            if (stride == 4) image.setAlpha(x, y, raw[i + 3]);
            i += stride;
        }
    }

    return image;
}
