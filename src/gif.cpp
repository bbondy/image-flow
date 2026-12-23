#include "gif.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <cstdlib>
#include <unistd.h>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
constexpr std::size_t kMaxImagePixels = 100000000;

std::size_t pixelIndex(int x, int y, int width) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
}

void validateGIFDimensions(int width, int height, const char* context) {
    if (width <= 0 || height <= 0) {
        throw std::runtime_error(std::string("Invalid ") + context + " dimensions");
    }
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    if (w > std::numeric_limits<std::size_t>::max() / h || (w * h) > kMaxImagePixels) {
        throw std::runtime_error(std::string("Unsupported ") + context + " dimensions");
    }
}

void writeU16LE(std::vector<std::uint8_t>& out, std::uint16_t value) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
}

std::uint16_t readU16LE(const std::vector<std::uint8_t>& in, std::size_t pos) {
    return static_cast<std::uint16_t>(in[pos]) |
           (static_cast<std::uint16_t>(in[pos + 1]) << 8);
}

int ceilLog2(int v) {
    int n = 0;
    int p = 1;
    while (p < v) {
        p <<= 1;
        ++n;
    }
    return n;
}

std::uint32_t colorKey(const Color& c) {
    return (static_cast<std::uint32_t>(c.r) << 16) |
           (static_cast<std::uint32_t>(c.g) << 8) |
           static_cast<std::uint32_t>(c.b);
}

class BitPackerLSB {
public:
    explicit BitPackerLSB(std::vector<std::uint8_t>& out) : m_out(out), m_cur(0), m_bits(0) {}

    void put(int code, int bits) {
        for (int i = 0; i < bits; ++i) {
            const int bit = (code >> i) & 1;
            m_cur |= static_cast<std::uint8_t>(bit << m_bits);
            ++m_bits;
            if (m_bits == 8) {
                m_out.push_back(m_cur);
                m_cur = 0;
                m_bits = 0;
            }
        }
    }

    void flush() {
        if (m_bits > 0) {
            m_out.push_back(m_cur);
            m_cur = 0;
            m_bits = 0;
        }
    }

private:
    std::vector<std::uint8_t>& m_out;
    std::uint8_t m_cur;
    int m_bits;
};

class BitReaderLSB {
public:
    explicit BitReaderLSB(const std::vector<std::uint8_t>& data)
        : m_data(data), m_bytePos(0), m_bitPos(0) {}

    bool read(int bits, int& out) {
        out = 0;
        for (int i = 0; i < bits; ++i) {
            if (m_bytePos >= m_data.size()) {
                return false;
            }
            const int bit = (m_data[m_bytePos] >> m_bitPos) & 1;
            out |= (bit << i);
            ++m_bitPos;
            if (m_bitPos == 8) {
                m_bitPos = 0;
                ++m_bytePos;
            }
        }
        return true;
    }

private:
    const std::vector<std::uint8_t>& m_data;
    std::size_t m_bytePos;
    int m_bitPos;
};

std::vector<std::uint8_t> lzwCompress(const std::vector<std::uint8_t>& indices, int minCodeSize) {
    const int clearCode = 1 << minCodeSize;
    const int endCode = clearCode + 1;

    std::vector<std::uint8_t> bytes;
    bytes.reserve(std::max<std::size_t>(16, indices.size() / 4));
    BitPackerLSB bw(bytes);

    int nextCode = endCode + 1;
    int codeSize = minCodeSize + 1;

    bw.put(clearCode, codeSize);
    if (indices.empty()) {
        bw.put(endCode, codeSize);
        bw.flush();
        return bytes;
    }

    constexpr std::size_t kHashSize = 16384;
    std::array<std::int32_t, kHashSize> hashKeys{};
    std::array<std::int16_t, kHashSize> hashVals{};
    hashKeys.fill(-1);

    int prefix = static_cast<int>(indices[0]);

    for (std::size_t i = 1; i < indices.size(); ++i) {
        const std::uint8_t k = indices[i];
        const std::int32_t key = (prefix << 8) | static_cast<std::int32_t>(k);
        std::size_t slot = (static_cast<std::uint32_t>(key) * 2654435761u) >> (32 - 14);

        bool found = false;
        while (hashKeys[slot] != -1) {
            if (hashKeys[slot] == key) {
                prefix = static_cast<int>(hashVals[slot]);
                found = true;
                break;
            }
            slot = (slot + 1) & (kHashSize - 1);
        }

        if (!found) {
            bw.put(prefix, codeSize);

            if (nextCode < 4096) {
                hashKeys[slot] = key;
                hashVals[slot] = static_cast<std::int16_t>(nextCode);
                ++nextCode;
                if (nextCode > (1 << codeSize) && codeSize < 12) {
                    ++codeSize;
                }
            } else {
                bw.put(clearCode, codeSize);
                hashKeys.fill(-1);
                nextCode = endCode + 1;
                codeSize = minCodeSize + 1;
            }

            prefix = static_cast<int>(k);
        }
    }

    bw.put(prefix, codeSize);
    if (nextCode == (1 << codeSize) && codeSize < 12) ++codeSize;
    bw.put(endCode, codeSize);
    bw.flush();
    return bytes;
}

