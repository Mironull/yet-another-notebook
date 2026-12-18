# Быстрый запуск штатной CMake-сборки.
BUILD_DIR ?= build
BUILD_TYPE ?= Debug
CMAKE_ARGS ?=
ARGS ?=
ifeq ($(shell uname -s),Darwin)
BINARY := $(BUILD_DIR)/notes-mvp.app/Contents/MacOS/notes-mvp
else
BINARY := $(BUILD_DIR)/notes-mvp
endif

.PHONY: all build configure test run check

all: configure
	+cmake --build "$(BUILD_DIR)" --config "$(BUILD_TYPE)"

build: all

configure:
	cmake -S . -B "$(BUILD_DIR)" -DCMAKE_BUILD_TYPE="$(BUILD_TYPE)" $(CMAKE_ARGS)

test: all
	ctest --test-dir "$(BUILD_DIR)" --output-on-failure

run: all
	"$(BINARY)" $(ARGS)

check: test
