#ifndef CLI_ARGS_H
#define CLI_ARGS_H

#include <istream>
#include <string>
#include <vector>

std::vector<std::string> collectArgs(int argc, char** argv);
bool getFlagValue(const std::vector<std::string>& args, const std::string& flag, std::string& value);
struct OpSource {
    std::string location;
    std::string text;
};
std::vector<OpSource> gatherOps(const std::vector<std::string>& args);

#endif
