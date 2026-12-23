#include "cli.h"
#include "cli_args.h"
#include "cli_help.h"
#include "cli_parse.h"
#include "cli_ops_core.h"
#include "cli_project_cmds.h"
#include "cli_shared.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <functional>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

namespace {
int runIFLOWOpsImpl(const std::vector<std::string>& args) {
    if (std::find(args.begin(), args.end(), "--help") != args.end() ||
        std::find(args.begin(), args.end(), "-h") != args.end()) {
        writeOpsUsage();
        return 0;
    }

    std::string inPath;
    std::string outPath;
    std::string widthValue;
    std::string heightValue;
    std::string renderPath;
    std::string imagePath, fit;
    const bool hasImage = getFlagValue(args, "--from-image", imagePath);
    const bool hasIn = getFlagValue(args, "--in", inPath);
    const bool hasOut = getFlagValue(args, "--out", outPath);
    const bool hasWidth = getFlagValue(args, "--width", widthValue);
    const bool hasHeight = getFlagValue(args, "--height", heightValue);
    const bool hasRender = getFlagValue(args, "--render", renderPath);
    const bool check = std::find(args.begin(), args.end(), "--check") != args.end();
    const auto opSpecs = gatherOps(args);
    std::vector<Operation> ops;
    for (const auto& source : opSpecs) {
        try {
            ops.push_back(parseOperation(source.text));
        } catch (const std::exception& ex) {
            throw std::runtime_error(source.location + ": " + ex.what());
        }
    }
    if (check && !hasIn && !hasImage && !hasWidth && !hasHeight && !ops.empty()) {
        std::cout << "Syntax checked for " << ops.size() << " operations\n";
        return 0;
    }
    if (hasIn && (hasImage || hasWidth || hasHeight || getFlagValue(args, "--fit", fit) ||
                  getFlagValue(args, "--fit-mode", fit) || getFlagValue(args, "--anchor", fit) ||
                  getFlagValue(args, "--background", fit)))
        throw std::runtime_error("--in cannot be combined with another input mode");
    const bool hasEmit = std::any_of(ops.begin(), ops.end(), [](const Operation& op) {
        return op.action == "emit";
    });
    if (ops.empty()) throw std::runtime_error("Provide at least one operation");
    if (!check && !hasOut && !hasRender && !hasEmit)
        throw std::runtime_error("Provide --out, --render or an emit operation");

    Document document = hasIn ? loadDocumentIFLOW(inPath) : createProject(args);
    const auto emitOutput = [&](const std::string& outputPath) {
        if (check) return;
        const ImageBuffer composite = document.composite();
        const std::filesystem::path outFsPath(outputPath);
        if (outFsPath.has_parent_path()) {
            std::filesystem::create_directories(outFsPath.parent_path());
        }
        if (!saveCompositeByExtension(composite, outputPath)) {
            throw std::runtime_error("Failed writing emit output: " + outputPath);
        }
        std::cout << "Emitted " << outputPath << "\n";
    };
    for (std::size_t i = 0; i < opSpecs.size(); ++i) {
        try {
            applyDocumentOperation(document, ops[i], emitOutput);
        } catch (const std::exception& ex) {
            throw std::runtime_error(opSpecs[i].location + " (" + ops[i].action + "): " + ex.what());
        }
    }

    if (check) return 0;
    if (hasOut) {
        const auto parent = std::filesystem::path(outPath).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        if (!saveDocumentIFLOW(document, outPath))
            throw std::runtime_error("Failed saving IFLOW document: " + outPath);
        std::cout << "Saved " << outPath << " after " << ops.size() << " ops\n";
    }
    if (hasRender) emitOutput(renderPath);
    return 0;
}
} // namespace

int runIFLOWOps(const std::vector<std::string>& args) {
    return runIFLOWOpsImpl(args);
}
