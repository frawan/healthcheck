# Panel case (3D print)

Two parts, PLA, white or a light colour (so the RGB light glows through):

| File | Print it | Size |
|---|---|---|
| `panel_case_front.stl` | face down, as the file is | 104 × 64.9 × 44 mm |
| `panel_case_back.stl` | outside face down, as the file is | 98.8 × 57.2 × 8.7 mm |

Supports only under the 4 small feet. About 45–60 g of PLA in total.

Inside: the 3.5" screen screws to 4 posts (4 × M3 × 5 mm), touch pads under the thin top,
ESP32 on the back cover with its USB-C at the left side, 28 mm speaker and DFPlayer Mini on
the back cover, front RGB LED on the floor shining down. The back cover is held by
2 × M2.5 × 8 mm screws from the sides.

`model.py` makes both files (Python, `pip install manifold3d trimesh`). Sizes are at the top.
The first print is a test fit; adjust the numbers there if anything is tight.
