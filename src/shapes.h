#pragma once
#include "cli_ops_core.h"
#include <nlohmann/json_fwd.hpp>

bool retainedPrimitive(const std::string &action);
nlohmann::json drawingCommands(const Layer &layer);
void replayDrawingCommand(Document &doc, const Operation &op);
void changeShape(Document &doc, const Operation &operation);
