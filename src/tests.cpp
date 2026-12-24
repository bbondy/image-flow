#include "example_api.h"
#include "bmp.h"
#include "cli.h"
#include "cli_parse.h"
#include "cli_ops_core.h"
#include "drawable.h"
#include "effects.h"
#include "gif.h"
#include "jpg.h"
#include "layer.h"
#include "png.h"
#include "resize.h"
#include "svg.h"
#include "webp.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <chrono>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <sstream>
#include <string>
#include <vector>

namespace {
struct DiffStats {
    double meanAbs = 0.0;
    int maxAbs = 0;
    std::size_t pixels = 0;
};

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

DiffStats compareImages(const Image& a, const Image& b) {
    require(a.width() == b.width(), "Image width mismatch");
    require(a.height() == b.height(), "Image height mismatch");

    DiffStats stats{};
    stats.pixels = static_cast<std::size_t>(a.width()) * static_cast<std::size_t>(a.height());

    std::uint64_t sum = 0;
    int maxAbs = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const Color& ca = a.getPixel(x, y);
            const Color& cb = b.getPixel(x, y);

            const int dr = std::abs(static_cast<int>(ca.r) - static_cast<int>(cb.r));
            const int dg = std::abs(static_cast<int>(ca.g) - static_cast<int>(cb.g));
            const int db = std::abs(static_cast<int>(ca.b) - static_cast<int>(cb.b));

            sum += static_cast<std::uint64_t>(dr + dg + db);
            maxAbs = std::max(maxAbs, std::max(dr, std::max(dg, db)));
        }
    }

    stats.meanAbs = static_cast<double>(sum) / static_cast<double>(stats.pixels * 3);
    stats.maxAbs = maxAbs;
    return stats;
}

int runCLIArgs(std::vector<std::string> args) {
    std::vector<char*> argv;
    argv.reserve(args.size());
    for (std::string& arg : args) {
        argv.push_back(arg.data());
    }
    return runCLI(static_cast<int>(argv.size()), argv.data());
}

std::string uniqueTestPath(const std::string& dir, const std::string& stem, const std::string& ext) {
    static std::uint64_t counter = 0;
    const auto now = std::chrono::high_resolution_clock::now().time_since_epoch().count();
    ++counter;
    return dir + "/" + stem + "_" + std::to_string(now) + "_" + std::to_string(counter) + ext;
}

void testReferenceSmileyShape() {
    PNGImage ref = example_api::createSmiley256PNG();

    require(ref.width() == 256 && ref.height() == 256, "Reference smiley dimensions must be 256x256");

    const Color bg = ref.getPixel(5, 5);
    require(bg.r == 255 && bg.g == 255 && bg.b == 255, "Background should be white");

    const Color face = ref.getPixel(128, 128);
    require(face.r == 255 && face.g == 220 && face.b == 40, "Face center should be yellow");

    const Color leftEye = ref.getPixel(92, 96);
    require(leftEye.r == 0 && leftEye.g == 0 && leftEye.b == 0, "Left eye should be black");

    const Color mouth = ref.getPixel(128, 188);
    require(mouth.r == 0 && mouth.g == 0 && mouth.b == 0, "Mouth sample should be black");
}

void testCodecRoundtripAgainstReference() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    PNGImage reference = example_api::createSmiley256PNG();

    BMPImage bmp = example_api::createSmiley256BMP();
    require(bmp.save(testOutDir + "/test_ref.bmp"), "Failed saving BMP in test");
    BMPImage bmpDecoded = BMPImage::load(testOutDir + "/test_ref.bmp");
    {
        const DiffStats s = compareImages(reference, bmpDecoded);
        require(s.maxAbs == 0, "BMP roundtrip must be pixel identical to reference");
    }

    PNGImage png = example_api::createSmiley256PNG();
    require(png.save(testOutDir + "/test_ref.png"), "Failed saving PNG in test");
    PNGImage pngDecoded = PNGImage::load(testOutDir + "/test_ref.png");
    {
        const DiffStats s = compareImages(reference, pngDecoded);
        require(s.maxAbs == 0, "PNG roundtrip must be pixel identical to reference");
    }

    GIFImage gif = example_api::createSmiley256GIF();
    require(gif.save(testOutDir + "/test_ref.gif"), "Failed saving GIF in test");
    GIFImage gifDecoded = GIFImage::load(testOutDir + "/test_ref.gif");
    {
        const DiffStats s = compareImages(reference, gifDecoded);
        require(s.maxAbs == 0, "GIF roundtrip must be pixel identical to reference");
    }

    JPGImage jpg = example_api::createSmiley256JPG();
    const std::string jpgPath = uniqueTestPath(testOutDir, "test_ref", ".jpg");
    require(jpg.save(jpgPath), "Failed saving JPG in test");
    JPGImage jpgDecoded = JPGImage::load(jpgPath);
    std::filesystem::resize_file(jpgPath, std::filesystem::file_size(jpgPath) / 2);
    bool rejected = false;
    try { JPGImage::load(jpgPath); } catch (const std::runtime_error&) { rejected = true; }
    require(rejected, "Truncated JPEG must be rejected");
    {
        const DiffStats s = compareImages(reference, jpgDecoded);
        std::cout << "JPEG diff stats mean=" << s.meanAbs << " max=" << s.maxAbs << "\n";
        require(s.meanAbs <= 12.0, "JPG mean absolute error is too high vs reference");
        require(s.maxAbs <= 180, "JPG max absolute channel error is too high vs reference");
    }

    if (WEBPImage::isToolingAvailable()) {
        WEBPImage webp = example_api::createSmiley256WEBP();
        require(webp.save(testOutDir + "/test_ref.webp"), "Failed saving WEBP in test");
        WEBPImage webpDecoded = WEBPImage::load(testOutDir + "/test_ref.webp");
        const DiffStats s = compareImages(reference, webpDecoded);
        require(s.maxAbs == 0, "WEBP lossless roundtrip must be pixel identical to reference");
    } else {
        std::cout << "Skipping WEBP roundtrip test (install cwebp and dwebp to enable)\n";
    }

    SVGImage svg = example_api::createSmiley256SVG();
    require(svg.save(testOutDir + "/test_ref.svg"), "Failed saving SVG in test");
    SVGImage svgDecoded = SVGImage::load(testOutDir + "/test_ref.svg");
    {
        const DiffStats s = compareImages(reference, svgDecoded);
        require(s.maxAbs == 0, "SVG roundtrip must be pixel identical to reference");
    }
}

void testSVGViewBoxFallback() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string svgPath = testOutDir + "/test_viewbox.svg";

    std::ofstream out(svgPath);
    require(static_cast<bool>(out), "Failed to open viewBox SVG for writing");
    out << "<svg viewBox=\"0 0 2 3\">"
           "<rect width=\"2\" height=\"3\" fill=\"rgb(10,20,30)\"/>"
           "</svg>";
    out.close();

    SVGImage image = SVGImage::load(svgPath);
    require(image.width() == 2 && image.height() == 3, "viewBox should provide SVG dimensions");
    const Color p = image.getPixel(0, 0);
    require(p.r == 10 && p.g == 20 && p.b == 30, "viewBox SVG should apply fill rect");
}

void testSVGTranslateTransform() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string svgPath = testOutDir + "/test_transform.svg";

    std::ofstream out(svgPath);
    require(static_cast<bool>(out), "Failed to open transform SVG for writing");
    out << "<svg width=\"4\" height=\"4\">"
           "<g transform=\"translate(1,2)\">"
           "<rect x=\"0\" y=\"0\" width=\"1\" height=\"1\" fill=\"rgb(5,10,15)\"/>"
           "</g>"
           "</svg>";
    out.close();

    SVGImage image = SVGImage::load(svgPath);
    require(image.width() == 4 && image.height() == 4, "Transform SVG dimensions should be 4x4");
    const Color p = image.getPixel(1, 2);
    require(p.r == 5 && p.g == 10 && p.b == 15, "translate() should offset rect position");
}

