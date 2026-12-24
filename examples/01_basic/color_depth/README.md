# Color Depth Example

Measures the grey levels a configuration really gives, on the board itself, then shows pictures that make missing levels
visible. No network, no tool on the computer: the results come out of the serial port.

## What It Does

1. **Measures** (ESP32-S3 only), at five brightnesses. An RMT receiver listens to the OE pin while the panel runs:
   nothing to wire, the pin is read back inside the chip. It prints:
   - the refresh rate;
   - how long each bit lights a pixel in a refresh, and its share of the top bit, which should halve at each bit down;
   - the number of levels left of the 256 input values, once these times are applied to the driver's gamma table.
2. **Shows** four pictures in a loop, 10 seconds each: ramps from 0 to 255, ramps from 0 to 63, a sunset, dim lights. It
   prints the time `draw_pixels()` takes.

The light itself is not measured: that takes a light meter or a camera with a manual exposure.

## Building

Build it with and without `HUB75_LSB_OE_WEIGHTING`, and compare:

```bash
cd examples/01_basic/color_depth
idf.py set-target esp32s3
idf.py menuconfig          # Board, panel, bit depth; "Color" menu for the OE weighting
idf.py build
idf.py flash monitor
```

## Expected Output

Six 64x32 panels in a chain, 16 MHz, 8 bits, with the weighting (the last line of each brightness is made to be parsed):

```
brightness 46: time each bit is lit in a refresh, share of the top bit (and the share it should have)
  bit  0:     0.50 us  0.00714 (0.00781)  sent once
  bit  1:     1.06 us  0.01518 (0.01562)  sent once
  bit  2:     2.19 us  0.03125 (0.03125)  sent once
  bit  3:     4.38 us  0.06250 (0.06250)
  ...
RESULT depth=8 weighting=1 brightness=46 transition=2 refresh_hz=76.59 levels=174 darker=0
```

Without it, the bits sent once are all lit for as long as the next one, and the same setup has 33 levels.

`darker` counts the input values that come out darker than the one before: it should be 0.
