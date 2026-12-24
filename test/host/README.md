# Host tests

## The GDMA drawing

Draws whole frames with `GdmaFrameWriter` (`gdma_frame_writer.h`, the path `draw_pixels` takes for a whole frame) and
with the GDMA backend's `draw_pixels` pixel loop of v0.4.0 (`reference_draw.h`, copied verbatim from `gdma_dma.cpp` by
`make_reference.py`), from the same buffers full of pseudo-random control bits, over panel geometries, layouts, scan
wirings, rotations, pixel formats and images: 256 frames. The writer's bytes must be the loop's, all of them. The CI
runs `make check` (`.github/workflows/host-test.yml`).

```sh
make check     # build and run
```

`make_reference.py` writes `reference_draw.h` again: only on the release it stands for (v0.4.0), since
`draw_pixels` now takes the writer's path for a whole frame. `stubs/` stands in for the few ESP-IDF headers the drawing
code includes.

## The OE weighting of the lowest bits

`bcm_oe_test.cpp` feeds a model of a panel (shift register, latch, OE) with the bit planes in the order of the DMA
descriptors, and counts how long each bit is lit with `HUB75_LSB_OE_WEIGHTING` (`bcm_oe.h`), at every brightness, for
several bit depths, transitions, widths and latch blankings. Each bit must be lit in proportion to its weight, to half a
pixel clock, and a greater value must never be darker. `make check` runs it too.
