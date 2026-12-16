# Host test for SixCell. Run `make` in this directory.
CXX      ?= c++
CXXFLAGS ?= -O1 -g -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all
SRC_DIR  := ../../src

sixcell_test: sixcell_test.cpp $(SRC_DIR)/SixCell.cpp $(SRC_DIR)/SixCell.h
	$(CXX) $(CXXFLAGS) -I$(SRC_DIR) sixcell_test.cpp $(SRC_DIR)/SixCell.cpp -o $@ -lm

.PHONY: test s2check clean
test: sixcell_test
	./sixcell_test

# Also compare with Google's S2 library: needs `pip install s2geometry`
PYTHON ?= python3
s2check: sixcell_test
	$(PYTHON) s2_reference.py > s2_reference.txt
	./sixcell_test s2_reference.txt

clean:
	rm -f sixcell_test s2_reference.txt

.DEFAULT_GOAL := test
