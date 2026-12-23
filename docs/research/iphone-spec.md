# iPhone Dynamic Island: build sheet (target: the owner's picture)

All values are iPhone points (pt). x/y are from the island's own top-left unless stated. Recommended Windows mapping: 1 pt = 1 DIP, with one global scale factor for the whole sheet (never reflow).

Confidence: **H** = measured at high resolution or two pictures agree within 1 pt. **M** = one source, or only the low-res picture. **L** = weak source, inference or a choice.

## 0. Sources

| key | what |
|---|---|
| OWN | owner's picture `images/2.png`, measured. It is an Apple iOS 16 render of a 430 pt-class phone (inference). Scale: top phone 0.616, middle 0.6295, bottom 0.644 px/pt. 1 px = about 1.6 pt, so about ±1 pt |
| US | `apple-docs/newsroom/ie_island.png`, the same artwork with a US song (images.indianexpress.com/2022/09/Apple-Dynamic-Island.jpg), 1.198 px/pt |
| HR | `pixels/phonearena.png`, high-res Apple still of the player on a 393 pt phone, 4.389 px/pt (m-cdn.phonearena.com/images/articles/394205-image/5.webp, URL per the pixel researcher) |
| DEV1 / DEV2 | real 3x captures, tapsmart.com/wp-content/uploads/2022/09/dynamicisland-01.jpg (compact, two activities) / -02.jpg (player) |
| HIG / TYPO | developer.apple.com/design/human-interface-guidelines/live-activities / typography |
| VID | apple.com/newsroom/videos/iphone-14-pro-3up/large_2x.mp4 |
| KEY | youtube ux6zXguiqxM, Apple keynote Sept 2022 (Apple's animation, not a device) |
| YTa/b/c/d | device footage, youtube ymtRAdfF23c / 70pGhT5a5gk / zc9twRzFnsY / xiSmrqWXSgs, about 30 fps, ±33 ms |
| REC | open-source recreations (other developers' choices, not Apple's) |

## 1. Shared rules

| item | value | source | conf |
|---|---|---|---|
| surface | opaque `#000000`, no blur, no translucency | HIG; DEV2 pixels | H |
| pill ends (idle, compact, minimal) | plain semicircle, radius = height/2 | DEV1, HR fit | H |
| card and cover corners | Apple continuous corner (path in §8). At these sizes a circular arc of the same radius is within about 0.5 pt | fit on HR | H |
| top offset from screen edge | 11.3 pt, centred horizontally, top edge never moves | OWN 11.4-11.7; HR/DEV 11.1-11.3; KEY | H |
| border / shadow when collapsed | none. Optional on dark backgrounds only: 1.6 pt inner keyline `#3E3E3E` | HIG says a keyline exists; width and colour from one compressed beta screenshot (cdn.redmondpie.com/wp-content/uploads/2022/10/gray-border-2.jpg) | L |
| shadow when expanded | soft black, about 25 % darkening at the edge, gone by 15-30 pt. Start with `0 4px 24px rgba(0,0,0,.35)` | HR (25 % at 0.8 pt, about 0 by 12-15 pt); VID (40 % below, 20 % at 11 pt, 0 by 30 pt). Not visible in OWN. CSS values are a choice | L |

## 2. Idle

| element | x, y | w × h | radius | colour | source | conf |
|---|---|---|---|---|---|---|
| pill | screen centre, top 11.3 | **125 × 36.67** | 18.33 | #000 | OWN top phone 125.4 × 36.7; Apple render 124.8 × 37 | H |

## 3. Compact

### 3a. Music playing (pill 193 × 36.67, radius 18.33)

Not in the owner's picture. Measured on DEV1 (393 pt phone). The width on a 430 pt phone was not found.

| element | x | y | w × h | radius | colour | source | conf |
|---|---|---|---|---|---|---|---|
| pill | 0 | 0 | 193 × 36.67 | 18.33 | #000 | DEV1 193.1 × 36.8 | H |
| album art (leading) | 9.4 | 6.6 | 23.4 × 23.4 | 5.7 continuous | cover | DEV1 | H |
| wave box (trailing) | 162.9 | centre y 18.33 | 20.6 wide, max about 18 high | - | from cover | DEV1 (right inset 9.7) | H |
| 6 bars | 162.9 + i × 3.67 | centred | 2.33 × h | 1.17 | from cover | DEV1 | H |

Frame used in the test: h = 7.7, 10.3, 14.7, 16.7, 16.7, 14.3. Minimum h = width (a dot).
Paused: the 6 bars become dots, about 2 pt, grey `#787878` (9to5mac.com/wp-content/uploads/sites/6/2022/11/iphone-14-pro-dynamic-island.jpg, 16.2 beta image, M).

### 3b. Phone call, as in the owner's middle phone (pill 238 × 36.67)

| element | x | y | w × h | font | colour | source | conf |
|---|---|---|---|---|---|---|---|
| pill | 0 | 0 | 238 × 36.67, r 18.33 | - | #000 | OWN 238 × 36.6; VID about 237 | H |
| handset glyph | 10.3 | 11.7 | 11.1 × 13.2 | - | #30D158 | OWN; VID 11.3 × 14. Colour: classic iOS green, noahgilmore.com/blog/dark-mode-uicolor-compatibility | M |
| time "0:08" | ink 26.4 to 55.8 | baseline 23.4 (digits 11.9-23.6) | about 29.4 wide | 15 semibold, tabular. Inter: 14.53, 600, letter-spacing -0.4 | #30D158 | OWN; VID digit height 10.7 | M |
| wave, 14 bars | 182.3 + i × 3.33 | centre y 18.3 | 2 × h; box 45.3 wide, h 2.7-22 | - | gradient green → orange `#FF9F0A` | VID bar geometry and range; OWN box 182-228 | M |

### 3c. Charging, as in the owner's top phone (pill 125 × 36.67)

"100%" ink x 24.5-62.8, y 10-23.6, white (size and weight not resolvable). Battery x 66.7-106.9, y 8.5-25.7, `#4CDA64`. All OWN, M/L (the text is about 8 px tall in the picture).

### 3d. Other activities (width only)

AirPods about 193.5 pt, voice memo about 215 pt, height 36.67 (media.idownloadblog.com/wp-content/uploads/2022/09/dynamic-island.jpg, scale assumed, L). Documented slot each side of the camera: 52.33 × 36.67 on 393 pt phones, 62.33 × 36.67 on 430 pt (HIG, H).

## 4. Expanded now-playing player (owner's bottom phone)

Card **408 × 200.5**, radius **44** continuous, `#000`. Screen position: centred, top 11.3.

| element | x | y | w × h | radius | style | source | conf |
|---|---|---|---|---|---|---|---|
| album art | 24 | 24 | 64.7 × 64.7 | 16 continuous | cover | OWN 24.0-88.7; US 24.5-88.5; HR 23.8-88.5 | H |
| title | text origin 105.3 (ink starts 106.8) | baseline 51.8 (cap top 39.8) | column to x 340 (234.7 wide) | - | 17 semibold `#FFFFFF`, one line | OWN; HR cap 12.0 = 17 pt SF; HR baseline 52.1 | H (size), M (weight) |
| artist | 105.3 (ink 106.8) | baseline 70.8 (cap top 59) | same column | - | 17 regular `#808080`, one line | OWN 70.8; HR 71.1, colour 128 | H |
| text cut | fade from x 332 to 340, **no ellipsis** | | | | alpha gradient | OWN ink ends at 337-338; fade width 8 is a choice (device marquee 5-8 pt) | M (position), L (width) |
| wave box | 354.4 to 380.4 (right margin 27.6) | centre y 39.7 | 26 × up to 33 | - | colour from cover | OWN; US 354.1-379.7, cy 39.9; HR max height 32.7 | H |
| 6 bars | 354.4 + i × 4.667 | centred on 39.7 | 2.667 × h | 1.333 | OWN colours: vertical, pale tan (195,170,143) top to deep orange (154,83,24) bottom | HR, US, DEV2 pitch 4.59-4.67 | H |
| elapsed | left origin 24 (ink 24.7-48.9) | baseline 117.2, centre 112.9 | about 24 wide | - | 12 regular tabular `#808080` | OWN; HR digit height 8.47 = 12 pt | H |
| remaining "-1:32" | right-aligned at 383 (ink 354.7-382.4) | baseline 117.2 | about 28 wide | - | same | OWN, US | H |
| progress track | 60.5 | 109.6 | 282.5 × 6.7 | 3.35 | `#333333` | OWN 60.6-343; HR right margin 65.8; HR colour (53,50,53) | H |
| progress fill | 60.5 | 109.6 | 282.5 × fraction | clipped by track, **flat leading edge, no knob** | `#FFFFFF` | OWN, DEV2 | H |
| previous | 107 | 147.7 | 34 × 19.4 (centre 124, 157.4) | §7 | `#FFFFFF` | OWN cx 123.8; US 123.8 | H |
| pause | 192.65 | 142.2 | 22.7 × 30.4 (centre 204, 157.4) | §7 | `#FFFFFF` | OWN 192.5-215.3 × 142-172.3; HR | H |
| next | 267 | 147.7 | 34 × 19.4 (centre 284, 157.4) | §7 | `#FFFFFF` | OWN cx 283.8; US 283.8 | H |
| AirPlay | 353.3 | 147 | 23.1 × 22.5 (arc centre 364.8, 158.6) | §7 | `#FFFFFF` | OWN cx 364.9; US 364.6; HR geometry | H |

In the frame tested, wave h = 10.6, 20.9, 14.8, 8.7, 13.6, 8.6 and progress fraction = 0.66.

Narrower 393 pt variant, only if asked: card 370.5 × 201.6, same left-anchored values and right margins, previous/next at centre ∓75.5 (HR).

## 5. Minimal (two activities)

On iOS the camera zone stays centred: the attached pill's right edge sits where the idle pill's does (+62.5 from screen centre), its content sticks out to the left, and the circle follows on the right.

| element | value | source | conf |
|---|---|---|---|
| attached pill | about 166 × 36.67, r 18.33 (width depends on content); leading content inset about 9.5 | DEV1 166.5 (that strip's pill is 39 pt tall, normalised to 36.67); KEY 160 | M |
| gap | **7.5** | DEV1 7.2-7.9. Disagrees: KEY 6, YTa 10, HIG diagram 13 | M |
| detached circle | **36.67 × 36.67**, r 18.33, same top | HIG allows 36.67-45 wide; KEY 37. DEV1 shows a 45-wide oval for album art | H (range), M (choice) |
| album art inside | 22 × 22, centred | DEV1 21.9 | M |
| art corner radius | not measured; 5.5 keeps the compact ratio | inference | L |

Windows has no camera, so centring the pair is a free choice.

## 6. Motion

Springs have mass 1: stiffness = (2π / response)², damping = 4π × ζ / response.

| transition | response / ζ | stiffness / damping | source | conf |
|---|---|---|---|---|
| compact → expanded | 0.53 s / 0.76 (width and height together, overshoot 2.5 % at about 470 ms, settled 670 ms) | 140 / 18 | KEY t=4366 s | H |
| idle → compact | 0.52 / 0.73 (+3.7 %) | 146 / 17.6 | KEY | H |
| compact → idle | 0.52 / 0.94 (no overshoot, about 450 ms) | 146 / 22.7 | KEY | H |
| expanded → compact | 0.38 / 0.98 | 273 / 32.4 | YTa, a call, not music | M |
| activity arrives (banner) | 0.385 / 0.75 device, 0.515 / 0.73 keynote | 266 / 24 (device) | YTa / KEY | M |

The owner's picture cannot decide motion. KEY is chosen for expansion because it is Apple's own, from the same launch as the picture. A real long press is faster (57 % at 33 ms, 95 % at 133 ms, about 101 % at 200 ms, YTc, M) after a 200 ms press swell of +13 to +25 % in height (L). If KEY feels slow, use response 0.38, the device value measured on other transitions.

| content / effect | timing | source | conf |
|---|---|---|---|
| expand: art and wave | same elements, travel and scale with the card (art 23.4 → 64.7 anchored top-left, wave anchored top-right) | KEY | H |
| expand: title, bar, controls | hidden until 200 ms; 80 % by 270 ms (title), bar 88 % by 370 ms; sharp by 430 ms; blurred → sharp, scale 0.8 → 1 | KEY | M |
| blur amount | not measured; 10 px is what DynamicNotchKit uses | REC github.com/MrKai77/DynamicNotchKit | L |
| collapse content | expanded content blurs out in 100 ms; compact content in from 133 ms, sharp by 230 ms | KEY | M |
| text on a device expand | sharp about 170-200 ms after the pop | YTc | M |
| wave while playing | bars independent, change every 1-2 frames; rise up to 3.6 pt per 33 ms, fall about half that; centre bars tallest, ends smallest. Relative medians bar1-6: .63 .38 .81 .58 .47 .16 | YTa | M |
| wave on pause | shrink to dim dots in 350 ms | YTb (expanded player) | M |
| wave on resume | starts 250 ms after release, full in 200-250 ms | YTb | M |
| art on pause (expanded) | scale 0.78, brightness 44 %, about 200 ms, no overshoot; reverse on resume (≤3 % overshoot) | YTb | H |
| play/pause swap | old glyph shrinks to 30 % and fades in 100 ms; new grows from 30-60 %, peaks 106-109 % at 230 ms, rests by 400-600 ms. Reacts on release | YTb | M |
| scrubbing | bar 7 → about 12 pt, time labels full white, back in 200 ms | YTd | L |
| long title | waits 2.8 s, scrolls left at 31 pt/s, second copy after 28 pt, edge fade 5-8 pt | YTc | M (delay), L (gap, fade) |
| split into two | neck thins from 96 % to 19 % of pill height over about 300 ms, snaps at 300-330 ms; circle starts stretched (×1.13), settled by 1.4 s; new icon sharp by 200 ms | KEY t=4433 s | H |
| any one animation | at most 2 s | HIG | H |

Split neck (metaball): v = 0.5, handleLenRate = 2.4, maxDist = r1 + 2.5 r2; skip if d > maxDist or d ≤ |r1 − r2| (varun.ca/writing/metaballs, not Apple's, M). Working copy: `windows-repro/metaball.py`.

## 7. Icons (own geometry; do not ship SF Symbols or SF Pro)

SF Symbols and SF Pro are licensed for Apple platforms only (apple.com/legal/sla/docs/xcode.pdf §2.10; developer.apple.com/fonts).

- **Pause** (box 22.7 × 30.4, centre cx): two rects 9 × 30.4, r 2.13, at x = cx − 11.35 and cx + 2.35. Fit on HR, H.
- **Next / previous** (box 34 × 19.4): two identical rounded triangles side by side, each visibly 17 × 19.4. Sharp vertices for a right-pointing one occupying [L, L+17]: base (L, cy ∓ 11.29), tip (L + 19.03, cy); corner radius 2.11. Previous is the mirror. Fit on HR, H.
- **AirPlay** (arc centre cx, cy): three arcs, stroke 1.5, mid radius 10.8 / 7.5 / 4.2, open at the bottom, ending 45° / 43° / 40.5° below horizontal; triangle apex (cx, cy + 2.6), base (cx ± 7.2, cy + 10.9). From HR, H.
- **Play** (not in the picture): box 26 × 28.86 path `M0 3 A3 3 0 0 1 4.489 .395 L24.489 11.825 A3 3 0 0 1 24.489 17.035 L4.489 28.465 A3 3 0 0 1 0 25.86 Z`, scaled 1.086 to match the pause height, centred on the pause centre. `windows-repro/icons.py`, not overlaid here, M.
- **Handset**: any own-drawn filled handset in the box of §3b.

## 8. Font and corner path

**Font:** Inter variable (SIL OFL 1.1). The copy in `assets/fonts` came after this sheet; the test below did not use it. `font-size = 0.968 × pt`, set `opsz` explicitly = max(14, pt), weight 600 / 400, `tabular-nums` on times.

| use | iOS pt / weight / tracking (TYPO) | Inter px / weight / letter-spacing |
|---|---|---|
| title | 17 / 600 / -0.43 | 16.46 / 600 / +0.1 (0 used in test) |
| artist | 17 / 400 / -0.43 | 16.46 / 400 / 0 |
| times | 12 / 400 / 0 | 11.62 / 400 / 0; minus sign letter-spacing -1.6 |
| call time | 15 / 600 / -0.23 | 14.53 / 600 / -0.4 |

Apple does not say which text styles the player uses: sizes come from cap and digit heights. Fallback without a download: Segoe UI Variable Text (installed; about 7 % narrower, `windows-repro/font_compare.png`).

**Continuous corner**, one corner in units of R (x = distance from the side edge, y = from the top edge), source paintcodeapp.com/news/code-for-ios-7-rounded-rectangles:
`M(1.52866483,0) C(1.08849323,0)(.86840689,0)(.66993427,.065496) L(.63149399,.074911) C(.37282392,.16905899)(.16906013,.37282401)(.07491176,.63149399) L(.065496,.66993427) C(0,.86840701)(0,1.08849299)(0,1.52866483)`
Mirror for the other corners. Needs w, h ≥ 3.06 R (R 44 needs 134.5). Working code: `reconcile/gen.py` → `cont_rect`.

## 9. Overlay test

`reconcile/gen.py` draws §2-§4 as SVG; headless Edge renders it at 8x and it is box-downsampled to the picture's scale. `run.py`, `run2.py`, `run3.py` measure the same 50 % edges on picture and render (0.4 px blur on the render). Offset = render − picture.

| overlay | edges | over 1 pt | worst |
|---|---|---|---|
| `overlay_expanded.png` / `edges_expanded.png` (owner's bottom phone) | 81 | 0 | 0.73 (card right edge) |
| `overlay_compact.png` / `edges_compact.png` (owner's middle and top phones) | 36 | 0 | 0.89 (call time right edge) |
| `overlay_music_tapsmart01.png` (compact music on DEV1) | 40 | 0 | 0.32 |

Read this as a consistency check, not independent proof: the values were tuned on the same pictures (wave heights and progress were copied from the frame). Independent agreement is that US and HR match OWN within about 1 pt on art, baselines, bar, icons and wave.

Not covered: text beyond the first letter and the cut point (placeholder strings); glyph interiors; minimal and motion (no overlay). The test used the Inter 18 pt Regular/Medium files already on this PC inside another app's folder, with a 0.25 px stroke for semibold. Do not depend on that path; re-run with the shipped variable font by changing the two `url()` paths in `gen.py`.

Corrections made during the test: title baseline 52 → 51.8; artist 71 → 70.8; bar right end 342.2 → 343; text cut 339 → 340; minus sign tightened by 1.6; call time tightened by 0.4 and baseline 23.6 → 23.4.

## 10. Disagreements settled

| item | reported | used | why |
|---|---|---|---|
| player size | 371 × 182; 408 × 199; 408 × 200.5; 370.5 × 201.8 (393 pt device) | 408 × 200.5 | OWN is a 430 pt phone. The 371 × 182 set (and its art 60, bar 257, pause 20.5 × 27) assumed 393: multiply by 1.1 |
| card radius | 39-48 | 44 | diagonal inset: OWN 42.2-43.8, HR 43.4-43.8 |
| art | 60 r16; 66; 67.7 r17 | 64.7 r16 | OWN, US, HR |
| time size | 11; 12-13 | 12 | HR digit height |
| wave | pitch 4.2-5; cy 36 to 48.8 | 4.667; cy 39.7 | OWN picture; the device capture sits lower (48.8) |
| previous/next offset | ±70; ±75.5; ±80 | ±80 | OWN |
| fill, AirPlay colour | grey (device) / white | white | OWN |
| compact wave max height | 13 (YTa); 16.7-18 (DEV1) | about 18 | sharp 3x capture |
| compact music width | 187.5-193; 230 (old docs) | 193 | real capture |

## 11. Unknown

See also the L rows above.

- Fonts, weights and tracking Apple really uses in the player.
- Width of compact music on a 430 pt phone.
- Title fade width.
- How the wave maps audio to bars, and whether the device music wave follows the sound (not verified by any measurement).
- Music player collapse timing; merge (circle rejoining the pill).
- Blur radius; press highlight and skip-glyph animation.
- Keyline width/colour; shadow parameters.
- Player layout on iOS 17-27 and on 402 pt phones.
- Hover, a 4 px slim state and a notification spark have no iPhone equivalent: nothing to copy.