std::vector<std::uint8_t> lzwDecompress(const std::vector<std::uint8_t>& data, int minCodeSize, std::size_t expectedPixels) {
    if (minCodeSize < 2 || minCodeSize > 8) {
        throw std::runtime_error("Unsupported GIF LZW code size");
    }

    const int clearCode = 1 << minCodeSize;
    const int endCode = clearCode + 1;

    std::array<int, 4096> prefix{};
    std::array<std::uint8_t, 4096> suffix{};
    std::array<std::uint8_t, 4096> stack{};

    auto resetTable = [&]() {
        for (int i = 0; i < clearCode; ++i) {
            prefix[i] = -1;
            suffix[i] = static_cast<std::uint8_t>(i);
        }
    };

    resetTable();

    int nextCode = endCode + 1;
    int codeSize = minCodeSize + 1;
    int oldCode = -1;
    std::uint8_t firstChar = 0;

    BitReaderLSB br(data);
    std::vector<std::uint8_t> out;
    out.reserve(expectedPixels);

    while (true) {
        int code = 0;
        if (!br.read(codeSize, code)) {
            break;
        }

        if (code == clearCode) {
            resetTable();
            nextCode = endCode + 1;
            codeSize = minCodeSize + 1;
            oldCode = -1;
            continue;
        }
        if (code == endCode) {
            break;
        }

        if (oldCode < 0) {
            if (code >= clearCode) {
                throw std::runtime_error("Corrupt GIF LZW first code");
            }
            firstChar = static_cast<std::uint8_t>(code);
            out.push_back(firstChar);
            oldCode = code;
            continue;
        }

        int inCode = code;
        int top = 0;

        if (code == nextCode) {
            stack[top++] = firstChar;
            code = oldCode;
        } else if (code > nextCode) {
            throw std::runtime_error("Corrupt GIF LZW code");
        }

        while (code >= clearCode) {
            if (code == clearCode || code == endCode) {
                throw std::runtime_error("Corrupt GIF LZW prefix chain");
            }
            if (top >= 4096) {
                throw std::runtime_error("Corrupt GIF LZW string");
            }
            stack[top++] = suffix[code];
            code = prefix[code];
            if (code < 0) {
                throw std::runtime_error("Corrupt GIF LZW prefix");
            }
        }

        firstChar = static_cast<std::uint8_t>(code);
        stack[top++] = firstChar;

        while (top > 0) {
            out.push_back(stack[--top]);
        }

        if (nextCode < 4096) {
            prefix[nextCode] = oldCode;
            suffix[nextCode] = firstChar;
            ++nextCode;
            if (nextCode == (1 << codeSize) && codeSize < 12) {
                ++codeSize;
            }
        }

        oldCode = inCode;
        if (out.size() >= expectedPixels) {
            break;
        }
    }

    if (out.size() < expectedPixels) {
        throw std::runtime_error("Truncated GIF image data");
    }

    out.resize(expectedPixels);
    return out;
}

