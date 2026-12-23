#ifndef CLI_JSON_H
#define CLI_JSON_H

#include "cli_ops_core.h"

#include <istream>
#include <string>
#include <vector>

std::vector<Operation> readJsonOps(std::istream& input, const std::string& source);
std::string documentJson(const Document& document);

#endif
