#pragma once
#include "cli_ops_core.h"
#include <nlohmann/json_fwd.hpp>

bool applyRule(Document &doc, const Operation &op);
void syncRules(Document &doc);
nlohmann::json checkRules(Document &doc, bool enforce);
