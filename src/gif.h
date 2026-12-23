#ifndef GIF_H
#define GIF_H

#include "image.h"

#include <string>
#include <cstdio>
#include <memory>
#include <vector>

struct GIFFrame;

class GIFImage : public RasterImage {
public:
    GIFImage();
    GIFImage(int width, int height, const Color& fill = Color());

    int width() const override;
    int height() const override;

    bool inBounds(int x, int y) const override;
    const Color& getPixel(int x, int y) const override;
    void setPixel(int x, int y, const Color& color) override;

    bool save(const std::string& filename) const;
    static GIFImage load(const std::string& filename);

    static bool saveAnimated(const std::string& filename,
                             const std::vector<GIFFrame>& frames,
                             int loopCount = 0);
    static bool saveAnimated(const std::string& filename,
                             const std::vector<GIFImage>& frames,
                             int delayCs = 8,
                             int loopCount = 0);
    static std::vector<GIFFrame> loadAnimated(const std::string& filename);

private:
    friend class GIFRecorder;
    int m_width;
    int m_height;
    std::vector<Color> m_pixels;
};

struct GIFFrame {
    GIFImage image;
    int delayCs = 10;
    int disposal = 1;

    GIFFrame() = default;
    GIFFrame(const GIFImage& img, int delay = 10, int disp = 1)
        : image(img), delayCs(delay), disposal(disp) {}
};

// Store snapshots on disk so the encoder can choose a shared palette in two passes.
class GIFRecorder {
public:
    void append(const GIFImage& image, int delayCs);
    bool save(const std::string& filename, int loopCount);

private:
    std::unique_ptr<std::FILE, decltype(&std::fclose)> spool{nullptr, std::fclose};
    int width = 0, height = 0;
    std::size_t count = 0;
};

#endif
