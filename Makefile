CXX := c++
DEBUG ?= 0
SANITIZE ?= 0
BASE_CXXFLAGS := -std=c++17 -Wall -Wextra -Wpedantic
OPT_CXXFLAGS := -O2
SAN_FLAGS :=
ifeq ($(DEBUG),1)
OPT_CXXFLAGS := -O0 -g3
endif
ifeq ($(SANITIZE),1)
SAN_FLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer
endif
CXXFLAGS := $(BASE_CXXFLAGS) $(OPT_CXXFLAGS) $(SAN_FLAGS)
LDFLAGS += $(SAN_FLAGS)
# pkg-config where available, otherwise use Homebrew or standard system paths.
BREW_PREFIX := $(firstword $(wildcard /opt/homebrew /usr/local))
CXXFLAGS += $(shell pkg-config --cflags cairo freetype2 harfbuzz libturbojpeg nlohmann_json 2>/dev/null || echo -I$(BREW_PREFIX)/include -I$(BREW_PREFIX)/include/freetype2)
LDLIBS += -lz $(shell pkg-config --libs cairo harfbuzz freetype2 libturbojpeg 2>/dev/null || echo -L$(BREW_PREFIX)/lib -lcairo -lharfbuzz -lfreetype -lturbojpeg)
DEPFLAGS := -MMD -MP
ARCH := $(shell uname -m)

BIN_DIR := build/bin
TARGET := $(BIN_DIR)/image_flow
SAMPLES_TARGET := $(BIN_DIR)/generate_samples
TEST_TARGET := $(BIN_DIR)/tests
OBJ_DIR := build/intermediate/$(ARCH)
CORE_SRCS := src/text.cpp src/bmp.cpp src/png.cpp src/jpg.cpp src/gif.cpp src/svg.cpp src/webp.cpp src/drawable.cpp src/example_api.cpp src/layer.cpp src/effects.cpp
APP_SRCS := src/main.cpp src/cli.cpp $(CORE_SRCS)
SAMPLES_SRCS := src/generate_samples_main.cpp src/sample_generator.cpp $(CORE_SRCS)
TEST_SRCS := src/tests.cpp src/cli.cpp $(CORE_SRCS)
CLI_SRCS := src/workspace.cpp src/focus.cpp src/shapes.cpp src/studio.cpp src/merge.cpp src/knowledge.cpp src/svg_backend.cpp src/rules.cpp src/team.cpp src/history_storage.cpp src/mcp.cpp src/session.cpp src/scene.cpp src/paint.cpp src/cli_json.cpp src/cli_schema.cpp src/cli_args.cpp src/cli_parse.cpp src/cli_help.cpp src/cli_shared.cpp src/cli_project_cmds.cpp src/cli_ops_resolve.cpp src/cli_ops_core.cpp src/cli_ops_effects.cpp src/cli_ops_draw.cpp src/cli_ops.cpp src/cli_impl.cpp
OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(APP_SRCS) $(CLI_SRCS))
SAMPLES_OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(SAMPLES_SRCS))
TEST_OBJS := $(patsubst %.cpp,$(OBJ_DIR)/%.o,$(TEST_SRCS) $(CLI_SRCS))
DEPS := $(OBJS:.o=.d) $(SAMPLES_OBJS:.o=.d) $(TEST_OBJS:.o=.d)

all: $(TARGET) $(SAMPLES_TARGET)

$(BIN_DIR)/viewer.py: viewer/server.py
	@mkdir -p $(BIN_DIR)
	cp $< $@

$(BIN_DIR)/viewer.html: viewer/index.html
	@mkdir -p $(BIN_DIR)
	cp $< $@

$(TARGET): $(OBJS) | $(BIN_DIR)/viewer.py $(BIN_DIR)/viewer.html
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Isrc $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

$(SAMPLES_TARGET): $(SAMPLES_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Isrc $(LDFLAGS) -o $@ $(SAMPLES_OBJS) $(LDLIBS)

test: $(TEST_TARGET) $(TARGET)
	./$(TEST_TARGET)
	python3 tests/workflows.py
	python3 tests/studio.py
	python3 tests/workspace.py
	python3 -m benchmarks.test_scale
	python3 -m benchmarks.test_five

$(TEST_TARGET): $(TEST_OBJS)
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -Isrc $(LDFLAGS) -o $@ $(TEST_OBJS) $(LDLIBS)

run: run-sample

run-sample: $(TARGET)
	./$(TARGET)

run-scripts: $(TARGET)
	./sample_scripts/run_all.sh

$(OBJ_DIR)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(DEPFLAGS) -Isrc -c $< -o $@

debug-test:
	$(MAKE) DEBUG=1 test

asan-test:
	$(MAKE) DEBUG=1 SANITIZE=1 test

clean:
	rm -rf build $(TARGET) $(SAMPLES_TARGET) $(TEST_TARGET)

.PHONY: all clean test run run-sample run-scripts debug-test asan-test

-include $(DEPS)
