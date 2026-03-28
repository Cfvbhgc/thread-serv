CXX      := g++
CXXFLAGS := -std=c++17 -Wall -Wextra -Wpedantic -O2 -pthread
INCLUDES := -Iinclude
LDFLAGS  := -pthread

# macOS doesn't need -lrt, linux does for some clock functions
UNAME_S := $(shell uname -s)
ifeq ($(UNAME_S),Linux)
	LDFLAGS += -lrt
endif

SRC_DIR  := src
INC_DIR  := include
BUILD_DIR := build
BIN      := thread-serv

SOURCES := $(wildcard $(SRC_DIR)/*.cpp)
OBJECTS := $(patsubst $(SRC_DIR)/%.cpp,$(BUILD_DIR)/%.o,$(SOURCES))

.PHONY: all clean run

all: $(BIN)

$(BIN): $(OBJECTS)
	$(CXX) $(LDFLAGS) -o $@ $^

$(BUILD_DIR)/%.o: $(SRC_DIR)/%.cpp | $(BUILD_DIR)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c -o $@ $<

$(BUILD_DIR):
	mkdir -p $(BUILD_DIR)

clean:
	rm -rf $(BUILD_DIR) $(BIN) thread_serv.log

run: $(BIN)
	./$(BIN)

# build with debug symbols and no optimization
debug: CXXFLAGS := -std=c++17 -Wall -Wextra -Wpedantic -g -O0 -pthread -DDEBUG
debug: clean all
