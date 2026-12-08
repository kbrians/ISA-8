CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra

all: misa8sim misa8asm

misa8sim: src/misa8sim.cpp src/isa.h
	$(CXX) $(CXXFLAGS) -o $@ src/misa8sim.cpp

misa8asm: src/misa8asm.cpp src/isa.h
	$(CXX) $(CXXFLAGS) -o $@ src/misa8asm.cpp

test: all
	./run_all.sh
	./tests/random_test.sh

clean:
	rm -f misa8sim misa8asm
