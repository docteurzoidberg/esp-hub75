# Host test of the GDMA backend's drawing, see bitplane_test.cpp. make check: build and run it, for each bit depth (a
# choice made at compile time).
LIB := ../../components/hub75
DEPTHS := 4 6 8 9 10 11 12
TESTS := $(DEPTHS:%=bitplane_test_%)
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -isystem stubs -isystem $(LIB)/include -isystem $(LIB)/src

bitplane_test_%: bitplane_test.cpp reference_draw.h target.h $(LIB)/src/platforms/gdma/gdma_frame_writer.h
	$(CXX) $(CXXFLAGS) -DHUB75_BIT_DEPTH=$* -o $@ bitplane_test.cpp

check: $(TESTS)
	set -e; for test in $(TESTS); do ./$$test; done

clean:
	rm -f $(TESTS)

.PHONY: check clean