void writeSubBlocks(std::vector<std::uint8_t>& out, const std::vector<std::uint8_t>& bytes) {
    std::size_t pos = 0;
    while (pos < bytes.size()) {
        const std::size_t len = std::min<std::size_t>(255, bytes.size() - pos);
        out.push_back(static_cast<std::uint8_t>(len));
        out.insert(out.end(), bytes.begin() + static_cast<std::ptrdiff_t>(pos),
                   bytes.begin() + static_cast<std::ptrdiff_t>(pos + len));
        pos += len;
    }
    out.push_back(0x00);
}

std::vector<std::uint8_t> readSubBlocks(const std::vector<std::uint8_t>& bytes, std::size_t& pos) {
    std::vector<std::uint8_t> out;
    while (true) {
        if (pos >= bytes.size()) {
            throw std::runtime_error("Corrupt GIF sub-block stream");
        }
        const std::uint8_t len = bytes[pos++];
        if (len == 0) {
            break;
        }
        if (pos + len > bytes.size()) {
            throw std::runtime_error("Corrupt GIF sub-block length");
        }
        out.insert(out.end(), bytes.begin() + static_cast<std::ptrdiff_t>(pos),
                   bytes.begin() + static_cast<std::ptrdiff_t>(pos + len));
        pos += len;
    }
    return out;
}

std::vector<Color> buildQuantized256Palette() {
    std::vector<Color> palette;
    palette.reserve(256);
    for (int r = 0; r < 6; ++r) {
        for (int g = 0; g < 6; ++g) {
            for (int b = 0; b < 6; ++b) {
                palette.emplace_back(static_cast<std::uint8_t>(r * 51),
                                     static_cast<std::uint8_t>(g * 51),
                                     static_cast<std::uint8_t>(b * 51));
            }
        }
    }
    for (int i = 0; i < 40; ++i) {
        const std::uint8_t v = static_cast<std::uint8_t>((i * 255 + 19) / 39);
        palette.emplace_back(v, v, v);
    }
    return palette;
}

std::uint8_t findNearestColorIndex(const Color& c,
                                   const std::vector<Color>& palette,
                                   std::unordered_map<std::uint32_t, std::uint8_t>& cache) {
    const std::uint32_t key = colorKey(c);
    const auto it = cache.find(key);
    if (it != cache.end()) {
        return it->second;
    }

    int bestDist = std::numeric_limits<int>::max();
    std::uint8_t bestIdx = 0;
    for (std::size_t i = 0; i < palette.size(); ++i) {
        const int dr = static_cast<int>(c.r) - static_cast<int>(palette[i].r);
        const int dg = static_cast<int>(c.g) - static_cast<int>(palette[i].g);
        const int db = static_cast<int>(c.b) - static_cast<int>(palette[i].b);
        const int dist = dr * dr + dg * dg + db * db;
        if (dist < bestDist) {
            bestDist = dist;
            bestIdx = static_cast<std::uint8_t>(i);
            if (dist == 0) {
                break;
            }
        }
    }
    if (cache.size() < 65536) cache.emplace(key, bestIdx);
    return bestIdx;
}

void writeGCE(std::vector<std::uint8_t>& out, int delayCs, int disposal) {
    out.push_back(0x21);
    out.push_back(0xF9);
    out.push_back(0x04);
    const int safeDisposal = (disposal >= 0 && disposal <= 3) ? disposal : 1;
    out.push_back(static_cast<std::uint8_t>((safeDisposal & 0x07) << 2));
    const int clampedDelay = std::max(0, std::min(65535, delayCs));
    writeU16LE(out, static_cast<std::uint16_t>(clampedDelay));
    out.push_back(0x00);
    out.push_back(0x00);
}

void writeNetscapeLoopExt(std::vector<std::uint8_t>& out, int loopCount) {
    out.push_back(0x21);
    out.push_back(0xFF);
    out.push_back(0x0B);
    const char sig[] = "NETSCAPE2.0";
    for (int i = 0; i < 11; ++i) {
        out.push_back(static_cast<std::uint8_t>(sig[i]));
    }
    out.push_back(0x03);
    out.push_back(0x01);
    const std::uint16_t count = static_cast<std::uint16_t>(std::max(0, std::min(65535, loopCount)));
    writeU16LE(out, count);
    out.push_back(0x00);
}

