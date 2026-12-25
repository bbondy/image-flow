#ifndef CLI_OPS_CORE_H
#define CLI_OPS_CORE_H

#include "layer.h"

#include <unordered_map>
#include <functional>
#include <string>
#include <vector>

struct Operation {
    std::string action;
    std::unordered_map<std::string, std::string> params;
    std::string location{};
};

struct CompactShape {
    std::string tag;
    std::string action;
    std::vector<std::string> fields;
};
const std::vector<CompactShape>& compactShapes();

void validateOperation(const Operation& op);
std::string parameterType(const std::string& action, const std::string& key);
Operation parseOperation(const std::string& spec);
std::string operationSchema(const std::string& action = {});
std::string operationHelp(const std::string& action);

void applyDocumentOperation(Document& document,
                            const Operation& op,
                            const std::function<void(const std::string&)>& emitOutput);

#endif
