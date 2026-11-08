UNAME_S := $(shell uname -s)

ifeq ($(origin CXX),default)
	ifeq ($(UNAME_S),Darwin)
		CXX = clang++
	else
		CXX = g++
	endif
endif

COMMON_FLAGS = -O3 -fstack-protector-all -g -W -Wall -Wextra -Wunused -Wcast-align -Werror -pedantic -pedantic-errors -Wfloat-equal -Wpointer-arith -Wformat-security -Wmissing-format-attribute -Wformat=1 -Wwrite-strings -Wcast-align -Wno-long-long -Woverloaded-virtual -Wnon-virtual-dtor -Wcast-qual -pthread

ifeq ($(UNAME_S),Darwin)
	# Apple Clang uses -Wformat; SSE math and suggest-attribute are GCC-specific.
	CXXFLAGS ?= -std=c++17 $(filter-out -Wformat=1,$(COMMON_FLAGS)) -Wformat
	FPFLAGS = -ffp-model=strict -ffp-contract=off
else
	CXXFLAGS ?= -std=c++17 $(COMMON_FLAGS) -mfpmath=sse -Wno-suggest-attribute=format
	FPFLAGS = -ftrapping-math -frounding-math -ffp-contract=off
endif

a.out: main.cpp Makefile
	$(CXX) $(CXXFLAGS) $(FPFLAGS) main.cpp -o ./a.out

zip:
	zip Korenev_ID.zip *.cpp *.h Makefile

clean:
	rm -f ./a.out Korenev_ID.zip