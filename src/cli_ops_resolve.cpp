#include "cli_ops_resolve.h"

#include "cli_parse.h"
#include "cli_shared.h"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
std::vector<std::size_t> parsePathIndices(const Document& document, const std::string& path) {
    if (!path.empty() && path.front() == '@') return document.pathForId(path.substr(1));
    if (path.empty() || path[0] != '/') {
        throw std::runtime_error("Path must start with '/': " + path);
    }
    if (path == "/") {
        return {};
    }

    std::vector<std::size_t> indices;
    std::size_t start = 1;
    while (start < path.size()) {
        std::size_t end = path.find('/', start);
        const std::string piece = path.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (piece.empty()) {
            throw std::runtime_error("Invalid empty segment in path: " + path);
        }
        const int value = parseIntStrict(piece, "path segment");
        if (value < 0) {
            throw std::runtime_error("Negative path segment in path: " + path);
        }
        indices.push_back(static_cast<std::size_t>(value));
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return indices;
}
} // namespace

void editNode(Document& document, const std::string& action,
              const std::unordered_map<std::string, std::string>& kv) {
    const auto source = parsePathIndices(document, kv.at("path"));
    if (source.empty()) throw std::runtime_error("Cannot edit the root node");
    auto* parent = &document.rootGroup();
    for (std::size_t i = 0; i + 1 < source.size(); ++i)
        parent = &parent->node(source[i]).asGroup();
    const auto index = source.back();
    if (action == "delete-node") {
        parent->removeNode(index);
        return;
    }
    auto& node = parent->node(index);
    auto& destination = resolveGroupPath(document, kv.count("parent") ? kv.at("parent") : "/");
    const bool moving = action == "move-node";
    if (moving && node.isGroup()) {
        const auto path = parsePathIndices(document, kv.count("parent") ? kv.at("parent") : "/");
        if (path.size() >= source.size() && std::equal(source.begin(), source.end(), path.begin()))
            throw std::runtime_error("Cannot move a group into its own subtree");
    }
    const auto last = destination.nodeCount() - (moving && parent == &destination ? 1 : 0);
    const auto target = kv.count("index") ? static_cast<std::size_t>(parseIntStrict(kv.at("index"), "index")) : last;
    if (target > last) throw std::runtime_error("Destination index out of range");
    if (moving) destination.insertNode(target, parent->extractNode(index));
    else {
        LayerNode copy(node);
        document.assignNewIds(copy, kv.count("id") ? kv.at("id") : "");
        destination.insertNode(target, std::move(copy));
    }
}

LayerGroup& resolveGroupPath(Document& document, const std::string& path) {
    LayerGroup* group = &document.rootGroup();
    const std::vector<std::size_t> indices = parsePathIndices(document, path);
    for (std::size_t index : indices) {
        LayerNode& node = group->node(index);
        if (!node.isGroup()) {
            throw std::runtime_error("Path does not resolve to group: " + path);
        }
        group = &node.asGroup();
    }
    return *group;
}

LayerNode& resolveNodePath(Document& document, const std::string& path) {
    const std::vector<std::size_t> indices = parsePathIndices(document, path);
    if (indices.empty()) {
        throw std::runtime_error("Path '/' resolves to root group, not a node");
    }

    LayerGroup* group = &document.rootGroup();
    for (std::size_t i = 0; i + 1 < indices.size(); ++i) {
        LayerNode& node = group->node(indices[i]);
        if (!node.isGroup()) {
            throw std::runtime_error("Intermediate path segment must be a group: " + path);
        }
        group = &node.asGroup();
    }
    return group->node(indices.back());
}

Layer& resolveLayerPath(Document& document, const std::string& path) {
    LayerNode& node = resolveNodePath(document, path);
    if (!node.isLayer()) {
        throw std::runtime_error("Path does not resolve to layer: " + path);
    }
    return node.asLayer();
}

ImageBuffer& resolveDrawTargetBuffer(Layer& layer, const std::unordered_map<std::string, std::string>& kv) {
    const std::string target = kv.find("target") == kv.end() ? "image" : toLower(kv.at("target"));
    if (target == "image") {
        return layer.image();
    }
    if (target == "mask") {
        if (!layer.hasMask()) {
            const PixelRGBA8 maskFill = kv.find("mask_fill") == kv.end() ? PixelRGBA8(0, 0, 0, 255) : parseRGBA(kv.at("mask_fill"), true);
            layer.ensureMask(maskFill);
        }
        return layer.maskOrThrow();
    }
    throw std::runtime_error("target must be image or mask");
}