void testSVGRasterizeToRequestedSize() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string svgPath = testOutDir + "/test_rasterize_size.svg";

    std::ofstream out(svgPath);
    require(static_cast<bool>(out), "Failed to open rasterize SVG for writing");
    out << "<svg viewBox=\"0 0 10 10\" preserveAspectRatio=\"none\">"
           "<rect x=\"0\" y=\"0\" width=\"5\" height=\"10\" fill=\"rgb(255,0,0)\"/>"
           "<rect x=\"5\" y=\"0\" width=\"5\" height=\"10\" fill=\"rgb(0,0,255)\"/>"
           "</svg>";
    out.close();

    SVGImage rasterized = SVGImage::load(svgPath, 40, 20);
    require(rasterized.width() == 40 && rasterized.height() == 20, "Rasterized SVG should use requested dimensions");

    const Color left = rasterized.getPixel(5, 10);
    const Color right = rasterized.getPixel(35, 10);
    require(left.r == 255 && left.g == 0 && left.b == 0, "Left half should rasterize as red");
    require(right.r == 0 && right.g == 0 && right.b == 255, "Right half should rasterize as blue");
}

void testRasterizeSVGFileToRasterImage() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string svgPath = testOutDir + "/test_raster_to_raster.svg";

    std::ofstream out(svgPath);
    require(static_cast<bool>(out), "Failed to open raster-to-raster SVG for writing");
    out << "<svg viewBox=\"0 0 2 1\" preserveAspectRatio=\"none\">"
           "<rect x=\"0\" y=\"0\" width=\"1\" height=\"1\" fill=\"rgb(10,20,30)\"/>"
           "<rect x=\"1\" y=\"0\" width=\"1\" height=\"1\" fill=\"rgb(200,210,220)\"/>"
           "</svg>";
    out.close();

    PNGImage raster(20, 10, Color(0, 0, 0));
    rasterizeSVGFileToRaster(svgPath, raster);
    const Color left = raster.getPixel(2, 5);
    const Color right = raster.getPixel(18, 5);
    require(left.r == 10 && left.g == 20 && left.b == 30, "rasterizeSVGFileToRaster should write left region");
    require(right.r == 200 && right.g == 210 && right.b == 220, "rasterizeSVGFileToRaster should write right region");
}

void testRasterizeSVGFileToLayer() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string svgPath = testOutDir + "/test_raster_to_layer.svg";

    std::ofstream out(svgPath);
    require(static_cast<bool>(out), "Failed to open raster-to-layer SVG for writing");
    out << "<svg width=\"4\" height=\"4\">"
           "<rect x=\"1\" y=\"1\" width=\"2\" height=\"2\" fill=\"rgb(12,34,56)\"/>"
           "</svg>";
    out.close();

    Layer layer("Vector Layer", 4, 4, PixelRGBA8(0, 0, 0, 0));
    rasterizeSVGFileToLayer(svgPath, layer, 222);
    const PixelRGBA8 center = layer.image().getPixel(2, 2);
    require(center.r == 12 && center.g == 34 && center.b == 56, "rasterizeSVGFileToLayer should copy RGB");
    require(center.a == 222, "rasterizeSVGFileToLayer should set layer alpha");
}

void testLayerBlendOutput() {
    PNGImage base = example_api::createSmiley256PNG();
    PNGImage blended = example_api::createLayerBlendDemoPNG();
    require(blended.width() == 256 && blended.height() == 256, "Layered blend image should be 256x256");

    const DiffStats s = compareImages(base, blended);
    require(s.meanAbs > 1.0, "Layered blend should visually differ from base smiley");
}

void testLayeredSmileyMatchesDirect() {
    PNGImage direct = example_api::createSmiley256PNG();
    PNGImage layered = example_api::createSmiley256LayeredPNG();
    const DiffStats s = compareImages(direct, layered);
    require(s.maxAbs == 0, "Layered smiley should match direct smiley pixel-for-pixel");
}

void testLayerMaskVisibilityControl() {
    Document doc(2, 1);

    Layer background("Background", 2, 1, PixelRGBA8(10, 20, 30, 255));
    doc.addLayer(background);

    Layer fg("Foreground", 2, 1, PixelRGBA8(200, 100, 50, 255));
    fg.ensureMask(PixelRGBA8(255, 255, 255, 255)).setPixel(1, 0, PixelRGBA8(0, 0, 0, 255));
    doc.addLayer(fg);

    const ImageBuffer out = doc.composite();
    const PixelRGBA8 left = out.getPixel(0, 0);
    const PixelRGBA8 right = out.getPixel(1, 0);

    require(left.r == 200 && left.g == 100 && left.b == 50, "Layer mask should keep fully white mask pixels visible");
    require(right.r == 10 && right.g == 20 && right.b == 30, "Layer mask should hide fully black mask pixels");
}

void testLayerMaskCanBeCleared() {
    Document doc(1, 1);
    Layer base("Base", 1, 1, PixelRGBA8(0, 0, 0, 255));
    doc.addLayer(base);

    Layer fg("FG", 1, 1, PixelRGBA8(255, 0, 0, 255));
    fg.enableMask(PixelRGBA8(0, 0, 0, 255));
    fg.clearMask();
    doc.addLayer(fg);

    const ImageBuffer out = doc.composite();
    const PixelRGBA8 p = out.getPixel(0, 0);
    require(p.r == 255 && p.g == 0 && p.b == 0, "Clearing a mask should restore full layer visibility");
}

void testDrawableRectAndFillRect() {
    PNGImage stroked(12, 12, Color(0, 0, 0));
    Drawable dStroke(stroked);
    dStroke.rect(2, 3, 6, 4, Color(255, 0, 0));
    const Color topEdge = stroked.getPixel(3, 3);
    const Color leftEdge = stroked.getPixel(2, 5);
    const Color interior = stroked.getPixel(4, 4);
    require(topEdge.r == 255 && topEdge.g == 0 && topEdge.b == 0, "rect should draw top edge");
    require(leftEdge.r == 255 && leftEdge.g == 0 && leftEdge.b == 0, "rect should draw left edge");
    require(interior.r == 0 && interior.g == 0 && interior.b == 0, "rect should not fill interior");

    PNGImage filled(12, 12, Color(0, 0, 0));
    Drawable dFill(filled);
    dFill.fillRect(2, 3, 6, 4, Color(0, 255, 0));
    const Color inside = filled.getPixel(4, 5);
    const Color outside = filled.getPixel(1, 2);
    require(inside.r == 0 && inside.g == 255 && inside.b == 0, "fillRect should fill pixels in bounds");
    require(outside.r == 0 && outside.g == 0 && outside.b == 0, "fillRect should not affect outside pixels");
}

void testDrawableEllipseAndFillEllipse() {
    PNGImage stroked(14, 14, Color(0, 0, 0));
    Drawable dStroke(stroked);
    dStroke.ellipse(7, 7, 4, 3, Color(255, 0, 0));
    const Color right = stroked.getPixel(11, 7);
    const Color top = stroked.getPixel(7, 4);
    const Color center = stroked.getPixel(7, 7);
    require(right.r == 255 && right.g == 0 && right.b == 0, "ellipse should reach rightmost point");
    require(top.r == 255 && top.g == 0 && top.b == 0, "ellipse should reach top point");
    require(center.r == 0 && center.g == 0 && center.b == 0, "ellipse stroke should not fill center");

    PNGImage filled(14, 14, Color(0, 0, 0));
    Drawable dFill(filled);
    dFill.fillEllipse(7, 7, 4, 3, Color(0, 0, 255));
    const Color inside = filled.getPixel(7, 7);
    const Color outside = filled.getPixel(1, 1);
    require(inside.r == 0 && inside.g == 0 && inside.b == 255, "fillEllipse should fill center");
    require(outside.r == 0 && outside.g == 0 && outside.b == 0, "fillEllipse should not affect outside pixels");
}