std::vector<GIFFrame> readGIFStream(const std::string& filename, std::size_t maxFrames) {
    std::ifstream in(filename, std::ios::binary);
    if (!in) {
        throw std::runtime_error("Cannot open GIF file: " + filename);
    }
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());

    if (bytes.size() < 13) {
        throw std::runtime_error("GIF file too small");
    }
    const bool sig87 = bytes[0] == 'G' && bytes[1] == 'I' && bytes[2] == 'F' && bytes[3] == '8' && bytes[4] == '7' && bytes[5] == 'a';
    const bool sig89 = bytes[0] == 'G' && bytes[1] == 'I' && bytes[2] == 'F' && bytes[3] == '8' && bytes[4] == '9' && bytes[5] == 'a';
    if (!sig87 && !sig89) {
        throw std::runtime_error("Not a GIF file");
    }

    std::size_t pos = 6;
    const int canvasW = readU16LE(bytes, pos);
    const int canvasH = readU16LE(bytes, pos + 2);
    const std::uint8_t lsdPacked = bytes[pos + 4];
    const std::uint8_t bgColorIdx = bytes[pos + 5];
    pos += 7;

    validateGIFDimensions(canvasW, canvasH, "GIF");

    std::vector<Color> globalPalette;
    if ((lsdPacked & 0x80) != 0) {
        const int sizeBits = (lsdPacked & 0x07) + 1;
        const int gctSize = 1 << sizeBits;
        if (pos + static_cast<std::size_t>(gctSize) * 3 > bytes.size()) {
            throw std::runtime_error("Corrupt GIF global color table");
        }
        globalPalette.resize(static_cast<std::size_t>(gctSize));
        for (int i = 0; i < gctSize; ++i) {
            globalPalette[static_cast<std::size_t>(i)] = Color(bytes[pos], bytes[pos + 1], bytes[pos + 2]);
            pos += 3;
        }
    }

    Color bgColor(0, 0, 0);
    if (bgColorIdx < globalPalette.size()) {
        bgColor = globalPalette[bgColorIdx];
    }

    GIFImage canvas(canvasW, canvasH, Color(0, 0, 0));
    std::vector<GIFFrame> frames;

    int pendingDelayCs = 10;
    int pendingDisposal = 1;
    bool hasTransparent = false;
    std::uint8_t transparentIdx = 0;

    while (pos < bytes.size()) {
        const std::uint8_t introducer = bytes[pos++];
        if (introducer == 0x3B) {
            break;
        }

        if (introducer == 0x21) {
            if (pos >= bytes.size()) {
                throw std::runtime_error("Corrupt GIF extension block");
            }
            const std::uint8_t label = bytes[pos++];
            const std::vector<std::uint8_t> extData = readSubBlocks(bytes, pos);
            if (label == 0xF9 && extData.size() >= 4) {
                const std::uint8_t packed = extData[0];
                pendingDisposal = (packed >> 2) & 0x07;
                hasTransparent = (packed & 0x01) != 0;
                pendingDelayCs = static_cast<int>(readU16LE(extData, 1));
                transparentIdx = extData[3];
            }
            continue;
        }

        if (introducer != 0x2C) {
            throw std::runtime_error("Unsupported GIF block type");
        }

        if (pos + 9 > bytes.size()) {
            throw std::runtime_error("Corrupt GIF image descriptor");
        }
        const int left = readU16LE(bytes, pos);
        const int top = readU16LE(bytes, pos + 2);
        const int imageW = readU16LE(bytes, pos + 4);
        const int imageH = readU16LE(bytes, pos + 6);
        const std::uint8_t idPacked = bytes[pos + 8];
        pos += 9;

        validateGIFDimensions(imageW, imageH, "GIF image");

        std::vector<Color> palette = globalPalette;
        if ((idPacked & 0x80) != 0) {
            const int sizeBits = (idPacked & 0x07) + 1;
            const int lctSize = 1 << sizeBits;
            if (pos + static_cast<std::size_t>(lctSize) * 3 > bytes.size()) {
                throw std::runtime_error("Corrupt GIF local color table");
            }
            palette.resize(static_cast<std::size_t>(lctSize));
            for (int i = 0; i < lctSize; ++i) {
                palette[static_cast<std::size_t>(i)] = Color(bytes[pos], bytes[pos + 1], bytes[pos + 2]);
                pos += 3;
            }
        }

        if (palette.empty()) {
            throw std::runtime_error("GIF has no color table");
        }

        if (pos >= bytes.size()) {
            throw std::runtime_error("Corrupt GIF LZW header");
        }
        const int minCodeSize = bytes[pos++];
        const std::vector<std::uint8_t> compressed = readSubBlocks(bytes, pos);
        const std::vector<std::uint8_t> indices =
            lzwDecompress(compressed, minCodeSize, static_cast<std::size_t>(imageW) * static_cast<std::size_t>(imageH));

        GIFImage prevCanvas;
        if (pendingDisposal == 3) {
            prevCanvas = canvas;
        }

        const bool interlaced = (idPacked & 0x40) != 0;
        std::size_t src = 0;
        if (!interlaced) {
            for (int y = 0; y < imageH; ++y) {
                for (int x = 0; x < imageW; ++x) {
                    const std::uint8_t idx = indices[src++];
                    if (hasTransparent && idx == transparentIdx) {
                        continue;
                    }
                    if (idx >= palette.size()) {
                        continue;
                    }
                    canvas.setPixel(left + x, top + y, palette[idx]);
                }
            }
        } else {
            const int starts[4] = {0, 4, 2, 1};
            const int steps[4] = {8, 8, 4, 2};
            for (int pass = 0; pass < 4; ++pass) {
                for (int y = starts[pass]; y < imageH; y += steps[pass]) {
                    for (int x = 0; x < imageW; ++x) {
                        if (src >= indices.size()) {
                            break;
                        }
                        const std::uint8_t idx = indices[src++];
                        if (hasTransparent && idx == transparentIdx) {
                            continue;
                        }
                        if (idx >= palette.size()) {
                            continue;
                        }
                        canvas.setPixel(left + x, top + y, palette[idx]);
                    }
                }
            }
        }

        frames.emplace_back(canvas, pendingDelayCs, pendingDisposal);
        if (frames.size() >= maxFrames) {
            break;
        }

        if (pendingDisposal == 2) {
            for (int y = 0; y < imageH; ++y) {
                for (int x = 0; x < imageW; ++x) {
                    canvas.setPixel(left + x, top + y, bgColor);
                }
            }
        } else if (pendingDisposal == 3) {
            canvas = prevCanvas;
        }

        pendingDelayCs = 10;
        pendingDisposal = 1;
        hasTransparent = false;
        transparentIdx = 0;
    }

    if (frames.empty()) {
        throw std::runtime_error("GIF file has no image frame");
    }

    return frames;
}
} // namespace

