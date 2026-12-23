#ifndef PNG_H
#define PNG_H

#include "image.h"

#include <string>
#include <vector>

class PNGImage : public RasterImage {
public:
    PNGImage();
    PNGImage(int width, int height, const Color& fill = Color());

    int width() const override;
    int height() const override;

    bool inBounds(int x, int y) const override;
    const Color& getPixel(int x, int y) const override;
    void setPixel(int x, int y, const Color& color) override;

    std::uint8_t alphaAt(int x, int y) const override;
    void setAlpha(int x, int y, std::uint8_t alpha) override;
    bool save(const std::string& filename) const;
    static PNGImage load(const std::string& filename);

private:
    int m_width;
    int m_height;
    std::vector<Color> m_pixels;
    std::vector<std::uint8_t> m_alpha;
};

#endif
