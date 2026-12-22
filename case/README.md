# Printable desk case

A two-part case for the dual-USB ESP32-2432S028R. The screen leans back 25 degrees and
the USB cable leaves on the right.

![Case on a desk](desk.jpg)

**The model is checked against the published board dimensions, but not yet on a real
board.** Print the gauge first.

| Order | File | Bambu P1S, PLA | Prusa XL, PLA |
| --- | --- | --- | --- |
| 1 | `fit-gauge.stl` | 4 g, 19 min | 4 g, 49 min |
| 2 | `front.stl` | 20 g, 40 min | 20 g, 1 h 33 min |
| 3 | `rear.stl` | 37 g, 1 h 11 min | 38 g, 2 h 29 min |

The files already lie the right way on the bed. 0.4 mm nozzle, 0.2 mm layers, 3 walls,
15% infill, no supports. You need 4 x M2.5 x 6 screws for the board and 2 x M3 x 8 for
the case. Four 10 mm stick-on feet fit into the recesses below.

With the gauge, check that the four holes meet the posts, the board does not rock, the
whole picture is visible and your cable clicks in fully. Then screw the board to the
front, hook the rear part under the top edge, swing it shut and fit the two M3 screws
from below.

The opening also fits the older board with one micro-USB port. That board needs the
ILI9341 driver, see `src/display/lgfx_cyd.hpp`.