void testDrawablePolylineAndPolygon() {
    PNGImage polylineImage(12, 12, Color(0, 0, 0));
    Drawable dPolyline(polylineImage);
    dPolyline.polyline({{1, 1}, {8, 1}, {8, 6}}, Color(255, 255, 0));
    const Color horizontal = polylineImage.getPixel(4, 1);
    const Color vertical = polylineImage.getPixel(8, 4);
    const Color untouched = polylineImage.getPixel(2, 4);
    require(horizontal.r == 255 && horizontal.g == 255 && horizontal.b == 0, "polyline should draw first segment");
    require(vertical.r == 255 && vertical.g == 255 && vertical.b == 0, "polyline should draw second segment");
    require(untouched.r == 0 && untouched.g == 0 && untouched.b == 0, "polyline should not fill enclosed area");

    const std::vector<std::pair<int, int>> tri = {{2, 2}, {9, 2}, {5, 8}};

    PNGImage polygonImage(12, 12, Color(0, 0, 0));
    Drawable dPolygon(polygonImage);
    dPolygon.polygon(tri, Color(255, 0, 255));
    const Color edge = polygonImage.getPixel(5, 2);
    const Color centerUnfilled = polygonImage.getPixel(5, 5);
    require(edge.r == 255 && edge.g == 0 && edge.b == 255, "polygon should draw closed outline");
    require(centerUnfilled.r == 0 && centerUnfilled.g == 0 && centerUnfilled.b == 0, "polygon should keep center unfilled");

    PNGImage fillPolygonImage(12, 12, Color(0, 0, 0));
    Drawable dFillPolygon(fillPolygonImage);
    dFillPolygon.fillPolygon(tri, Color(0, 255, 255));
    const Color inside = fillPolygonImage.getPixel(5, 5);
    const Color outside = fillPolygonImage.getPixel(0, 0);
    require(inside.r == 0 && inside.g == 255 && inside.b == 255, "fillPolygon should fill interior");
    require(outside.r == 0 && outside.g == 0 && outside.b == 0, "fillPolygon should not affect outside pixels");
}

void testDrawablePathStrokeAndFill() {
    PNGImage strokeImg(12, 12, Color(0, 0, 0));
    Drawable ds(strokeImg);
    ds.beginPath();
    ds.moveTo(2.0f, 2.0f);
    ds.lineTo(9.0f, 2.0f);
    ds.lineTo(9.0f, 9.0f);
    ds.closePath();
    ds.stroke(Color(255, 0, 0));
    const Color strokeEdge = strokeImg.getPixel(5, 2);
    const Color strokeInside = strokeImg.getPixel(7, 6);
    require(strokeEdge.r == 255 && strokeEdge.g == 0 && strokeEdge.b == 0, "stroke should draw closed path edge");
    require(strokeInside.r == 0 && strokeInside.g == 0 && strokeInside.b == 0, "stroke should not fill path interior");

    PNGImage fillImg(12, 12, Color(0, 0, 0));
    Drawable df(fillImg);
    df.beginPath();
    df.moveTo(2.0f, 2.0f);
    df.lineTo(9.0f, 2.0f);
    df.lineTo(6.0f, 9.0f);
    df.fillPath(Color(0, 255, 0));
    const Color fillInside = fillImg.getPixel(6, 5);
    const Color fillOutside = fillImg.getPixel(1, 1);
    require(fillInside.r == 0 && fillInside.g == 255 && fillInside.b == 0, "fillPath should fill open path as closed polygon");
    require(fillOutside.r == 0 && fillOutside.g == 0 && fillOutside.b == 0, "fillPath should not affect outside pixels");
}

void testDrawableStrokeStyleControls() {
    PNGImage thickImg(20, 20, Color(0, 0, 0));
    Drawable d(thickImg);
    d.setLineWidth(5);
    d.beginPath();
    d.moveTo(2.0f, 10.0f);
    d.lineTo(17.0f, 10.0f);
    d.stroke(Color(255, 255, 255));
    const Color thickCenter = thickImg.getPixel(10, 10);
    const Color thickOffset = thickImg.getPixel(10, 12);
    require(thickCenter.r == 255 && thickCenter.g == 255 && thickCenter.b == 255, "stroke lineWidth should color center");
    require(thickOffset.r == 255 && thickOffset.g == 255 && thickOffset.b == 255, "stroke lineWidth should increase thickness");

    PNGImage roundCapImg(20, 20, Color(0, 0, 0));
    Drawable rc(roundCapImg);
    rc.setLineWidth(6);
    rc.setLineCap(Drawable::LineCap::Round);
    rc.beginPath();
    rc.moveTo(6.0f, 10.0f);
    rc.lineTo(14.0f, 10.0f);
    rc.stroke(Color(255, 0, 0));
    const Color beforeStart = roundCapImg.getPixel(4, 10);
    require(beforeStart.r == 255 && beforeStart.g == 0 && beforeStart.b == 0, "round cap should extend stroke with rounded end");

    PNGImage joinImg(20, 20, Color(0, 0, 0));
    Drawable j(joinImg);
    j.setLineWidth(6);
    j.setLineJoin(Drawable::LineJoin::Round);
    j.beginPath();
    j.moveTo(4.0f, 16.0f);
    j.lineTo(10.0f, 8.0f);
    j.lineTo(16.0f, 16.0f);
    j.stroke(Color(0, 255, 0));
    const Color joinCenter = joinImg.getPixel(10, 8);
    require(joinCenter.r == 0 && joinCenter.g == 255 && joinCenter.b == 0, "round join should color join pivot");
}

void testDrawableArcDirectionAndWrap() {
    const float pi = 3.14159265358979323846f;
    const float start = 350.0f * pi / 180.0f;
    const float end = 10.0f * pi / 180.0f;

    PNGImage cwImg(24, 24, Color(0, 0, 0));
    Drawable cw(cwImg);
    cw.arc(12, 12, 8, start, end, Color(255, 0, 0), false);
    const Color cwRight = cwImg.getPixel(20, 12);
    const Color cwLeft = cwImg.getPixel(4, 12);
    require(cwRight.r == 255 && cwRight.g == 0 && cwRight.b == 0, "clockwise arc should wrap across 0 radians");
    require(cwLeft.r == 0 && cwLeft.g == 0 && cwLeft.b == 0, "clockwise short arc should not cross opposite side");

    PNGImage ccwImg(24, 24, Color(0, 0, 0));
    Drawable ccw(ccwImg);
    ccw.arc(12, 12, 8, start, end, Color(0, 255, 0), true);
    const Color ccwLeft = ccwImg.getPixel(4, 12);
    require(ccwLeft.r == 0 && ccwLeft.g == 255 && ccwLeft.b == 0, "counterclockwise arc should take long sweep");
}

void testDrawableFloodFill() {
    PNGImage img(12, 12, Color(0, 0, 0));
    Drawable d(img);
    d.rect(2, 2, 8, 8, Color(255, 255, 255));
    d.floodFill(4, 4, Color(0, 0, 255));
    const Color inside = img.getPixel(4, 4);
    const Color border = img.getPixel(2, 2);
    const Color outside = img.getPixel(1, 1);
    require(inside.r == 0 && inside.g == 0 && inside.b == 255, "floodFill should fill connected interior");
    require(border.r == 255 && border.g == 255 && border.b == 255, "floodFill should stop at border");
    require(outside.r == 0 && outside.g == 0 && outside.b == 0, "floodFill should not leak outside border");
}

void testDrawableRoundRectAndFillRoundRect() {
    PNGImage strokeImg(20, 20, Color(0, 0, 0));
    Drawable ds(strokeImg);
    ds.roundRect(3, 3, 12, 10, 3, Color(255, 0, 255));
    const Color edge = strokeImg.getPixel(9, 3);
    const Color cornerOutside = strokeImg.getPixel(3, 3);
    require(edge.r == 255 && edge.g == 0 && edge.b == 255, "roundRect should draw edge segments");
    require(cornerOutside.r == 0 && cornerOutside.g == 0 && cornerOutside.b == 0, "roundRect should clip sharp corner");

    PNGImage fillImg(20, 20, Color(0, 0, 0));
    Drawable df(fillImg);
    df.fillRoundRect(3, 3, 12, 10, 3, Color(0, 255, 255));
    const Color inside = fillImg.getPixel(9, 8);
    const Color outside = fillImg.getPixel(1, 1);
    require(inside.r == 0 && inside.g == 255 && inside.b == 255, "fillRoundRect should fill interior");
    require(outside.r == 0 && outside.g == 0 && outside.b == 0, "fillRoundRect should not affect outside pixels");
}

