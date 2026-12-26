#pragma once
#include "cli_ops_core.h"
#include <nlohmann/json_fwd.hpp>

std::vector<const LayerNode *> visibleLayers(const LayerGroup &group);

bool pixelChanged(PixelRGBA8 a, PixelRGBA8 b);
nlohmann::json editFeedback(const Document &before, const Document &after, const std::string &prefix, bool images = false);

// Operates on an isolated document so preview visibility never reaches disk.
nlohmann::json inspectScene(Document &doc, const nlohmann::json &options, const std::string &thumbnail);
int runInspect(const std::vector<std::string> &args);
bool applyScene(Document &doc, const Operation &op);
void keyframe(Document &doc, const Operation &op, int delay, const std::function<void(int)> &capture);