GIFImage::GIFImage() : m_width(0), m_height(0) {}

GIFImage::GIFImage(int width, int height, const Color& fill)
    : m_width(width), m_height(height), m_pixels(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), fill) {
    if (width <= 0 || height <= 0) {
        throw std::invalid_argument("Image dimensions must be positive");
    }
}

int GIFImage::width() const {
    return m_width;
}

int GIFImage::height() const {
    return m_height;
}

bool GIFImage::inBounds(int x, int y) const {
    return x >= 0 && x < m_width && y >= 0 && y < m_height;
}

const Color& GIFImage::getPixel(int x, int y) const {
    if (!inBounds(x, y)) {
        throw std::out_of_range("Pixel out of bounds");
    }
    return m_pixels[pixelIndex(x, y, m_width)];
}

void GIFImage::setPixel(int x, int y, const Color& color) {
    if (!inBounds(x, y)) {
        return;
    }
    m_pixels[pixelIndex(x, y, m_width)] = color;
}

bool GIFImage::save(const std::string& filename) const {
    if (m_width <= 0 || m_height <= 0) {
        return false;
    }

    std::unordered_map<std::uint32_t, std::uint8_t> colorToIndex;
    std::vector<Color> palette;
    palette.reserve(256);
    std::vector<std::uint8_t> indices;
    indices.resize(m_pixels.size());

    for (std::size_t i = 0; i < m_pixels.size(); ++i) {
        const Color& c = m_pixels[i];
        const std::uint32_t key = colorKey(c);
        const auto it = colorToIndex.find(key);
        if (it != colorToIndex.end()) {
            indices[i] = it->second;
            continue;
        }
        if (palette.size() >= 256) {
            return false;
        }
        const std::uint8_t idx = static_cast<std::uint8_t>(palette.size());
        palette.push_back(c);
        colorToIndex.emplace(key, idx);
        indices[i] = idx;
    }

    const int colorCount = static_cast<int>(palette.size());
    const int tableBits = std::max(1, ceilLog2(std::max(2, colorCount)));
    const int tableSize = 1 << tableBits;
    const int minCodeSize = std::max(2, tableBits);

    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(m_width) * static_cast<std::size_t>(m_height) / 4);

    out.push_back('G');
    out.push_back('I');
    out.push_back('F');
    out.push_back('8');
    out.push_back('9');
    out.push_back('a');

    writeU16LE(out, static_cast<std::uint16_t>(m_width));
    writeU16LE(out, static_cast<std::uint16_t>(m_height));
    const std::uint8_t packed = static_cast<std::uint8_t>(0x80 | (7 << 4) | (tableBits - 1));
    out.push_back(packed);
    out.push_back(0x00);
    out.push_back(0x00);

    for (int i = 0; i < tableSize; ++i) {
        if (i < colorCount) {
            out.push_back(palette[static_cast<std::size_t>(i)].r);
            out.push_back(palette[static_cast<std::size_t>(i)].g);
            out.push_back(palette[static_cast<std::size_t>(i)].b);
        } else {
            out.push_back(0);
            out.push_back(0);
            out.push_back(0);
        }
    }

    out.push_back(0x2C);
    writeU16LE(out, 0);
    writeU16LE(out, 0);
    writeU16LE(out, static_cast<std::uint16_t>(m_width));
    writeU16LE(out, static_cast<std::uint16_t>(m_height));
    out.push_back(0x00);

    out.push_back(static_cast<std::uint8_t>(minCodeSize));
    const std::vector<std::uint8_t> compressed = lzwCompress(indices, minCodeSize);
    writeSubBlocks(out, compressed);

    out.push_back(0x3B);

    std::ofstream file(filename, std::ios::binary);
    if (!file) {
        return false;
    }
    file.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(file);
}