void testDrawableBezierCurves() {
    PNGImage quadraticImg(22, 22, Color(0, 0, 0));
    Drawable q(quadraticImg);
    q.beginPath();
    q.moveTo(2.0f, 16.0f);
    q.quadraticCurveTo(11.0f, 2.0f, 19.0f, 16.0f);
    q.stroke(Color(255, 255, 0));
    const Color qMid = quadraticImg.getPixel(10, 9);
    require(qMid.r == 255 && qMid.g == 255 && qMid.b == 0, "quadraticCurveTo should trace curved midpoint");

    PNGImage cubicImg(24, 24, Color(0, 0, 0));
    Drawable c(cubicImg);
    c.beginPath();
    c.moveTo(2.0f, 20.0f);
    c.bezierCurveTo(8.0f, 2.0f, 16.0f, 2.0f, 22.0f, 20.0f);
    c.stroke(Color(0, 255, 255));
    const Color cMid = cubicImg.getPixel(12, 7);
    require(cMid.r == 0 && cMid.g == 255 && cMid.b == 255, "bezierCurveTo should trace cubic curved midpoint");
}

void testRasterResizeFilters() {
    PNGImage src(2, 2, Color(0, 0, 0));
    src.setPixel(0, 0, Color(0, 0, 0));
    src.setPixel(1, 0, Color(100, 0, 0));
    src.setPixel(0, 1, Color(0, 100, 0));
    src.setPixel(1, 1, Color(100, 100, 0));

    PNGImage nearest = resizeImage(src, 4, 4, ResizeFilter::Nearest);
    require(nearest.width() == 4 && nearest.height() == 4, "Nearest resize should produce requested dimensions");
    const Color n00 = nearest.getPixel(0, 0);
    const Color n11 = nearest.getPixel(1, 1);
    const Color n22 = nearest.getPixel(2, 2);
    require(n00.r == 0 && n00.g == 0 && n00.b == 0, "Nearest should map top-left to source 0,0");
    require(n11.r == 0 && n11.g == 0 && n11.b == 0, "Nearest should keep first 2x2 block from source 0,0");
    require(n22.r == 100 && n22.g == 100 && n22.b == 0, "Nearest should map bottom-right block to source 1,1");

    PNGImage bilinearDefault = resizeImage(src, 4, 4);
    const Color b11 = bilinearDefault.getPixel(1, 1);
    require(b11.r == 25 && b11.g == 25 && b11.b == 0, "Bilinear default should interpolate center of first quadrant");
    const Color b22 = bilinearDefault.getPixel(2, 2);
    require(b22.r == 75 && b22.g == 75 && b22.b == 0, "Bilinear should interpolate toward bottom-right");

    PNGImage boxAverage = resizeImage(src, 4, 4, ResizeFilter::BoxAverage);
    const Color a11 = boxAverage.getPixel(1, 1);
    const Color a22 = boxAverage.getPixel(2, 2);
    require(a11.r == 25 && a11.g == 25 && a11.b == 0, "BoxAverage should blend nearby pixels when upscaling");
    require(a22.r == 75 && a22.g == 75 && a22.b == 0, "BoxAverage should keep center region smooth");
}

void testEffectsOnRasterImage() {
    PNGImage img(1, 1, Color(10, 40, 90));

    applyGrayscale(img);
    const Color gray = img.getPixel(0, 0);
    require(gray.r == 37 && gray.g == 37 && gray.b == 37, "Grayscale should convert RGB to luma for RasterImage");

    img.setPixel(0, 0, Color(10, 40, 90));
    applySepia(img);
    const Color sepia = img.getPixel(0, 0);
    require(sepia.r == 52 && sepia.g == 46 && sepia.b == 36, "Sepia should apply full matrix transform for RasterImage");

    img.setPixel(0, 0, Color(11, 22, 33));
    applySepia(img, 0.0f);
    const Color unchanged = img.getPixel(0, 0);
    require(unchanged.r == 11 && unchanged.g == 22 && unchanged.b == 33, "Sepia strength 0 should keep RasterImage pixels unchanged");
}

void testEffectsOnLayerImageBuffer() {
    Layer layer("Effect Layer", 1, 1, PixelRGBA8(100, 150, 200, 77));

    applyGrayscale(layer);
    const PixelRGBA8 gray = layer.image().getPixel(0, 0);
    require(gray.r == 141 && gray.g == 141 && gray.b == 141, "Grayscale should convert Layer image RGB to luma");
    require(gray.a == 77, "Grayscale should preserve alpha in Layer image");

    layer.image().setPixel(0, 0, PixelRGBA8(100, 150, 200, 77));
    applySepia(layer, 1.0f);
    const PixelRGBA8 sepia = layer.image().getPixel(0, 0);
    require(sepia.r == 192 && sepia.g == 171 && sepia.b == 134, "Sepia should apply full transform to Layer image");
    require(sepia.a == 77, "Sepia should preserve alpha in Layer image");
}

void testLayerTransformRotation() {
    Document doc(5, 5);
    Layer layer("Dot", 5, 5, PixelRGBA8(0, 0, 0, 0));
    layer.image().setPixel(3, 2, PixelRGBA8(255, 0, 0, 255));
    layer.transform().setRotationDegrees(90.0, 2.0, 2.0);
    doc.addLayer(layer);

    const ImageBuffer out = doc.composite();
    const PixelRGBA8 p = out.getPixel(1, 3);
    require(p.r == 255 && p.g == 0 && p.b == 0, "Rotation transform should rotate pixels around pivot");
}

void testGroupTransformTranslate() {
    Document doc(4, 4);
    LayerGroup group("Group");
    group.transform().setTranslation(1.0, 1.0);

    Layer layer("Dot", 4, 4, PixelRGBA8(0, 0, 0, 0));
    layer.image().setPixel(0, 0, PixelRGBA8(0, 255, 0, 255));
    group.addLayer(layer);
    doc.addGroup(group);

    const ImageBuffer out = doc.composite();
    const PixelRGBA8 p = out.getPixel(1, 1);
    require(p.g == 255, "Group translation should offset child layers");
}

void testGroupedLayerOffsetAndVisibility() {
    Document doc(3, 1);
    doc.addLayer(Layer("Background", 3, 1, PixelRGBA8(5, 5, 5, 255)));

    LayerGroup group("Group A");
    group.setOffset(1, 0);
    group.setVisible(true);
    group.addLayer(Layer("Dot", 1, 1, PixelRGBA8(240, 0, 0, 255)));
    doc.addGroup(group);

    ImageBuffer out = doc.composite();
    require(out.getPixel(0, 0).r == 5, "Group offset should not affect untouched pixels");
    require(out.getPixel(1, 0).r == 240, "Grouped layer should render with group offset");

    doc.node(1).asGroup().setVisible(false);
    out = doc.composite();
    require(out.getPixel(1, 0).r == 5, "Hidden groups should not render");
}

void testGroupedLayerOpacityAffectsComposite() {
    Document doc(1, 1);
    doc.addLayer(Layer("Background", 1, 1, PixelRGBA8(0, 0, 0, 255)));

    LayerGroup group("Fade Group");
    group.setOpacity(0.5f);
    group.addLayer(Layer("White Pixel", 1, 1, PixelRGBA8(255, 255, 255, 255)));
    doc.addGroup(group);

    const PixelRGBA8 p = doc.composite().getPixel(0, 0);
    require(p.r == 188 && p.g == 188 && p.b == 188, "Group opacity should apply to the flattened group result");
}

void testIFLOWSerializationRoundtripPreservesStack() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string iflowPath = testOutDir + "/roundtrip.iflow";

    Document original(4, 2);
    original.addLayer(Layer("Background", 4, 2, PixelRGBA8(12, 24, 36, 255)));

    LayerGroup faceGroup("Face Group");
    faceGroup.setOffset(1, 0);
    faceGroup.setOpacity(0.8f);
    faceGroup.transform().setTranslation(0.0, 1.0);

    Layer fill("Fill", 2, 2, PixelRGBA8(220, 180, 80, 255));
    fill.transform().setTranslation(1.0, 0.0);
    fill.ensureMask(PixelRGBA8(255, 255, 255, 255)).setPixel(1, 1, PixelRGBA8(0, 0, 0, 255));
    faceGroup.addLayer(fill);

    Layer shade("Shade", 2, 2, PixelRGBA8(20, 40, 100, 180));
    shade.setBlendMode(BlendMode::Multiply);
    faceGroup.addLayer(shade);

    original.addGroup(faceGroup);

    require(saveDocumentIFLOW(original, iflowPath), "Saving IFLOW document should succeed");
    Document loaded = loadDocumentIFLOW(iflowPath);

    require(loaded.width() == original.width() && loaded.height() == original.height(), "IFLOW should preserve dimensions");
    require(loaded.nodeCount() == 2, "IFLOW should preserve root node count");
    require(loaded.node(1).isGroup(), "IFLOW should preserve group nodes");
    const LayerGroup& loadedGroup = loaded.node(1).asGroup();
    require(loadedGroup.nodeCount() == 2, "IFLOW should preserve group children");
    require(loadedGroup.node(0).asLayer().hasMask(), "IFLOW should preserve per-layer masks");

    const ImageBuffer a = original.composite();
    const ImageBuffer b = loaded.composite();
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const PixelRGBA8 pa = a.getPixel(x, y);
            const PixelRGBA8 pb = b.getPixel(x, y);
            require(pa.r == pb.r && pa.g == pb.g && pa.b == pb.b && pa.a == pb.a, "IFLOW roundtrip should preserve composite output");
        }
    }
}

