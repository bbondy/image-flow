#ifndef RESIZE_H
#define RESIZE_H

#include "image.h"
#include "layer.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

enum class ResizeFilter {
    Nearest,
    Bilinear,
    BoxAverage
};

namespace detail {
inline int clampInt(int value, int low, int high) {
    return std::max(low, std::min(value, high));
}

inline float lerp(float a, float b, float t) {
    return a + (b - a) * t;
}

inline std::uint8_t toByte(float value) {
    float clamped = std::max(0.0f, std::min(value, 255.0f));
    return static_cast<std::uint8_t>(std::lround(clamped));
}

inline int floorToInt(float value) {
    return static_cast<int>(std::floor(value));
}
} // namespace detail

template <typename ImageT>
ImageT resizeImage(const ImageT& source, int newWidth, int newHeight,
                   ResizeFilter filter = ResizeFilter::Bilinear) {
    const int srcWidth = source.width();
    const int srcHeight = source.height();
    if (srcWidth <= 0 || srcHeight <= 0) {
        throw std::invalid_argument("Source image dimensions must be positive");
    }
    if (newWidth <= 0 || newHeight <= 0) {
        throw std::invalid_argument("Resize dimensions must be positive");
    }

    ImageT output(newWidth, newHeight);
    if (newWidth == srcWidth && newHeight == srcHeight) {
        for (int y = 0; y < srcHeight; ++y) {
            for (int x = 0; x < srcWidth; ++x) {
                output.setPixel(x, y, source.getPixel(x, y));
            }
        }
        return output;
    }

    const float scaleX = static_cast<float>(srcWidth) / static_cast<float>(newWidth);
    const float scaleY = static_cast<float>(srcHeight) / static_cast<float>(newHeight);

    for (int y = 0; y < newHeight; ++y) {
        const float srcY = (static_cast<float>(y) + 0.5f) * scaleY - 0.5f;
        if (filter == ResizeFilter::Nearest) {
            const int iy = detail::clampInt(static_cast<int>(std::lround(srcY)), 0, srcHeight - 1);
            for (int x = 0; x < newWidth; ++x) {
                const float srcX = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
                const int ix = detail::clampInt(static_cast<int>(std::lround(srcX)), 0, srcWidth - 1);
                output.setPixel(x, y, source.getPixel(ix, iy));
            }
            continue;
        }
        if (filter == ResizeFilter::BoxAverage) {
            const float footprintX = std::max(1.0f, scaleX);
            const float footprintY = std::max(1.0f, scaleY);
            const float yLeft = srcY - footprintY * 0.5f;
            const float yRight = srcY + footprintY * 0.5f;
            const int yStart = detail::clampInt(detail::floorToInt(yLeft - 0.5f), 0, srcHeight - 1);
            const int yEnd = detail::clampInt(detail::floorToInt(yRight + 0.5f), 0, srcHeight - 1);
            for (int x = 0; x < newWidth; ++x) {
                const float srcX = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
                const float xLeft = srcX - footprintX * 0.5f;
                const float xRight = srcX + footprintX * 0.5f;
                const int xStart = detail::clampInt(detail::floorToInt(xLeft - 0.5f), 0, srcWidth - 1);
                const int xEnd = detail::clampInt(detail::floorToInt(xRight + 0.5f), 0, srcWidth - 1);

                float sumR = 0.0f;
                float sumG = 0.0f;
                float sumB = 0.0f;
                float totalWeight = 0.0f;
                for (int sy = yStart; sy <= yEnd; ++sy) {
                    const float syMin = static_cast<float>(sy) - 0.5f;
                    const float syMax = static_cast<float>(sy) + 0.5f;
                    const float overlapY = std::max(0.0f, std::min(yRight, syMax) - std::max(yLeft, syMin));
                    if (overlapY <= 0.0f) {
                        continue;
                    }
                    for (int sx = xStart; sx <= xEnd; ++sx) {
                        const float sxMin = static_cast<float>(sx) - 0.5f;
                        const float sxMax = static_cast<float>(sx) + 0.5f;
                        const float overlapX = std::max(0.0f, std::min(xRight, sxMax) - std::max(xLeft, sxMin));
                        if (overlapX <= 0.0f) {
                            continue;
                        }
                        const float weight = overlapX * overlapY;
                        const Color& c = source.getPixel(sx, sy);
                        sumR += static_cast<float>(c.r) * weight;
                        sumG += static_cast<float>(c.g) * weight;
                        sumB += static_cast<float>(c.b) * weight;
                        totalWeight += weight;
                    }
                }
                Color out;
                if (totalWeight <= 0.0f) {
                    const int ix = detail::clampInt(static_cast<int>(std::lround(srcX)), 0, srcWidth - 1);
                    const int iy = detail::clampInt(static_cast<int>(std::lround(srcY)), 0, srcHeight - 1);
                    out = source.getPixel(ix, iy);
                } else {
                    out.r = detail::toByte(sumR / totalWeight);
                    out.g = detail::toByte(sumG / totalWeight);
                    out.b = detail::toByte(sumB / totalWeight);
                }
                output.setPixel(x, y, out);
            }
            continue;
        }

        const int y0 = detail::clampInt(static_cast<int>(std::floor(srcY)), 0, srcHeight - 1);
        const int y1 = detail::clampInt(y0 + 1, 0, srcHeight - 1);
        const float fy = srcY - static_cast<float>(y0);
        for (int x = 0; x < newWidth; ++x) {
            const float srcX = (static_cast<float>(x) + 0.5f) * scaleX - 0.5f;
            const int x0 = detail::clampInt(static_cast<int>(std::floor(srcX)), 0, srcWidth - 1);
            const int x1 = detail::clampInt(x0 + 1, 0, srcWidth - 1);
            const float fx = srcX - static_cast<float>(x0);

            const Color& c00 = source.getPixel(x0, y0);
            const Color& c10 = source.getPixel(x1, y0);
            const Color& c01 = source.getPixel(x0, y1);
            const Color& c11 = source.getPixel(x1, y1);

            const float r0 = detail::lerp(static_cast<float>(c00.r), static_cast<float>(c10.r), fx);
            const float r1 = detail::lerp(static_cast<float>(c01.r), static_cast<float>(c11.r), fx);
            const float g0 = detail::lerp(static_cast<float>(c00.g), static_cast<float>(c10.g), fx);
            const float g1 = detail::lerp(static_cast<float>(c01.g), static_cast<float>(c11.g), fx);
            const float b0 = detail::lerp(static_cast<float>(c00.b), static_cast<float>(c10.b), fx);
            const float b1 = detail::lerp(static_cast<float>(c01.b), static_cast<float>(c11.b), fx);

            Color out;
            out.r = detail::toByte(detail::lerp(r0, r1, fy));
            out.g = detail::toByte(detail::lerp(g0, g1, fy));
            out.b = detail::toByte(detail::lerp(b0, b1, fy));
            output.setPixel(x, y, out);
        }
    }

    return output;
}