GIFImage GIFImage::load(const std::string& filename) {
    return readGIFStream(filename, 1).front().image;
}

namespace {
struct PendingGIF {
    std::string path;
    std::unique_ptr<std::FILE, decltype(&std::fclose)> file{nullptr, std::fclose};

    explicit PendingGIF(const std::string& filename) : path(filename + ".XXXXXX") {
        int fd = mkstemp(path.data());
        if (fd < 0) throw std::runtime_error("Cannot create temporary GIF beside " + filename);
        file.reset(fdopen(fd, "wb"));
        if (!file) {
            close(fd);
            std::remove(path.c_str());
            throw std::runtime_error("Cannot open temporary GIF");
        }
    }
    ~PendingGIF() {
        file.reset();
        if (!path.empty()) std::remove(path.c_str());
    }
    bool commit(const std::string& filename) {
        if (std::fclose(file.release()) || std::rename(path.c_str(), filename.c_str())) return false;
        path.clear();
        return true;
    }
};

// frameAt is called in order, starting at zero on each pass.
template<class ReadFrame>
bool encodeAnimation(const std::string& filename, int width, int height, int loopCount,
                     std::size_t count, ReadFrame frameAt) {
    if (width <= 0 || height <= 0 || width > 65535 || height > 65535) {
        return false;
    }
    const std::size_t w = static_cast<std::size_t>(width);
    const std::size_t h = static_cast<std::size_t>(height);
    if (w > std::numeric_limits<std::size_t>::max() / h || (w * h) > kMaxImagePixels) {
        return false;
    }
    std::unordered_map<std::uint32_t, std::uint8_t> colorToIndex;
    std::vector<Color> palette;
    palette.reserve(256);
    bool exceeds256 = false;

    for (std::size_t i = 0; i < count; ++i) {
        const auto& f = frameAt(i);
        for (int y = 0; y < height && !exceeds256; ++y) {
            for (int x = 0; x < width; ++x) {
                const Color& c = f.image.getPixel(x, y);
                const std::uint32_t key = colorKey(c);
                if (colorToIndex.find(key) == colorToIndex.end()) {
                    if (palette.size() >= 256) {
                        exceeds256 = true;
                        break;
                    }
                    const std::uint8_t idx = static_cast<std::uint8_t>(palette.size());
                    palette.push_back(c);
                    colorToIndex.emplace(key, idx);
                }
            }
        }
        if (exceeds256) {
            break;
        }
    }

    if (exceeds256) {
        palette = buildQuantized256Palette();
        colorToIndex.clear();
        for (std::size_t i = 0; i < palette.size(); ++i) {
            colorToIndex.emplace(colorKey(palette[i]), static_cast<std::uint8_t>(i));
        }
    }

    const int colorCount = static_cast<int>(palette.size());
    const int tableBits = std::max(1, ceilLog2(std::max(2, colorCount)));
    const int tableSize = 1 << tableBits;
    const int minCodeSize = std::max(2, tableBits);

    std::vector<std::uint8_t> out;
    out.reserve(w * h);

    out.push_back('G');
    out.push_back('I');
    out.push_back('F');
    out.push_back('8');
    out.push_back('9');
    out.push_back('a');

    writeU16LE(out, static_cast<std::uint16_t>(width));
    writeU16LE(out, static_cast<std::uint16_t>(height));
    const std::uint8_t packed = static_cast<std::uint8_t>(0x80 | (7 << 4) | (tableBits - 1));
    out.push_back(packed);
    out.push_back(0x00);
    out.push_back(0x00);

    for (int i = 0; i < tableSize; ++i) {
        if (i < colorCount) {
            out.push_back(palette[static_cast<std::size_t>(i)].r);
            out.push_back(palette[static_cast<std::size_t>(i)].g);
            out.push_back(palette[static_cast<std::size_t>(i)].b);
        } else {
            out.push_back(0);
            out.push_back(0);
            out.push_back(0);
        }
    }

    if (loopCount >= 0) {
        writeNetscapeLoopExt(out, loopCount);
    }

    const std::size_t framePixels = w * h;
    std::vector<std::uint8_t> prevIndices(framePixels, 0);
    std::vector<std::uint8_t> curIndices(framePixels, 0);
    int prevEmittedDisposal = 1;

    PendingGIF output(filename);
    for (std::size_t fi = 0; fi < count; ++fi) {
        const GIFFrame& frame = frameAt(fi);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                const Color& c = frame.image.getPixel(x, y);
                const std::uint8_t idx = exceeds256
                    ? findNearestColorIndex(c, palette, colorToIndex)
                    : colorToIndex.at(colorKey(c));
                curIndices[pixelIndex(x, y, width)] = idx;
            }
        }

