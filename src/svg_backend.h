#pragma once
#include "layer.h"

// Produces a self-contained SVG. Strict mode requires vector content throughout.
std::string documentSVG(const Document &document, bool strict = false);
bool saveRendering(const Document &document, const std::string &path, bool strict);
