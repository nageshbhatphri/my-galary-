# Fallback Makefile for environments without CMake (extracts version directly from CMakeLists.txt)
CXX      := g++
CC       := gcc
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -Wpedantic -pthread
CFLAGS   := -O2 -pthread -DSQLITE_THREADSAFE=1 -DSQLITE_ENABLE_FTS5=1 -DSQLITE_ENABLE_JSON1=1 -DSQLITE_DEFAULT_MEMSTATUS=0

VERSION := $(shell sed -n 's/^[[:space:]]*VERSION[[:space:]]\+\([0-9]\+\.[0-9]\+\.[0-9]\+\).*/\1/p' CMakeLists.txt | head -n1)
VER_MAJ := $(word 1,$(subst ., ,$(VERSION)))
VER_MIN := $(word 2,$(subst ., ,$(VERSION)))
VER_PAT := $(word 3,$(subst ., ,$(VERSION)))

BUILD_DIR := build/make
GEN_INC   := $(BUILD_DIR)/generated/include
INCLUDES  := -Isrc/core/include -I$(GEN_INC) -Ithird_party/sqlite -Ithird_party/catch2

CORE_SRCS := \
	src/core/logging/logger.cpp \
	src/core/db/database.cpp \
	src/core/db/migrations.cpp \
	src/core/db/media_repository.cpp \
	src/core/indexer/thread_pool.cpp \
	src/core/indexer/file_classifier.cpp \
	src/core/indexer/library_manager.cpp \
	src/core/indexer/indexer.cpp \
	src/core/media/metadata_extractor.cpp \
	src/core/media/hasher.cpp \
	src/core/media/thumbnail_cache.cpp \
	src/core/media/media_decoder.cpp \
	src/core/media/thumbnail_pipeline.cpp \
	src/platform/stub/posix_file_watcher.cpp \
	src/platform/stub/posix_drive_status.cpp \
	src/platform/stub/posix_crash_handler.cpp

TEST_SRCS := \
	tests/test_database.cpp \
	tests/test_library_manager.cpp \
	tests/test_indexer_instant_startup.cpp \
	tests/test_thread_pool_and_logging.cpp \
	tests/test_phase2_3_media.cpp

CORE_OBJS := $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(CORE_SRCS))
TEST_OBJS := $(patsubst %.cpp,$(BUILD_DIR)/%.o,$(TEST_SRCS))
SQLITE_OBJ := $(BUILD_DIR)/third_party/sqlite/sqlite3.o
CATCH_OBJ  := $(BUILD_DIR)/third_party/catch2/catch_amalgamated.o
TEST_BIN   := $(BUILD_DIR)/fg_core_tests

.PHONY: all test clean

all: $(TEST_BIN)

$(GEN_INC)/fg/version.hpp: CMakeLists.txt src/core/include/fg/version.hpp.in
	@mkdir -p $(dir $@)
	@sed -e 's/@PROJECT_VERSION_MAJOR@/$(VER_MAJ)/g' \
	     -e 's/@PROJECT_VERSION_MINOR@/$(VER_MIN)/g' \
	     -e 's/@PROJECT_VERSION_PATCH@/$(VER_PAT)/g' \
	     -e 's/@PROJECT_VERSION@/$(VERSION)/g' \
	     src/core/include/fg/version.hpp.in > $@

$(SQLITE_OBJ): third_party/sqlite/sqlite3.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(CATCH_OBJ): third_party/catch2/catch_amalgamated.cpp
	@mkdir -p $(dir $@)
	$(CXX) -std=c++20 -O2 -c $< -o $@

$(BUILD_DIR)/%.o: %.cpp $(GEN_INC)/fg/version.hpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -DFG_USE_CATCH_AMALGAMATED=1 -c $< -o $@

$(TEST_BIN): $(CORE_OBJS) $(TEST_OBJS) $(SQLITE_OBJ) $(CATCH_OBJ)
	$(CXX) $(CXXFLAGS) $^ -ldl -pthread -o $@

test: $(TEST_BIN)
	./$(TEST_BIN)

clean:
	rm -rf $(BUILD_DIR)
