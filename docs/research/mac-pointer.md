# The Mac's "shake to locate" pointer: measured numbers

× = times the user's own normal pointer. Shape units: box 100 high (white edge's tip to lowest corner), tip 0,0, x right, y down.
Sure: H high, M medium, L low. Letters are the sources at the end.

| What | Number | Sure | From |
|---|---|---|---|
| First thing seen | 1× jumps to 3.0× in one frame (≤17 ms), no in-between size | H | A (3.01), B (3.05) |
| More shaking | +0.5× one frame after each further change of direction: 3, 3.5, 4, 4.5, 5 | H | A |
| Largest | 5.0×, held as long as the shaking goes on (seen for 3 s) | H | A (5.02), B (5.1) |
| First reaction to largest | 0.28–0.37 s of unbroken shaking (4 turns, so the shake's pace sets it) | M | A, B |
| Growth curve | none: hard steps. A pause drops it some steps, the next turns add them back | M | A |
| Stays large after shaking | hardly: shrinking starts 0.10–0.25 s after the last turn (0.03–0.15 s after rest) | M | A, B |
| Shrinking, largest to normal | 0.07–0.08 s (A, 60 fps); 0.17 s (B, 30 fps) | M | A, B |
| Shrink curve, per 60 Hz frame | 4.5 → 3.5 → 2.5 → 2.0 → 1.5 → 1.0× (fastest first) | M | A |
| Turns before first reaction | 5–6, over 0.40–0.50 s, one turn every 0.07–0.13 s | L | A, 3 shakes |
| Swing in those shakes | 200–1000 px on a 1920 px wide capture, about 1.5–6 screen widths a second | L | A |
| Path ÷ box diagonal (last 1 s) at first reaction | 2.9, 4.1, 4.1 | L | A |
| Smallest or slowest shake that sets it off | not found (the recordings only show hard shaking) | | |
| Height : width | 100 : 63.7 | H | B, C, D |
| Edges | left vertical; right 45°; wing underside level; lower left 45° | H | B, C, D |
| Tail | 22° from vertical; 21.3 wide (black 10.9); sides 30 (right), 32 (left); end square to it | H | B, C, D |
| White edge | 5.5 thick; 6.4 across the tail's end | M | B, C, D |
| Shadow | black, opacity 0.31, offset x 0, y 6.1, Gaussian sigma 4.1 | M | B, 12 frames |
| Point that stays put while the size changes | 0, 9 (below the white tip, not on it) | M | A, 2 shrinks |

The "L" trigger rows are what did set it off, not the least that does. Once large, smaller swings (20–70 px) kept it at 5× (A, L).

## Shape (average of three versions, each within 0.7 of it)

Outer (white) polygon, clockwise from the tip:
`0,0  63.7,63.7  38.3,63.6  49.7,91.6  30.1,100  17.6,70.7  0,87.6`

Inner (black) polygon, same order:
`5.3,13.0  50.2,57.9  29.9,57.9  42.4,87.7  32.4,92.0  19.3,60.9  5.3,74.4`

Corners are sharp. Black fill, white edge, soft shadow under it.

## Newer macOS

- El Capitan (2015), Big Sur (2021) and Ventura: the same shape (C, B, D).
- macOS 26 Tahoe redrew the arrow with rounded corners and a rounded tail end (E). Proportions not measured. M-L.

## Open rebuilds (read for their numbers only; GPL code must not be copied into the program)

KDE KWin `shakecursor`, GPL-2.0-or-later (invent.kde.org/plasma/kwin, src/plugins/shakecursor)
- Window 1000 ms. Hit when path ÷ diagonal of the path's box > 4, diagonal ≥ 100 px. History cleared after a hit.
- Samples going the same way are merged (1 px tolerance). Reset while a button is down or on a warp; off while the pointer is confined.
- First hit 3×, each further hit +1× (no cap). 200 ms InOutCubic per change. Back to 1× 2000 ms after the last hit.

PowerToys Find My Mouse, MIT (FindMyMouse.cpp `DetectShake`; shows a spotlight, not a bigger pointer)
- Window 1000 ms. Path ≥ 1000 (raw input mouse counts, not screen pixels) and path ÷ diagonal > 4.0 (factor 400 %).
- Checked at each change of direction; same-direction moves merged; history cleared on a hit; a button press stops it.

GNOME Jiggle (github.com/jeffchannell/jiggle), GPL-2.0
- Window 500 ms. Turning angles add up to > 500° and one step between two samples > 180 px (default).
- Sampled every 10 ms. 3× the system pointer. Grow 35 steps easeOutQuad, shrink 25 easeInQuad (at most 0.35 s and 0.25 s: a step every 10 ms or oftener).

hypr-dynamic-cursors, MIT (github.com/VirtCode/hypr-dynamic-cursors, src/other/Shake.cpp)
- Window 1 s. path ÷ diagonal > 6, diagonal > 100 px. Starts at 4×, +4× a second while shaking, no limit by default.
- Stays 2000 ms after the shaking. 400 ms bezier (0.22,1) (0.36,1).

## Sources and method

- A: youtube.com/watch?v=g4GKoPLDI-c (DragoNate, 2021): OBS screen capture, 1080p 60 fps, Big Sur era. Picture stretched 1.11 sideways; corrected.
- B: youtube.com/watch?v=U5n-JE7r_8g (Show Me on Mac, 2021): Big Sur, 4K 30 fps, from 0:42. The editor zooms slowly (1.00–1.18); measured and divided out. Pointer size slider one step above normal.
- C: youtube.com/watch?v=qIKdySpm4Qg (MacXeon, 2015): El Capitan, 1080p, 0:07. Shape only.
- D: youtube.com/watch?v=2jl-aW0nnt8 (Apple Explained, 2023): the System Settings recording at 1:48, 4K. Shape only. Its opening arrow (tail 28°) is a drawn animation, not used.
- E: youtube.com/watch?v=JeY3-uzUfsk (macOS 26, blurry view); reddit.com/r/mac/comments/1l8azzz (search excerpt only).
- Apple (support.apple.com/guide/mac-help/mchlp2920) says only that a quick move makes the pointer larger. No numbers from Apple; none measured by others found.
- Sizes: the outline fitted to each frame's pixels. Vertices: sub-pixel line fits along each edge (residual about 0.1 px). Shadow: darkening against the same wallpaper one frame away.
- Limit: these are screen recordings, not the glass. Both timing sources are one macOS generation.
