#ifndef CLI_SHARED_H
#define CLI_SHARED_H

#include "bmp.h"
#include "gif.h"
#include "jpg.h"
#include "layer.h"
#include "png.h"
#include "webp.h"

#include <string>
#include <istream>

std::string base64(std::istream& input);
std::string pngBase64(const ImageBuffer &image, const Layer *mask = nullptr);

const char* blendModeName(BlendMode mode);
std::string toLower(std::string value);
std::string extensionLower(const std::string& path);
bool saveCompositeByExtension(const ImageBuffer& composite, const std::string& outPath);
RasterImage* loadImageByExtension(const std::string& imagePath, BMPImage& bmp, PNGImage& png, JPGImage& jpg, GIFImage& gif, WEBPImage& webp);
void printGroupInfo(const LayerGroup& group, const std::string& indent, const std::string& path = "", const std::string& id = "");

#endif
