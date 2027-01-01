# Color management

The [TinyMFP renderer](../../main/qpdl.c) handles black halftoning and
color separation independently. Both settings carry the label E.

## Black halftoning

The black screen uses two 45-degree clusters in a repeating 8 × 8 tile.
Each threshold controls both bits of a dot. Testing the bits separately
produced intermediate patterns in highlights. The tile also accounts for
the difference between a 10% chart patch rounded to 26 and a CUPS gray
value that gives a black density of 25.

## Color separation

After black generation, separation E redistributes chromatic density
in two regions.

- When green exceeds both red and blue, move magenta to yellow by up to
  `G - max(R,B)`, bounded by the available magenta and yellow headroom.
- When red and blue both exceed green, move yellow to cyan. Scale
  `min(R,B) - G` by 1/8 in shadows (maximum channel at most 64), rising
  linearly to 3/8 at 160 and above. This limits darkening in violet shadows.

The three chromatic planes use phase-shifted Bayer screens. The black
screen has its own thresholds.

## Regression checks

[The exhaustive test](../../tests/separation_e.c) evaluates all 16,777,216
8-bit RGB inputs. Compared with the baseline separation D, E preserves
K and the sum of C, M and Y before screening. Neutral grays stay on K alone. These invariants do
not predict physical toner consumption. For changes to the screens,
print matching neutral ramps and green and violet patches side by side.
Compare adjacent patches within the same scan. Paper and scanner response
affect the measured RGB values, so they cannot serve as absolute references.
