.PHONY:	clean docs format all test

CPP = g++ -pedantic -Wall -std=c++20 -O3 -g
HEADERS = src/parse.hpp src/trusted.hpp src/packages.hpp \
	src/cli.hpp src/inference.hpp

OBJECTS = $(HEADERS:.hpp=.o)

all:	$(OBJECTS) verily.out hark.out verily.o hark.o

install:	verily.out hark.out
	echo 'y' | ./hark.out --purge
	./hark.out --add-local-version .
	./hark.out --add-local std
	./hark.out --set-version `./hark.out --version`

%.out:	%.o $(OBJECTS)
	$(CPP) -o $@ $^

%.o:	%.cpp $(HEADERS)
	$(CPP) -c -o $@ $<

format:
	find . -type f \( -iname "*.cpp" -or -iname "*.hpp" \) \
		-exec clang-format -i "{}" \;

clean:
	find . \( -iname "*.o" -or -iname "*.out" -or -iname \
		"*.verily.*" -or -iname "*.log" \) -exec rm -rf "{}" \;
	rm -rf latex/

docs:
	doxygen -q
	$(MAKE) -C latex
	cp latex/refman.pdf refman.pdf
