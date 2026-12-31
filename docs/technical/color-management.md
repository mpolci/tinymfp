# Color management

The current settings were selected by comparing printed A4 sheets on
one CLP-365. Scans helped compare adjacent patches on the same sheet.
The scanner RGB values include paper, lighting and scanner response.
They are unsuitable as absolute measurements of the source colors.

## Two independent choices named E

**Black screen E** uses two 45-degree clusters in a repeating 8 × 8 tile.
Each threshold controls both bits of a dot. Testing the bits separately
produced intermediate patterns in highlights. The tile also accounts for
the difference between a 10% chart patch rounded to 26 and a CUPS gray
value that gives a black density of 25.

**Color separation E** starts from separation D. After black generation,
it redistributes chromatic density in two regions.

- When green exceeds both red and blue, move magenta to yellow by up to
  `G - max(R,B)`, bounded by the available magenta and yellow headroom.
- When red and blue both exceed green, move yellow to cyan. Scale
  `min(R,B) - G` by 1/8 in shadows (maximum channel at most 64), rising
  linearly to 3/8 at 160 and above. This limits darkening in violet shadows.

The three chromatic planes use phase-shifted Bayer screens. The black
screen has its own thresholds. See [the rendering code](../../main/qpdl.c).

## Regression checks

[The exhaustive test](../../tests/separation_e.c) evaluates all 16,777,216
8-bit RGB inputs. Compared with D, E preserves K and the sum of C, M and
Y before screening. Neutral grays stay on K alone. These invariants do
not predict physical toner consumption. For changes to the screens,
print matching neutral ramps and green and violet patches side by side.
