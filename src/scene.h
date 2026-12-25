#pragma once
#include "cli_ops_core.h"
#include <nlohmann/json_fwd.hpp>

std::vector<const LayerNode *> visibleLayers(const LayerGroup &group);

// Operates on an isolated document so preview visibility never reaches disk.
nlohmann::json inspectScene(Document &doc, const nlohmann::json &options, const std::string &thumbnail);
int runInspect(const std::vector<std::string> &args);
bool applyScene(Document &doc, const Operation &op);
void keyframe(Document &doc, const Operation &op, int delay, const std::function<void(int)> &capture);
