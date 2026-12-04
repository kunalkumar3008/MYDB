CXX ?= g++
CXXFLAGS ?= -std=c++17 -Wall -Wextra -Wpedantic -O2
CPPFLAGS ?= -Isrc

SOURCES := $(wildcard src/storage/*.cpp src/catalog/*.cpp src/index/*.cpp src/parser/*.cpp src/execution/*.cpp)
OBJECTS := $(patsubst src/%.cpp,build/%.o,$(SOURCES))

.PHONY: all test clean integration-test shell
all: build/libmydb.a

build/libmydb.a: $(OBJECTS)
	@mkdir -p $(dir $@)
	ar rcs $@ $^

build/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -c $< -o $@

test: smoke-test integration-test

.PHONY: smoke-test
smoke-test: tests/smoke_test.cpp $(SOURCES)
	@mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. $^ -o build/smoke_test
	./build/smoke_test

clean:
	rm -rf build

integration-test: tests/executor_test.cpp $(SOURCES)
	@mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -I. $^ -o build/executor_test
	./build/executor_test

shell: $(SOURCES) src/main.cpp
	@mkdir -p build
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -Isrc $^ -o build/mydb
