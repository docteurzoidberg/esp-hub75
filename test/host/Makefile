# Host tests: the GDMA backend's drawing (bitplane_test.cpp), the OE weighting of the lowest bits (bcm_oe_test.cpp).
# make check: build and run them.
LIB := ../../components/hub75
CXXFLAGS := -std=c++20 -O2 -Wall -Wextra -isystem stubs -isystem $(LIB)/include -isystem $(LIB)/src

bitplane_test: bitplane_test.cpp reference_draw.h target.h $(LIB)/src/platforms/gdma/gdma_frame_writer.h
	$(CXX) $(CXXFLAGS) -o $@ bitplane_test.cpp

bcm_oe_test: bcm_oe_test.cpp $(LIB)/src/platforms/bcm_oe.h $(LIB)/src/color/color_lut.h
	$(CXX) $(CXXFLAGS) -o $@ bcm_oe_test.cpp

check: bitplane_test bcm_oe_test
	./bitplane_test
	./bcm_oe_test

clean:
	rm -f bitplane_test bcm_oe_test

.PHONY: check clean