void testImageBufferRejectsExcessiveDimensions() {
    bool threw = false;
    try {
        (void)ImageBuffer(20000, 20000, PixelRGBA8(0, 0, 0, 0));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    require(threw, "ImageBuffer should reject dimensions that exceed pixel limits");
}

void testCLIRejectsInvalidNumericInput() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string badWidthOut = testOutDir + "/bad-width.iflow";
    const std::string badRgbaOut = testOutDir + "/bad-rgba.iflow";
    const std::string goodOut = testOutDir + "/good-cli.iflow";

    require(runCLIArgs({"image_flow", "new", "--width", "10px", "--height", "8", "--out", badWidthOut}) == 1,
            "CLI should reject non-integer width values");

    require(runCLIArgs({"image_flow", "ops",
                        "--width", "2",
                        "--height", "2",
                        "--out", badRgbaOut,
                        "--op", "add-layer name=L width=2 height=2 fill=0,0,0,0",
                        "--op", "fill-layer path=/0 rgba=300,0,0,255"}) == 1,
            "CLI should reject RGBA channels outside byte range");

    require(runCLIArgs({"image_flow", "new", "--width", "3", "--height", "2", "--out", goodOut}) == 0,
            "CLI should accept valid integer width/height");
}

void testCLIOpSupportsQuotedValues() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string outPath = testOutDir + "/quoted-values.iflow";

    require(runCLIArgs({"image_flow", "ops",
                        "--width", "2",
                        "--height", "1",
                        "--out", outPath,
                        "--op", "add-layer parent=/ name=\"Layer One\" width=2 height=1 fill=10,20,30,255"}) == 0,
            "CLI should allow quoted values in --op specs");

    const Document document = loadDocumentIFLOW(outPath);
    require(document.nodeCount() == 1, "Quoted-value op should create one layer");
    require(document.node(0).isLayer(), "Quoted-value op should create a layer node");
    require(document.node(0).asLayer().name() == "Layer One", "Quoted layer name should roundtrip correctly");
}

void testCLIRejectsConflictingFlagCombinations() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string fromImageOut = testOutDir + "/conflict-from-image.iflow";
    const std::string fitOut = testOutDir + "/conflict-fit.iflow";
    const std::string baseOut = testOutDir + "/conflict-base.iflow";
    const std::string opsOut = testOutDir + "/conflict-ops.iflow";
    const std::string sampleImage = "samples/tahoe200-finish.webp";

    require(runCLIArgs({"image_flow", "new",
                        "--from-image", sampleImage,
                        "--width", "10",
                        "--height", "10",
                        "--out", fromImageOut}) == 1,
            "CLI should reject --from-image combined with --width/--height");

    require(runCLIArgs({"image_flow", "new",
                        "--width", "10",
                        "--height", "10",
                        "--fit", "4x4",
                        "--out", fitOut}) == 1,
            "CLI should reject --fit without --from-image");

    require(runCLIArgs({"image_flow", "new", "--width", "2", "--height", "2", "--out", baseOut}) == 0,
            "CLI should create project used for conflicting ops test");

    require(runCLIArgs({"image_flow", "ops",
                        "--in", baseOut,
                        "--width", "2",
                        "--height", "2",
                        "--out", opsOut,
                        "--op", "add-layer name=L width=2 height=2 fill=0,0,0,0"}) == 1,
            "CLI should reject ops mixing --in with --width/--height");
}

void testCLIHelpOpsCommand() {
    require(runCLIArgs({"image_flow", "help", "ops"}) == 0,
            "CLI should support image_flow help ops");
    require(runCLIArgs({"image_flow", "ops", "--help"}) == 0,
            "CLI should support image_flow ops --help");
}

void testPNGAlpha() {
    const auto path = uniqueTestPath("build/output/test-images", "alpha", ".png");
    PNGImage input(3, 1, Color(255, 0, 0));
    input.setAlpha(0, 0, 0);
    input.setAlpha(1, 0, 128);
    require(input.save(path), "Save RGBA");
    require(runCLIArgs({"image_flow", "new", "--from-image", path, "--out", path + ".iflow"}) == 0,
            "Load RGBA");
    require(runCLIArgs({"image_flow", "render", "--in", path + ".iflow", "--out", path}) == 0,
            "Export RGBA");
    auto png = PNGImage::load(path);
    require(png.alphaAt(0, 0) == 0 && png.alphaAt(1, 0) == 128 && png.alphaAt(2, 0) == 255,
            "Preserve PNG transparency");
    require(fromRasterImage(png, 128).getPixel(1, 0).a == 64, "Multiply import alpha");
}

void testResizeMaskedLayer() {
    Layer layer("Ink", 2, 1, PixelRGBA8(255, 0, 0, 255));
    layer.image().setPixel(1, 0, PixelRGBA8(0, 255, 0, 0));
    layer.enableMask(PixelRGBA8(0, 0, 0, 255));
    layer.mask().setPixel(1, 0, PixelRGBA8(255, 255, 255, 255));
    resizeLayer(layer, 2, 1, ResizeFilter::Bilinear);
    require(layer.image().getPixel(1, 0).g == 255, "Preserve transparent RGB for identity resize");
    for (auto filter : {ResizeFilter::Bilinear, ResizeFilter::BoxAverage}) {
        Layer copy = layer;
        resizeLayer(copy, 1, 1, filter);
        auto p = copy.image().getPixel(0, 0);
        require(p.a == 128 && p.r == 255 && p.g == 0, "No transparent color fringe");
        require(copy.mask().width() == 1 && copy.mask().getPixel(0, 0).r == 128, "Aligned mask");
    }
    resizeLayer(layer, 4, 2, ResizeFilter::Nearest);
    require(layer.mask().getPixel(0, 0).r == 0 && layer.image().getPixel(3, 0).a == 0, "Nearest RGBA");
}

