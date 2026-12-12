CXX      ?= g++
CXXFLAGS ?= -O3 -march=native -flto -std=c++17 -Wall -Wextra -DNDEBUG
LDFLAGS  ?= -pthread -flto

SRC  := $(wildcard src/*.cpp)
HDR  := $(wildcard src/*.h)
EXE  := xeque

$(EXE): $(SRC) $(HDR)
	$(CXX) $(CXXFLAGS) -o $@ $(SRC) $(LDFLAGS)

debug: CXXFLAGS = -O1 -g -std=c++17 -Wall -Wextra -fsanitize=address,undefined
debug: LDFLAGS = -pthread -fsanitize=address,undefined
debug: $(SRC) $(HDR)
	$(CXX) $(CXXFLAGS) -o $(EXE)-debug $(SRC) $(LDFLAGS)

test: $(EXE)
	./$(EXE) test

bench: $(EXE)
	./$(EXE) bench 10

clean:
	rm -f $(EXE) $(EXE)-debug

.PHONY: test bench clean debug