        const int effectiveDisposal = (frame.disposal == 0) ? 1 : frame.disposal;
        int left = 0;
        int top = 0;
        int rectW = width;
        int rectH = height;

        if (fi > 0 && (prevEmittedDisposal == 0 || prevEmittedDisposal == 1) &&
            (effectiveDisposal == 0 || effectiveDisposal == 1)) {
            int minX = width;
            int minY = height;
            int maxX = -1;
            int maxY = -1;
            for (int y = 0; y < height; ++y) {
                const std::size_t rowOff = static_cast<std::size_t>(y) * w;
                for (int x = 0; x < width; ++x) {
                    if (curIndices[rowOff + static_cast<std::size_t>(x)] !=
                        prevIndices[rowOff + static_cast<std::size_t>(x)]) {
                        if (x < minX) minX = x;
                        if (x > maxX) maxX = x;
                        if (y < minY) minY = y;
                        if (y > maxY) maxY = y;
                    }
                }
            }

            if (maxX < minX) {
                left = 0;
                top = 0;
                rectW = 1;
                rectH = 1;
            } else {
                left = minX;
                top = minY;
                rectW = maxX - minX + 1;
                rectH = maxY - minY + 1;
            }
        }

        writeGCE(out, frame.delayCs, effectiveDisposal);

        out.push_back(0x2C);
        writeU16LE(out, static_cast<std::uint16_t>(left));
        writeU16LE(out, static_cast<std::uint16_t>(top));
        writeU16LE(out, static_cast<std::uint16_t>(rectW));
        writeU16LE(out, static_cast<std::uint16_t>(rectH));
        out.push_back(0x00);