void testJsonCli() {
    const auto file = uniqueTestPath("build/output/test-images", "scene", ".json");
    const auto project = file + ".iflow";
    const std::string script = R"json([
        {"action":"add-group","id":"scene"},
        {"action":"add-layer","id":"ink","parent":"@scene","name":"Café \"A\" \\ path=/9"},
        {"action":"set-group","path":"@scene","visible":true,"opacity":0.5,"offset":[1,-2]},
        {"action":"draw-polyline","path":"@ink","points":[[0,0],[3,3]],"rgba":[10,20,30,255]},
        {"action":"mask-enable","path":"@ink"},
        {"action":"set-transform","path":"@ink","matrix":[1,0,0,1,2,3]},
        {"action":"frame","delay_cs":4}
    ])json";
    std::istringstream input(script);
    auto* in = std::cin.rdbuf(input.rdbuf());
    int status = runCLIArgs({"image_flow", "ops", "--width", "4", "--height", "4", "--ops-json", "-",
                             "--out", project, "--animate", file + ".gif"});
    std::cin.rdbuf(in);
    require(status == 0 && GIFImage::loadAnimated(file + ".gif").front().delayCs == 4, "JSON stdin and frames");
    const auto doc = loadDocumentIFLOW(project);
    require(doc.node(0).asGroup().layer(0).image().getPixel(0, 0).g == 20, "JSON points and RGBA");
    std::ostringstream output;
    auto* out = std::cout.rdbuf(output.rdbuf());
    status = runCLIArgs({"image_flow", "info", "--in", project, "--json"});
    std::cout.rdbuf(out);
    const auto info = nlohmann::json::parse(output.str());
    const auto& group = info.at("root").at("children").at(0);
    const auto& ink = group.at("children").at(0);
    require(status == 0 && info.at("width") == 4 && group.at("opacity") == 0.5 &&
            group.at("visible") == true && group.at("offset").at(1) == -2 &&
            ink.at("id") == "ink" && ink.at("path") == "/0/0" && ink.at("selector") == "@ink" &&
            ink.at("has_mask") == true && ink.at("matrix").at(4) == 2 &&
            ink.at("name") == "Café \"A\" \\ path=/9", "Parseable and reusable JSON inspection");
    std::ofstream(file) << script;
    require(runCLIArgs({"image_flow", "ops", "--check", "--ops-json", file}) == 0, "JSON file");
    require(runCLIArgs({"image_flow", "ops", "--check", "--ops-json", file, "--stdin"}) != 0, "Mixed syntax");
    for (const char* invalid : {"{", "{}", "[]", "[null]", R"([{"action":"add-layer","id":"a","id":"b"}])",
                                R"([{"action":"add-layer","name":["a"]}])", R"([{"action":"add-layer","id":null}])",
                                R"([{"action":"add-layer","fill":[0,0,0,999]}])", R"([{"action":"add-layer","oops":3}])"}) {
        std::ofstream(file) << invalid;
        require(runCLIArgs({"image_flow", "ops", "--check", "--ops-json", file}) != 0, "Reject invalid JSON op");
    }
    std::ofstream(file) << R"([{"action":"emit","file":")" << file << R"(.png"},{"action":"set-layer","path":"/0","opacity":2}])";
    std::ostringstream errors;
    auto* previous = std::cerr.rdbuf(errors.rdbuf());
    status = runCLIArgs({"image_flow", "ops", "--in", project, "--ops-json", file});
    std::cerr.rdbuf(previous);
    require(status != 0 && errors.str().find(file + "[1]") != std::string::npos &&
            !std::filesystem::exists(file + ".png"), "JSON preflight and error index");
}

void testOpsPreflight() {
    const auto path = uniqueTestPath("build/output/test-images", "check", ".ops");
    std::ofstream(path) << "# header\n\nadd-layer\nemit file=" << path << ".png\nset-layer path=/0 opactiy=0.2\n";
    std::ostringstream errors;
    auto* previous = std::cerr.rdbuf(errors.rdbuf());
    int result = runCLIArgs({"image_flow", "ops", "--width", "2", "--height", "2",
                             "--ops-file", path, "--out", path + ".iflow"});
    std::cerr.rdbuf(previous);
    require(result != 0 && errors.str().find(path + ":5") != std::string::npos &&
            errors.str().find("opacity") != std::string::npos, "Source and suggested key");
    for (const auto* value : {"0.25xyz", "nan", "1.1", "1 opacity=0"}) {
        require(runCLIArgs({"image_flow", "ops", "--check", "--op",
                            std::string("set-layer path=/0 opacity=") + value}) != 0, "Reject bad opacity");
    }
    require(runCLIArgs({"image_flow", "ops", "--check", "--width", "2", "--height", "2",
                        "--op", "add-layer name='Ink Pen'", "--op", "emit file=" + path + ".png"}) == 0,
            "Check valid ops");
    require(!std::filesystem::exists(path + ".png"), "Preflight and check must not emit");
}

void testDirectEdits() {
    auto out = uniqueTestPath("build/output/test-images", "direct", ".png");
    std::string op = "apply-effect path=/0 effect=grayscale";
    require(runCLIArgs({"image_flow", "ops", "--from-image", "samples/smiley.png",
                        "--op", op, "--render", out}) == 0, "Direct render");
    require(runCLIArgs({"image_flow", "new", "--from-image", "samples/smiley.png",
                        "--out", out + ".iflow"}) == 0, "Seed project");
    require(runCLIArgs({"image_flow", "ops", "--in", out + ".iflow", "--op", op,
                        "--op", "emit file=" + out + ".png"}) == 0, "Emit-only workflow");
    require(compareImages(PNGImage::load(out), PNGImage::load(out + ".png")).maxAbs == 0, "Equal output");
    require(runCLIArgs({"image_flow", "ops", "--from-image", "samples/smiley.png", "--op", op}) != 0,
            "Output required");
}

void testSVGShapes() {
    auto path = uniqueTestPath("build/output/test-images", "shapes", ".svg");
    std::ofstream(path) << R"xml(<svg viewBox="0 0 16 16"><circle cx="4" cy="4" r="3"/>
        <g transform="translate(8 0)" stroke="#f00" stroke-width="2" fill="none" opacity="0.5">
        <path d="M0 8 q2 -4 4 0 C5 8 6 8 7 8"/></g></svg>)xml";
    require(runCLIArgs({"image_flow", "new", "--from-image", path, "--out", path + ".iflow"}) == 0,
            "SVG input");
    const auto image = loadDocumentIFLOW(path + ".iflow").composite();
    require(image.getPixel(4, 4).a == 255 && image.getPixel(0, 0).a == 0, "Filled circle");
    require(runCLIArgs({"image_flow", "ops", "--width", "32", "--height", "32",
                        "--op", "add-layer", "--op", "import-image path=/0 file=" + path,
                        "--out", path + ".iflow"}) == 0, "SVG layer input");
    require(loadDocumentIFLOW(path + ".iflow").composite().getPixel(26, 16).a == 128, "Scaled curve");
    auto p = image.getPixel(13, 8);
    require(p.r == 255 && p.a == 128, "Nested transformed curve");
    std::ofstream(path) << R"(<svg width="10" height="10"><text/></svg>)";
    bool failed = false;
    try { SVGImage::load(path); } catch (const std::exception& e) {
        failed = std::string(e.what()).find("text") != std::string::npos;
    }
    require(failed, "Unsupported element diagnostic");
}

void testStableNodeIds() {
    Document doc(2, 2);
    auto run = [&](const std::string& op) { applyDocumentOperation(doc, parseOperation(op), {}); };
    auto rejects = [&](const std::string& op) {
        try { run(op); } catch (const std::exception&) { return; }
        throw std::runtime_error("Expected ID error for " + op);
    };
    run("add-layer");
    run("add-group id=scene");
    run("add-layer parent=@scene id=ink");
    run("duplicate-node path=@scene id=copy index=0");
    const auto copiedId = doc.node(0).asGroup().node(0).id();
    require(!copiedId.empty() && copiedId != "ink", "Duplicated children get distinct IDs");
    rejects("move-node path=/0 parent=@copy");
    rejects("add-layer id=scene");
    rejects("add-group id=123");
    rejects("duplicate-node path=@ink id=ink");
    rejects("set-layer path=@missing visible=false");
    rejects("draw-fill path=@bad/path rgba=1,2,3,4");
    run("delete-node path=@1");
    run("move-node path=@ink parent=@copy");
    run("set-layer path=@ink name=Renamed");
    run("mask-enable path=@ink");
    run("set-group path=@copy offset=1,2");
    run("draw-fill path=@ink rgba=9,8,7,255");
    run("delete-node path=@" + copiedId);
    const auto path = uniqueTestPath("build/output/test-images", "stable", ".iflow");
    require(saveDocumentIFLOW(doc, path), "Save stable IDs");
    doc = loadDocumentIFLOW(path);
    run("apply-effect path=@ink effect=invert");
    const auto& group = doc.node(0).asGroup();
    require(group.offsetX() == 1 && group.offsetY() == 2 && group.node(0).id() == "ink" &&
            group.layer(0).name() == "Renamed" && group.layer(0).hasMask() &&
            group.layer(0).image().getPixel(0, 0).r == 246, "Stable references survive structural changes and reload");
    run("add-grid-layers rows=1 cols=2");
    rejects("delete-node path=@" + copiedId);
    require(!doc.node(2).id().empty() && doc.node(2).id() != doc.node(3).id(), "Unique grid IDs");

    doc = loadDocumentIFLOW("tests/fixtures/layers-v2.iflow");
    run("set-layer path=@2 name=Upgraded");
    run("add-layer parent=@1");
    require(saveDocumentIFLOW(doc, path), "Upgrade version 2 with IDs");
    doc = loadDocumentIFLOW(path);
    require(doc.node(0).asGroup().layer(0).name() == "Upgraded" &&
            doc.pathForId("3") == std::vector<std::size_t>({0, 1}), "Legacy IDs survive upgrade");
}

