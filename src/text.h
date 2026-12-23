#pragma once

#include "layer.h"

void drawText(ImageBuffer& target, const std::string& text, const std::string& font,
              int size, int x, int baseline, const std::string& alignment, PixelRGBA8 ink);
