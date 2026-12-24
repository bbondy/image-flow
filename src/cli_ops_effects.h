#ifndef CLI_OPS_EFFECTS_H
#define CLI_OPS_EFFECTS_H

#include "layer.h"

#include <string>
#include <unordered_map>

void blurShadow(ImageBuffer& image, int radius);

bool tryApplyEffectsOperation(
    const std::string& action,
    Document& document,
    const std::unordered_map<std::string, std::string>& kv);

#endif
