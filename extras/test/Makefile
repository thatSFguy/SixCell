# Host test for GARSplus. Run `make` in this directory.
CXX      ?= c++
CXXFLAGS ?= -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all
SRC_DIR  := ../../src

garsplus_test: garsplus_test.cpp $(SRC_DIR)/GARSplus.cpp $(SRC_DIR)/GARSplus.h
	$(CXX) $(CXXFLAGS) -I$(SRC_DIR) garsplus_test.cpp $(SRC_DIR)/GARSplus.cpp -o $@ -lm

.PHONY: test clean
test: garsplus_test
	./garsplus_test

clean:
	rm -f garsplus_test

.DEFAULT_GOAL := test
