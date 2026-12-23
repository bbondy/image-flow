#ifndef CLI_ARGS_H
#define CLI_ARGS_H

#include "cli_ops_core.h"

#include <istream>
#include <string>
#include <vector>

std::vector<std::string> collectArgs(int argc, char** argv);
bool getFlagValue(const std::vector<std::string>& args, const std::string& flag, std::string& value);
std::vector<Operation> gatherOps(const std::vector<std::string>& args);

#endif
