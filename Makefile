CXXFLAGS ?= -O2 -Wall -Wextra -Wpedantic
CPPFLAGS += -Isrc
GTEST_LIBS ?= -lgtest_main -lgtest
GTEST_DIR ?= $(firstword $(wildcard googletest googletest-main/googletest-main/googletest))

APP = coursework.exe
TEST = file_tree_tests.exe
BENCHMARK = benchmark.exe
CORE = src/file_tree.cpp
APP_SOURCES = $(CORE) src/main.cpp src/template_demo.cpp
TEST_SOURCES = $(CORE) tests/file_tree_tests.cpp
BENCHMARK_SOURCES = $(CORE) src/benchmark.cpp
HEADERS = $(wildcard src/*.hpp)

ifneq ($(GTEST_DIR),)
GTEST_CPPFLAGS = -I"$(GTEST_DIR)/include" -I"$(GTEST_DIR)"
GTEST_LIBS = "$(GTEST_DIR)/src/gtest-all.cc" "$(GTEST_DIR)/src/gtest_main.cc"
endif

.PHONY: all run test benchmark clean
all: $(APP)

$(APP): $(APP_SOURCES) $(HEADERS)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 $(APP_SOURCES) $(LDFLAGS) -o $@

$(TEST): $(TEST_SOURCES) $(HEADERS)
	$(CXX) $(CPPFLAGS) $(GTEST_CPPFLAGS) $(CXXFLAGS) -std=c++17 $(TEST_SOURCES) $(LDFLAGS) $(GTEST_LIBS) -pthread -o $@

$(BENCHMARK): $(BENCHMARK_SOURCES) src/file_tree.hpp src/temp_directory.hpp
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 $(BENCHMARK_SOURCES) $(LDFLAGS) -o $@

run: $(APP)
	./$(APP)

test: $(TEST)
	./$(TEST)

benchmark: $(BENCHMARK)
	./$(BENCHMARK)

clean:
	powershell.exe -NoProfile -Command "if (Test-Path -LiteralPath '$(APP)') { Remove-Item -LiteralPath '$(APP)' -ErrorAction Stop }"
	powershell.exe -NoProfile -Command "if (Test-Path -LiteralPath '$(TEST)') { Remove-Item -LiteralPath '$(TEST)' -ErrorAction Stop }"
	powershell.exe -NoProfile -Command "if (Test-Path -LiteralPath '$(BENCHMARK)') { Remove-Item -LiteralPath '$(BENCHMARK)' -ErrorAction Stop }"
