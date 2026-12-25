#include "scene.h"
#include "rules.h"
#include <nlohmann/json.hpp>
#include "cli.h"
#include "cli_args.h"
#include "cli_help.h"
#include "cli_parse.h"
#include "cli_ops_core.h"
#include "cli_project_cmds.h"
#include "cli_shared.h"
#include "svg_backend.h"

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
    const auto ops = gatherOps(args);
    std::string animation, loops, interval, delay;
    const bool animate = getFlagValue(args, "--animate", animation);
    const bool hasLoops = getFlagValue(args, "--loop-count", loops);
    const bool automatic = getFlagValue(args, "--frame-every", interval);
    const bool hasDelay = getFlagValue(args, "--delay-cs", delay);
    if (!args.empty() && (args.back() == "--loop-count" || args.back() == "--animate" ||
                          args.back() == "--frame-every" || args.back() == "--delay-cs"))
        throw std::runtime_error("Missing value for " + args.back());
    const int every = automatic ? parseIntInRange(interval, "frame interval", 1, std::numeric_limits<int>::max()) : 0;
    const int defaultDelay = hasDelay ? parseIntInRange(delay, "frame delay", 1, 65535) : 10;
    const int loopCount = hasLoops ? parseIntInRange(loops, "loop count", 0, 65535) : 0;
    const bool hasFrames = std::any_of(ops.begin(), ops.end(), [](const Operation& op) {
        return op.action == "frame" || op.action == "keyframe";
    });
    if (animate && std::any_of(ops.begin(), ops.end(), [](const Operation& op) {
            return op.action == "trim-canvas" || op.action == "fit-canvas";
        })) throw std::runtime_error("Resize the canvas before starting an animation");
    if (animate && extensionLower(animation) != "gif") throw std::runtime_error("--animate expects a .gif path");
    if (animate && (animation == renderPath || animation == outPath))
        throw std::runtime_error("Choose separate paths for animation and still/project outputs");
    if (hasLoops && !animate) throw std::runtime_error("--loop-count requires --animate");
    if (automatic && hasFrames)
        throw std::runtime_error("Choose --frame-every or explicit frame operations");
    if (automatic && std::none_of(ops.begin(), ops.end(), [](const Operation& op) { return op.action != "emit"; }))
        throw std::runtime_error("--frame-every requires at least one edit");
    if ((animate && !hasFrames && !automatic) || (!check && (hasFrames || automatic) && !animate))
        throw std::runtime_error("Use --animate with frame operations or --frame-every");
    if (hasDelay && !automatic && !hasFrames)
        throw std::runtime_error("--delay-cs requires --frame-every or frame operations");
    if (animate) {
        for (const auto& op : ops) {
            if (op.action == "emit" && op.params.at(op.params.count("file") ? "file" : "out") == animation)
                throw std::runtime_error("Choose separate paths for animation and emit outputs");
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
    if (!check && !hasOut && !hasRender && !hasEmit && !animate)
        throw std::runtime_error("Provide --out, --render or an emit operation");

    Document document = hasIn ? loadDocumentIFLOW(inPath) : createProject(args);
    GIFRecorder recorder;
    const auto capture = [&](int delayCs) {
        syncRules(document);
        checkRules(document, true);
        if (check) return;
        GIFImage frame(document.width(), document.height());
        copyToRasterImage(document.composite(), frame);
        recorder.append(frame, delayCs);
    };
    int pendingEdits = 0;
    const auto emitOutput = [&](const std::string& outputPath) {
        if (check) return;
        checkRules(document, true);
        const bool strict = std::find(args.begin(), args.end(), "--svg-strict") != args.end();
        const std::filesystem::path outFsPath(outputPath);
        if (outFsPath.has_parent_path()) {
            std::filesystem::create_directories(outFsPath.parent_path());
        }
        if (!saveRendering(document, outputPath, strict)) {
            throw std::runtime_error("Failed writing emit output: " + outputPath);
        }
        std::cout << "Emitted " << outputPath << "\n";
    };
    for (const auto& op : ops) {
        try {
            if (op.action == "keyframe") {
                keyframe(document, op, op.params.count("delay_cs") ? std::stoi(op.params.at("delay_cs")) : defaultDelay, capture);
            } else if (op.action == "frame") {
                const auto& params = op.params;
                capture(params.count("delay_cs") ? std::stoi(params.at("delay_cs")) : defaultDelay);
            } else {
                applyDocumentOperation(document, op, emitOutput);
                syncRules(document);
                if (automatic && op.action != "emit" && ++pendingEdits == every) {
                    capture(defaultDelay);
                    pendingEdits = 0;
                }
            }
        } catch (const std::exception& ex) {
            throw std::runtime_error(op.location + " (" + op.action + "): " + ex.what());
        }
    }

    checkRules(document, true);
    if (check) return 0;
    if (pendingEdits) capture(defaultDelay);
    if (hasOut) {
        const auto parent = std::filesystem::path(outPath).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        if (!saveDocumentIFLOW(document, outPath))
            throw std::runtime_error("Failed saving IFLOW document: " + outPath);
        std::cout << "Saved " << outPath << " after " << ops.size() << " ops\n";
    }
    if (hasRender) emitOutput(renderPath);
    if (animate) {
        const auto parent = std::filesystem::path(animation).parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        if (!recorder.save(animation, loopCount)) throw std::runtime_error("Failed to save " + animation);
        std::cout << "Animated " << animation << "\n";
    }
    return 0;
}
} // namespace

int runIFLOWOps(const std::vector<std::string>& args) {
    return runIFLOWOpsImpl(args);
}
