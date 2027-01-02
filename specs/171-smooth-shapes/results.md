# Results

2027-01-02, x86-64 build.

- **SC-001**: met. `fill_round_rect` and `fill_polygon` give the same pixels as the plain vo version in `tests/cases/library/window_reference.vo` on 100 inputs each
  there and 900 more in `tests/window_seeds.py`. Five deliberate faults in the C (rounding, which end of an edge counts, the last pixel's cover) each make a
  test fail. Two of them did so only after discs of each size from 1 to 23 and corners exactly at the sampled heights were added.
- **SC-002**: met. 64 blocks of 50 by 50 with radius 8: 0.25 to 0.30 ms, against 0.33 to 0.51 ms with voblast's rows of `fill_rect` (the machine was not
  idle). 64 turned squares as polygons take 0.56 to 0.63 ms.
- **FR-004**: the note's example gives one error (it was four here), and its fix checks and runs.

## Limits kept

- **Two shapes that share a slanted edge show a faint line between them**: each covers its pixels in part, and two halves blended are three quarters. Draw them as one
  polygon, or the one below a little larger.
- **Four heights to a row**: an almost level edge has four steps of shade, an almost upright one 256.
- **`draw` takes no angle** (D1). voblast still has its own `rounded` and its rows of sines; its blocks have another color in each row of a corner, which
  `fill_round_rect` does not do.

## Afterwards

voblast reported a board with 688 flying bits at 2.5 ms, where its own strips took 1.5. Each row of a polygon cleared and walked as many columns as the canvas is wide.
It is now only the columns the shape can touch: 688 squares of 8 pixels on a canvas 480 wide take 0.50 ms, before 0.95. The pixels are the same.
