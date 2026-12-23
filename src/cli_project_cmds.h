#ifndef CLI_PROJECT_CMDS_H
#define CLI_PROJECT_CMDS_H

#include "layer.h"
#include <string>
#include <vector>

Document createProject(const std::vector<std::string>& args);
int runIFLOWNew(const std::vector<std::string>& args);
int runIFLOWInfo(const std::vector<std::string>& args);
int runIFLOWRender(const std::vector<std::string>& args);

#endif