        out.push_back(static_cast<std::uint8_t>(minCodeSize));
        std::vector<std::uint8_t> rectIndices;
        if (left == 0 && top == 0 && rectW == width && rectH == height) {
            const std::vector<std::uint8_t> compressed = lzwCompress(curIndices, minCodeSize);
            writeSubBlocks(out, compressed);
        } else {
            rectIndices.resize(static_cast<std::size_t>(rectW) * static_cast<std::size_t>(rectH));
            for (int ry = 0; ry < rectH; ++ry) {
                const std::size_t srcOff = static_cast<std::size_t>(top + ry) * w + static_cast<std::size_t>(left);
                const std::size_t dstOff = static_cast<std::size_t>(ry) * static_cast<std::size_t>(rectW);
                std::copy_n(curIndices.data() + srcOff, static_cast<std::size_t>(rectW), rectIndices.data() + dstOff);
            }
            const std::vector<std::uint8_t> compressed = lzwCompress(rectIndices, minCodeSize);
            writeSubBlocks(out, compressed);
        }

        prevIndices.swap(curIndices);
        prevEmittedDisposal = effectiveDisposal;
        if (std::fwrite(out.data(), 1, out.size(), output.file.get()) != out.size()) return false;
        out.clear();
    }
    return std::fputc(0x3B, output.file.get()) != EOF && output.commit(filename);
}
} // namespace

void GIFRecorder::append(const GIFImage& image, int delayCs) {
    if (!spool) {
        width = image.width();
        height = image.height();
        validateGIFDimensions(width, height, "GIF frame");
        if (width > 65535 || height > 65535) throw std::runtime_error("GIF dimensions exceed 65535");
        spool.reset(std::tmpfile());
        if (!spool) throw std::runtime_error("Cannot create frame spool");
    }
    if (width != image.width() || height != image.height() || delayCs < 1 || delayCs > 65535)
        throw std::runtime_error("Invalid frame dimensions or delay");
    const auto& pixels = image.m_pixels;
    if (std::fwrite(&delayCs, sizeof(delayCs), 1, spool.get()) != 1 ||
        std::fwrite(pixels.data(), sizeof(Color), pixels.size(), spool.get()) != pixels.size())
        throw std::runtime_error("Failed to spool GIF frame");
    ++count;
}

bool GIFRecorder::save(const std::string& filename, int loopCount) {
    if (!count || std::fflush(spool.get())) return false;
    GIFFrame current;
    current.image = GIFImage(width, height);
    return encodeAnimation(filename, width, height, loopCount, count, [&](std::size_t i) -> const GIFFrame& {
        auto& pixels = current.image.m_pixels;
        if ((i == 0 && std::fseek(spool.get(), 0, SEEK_SET)) ||
            std::fread(&current.delayCs, sizeof(current.delayCs), 1, spool.get()) != 1 ||
            std::fread(pixels.data(), sizeof(Color), pixels.size(), spool.get()) != pixels.size())
            throw std::runtime_error("Failed to read spooled GIF frame");
        return current;
    });
}

bool GIFImage::saveAnimated(const std::string& filename, const std::vector<GIFFrame>& frames, int loopCount) {
    if (frames.empty()) return false;
    int width = frames.front().image.width(), height = frames.front().image.height();
    for (const auto& f : frames)
        if (f.image.width() != width || f.image.height() != height) return false;
    return encodeAnimation(filename, width, height, loopCount, frames.size(),
                           [&](std::size_t i) -> const GIFFrame& { return frames[i]; });
}

bool GIFImage::saveAnimated(const std::string& filename,
                            const std::vector<GIFImage>& frames,
                            int delayCs,
                            int loopCount) {
    std::vector<GIFFrame> wrapped;
    wrapped.reserve(frames.size());
    for (const auto& img : frames) {
        wrapped.emplace_back(img, delayCs, 1);
    }
    return saveAnimated(filename, wrapped, loopCount);
}

std::vector<GIFFrame> GIFImage::loadAnimated(const std::string& filename) {
    return readGIFStream(filename, std::numeric_limits<std::size_t>::max());
}
