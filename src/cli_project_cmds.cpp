#include "cli_project_cmds.h"

#include "cli_args.h"
#include "cli_ops_resolve.h"
#include <fstream>
#include "cli_json.h"
#include "cli_parse.h"
#include "cli_shared.h"
#include "svg_backend.h"
#include "layer.h"
#include "resize.h"

#include "bmp.h"
#include "gif.h"
#include "jpg.h"
#include "png.h"
#include "webp.h"
#include "svg.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

Document createProject(const std::vector<std::string>& args) {
    std::string widthValue;
    std::string heightValue;
    std::string fromImagePath;
    std::string fitValue;
    const bool hasWidth = getFlagValue(args, "--width", widthValue);
    const bool hasHeight = getFlagValue(args, "--height", heightValue);
    const bool hasFromImage = getFlagValue(args, "--from-image", fromImagePath);
    const bool hasFit = getFlagValue(args, "--fit", fitValue);

    std::string mode = "stretch", anchor = "center", background;
    const bool hasMode = getFlagValue(args, "--fit-mode", mode);
    const bool hasAnchor = getFlagValue(args, "--anchor", anchor);
    const bool hasBackground = getFlagValue(args, "--background", background);
    if (!hasFit && (hasMode || hasAnchor || hasBackground))
        throw std::runtime_error("--fit-mode, --anchor and --background require --fit");
    const auto fit = parseFitOptions(mode, anchor, background);

    if (hasFromImage == (hasWidth || hasHeight) || hasWidth != hasHeight)
        throw std::runtime_error("Choose --from-image or both --width and --height");
    if (hasFit && !hasFromImage) throw std::runtime_error("--fit requires --from-image");

    int width = 0;
    int height = 0;
    Layer baseLayer;
    bool addBaseLayer = false;

    if (hasFromImage) {
        addBaseLayer = true;
        if (extensionLower(fromImagePath) == "svg") {
            baseLayer.setName("Base");
            baseLayer.setSVG(readSVGSource(fromImagePath));
            width = baseLayer.width();
            height = baseLayer.height();
        } else {
            BMPImage bmp;
            PNGImage png;
            JPGImage jpg;
            GIFImage gif;
            WEBPImage webp;
            auto* source = loadImageByExtension(fromImagePath, bmp, png, jpg, gif, webp);
            width = source->width();
            height = source->height();
            baseLayer = Layer("Base", width, height);
            baseLayer.setImageFromRaster(*source, 255);
        }

        if (hasFit) {
            const std::size_t split = fitValue.find('x');
            if (split == std::string::npos || split == 0 || split + 1 >= fitValue.size()) {
                throw std::runtime_error("Invalid --fit value; expected <w>x<h>");
            }
            width = parseIntInRange(fitValue.substr(0, split), "fit width", 1, std::numeric_limits<int>::max());
            height = parseIntInRange(fitValue.substr(split + 1), "fit height", 1, std::numeric_limits<int>::max());
            const ResizeFilter filter = ResizeFilter::Bilinear;
            resizeLayer(baseLayer, width, height, filter, fit);
        }
    } else {
        width = parseIntInRange(widthValue, "width", 1, std::numeric_limits<int>::max());
        height = parseIntInRange(heightValue, "height", 1, std::numeric_limits<int>::max());
    }

    Document document(width, height);
    if (addBaseLayer) {
        document.addLayer(baseLayer);
    }
    return document;
}

int runIFLOWNew(const std::vector<std::string>& args) {
    std::string outPath;
    if (!getFlagValue(args, "--out", outPath)) throw std::runtime_error("new requires --out");
    auto document = createProject(args);
    if (!saveDocumentIFLOW(document, outPath)) {
        std::cerr << "Failed saving IFLOW document: " << outPath << "\n";
        return 1;
    }

    std::cout << "Created IFLOW project " << outPath << " (" << document.width() << "x" << document.height() << ")";
    if (document.nodeCount()) {
        std::cout << " with imported base layer";
    }
    std::cout << "\n";
    return 0;
}

int runIFLOWInfo(const std::vector<std::string>& args) {
    std::string inPath;
    if (!getFlagValue(args, "--in", inPath)) {
        std::cerr << "Usage: image_flow info --in <project.iflow> [--json]\n";
        return 1;
    }

    Document document = loadDocumentIFLOW(inPath);
    if (std::find(args.begin(), args.end(), "--json") != args.end()) {
        std::cout << documentJson(document) << "\n";
        return 0;
    }
    std::cout << "Document: " << inPath << "\n";
    std::cout << "Size: " << document.width() << "x" << document.height() << "\n";
    printGroupInfo(document.rootGroup(), "");
    return 0;
}

int runIFLOWRender(const std::vector<std::string>& args) {
    std::string inPath;
    std::string outPath;
    if (!getFlagValue(args, "--in", inPath) || !getFlagValue(args, "--out", outPath)) {
        std::cerr << "Usage: image_flow render --in <project.iflow> --out <image.{png|bmp|jpg|gif|webp|svg}>\n";
        return 1;
    }

    Document document = loadDocumentIFLOW(inPath);
    std::string source;
    if (getFlagValue(args, "--svg-source", source)) {
        const auto& svg = resolveLayerPath(document, source).svgSource();
        if (svg.empty() || extensionLower(outPath) != "svg")
            throw std::runtime_error("Expected a retained SVG layer and .svg output");
        std::ofstream out(outPath);
        out.exceptions(std::ios::badbit | std::ios::failbit);
        out << svg;
        out.close();
        return 0;
    }
    const bool strict = std::find(args.begin(), args.end(), "--svg-strict") != args.end();

    const std::filesystem::path outFsPath(outPath);
    if (outFsPath.has_parent_path()) {
        std::filesystem::create_directories(outFsPath.parent_path());
    }

    if (!saveRendering(document, outPath, strict)) {
        std::cerr << "Failed writing image output: " << outPath << "\n";
        return 1;
    }

    std::cout << "Rendered " << inPath << " -> " << outPath << "\n";
    return 0;
}