void testNodeEditing() {
    Document doc(1, 1);
    auto run = [&](const std::string& op) { applyDocumentOperation(doc, parseOperation(op), {}); };
    run("add-group name=A");
    run("add-layer parent=/0 name=Ink fill=0,0,0,255");
    run("mask-enable path=/0/0");
    run("duplicate-node path=/0");
    run("mask-clear path=/1/0");
    run("fill-layer path=/1/0 rgba=255,0,0,255");
    const auto& original = doc.node(0).asGroup().layer(0);
    require(original.hasMask() && original.image().getPixel(0, 0).r == 0, "Independent subtree copy");
    run("add-group parent=/0");
    bool failed = false;
    try { run("move-node path=/0 parent=/0/1"); } catch (const std::exception&) { failed = true; }
    require(failed && doc.nodeCount() == 2, "Reject cycles before mutation");
    run("move-node path=/1/0 index=0");
    run("delete-node path=/2");
    run("move-node path=/0 index=1");
    auto path = uniqueTestPath("build/output/test-images", "nodes", ".iflow");
    require(saveDocumentIFLOW(doc, path) && loadDocumentIFLOW(path).composite().getPixel(0, 0).r == 255,
            "Reordered stack survives serialization");
}

void testStyledLines() {
    Document doc(20, 20);
    auto run = [&](const std::string& op) { applyDocumentOperation(doc, parseOperation(op), {}); };
    run("add-layer");
    std::string line = "draw-line path=/0 x0=5 y0=8 x1=15 y1=8 stroke_width=5 rgba=255,255,255,128";
    run(line + " cap=butt");
    const auto& image = doc.layer(0).image();
    int rows = 0;
    for (int i = 0; i < 20; ++i) rows += image.getPixel(10, i).a != 0;
    require(rows == 5 && !image.getPixel(4, 8).a, "Five rows with a butt cap");
    run(line + " cap=round target=mask mask_fill=0,0,0,0");
    require(doc.layer(0).mask().getPixel(4, 8).a == 128, "Round cap mask");
    run("fill-layer path=/0 rgba=0,0,0,0");
    run("draw-polyline path=/0 points=1,1;10,13;18,4 rgba=255,0,0,128 antialias=true stroke_width=3 join=round");
    bool partial = false;
    for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x) {
        auto a = image.getPixel(x, y).a;
        require(a <= 128, "No join overdrawing");
        if (a && a < 128) partial = true;
    }
    require(partial, "Antialiased edge");
}

void testFitModes() {
    auto out = uniqueTestPath("build/output/test-images", "contain", ".iflow");
    require(runCLIArgs({"image_flow", "new", "--from-image", "samples/smiley.png", "--fit", "320x180",
                        "--fit-mode", "contain", "--out", out}) == 0, "Contain import");
    const auto p = loadDocumentIFLOW(out).composite();
    require(!p.getPixel(69, 20).a && p.getPixel(70, 20).a && p.getPixel(249, 20).a &&
            !p.getPixel(250, 20).a, "Centered square with padding");
    int expected = 1;
    for (auto anchor : {"top", "center", "bottom"}) {
        Layer layer("bands", 1, 3);
        layer.enableMask();
        for (int i = 0; i < 3; ++i) {
            layer.image().setPixel(0, i, PixelRGBA8(i+1, 0, 0, 255));
            layer.mask().setPixel(0, i, PixelRGBA8(i+1, 0, 0, 255));
        }
        resizeLayer(layer, 1, 1, ResizeFilter::Nearest, parseFitOptions("cover", anchor, ""));
        require(layer.image().getPixel(0, 0).r == expected && layer.mask().getPixel(0, 0).r == expected,
                "Cropped bands and mask");
        ++expected;
    }
}

void testGIFAnimatedRoundtripAndHeaders() {
    const std::string testOutDir = "build/output/test-images";
    std::filesystem::create_directories(testOutDir);
    const std::string animPath = uniqueTestPath(testOutDir, "test_anim", ".gif");

    std::vector<GIFFrame> frames;
    {
        GIFImage f0(16, 12, Color(250, 246, 236));
        f0.setPixel(2, 2, Color(30, 30, 35));
        frames.emplace_back(f0, 6, 1);

        GIFImage f1 = f0;
        for (int x = 3; x <= 10; ++x) {
            f1.setPixel(x, 5, Color(80, 75, 70));
        }
        frames.emplace_back(f1, 12, 1);

        GIFImage f2 = f1;
        for (int y = 2; y <= 9; ++y) {
            f2.setPixel(12, y, Color(140, 130, 120));
        }
        frames.emplace_back(f2, 40, 1);
    }

    require(GIFImage::saveAnimated(animPath, frames, 0),
            "saveAnimated(GIFFrame) should succeed");

    {
        std::ifstream in(animPath, std::ios::binary);
        require(static_cast<bool>(in), "Animated GIF should exist on disk");
        const std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        require(raw.size() > 20 && raw.compare(0, 6, "GIF89a") == 0,
                "Animated GIF must start with GIF89a header");
        require(raw.find("NETSCAPE2.0") != std::string::npos,
                "Animated GIF with loopCount>=0 must contain NETSCAPE2.0 extension");
    }

    const std::vector<GIFFrame> decoded = GIFImage::loadAnimated(animPath);
    require(decoded.size() == 3, "loadAnimated should decode all 3 frames");
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const DiffStats s = compareImages(frames[i].image, decoded[i].image);
        require(s.maxAbs == 0, "Animated GIF frame roundtrip must be pixel-identical");
        require(decoded[i].delayCs == frames[i].delayCs, "Animated GIF frame delayCs must roundtrip");
        require(decoded[i].disposal == 1, "Animated GIF frame disposal must roundtrip");
    }

    const GIFImage firstFrame = GIFImage::load(animPath);
    require(compareImages(frames[0].image, firstFrame).maxAbs == 0,
            "GIFImage::load should return first frame of animated GIF");

    const std::string imgAnimPath = uniqueTestPath(testOutDir, "test_anim_imgs", ".gif");
    std::vector<GIFImage> imgFrames = {frames[0].image, frames[1].image};
    require(GIFImage::saveAnimated(imgAnimPath, imgFrames, 8, 2),
            "saveAnimated(GIFImage) overload should succeed");
    const std::vector<GIFFrame> decodedImgs = GIFImage::loadAnimated(imgAnimPath);
    require(decodedImgs.size() == 2, "saveAnimated(GIFImage) should encode 2 frames");
    require(decodedImgs[0].delayCs == 8 && decodedImgs[1].delayCs == 8,
            "saveAnimated(GIFImage) should apply uniform delayCs");
    require(compareImages(imgFrames[1], decodedImgs[1].image).maxAbs == 0,
            "saveAnimated(GIFImage) frame 1 must roundtrip");

    std::vector<GIFFrame> emptyFrames;
    require(!GIFImage::saveAnimated(animPath, emptyFrames, 0),
            "saveAnimated should reject empty frame list");

    std::vector<GIFFrame> mismatched;
    mismatched.emplace_back(GIFImage(8, 8, Color(0, 0, 0)), 5, 1);
    mismatched.emplace_back(GIFImage(10, 8, Color(0, 0, 0)), 5, 1);
    require(!GIFImage::saveAnimated(animPath, mismatched, 0),
            "saveAnimated should reject mismatched frame dimensions");
}

void testTextLabels() {
    Document doc(100, 32);
    doc.addLayer(Layer("Text", 100, 32));
    const std::string base = "draw-text path=/0 font=tests/fixtures/flow-test.ttf size=20 y=24 rgba=255,255,255,128 ";
    auto run = [&](std::string spec) { applyDocumentOperation(doc, parseOperation(base + spec), {}); };
    int previous = 100;
    auto& image = doc.layer(0).image();
    for (std::string align : {"left", "center", "right"}) {
        image.fill({});
        run("text='I Í' x=50 align=" + align);
        int first = 100;
        for (int x = 0; x < 100; ++x)
            if (image.getPixel(x, 20).a == 128) first = std::min(first, x);
        require(first < previous && first >= 20, "Text aligned by advance");
        previous = first;
    }
    run("text=I x=-4 target=mask mask_fill=0,0,0,0");
    require(doc.layer(0).mask().getPixel(0, 20).a > 0, "Clipped text on mask");
    bool missing = false;
    try { run("text=Z x=0"); } catch (const std::exception& e) {
        missing = std::string(e.what()).find("Missing glyph") != std::string::npos;
    }
    require(missing, "Report missing glyphs");
}

