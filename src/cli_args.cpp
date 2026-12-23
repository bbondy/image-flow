#include "cli_args.h"
#include "cli_json.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <stdexcept>

std::vector<std::string> collectArgs(int argc, char** argv) {
    std::vector<std::string> args;
    args.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; ++i) {
        args.emplace_back(argv[i]);
    }
    return args;
}

bool getFlagValue(const std::vector<std::string>& args, const std::string& flag, std::string& value) {
    for (std::size_t i = 0; i + 1 < args.size(); ++i) {
        if (args[i] == flag) {
            value = args[i + 1];
            return true;
        }
    }
    return false;
}

static Operation textOperation(const std::string& location, const std::string& spec) {
    try {
        auto op = parseOperation(spec);
        op.location = location;
        return op;
    } catch (const std::exception& error) {
        throw std::runtime_error(location + ": " + error.what());
    }
}

static void addOpsFromStream(std::istream& in, const std::string& name, std::vector<Operation>& outOps) {
    std::size_t number = 0;
    std::string line;
    while (std::getline(in, line)) {
        ++number;
        std::size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) {
            continue;
        }
        if (line[start] == '#') {
            continue;
        }
        const std::size_t end = line.find_last_not_of(" \t\r\n");
        outOps.push_back(textOperation(name + ":" + std::to_string(number), line.substr(start, end - start + 1)));
    }
}

std::vector<Operation> gatherOps(const std::vector<std::string>& args) {
    const auto json = std::find(args.begin(), args.end(), "--ops-json");
    if (json != args.end()) {
        if (json + 1 == args.end()) throw std::runtime_error("Missing --ops-json path");
        if (std::count(args.begin(), args.end(), "--ops-json") != 1 ||
            std::find(args.begin(), args.end(), "--op") != args.end() ||
            std::find(args.begin(), args.end(), "--ops-file") != args.end() ||
            std::find(args.begin(), args.end(), "--stdin") != args.end())
            throw std::runtime_error("Use --ops-json as the only operation source");
        const auto& path = *(json + 1);
        if (path == "-") return readJsonOps(std::cin, "stdin");
        std::ifstream file(path);
        if (!file) throw std::runtime_error("Cannot open JSON file: " + path);
        return readJsonOps(file, path);
    }
    std::vector<Operation> ops;
    for (std::size_t i = 2; i < args.size(); ++i) {
        if (args[i] != "--op") continue;
        if (i + 1 == args.size()) throw std::runtime_error("Missing --op value");
        ops.push_back(textOperation("argument " + std::to_string(i), args[i + 1]));
        ++i;
    }
    std::string opsFilePath;
    if (getFlagValue(args, "--ops-file", opsFilePath)) {
        std::ifstream file(opsFilePath);
        if (!file.is_open()) {
            throw std::runtime_error("Failed to open ops file: " + opsFilePath);
        }
        addOpsFromStream(file, opsFilePath, ops);
    }

    const bool useStdin = std::find(args.begin(), args.end(), "--stdin") != args.end();
    if (useStdin) {
        addOpsFromStream(std::cin, "stdin", ops);
    }

    return ops;
}
