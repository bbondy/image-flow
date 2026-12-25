#ifndef SVG_H
#define SVG_H

#include "image.h"

#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <utility>

struct SVGElement {
    std::string tag;
    std::unordered_map<std::string,std::string> attributes;
};
std::string readSVGSource(const std::string& filename);
std::pair<int,int> validateSVG(const std::string& source, int width, int height);
std::vector<SVGElement> svgElements(const std::string& source);
std::string editSVG(const std::string& source,const std::string& id,
                    const std::string& attribute,const std::string& value);

class Layer;
std::string svgGeometry(const Layer& layer, const std::string& prefix);
std::string svgEscape(const std::string& text);

class SVGImage : public VectorImage {
public:
    SVGImage();
    SVGImage(int width, int height, const Color& fill = Color());

    int width() const override;
    int height() const override;
    bool inBounds(int x, int y) const override;
    const Color& getPixel(int x, int y) const override;
    void setPixel(int x, int y, const Color& color) override;

    std::uint8_t alphaAt(int x, int y) const override;
    void setAlpha(int x, int y, std::uint8_t alpha) override;
    bool save(const std::string& filename) const;
    static SVGImage render(const std::string& source, int width, int height);
    static SVGImage load(const std::string& filename);
    static SVGImage load(const std::string& filename, int rasterWidth, int rasterHeight);

private:
    int m_width;
    int m_height;
    std::vector<Color> m_pixels;
    std::vector<std::uint8_t> m_alpha;
};

void copyToRasterImage(const SVGImage& source, RasterImage& destination);
void copyToLayer(const SVGImage& source, Layer& destination, std::uint8_t alpha = 255);
void rasterizeSVGFileToRaster(const std::string& filename, RasterImage& destination);
void rasterizeSVGFileToLayer(const std::string& filename, Layer& destination, std::uint8_t alpha = 255);

#endif
