# Build and test

Use a C++17 compiler, Make and the packages below. Python 3.9+ runs the viewer,
integration tests and benchmarks. WebP support uses `cwebp` and `dwebp` on PATH.
Omit the WebP package if you don't need that format.

### macOS

```sh
brew install pkgconf cairo harfbuzz freetype jpeg-turbo nlohmann-json webp
```

### Ubuntu

```sh
sudo apt install build-essential pkg-config zlib1g-dev libcairo2-dev libharfbuzz-dev \
  libfreetype-dev libturbojpeg0-dev nlohmann-json3-dev webp python3
```

### From the repository root

```sh
make -j4
make test
python3 benchmarks/run.py --label reference
```

Keep `viewer.py` and `viewer.html` next to `build/bin/image_flow` when moving the
binary. The editor and MCP server run without Python.

`make test` runs the C++ suite, renders [dusk](../samples/dusk.json) and tests
the CLI, MCP, concurrent writes and viewer. The dusk test compares RGB pixels
against the [reviewed PNG](../tests/fixtures/dusk.png). Mean channel error must
stay below 0.6 and fewer than 0.5% of pixels may differ by more than 12 in any
channel. Inspect `build/output/test-images/dusk.png` before updating the fixture.

The [CI workflow](../.github/workflows/test.yml) runs on Ubuntu and macOS.
`make run-scripts` runs the [shell examples](../sample_scripts/).
`make clean` removes the entire build directory, including any projects saved there.