void testDuskRender() {
    const std::string path = "build/output/test-images/dusk.png";
    require(runCLIArgs({"image_flow", "ops", "--width", "480", "--height", "300",
                        "--ops-json", "samples/dusk.json", "--render", path}) == 0, "Render dusk");
    const auto actual = PNGImage::load(path);
    const auto expected = PNGImage::load("tests/fixtures/dusk.png");
    const auto diff = compareImages(actual, expected);
    std::size_t changed = 0;
    for (int y = 0; y < actual.height(); ++y) {
        for (int x = 0; x < actual.width(); ++x) {
            require(actual.alphaAt(x,y) == 255, "Dusk background must be opaque");
            auto a = actual.getPixel(x, y), b = expected.getPixel(x, y);
            if (std::max({std::abs(a.r-b.r),std::abs(a.g-b.g),std::abs(a.b-b.b)}) > 12) ++changed;
        }
    }
    std::cout << "Dusk mean channel error " << diff.meanAbs << ", pixels over tolerance " << changed << "\n";
    require(diff.meanAbs < 0.6 && changed < diff.pixels / 200, "Visual regression in dusk.png");
}

void testKeyframes() {
    const auto path = uniqueTestPath("build/output/test-images", "motion", ".gif");
    require(runCLIArgs({"image_flow","ops","--width","32","--height","16",
                        "--op","add-layer id=dot width=2 height=2 fill=255,0,0,255",
                        "--op","frame","--op","keyframe path=@dot translate=16,0 frames=4 ease=in delay_cs=6",
                        "--op","keyframe path=@dot frames=2 rotate=90 scale=2 opacity=0.5",
                        "--animate",path,"--out",path+".iflow"}) == 0, "Render keyframes");
    const auto frames = GIFImage::loadAnimated(path);
    require(frames.size()==7 && frames[1].delayCs==6, "Keyframe timing");
    const int expected[] = {0,1,4,9,16};
    for (int i=0; i<5; ++i)
        require(frames[i].image.getPixel(expected[i],0).r==255, "Quadratic ease-in position");
    const auto doc = loadDocumentIFLOW(path+".iflow");
    const auto& item = doc.layer(0);
    require(std::abs(item.transform().b()-2)<1e-5 && std::abs(item.transform().c()+2)<1e-5 &&
            std::abs(item.transform().tx()-16)<1e-5 && item.opacity()==0.5f,"Persist interpolated endpoint");
}

void testAutomaticFrames() {
    const auto out = uniqueTestPath("build/output/test-images", "automatic", ".gif");
    std::vector<std::string> args = {"image_flow", "ops", "--width", "2", "--height", "1",
                                    "--animate", out, "--delay-cs", "7", "--frame-every", "2",
                                    "--op", "add-layer", "--op", "emit file=" + out + ".png",
                                    "--op", "fill-layer path=/0 rgba=255,0,0,255",
                                    "--op", "fill-layer path=/0 rgba=0,0,255,255"};
    auto check = args;
    check.push_back("--check");
    require(runCLIArgs(check) == 0 && !std::filesystem::exists(out) && !std::filesystem::exists(out + ".png"),
            "Animation preflight does not write files");
    auto mixed = args;
    mixed.insert(mixed.end(), {"--op", "frame"});
    require(runCLIArgs(mixed) != 0 && !std::filesystem::exists(out), "Reject ambiguous capture modes");
    require(runCLIArgs(args) == 0, "Capture intermediate states automatically");
    auto frames = GIFImage::loadAnimated(out);
    require(frames.size() == 2 && frames[0].image.getPixel(0, 0).r == 255 &&
            frames[1].image.getPixel(0, 0).b == 255 && frames[0].delayCs == 7 && frames[1].delayCs == 7,
            "Ignore emits and include the final partial interval");
}

void testFrameOps() {
    const auto out = uniqueTestPath("build/output/test-images", "sequence", ".gif");
    const auto quantized = out + ".quantized.gif";
    require(runCLIArgs({"image_flow", "ops", "--width", "80", "--height", "80", "--op", "add-layer fill=128,128,128,255",
                        "--op", "noise-layer path=/0 seed=1 amount=1", "--op", "frame",
                        "--op", "noise-layer path=/0 seed=2 amount=1", "--op", "frame",
                        "--animate", quantized}) == 0, "Write a quantized GIF");
    require(GIFImage::loadAnimated(quantized).size() == 2, "Quantized frame round trip");
    const std::vector<std::string> args = {"image_flow", "ops", "--width", "5", "--height", "4",
                                           "--animate", out, "--loop-count", "3", "--op", "add-layer"};
    for (auto invalid : {"frame delay_cs=0", "frame delay_cs=65536", "set-layer path=/0 visible=true"}) {
        auto bad = args;
        bad.insert(bad.end(), {"--op", invalid});
        require(runCLIArgs(bad) != 0 && !std::filesystem::exists(out), "Invalid sequence produces no GIF");
    }
    auto valid = args;
    valid.insert(valid.end(), {"--op", "fill-layer path=/0 rgba=255,0,0,255", "--op", "frame delay_cs=3",
                               "--op", "fill-layer path=/0 rgba=0,255,0,255", "--op", "emit file=" + out + ".png",
                               "--op", "frame delay_cs=9", "--op", "fill-layer path=/0 rgba=0,0,255,255",
                               "--op", "frame delay_cs=23"});
    require(runCLIArgs(valid) == 0 && PNGImage::load(out + ".png").getPixel(1, 1).g == 255, "GIF and emit");
    auto frames = GIFImage::loadAnimated(out);
    require(frames.size() == 3 && frames[0].delayCs == 3 && frames[1].delayCs == 9 && frames[2].delayCs == 23,
            "Three timed frames");
    require(frames[0].image.getPixel(4, 3).r == 255 && frames[1].image.getPixel(4, 3).g == 255 &&
            frames[2].image.getPixel(4, 3).b == 255, "Capture independent snapshots");
    std::ifstream stream(out, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(stream)), {});
    require(bytes.find(std::string("NETSCAPE2.0\x03\x01\x03\x00", 15)) != std::string::npos, "Loop count");
}
} // namespace

int main() {
    try {
        testReferenceSmileyShape();
        testCodecRoundtripAgainstReference();
        testSVGViewBoxFallback();
        testSVGTranslateTransform();
        testSVGRasterizeToRequestedSize();
        testRasterizeSVGFileToRasterImage();
        testRasterizeSVGFileToLayer();
        testLayerTransformRotation();
        testGroupTransformTranslate();
        testLayerBlendOutput();
        testLayeredSmileyMatchesDirect();
        testLayerMaskVisibilityControl();
        testLayerMaskCanBeCleared();
        testDrawableRectAndFillRect();
        testDrawableEllipseAndFillEllipse();
        testDrawablePolylineAndPolygon();
        testDrawablePathStrokeAndFill();
        testDrawableStrokeStyleControls();
        testDrawableArcDirectionAndWrap();
        testDrawableFloodFill();
        testDrawableRoundRectAndFillRoundRect();
        testDrawableBezierCurves();
        testRasterResizeFilters();
        testEffectsOnRasterImage();
        testEffectsOnLayerImageBuffer();
        testGroupedLayerOffsetAndVisibility();
        testGroupedLayerOpacityAffectsComposite();
        testIFLOWSerializationRoundtripPreservesStack();
        testImageBufferRejectsExcessiveDimensions();
        testCLIRejectsInvalidNumericInput();
        testCLIOpSupportsQuotedValues();
        testCLIRejectsConflictingFlagCombinations();
        testPNGAlpha();
        testResizeMaskedLayer();
        testOpsPreflight();
        testJsonCli();
        testDirectEdits();
        testSVGShapes();
        testNodeEditing();
        testStableNodeIds();
        testStyledLines();
        testFitModes();
        testTextLabels();
        testGIFAnimatedRoundtripAndHeaders();
        testFrameOps();
        testAutomaticFrames();
        testDuskRender();
        testKeyframes();
        testCLIHelpOpsCommand();

        std::cout << "All tests passed\n";
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "Test failure: " << ex.what() << "\n";
        return 1;
    }
}