// Coordinates are in source pixel space, with centers at integer positions.
inline PixelRGBA8 sampleRGBA(const ImageBuffer& image, double x, double y,
                             double scaleX, double scaleY, ResizeFilter filter) {
    auto pixel = [&](int i, int j) {
        return image.getPixel(std::clamp(i, 0, image.width() - 1),
                              std::clamp(j, 0, image.height() - 1));
    };
    if (filter == ResizeFilter::Nearest) return pixel(std::lround(x), std::lround(y));

    // A unit box centered between samples gives bilinear weights.
    const double wx = filter == ResizeFilter::BoxAverage ? std::max(1., scaleX) : 1.;
    const double wy = filter == ResizeFilter::BoxAverage ? std::max(1., scaleY) : 1.;
    const double left = x + 0.5 - wx / 2, right = left + wx;
    const double top = y + 0.5 - wy / 2, bottom = top + wy;
    double r = 0, g = 0, b = 0, alpha = 0;
    for (int j = std::floor(top); j < bottom; ++j) {
        const double h = std::min(bottom, j + 1.) - std::max(top, double(j));
        for (int i = std::floor(left); i < right; ++i) {
            const double w = std::min(right, i + 1.) - std::max(left, double(i));
            const auto p = pixel(i, j);
            const double weight = w * h * p.a;
            alpha += weight;
            r += weight * p.r;
            g += weight * p.g;
            b += weight * p.b;
        }
    }
    if (alpha == 0) return {};
    return PixelRGBA8(detail::toByte(r / alpha), detail::toByte(g / alpha),
                      detail::toByte(b / alpha), detail::toByte(alpha / (wx * wy)));
}

enum class FitMode { Stretch, Contain, Cover };
struct FitOptions {
    FitMode mode = FitMode::Stretch;
    double anchorX = 0.5, anchorY = 0.5;
    PixelRGBA8 background;
};

inline void resizeLayer(Layer& layer, int width, int height, ResizeFilter filter,
                        const FitOptions& fit = {}) {
    if (width == layer.image().width() && height == layer.image().height()) return;
    ImageBuffer result(width, height, fit.background);
    ImageBuffer mask;
    if (layer.hasMask()) mask = ImageBuffer(width, height, PixelRGBA8(255, 255, 255, 255));
    double sx = double(layer.image().width()) / width;
    double sy = double(layer.image().height()) / height;
    double left = 0, top = 0, scaledWidth = width, scaledHeight = height;
    if (fit.mode != FitMode::Stretch) {
        sx = sy = fit.mode == FitMode::Contain ? std::max(sx, sy) : std::min(sx, sy);
        scaledWidth = std::max(1., std::round(layer.image().width() / sx));
        scaledHeight = std::max(1., std::round(layer.image().height() / sy));
        left = std::trunc((width - scaledWidth) * fit.anchorX);
        top = std::trunc((height - scaledHeight) * fit.anchorY);
    }
    // Inverse-map into the visible rectangle without allocating an oversized crop.
    for (int y = std::max(0., top); y < std::min(double(height), top + scaledHeight); ++y) {
        for (int x = std::max(0., left); x < std::min(double(width), left + scaledWidth); ++x) {
            const double u = (x - left + 0.5) * sx - 0.5;
            const double v = (y - top + 0.5) * sy - 0.5;
            result.setPixel(x, y, sampleRGBA(layer.image(), u, v, sx, sy, filter));
            if (layer.hasMask()) mask.setPixel(x, y, sampleRGBA(layer.mask(), u, v, sx, sy, filter));
        }
    }
    layer.image() = std::move(result);
    if (layer.hasMask()) layer.mask() = std::move(mask);
}

#endif
