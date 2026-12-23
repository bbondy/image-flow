#include "cli_help.h"

#include <iostream>

void writeUsage() {
    std::cout
        << "image_flow CLI\n\n"
        << "Usage:\n"
        << "  image_flow help\n"
        << "  image_flow help ops\n"
        << "  image_flow new --width <w> --height <h> --out <project.iflow>\n"
        << "  image_flow new --from-image <file> [--fit <w>x<h> --fit-mode stretch|contain|cover] --out <project.iflow>\n"
        << "  image_flow info --in <project.iflow>\n"
        << "  image_flow render --in <project.iflow> --out <image.{png|bmp|jpg|gif|webp|svg}>\n"
        << "  image_flow ops --from-image <image> [--fit WxH] --render <image> --op \"...\"\n"
        << "  image_flow ops --in <project.iflow> --out <project.iflow> --op \"<action key=value ...>\" [--op ...]\n\n"
        << "  image_flow ops --width <w> --height <h> --out <project.iflow> [--op ...|--ops-file <path>|--stdin]\n\n"
        << "Notes:\n"
        << "  - WebP output requires cwebp/dwebp tooling in PATH.\n";
}

void writeOpsUsage() {
    std::cout
        << "image_flow ops reference\n\n"
        << "Usage:\n"
        << "  image_flow ops --from-image <image> [--fit WxH] --render <image> --op \"...\"\n"
        << "  image_flow ops --in <project.iflow> --out <project.iflow> --op \"<action key=value ...>\" [--op ...]\n"
        << "  image_flow ops --width <w> --height <h> --out <project.iflow> [--op ...|--ops-file <path>|--stdin]\n\n"
        << "Input modes:\n"
        << "  - Use --in for existing projects.\n"
        << "  - Use --width/--height to start a new in-memory document.\n"
        << "  - Choose one input mode. Use --out, --render, emit or a combination for outputs.\n\n"
        << "  - Use --check to validate without outputs. Omit input for syntax only.\n"
        << "  - image_flow help ops <action> lists accepted parameters.\n\n"
        << "Animation:\n"
        << "  - Use --animate out.gif with frame operations or --frame-every N edits.\n"
        << "  - --delay-cs 10 sets the default frame duration. --loop-count 0 repeats forever.\n\n"
        << "Op sources:\n"
        << "  - --op \"...\" (repeatable)\n"
        << "  - --ops-file <path> (one op per line, '#' comments supported)\n"
        << "  - --stdin (one op per line)\n\n"
        << "Layer references:\n"
        << "  - Use path=@ink or parent=@scene with stable IDs from info, or numeric paths like /0/1.\n"
        << "  - add-layer, add-group and duplicate-node accept an optional unique id=ink.\n\n"
        << "Tokenization rules:\n"
        << "  - Op tokens are key=value pairs separated by spaces.\n"
        << "  - Quote values containing spaces: name=\"Layer One\" or name='Layer One'.\n"
        << "  - Escape quote/backslash inside values with backslash.\n\n"
        << "Common actions:\n"
        << "  - Structure: add-layer add-group add-grid-layers duplicate-node move-node delete-node set-layer set-group import-image resize-layer\n"
        << "  - Transform: set-transform concat-transform clear-transform\n"
        << "  - Drawing: draw-text draw-fill draw-line draw-rect draw-fill-rect draw-round-rect draw-fill-round-rect draw-ellipse\n"
        << "             draw-fill-ellipse draw-polyline draw-polygon draw-fill-polygon draw-flood-fill draw-circle\n"
        << "             draw-fill-circle draw-arc draw-quadratic-bezier draw-bezier\n"
        << "  - Effects: apply-effect replace-color channel-mix levels gamma curves gaussian-blur edge-detect morphology\n"
        << "             fractal-noise hatch pencil-strokes noise-layer checker-layer gradient-layer\n"
        << "  - Pixel/mask: fill-layer set-pixel mask-enable mask-clear mask-set-pixel\n"
        << "  - Output: emit, frame delay_cs=10 with --animate output.gif [--loop-count 0]\n\n"
        << "Example:\n"
        << "  image_flow ops --from-image <image> [--fit WxH] --render <image> --op \"...\"\n"
        << "  image_flow ops --in in.iflow --out out.iflow \\\n"
        << "    --op \"add-layer parent=/ name=Sketch width=800 height=600 fill=0,0,0,0\" \\\n"
        << "    --op \"draw-fill-rect path=/0 x=40 y=30 width=220 height=140 rgba=255,180,20,220\"\n";
}
