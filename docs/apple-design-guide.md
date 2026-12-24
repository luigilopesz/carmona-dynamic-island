# How to build something that really looks like Apple made it

This guide comes from a finished project: a Dynamic Island for Windows 11 that its owner accepted as "just like the iPhone's". It holds the method, every design choice with its reason, all numbers, the formulas, and where to research more. It stands alone. You do not need the project to use it.

**If you are the Claude reading this:** follow section 1 before you draw anything, take numbers from sections 3 to 6, and do your own research with section 8 for whatever is not in here. Never fill a gap from memory.

How sure a number is: **H** = measured at high resolution, or two sources agree. **M** = one source. **L** = weak source or our own choice. Lengths are iPhone points (pt). We used 1 pt = 1 device-independent pixel.

---

## 1. The method (this mattered more than any single number)

The first mockup was drawn from memory of "how the iPhone looks". The owner rejected it: *"the style is still way too off, I want it JUST LIKE iphones. Do not guess the style, research about it."* The second one was built only from measurements and was approved. The difference was this order of work:

1. **Get the real thing in pictures.** Apple's own press pictures, real device screenshots at 3x, and screen recordings for motion. A drawing by a third party is not a source.
2. **Find the scale of each picture** from something whose size is known (screen width of that phone, the pill's documented height). Write it down as px per pt.
3. **Measure edges, not impressions.** The edge is where the brightness is half way between inside and outside. That gives about a third of a pixel. Measure the same edge in two or three pictures.
4. **Write a spec sheet before any code:** element, x, y, width, height, radius, colour, font, source, how sure. Where sources disagree, list what was reported, what you use and why. Where nothing was found, write "unknown". An honest gap is useful; a guessed number looks like a fact and is never questioned again.
5. **Build a plain mockup from the sheet** (HTML and SVG are enough).
6. **Lay the mockup over the reference and measure the same edges again.** Our limit was 1 pt. Result: 157 edges over three pictures, none off by more than 1 pt, worst 0.89. This shows that the sheet and the drawing agree. It is not independent proof, because the numbers were tuned on the same pictures. The proof is that other pictures, from other people, gave the same sizes within about 1 pt.
7. **Show the owner the picture, get a yes, freeze it.** The real program then copies the mockup number for number. Nobody "improves" it on the way.
8. **Do the same for motion, frame by frame.** Take a video apart into frames, write the size and place per frame into a table, fit a curve to it, then compare your own frames with the table.
9. **For things Apple does not have, show choices side by side** in one picture and let the owner pick. For the mouse-over look we drew seven, and the owner picked another one than we had recommended.

Two habits that caught most faults later:
- **Look at the result yourself, enlarged with whole pixels, before saying it is done.** Tests passed on things that looked wrong.
- **Give every number one place in the code** and a comment with where it is from.

---

## 2. Design principles we followed, and why

| Principle | What it means here | Why |
|---|---|---|
| The surface is hardware, not a window | Pure opaque black `#000000`. No blur, no transparency, no gradient, no border on normal backgrounds | Apple says the Dynamic Island uses an opaque black background, so it blends with the camera cut-out. Glass or dark grey is the first thing that looks like a copy |
| One shape that changes, never two that swap | Pill, card and menu are the same black shape in different sizes. The menu is the island opening, not a second window | This is what makes it feel alive. A pop-up next to the pill breaks it at once |
| Content belongs to places | The cover travels and grows from pill to card, anchored top left. The wave does the same at the top right. Everything else fades | Two moving anchors are enough for the eye to understand the change |
| Shape first, content second | On opening, the card grows for 200 ms with only cover and wave. Text and buttons then come in from blurred to sharp | Text that is stretched or moves with the shape looks cheap |
| Concentric corners | A rounded thing near a corner follows that corner. Even margins all round | Apple's own rule for Live Activities. A gap that is 2 pt wider on one side is seen immediately, the owner found one |
| Hierarchy by weight and grey, not by size | Title and artist have the **same** size (17). Title: semibold white. Artist: regular `#808080` | This is the most typical thing about Apple's player, and the one people get wrong by making the second line smaller |
| Colour is information | White and grey for everything. Colour only for state (green, orange, blue) and what comes from the cover (the wave) | Black, white and one accent is why it looks calm |
| No decoration for the mouse | Under the mouse the icon grows to 1.1 and the other buttons go to 50 %. No circle, box, outline or tint | It uses the same means as the rest: size and brightness |
| Motion is a spring, and hardly bounces | Opening passes its size by 2.5 %. Closing does not pass at all | Bouncing more looks like a toy, a plain ease looks like a web page |
| Quiet when nothing happens | At rest a 4 px line at the screen's edge. Light and sound of the interface only when there is news | Apple: motion should be brief, precise and never in the way |
| Everything can be interrupted | A new target takes over from the present place and speed, no animation is waited for | Apple's talk "Designing Fluid Interfaces". It is why springs are used and not fixed timelines |

---

## 3. Shape

| Item | Value | Sure |
|---|---|---|
| Distance from the top edge of the screen | 11.3, centred sideways. The top edge never moves in any change | H |
| Idle pill | 125 × 36.67 | H |
| Pill with music | 193 × 36.67 | H |
| Pill ends | plain half circles, radius = height / 2. **Not** the continuous corner | H |
| Open player | 408 × 200.5, corner 44, continuous | H |
| Second circle beside the pill | 36.67 × 36.67, gap to the pill 7.5 | M |
| Cover in the pill | 23.4 × 23.4, corner 5.7, inset 9.4 left and 6.6 top | H |
| Cover in the player | 64.7 × 64.7, corner 16, inset 24 left and top | H |
| Shadow | none while small. When open, black, soft: we use offset y 4, CSS blur 24, 42 % | L |
| Edge line | only on dark backgrounds: 1.6 wide, inside, `#3E3E3E` | L |

### Apple's continuous corner

Cards, covers and app icons do not have quarter circles. The straight edge bends slowly into the curve. These are the numbers known from Apple's own rounded rectangle, one corner in units of the radius R (x = distance from the side edge, y = from the top edge):

```
M 1.52866483,0
C 1.08849323,0  0.86840689,0  0.66993427,0.065496
L 0.63149399,0.074911
C 0.37282392,0.16905899  0.16906013,0.37282401  0.07491176,0.63149399
L 0.065496,0.66993427
C 0,0.86840701  0,1.08849299  0,1.52866483
```

As a function (tested):

```js
const K = [[1.52866483,0],[1.08849323,0],[.86840689,0],[.66993427,.065496],[.63149399,.074911],[.37282392,.16905899],
  [.16906013,.37282401],[.07491176,.63149399],[.065496,.66993427],[0,.86840701],[0,1.08849299],[0,1.52866483]];
function continuousRect(w, h, r) {              // SVG path; needs w and h >= 3.06 * r
  const corner = (flipX, flipY, back) => {
    const p = K.map(([x, y]) => [flipX ? w - x * r : x * r, flipY ? h - y * r : y * r].map(v => +v.toFixed(3)).join());
    if (back) p.reverse();
    return `L${p[0]}C${p[1]} ${p[2]} ${p[3]}L${p[4]}C${p[5]} ${p[6]} ${p[7]}L${p[8]}C${p[9]} ${p[10]} ${p[11]}`;
  };
  return "M" + (corner(true, false, false) + corner(true, true, true) + corner(false, true, false) + corner(false, false, true)).slice(1) + "Z";
}
```

- One corner needs 1.53 R of straight edge. If a side is shorter than that, blend towards a plain quarter circle. We interpolate the twelve points between both forms while the pill grows into the card, so no jump is seen.
- A finished card measured on screen lay 0.05 px (worst 0.26) from Apple's curve. An ordinary round corner was 0.25 px (worst 0.87) off.
- CSS `border-radius` is the ordinary corner. A superellipse ("squircle") is a third curve, close but not this one.

### Two shapes that flow into each other (the drop)

When the circle leaves the pill, a neck joins them, gets thinner and breaks. It is the "metaball" construction: two circles, two tangent points on each, joined with cubic curves (v = 0.5, handle length rate 2.4). What made it look right:

- Pill, neck and circle are **one outline**, filled once. Three overlapping shapes show seams and notches.
- All three share **one middle line** at every height.
- Only the middle of the neck is squeezed to thin it. The ends keep their tangents, so there is never a corner.
- After the break the two tips draw back into the round ends over 30 to 40 ms. Tips that vanish in one frame look like a fault.

---

## 4. Type, colour, icons

### Type

Apple's font SF Pro may only be used on Apple's platforms. We use **Inter** (variable, SIL Open Font License), matched so that capitals have the same height:

- font size = 0.968 × the iPhone's point size
- optical size axis `opsz` set by hand to max(14, pt)
- figures that change are tabular (`tabular-nums`)

| Use | iPhone | Inter px / weight / spacing | Colour |
|---|---|---|---|
| Title | 17 semibold | 16.46 / 600 / +0.1 | `#FFFFFF` |
| Second line | 17 regular | 16.46 / 400 / 0 | `#808080` |
| Times | 12 regular | 11.62 / 400 / 0 | `#808080` |
| Name in the pill | our choice | 14.5 / 600 | `#FFFFFF` |
| Small label | our choice | 12.6 / 400 | `#848484` |
| Longer text on a card | our choice | 14.5 / 400, line 19 | `#EBEBF5` at 60 % |

- Text that is too long **fades out over 8 pt** at the right. No "…". (Position M, width of the fade L.)
- A long title waits 2.8 s, then runs left at 31 pt a second, with a second copy 28 pt behind it.
- Grey-scale smoothing for text, not coloured sub-pixels. Coloured fringes give Windows away.
- Inter's tabular "1" has a foot that Apple's does not have. We draw figures in equal cells with the normal "1".
- A real minus sign needs tightening: spacing -1.6 before "1:32".

### Colour

| Use | Value |
|---|---|
| Surface | `#000000` |
| Main text, icons, played part of the bar | `#FFFFFF` |
| Second text | `#808080` |
| Rest of the bar | `#333333` |
| Filled circle on black | `#1C1C1E`, a button on black `#3A3A3C` (Apple's dark greys) |
| Done / on | `#30D158` (Apple's green on dark) |
| Needs you | `#FF9F0A` (Apple's orange on dark) |

Use Apple's **dark-mode** system colours on black. The light-mode ones look dull there.

The wave takes its colour from the album cover: the two hues that are strongest in the cover (colourful pixels count more, 24 hue steps), the lighter one on top as a vertical gradient. Colours that are too dark on black are lifted in brightness first, so the hue stays. A cover without colour gives greys, never an invented hue.

### Icons

SF Symbols may only be used on Apple's platforms too. We redrew what we needed from measurements:

| Icon | Construction |
|---|---|
| Pause | box 22.7 × 30.4: two bars 9 × 30.4, corner 2.13, 4.7 apart |
| Next, back | box 34 × 19.4: two equal triangles, each 17 × 19.4, corners 2.11 |
| Play | box 26 × 28.86, corners 3, drawn 1.086 larger so that it looks as high as pause |
| Line icons | 24 × 24 box, stroke 2, round ends and joins |

- Centre by **ink**, not by box. A play triangle or a logo that is centred by its box looks shifted.
- Brand logos are never redrawn by eye. Take the original path, or trace it and lay it over the original (ours: worst 0.4 px at 256 px).

### The open player, as measured (left edge of the card = 0, top = 0)

| Element | Place |
|---|---|
| Cover | x 24, y 24, 64.7 square |
| Title / artist | text from x 105.3, baselines 51.8 and 70.8, cut at 340 |
| Wave | x 354.4 to 380.4, middle at y 39.7, up to 33 high: 6 bars, 2.67 wide, 4.67 apart, round ends |
| Times | left from x 24, right up to x 383, baseline 117.2 |
| Bar | x 60.5 to 343, y 109.6, 6.7 high, round ends, played part with a **flat** end and no knob |
| Buttons | middle at y 157.4: back at x 124, pause 204, next 284 |

Small wave in the pill: 6 bars, 2.33 wide, 3.67 apart, up to 18 high, right inset 9.7.

---

## 5. Motion

### Springs

All size changes are springs with mass 1, given as response and damping ratio ζ:

`stiffness = (2π / response)²`, `damping = 4π × ζ / response`

| Change | response / ζ | What is seen | Sure |
|---|---|---|---|
| Pill opens to the card | 0.53 / 0.76 | passes by 2.5 %, at rest after about 0.7 s | H |
| Small pill gets wider | 0.52 / 0.73 | passes by 3.5 % (3.7 % measured) | H |
| Pill gets smaller | 0.52 / 0.94 | does not pass | H |
| Card closes | 0.38 / 0.98 | faster than opening, does not pass | M |
| Circle leaves the pill | 0.65 / 0.54, then 0.70 on the way back | swings past its place once | fitted to frames |
| Press down by the wheel (our own) | 0.40 / 0.44 | squeezed, back past normal once, still after 0.45 s | our choice |

- Width, height and both corner radii run on the same spring.
- In SwiftUI words: `response` is the duration, bounce = 1 − ζ. So Apple's opening is about a 0.53 s spring with bounce 0.24.
- Compute the motion in fixed small steps (we use 4 ms), so it looks the same at 60 and 120 Hz.

### Content

| What | When | Sure |
|---|---|---|
| Card content comes in | nothing for 200 ms, 80 % at 270, 90 % at 370, full at 430 | M |
| its blur meanwhile | 10 at 200 ms, 3 at 270, 1.2 at 330, 0 at 430. The amount comes from an open rebuild, not from Apple | L |
| Card content goes | the same way back, 2.5 times as fast (0.17 s) | M |
| Pill content comes in | from 130 to 230 ms, blur 6 to 0 | M, blur L |
| Pause: cover | scale 0.78, brightness 44 %, in 200 ms, no bounce | H |
| Pause: wave | shrinks to dots in 350 ms. On play it starts after 250 ms and is full after about 220 more | M |
| Pause / play sign | the old one shrinks to 30 % and fades in 100 ms; the new one grows from 30 to 60 %, passes to 106 to 109 % at 230 ms, rests by 400 to 600 ms | M |
| Any one animation | 2 s at most (Apple's rule) | H |

### Buttons (Apple has no mouse here, so this is ours)

- Mouse on a button: its icon 1.1, the other buttons 50 %. Pressed: 0.84. All in 0.1 s, `cubic-bezier(0, 0, .58, 1)`.
- Between two buttons the last look stays for 0.15 s. Without this everything flashes when the mouse travels along a row.
- Resting 250 ms on the pill opens it, leaving closes it after 300 ms. Resting on a small button does not open it, so quick clicks work.
- **What lights up is always exactly what a click would press.**
- A shape that moves under a still mouse triggers nothing.

### The circle leaving the pill, frame by frame (Apple's keynote, 33 ms a frame)

`d` = distance of the middles, as a share of its value at rest. Pill height 36.7.

| ms | 67 | 100 | 134 | 167 | 200 | 234 | 300 | 334–400 | 434 | 501 | 568 | 635 | 700 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| d | .26 | .44 | .61 | .78 | .93 | 1.06 | 1.21 | 1.23 | 1.20 | 1.12 | 1.05 | 1.00 | .98 |
| circle's width | 39 | 39 | 39.2 | 39.6 | 40.8 | 41.2 | 41.5 | 41.9 | 41.1 | 39.3 | 37.4 | 36.3 | 35.2 |
| neck | 34.8 | 32.6 | 29.3 | 24.5 | 18.2 | 7.4 | broken | | | | | | |

What this taught us: the circle is stretched **while** it leaves, not after the break; it breaks at full speed; it swings out past its place and glides back; the pill itself does not swing with it.

### The sound wave

- 6 bars that move independently and get a new height about every 33 ms. The middle ones are the tallest, the last one is the smallest. Typical heights, as shares of the tallest: .63 .38 .81 .58 .47 .16. (M)
- Bars rise about twice as fast as they fall (at most 108 pt a second up, 54 down).
- Ours reacts to the real sound: six bands around 70, 180, 450, 1100, 2800 and 8000 Hz, each measured against its **own usual loudness**. Without that the bass bar is always full and the treble bar always flat.
- Whether Apple's wave really follows the sound was not provable from the videos.

### Light for news (ours, no Apple source)

A white light starts in the middle of the top edge and runs along it to both sides in 0.9 s. It took three rounds: first it looked like beads (drawn in pieces), then it ended too hard at the sides, then it was too weak. Final: one continuous brightness along the edge, a soft head, a line 3 wide with a glow reaching 16.5 at 82 % brightness, fading to nothing before it reaches its end.

### Mac pointer that grows when shaken

| What | Value | Sure |
|---|---|---|
| Growth | jumps to 3 × the normal size, then +0.5 × for each further change of direction, up to 5 × | H |
| Back to normal | starts 0.10 to 0.25 s after the last turn, takes 0.07 to 0.17 s | M |
| Shape, white outline (box 100 high, tip 0,0) | `0,0 63.7,63.7 38.3,63.6 49.7,91.6 30.1,100 17.6,70.7 0,87.6` | H |
| Shape, black inside | `5.3,13 50.2,57.9 29.9,57.9 42.4,87.7 32.4,92 19.3,60.9 5.3,74.4` | H |
| Shadow | black 31 %, 6.1 down, Gaussian sigma 4.1 | M |

macOS 26 redrew the arrow with round corners. We did not measure that one.

---

## 6. Drawing it sharply

This part separates "nearly" from "exactly". Much of it came from faults that somebody saw.

- **Let shapes lie on fractions of a pixel, but paint text and icons for that fraction.** Do not paint on whole pixels and then shift by 0.4: that blurs. We paint once for the place where a thing comes to rest.
- **Never round two things that belong together separately.** Our ring sat 0.39 px left of its circle because one was rounded and the other was not. The owner saw it. The limit since then is 0.1 px.
- **A grown icon gets its own sharp picture** at 1.1. Scaling the small one is soft.
- Measure at 100, 125 and 150 % display scale. Faults often show at only one of them.
- At rest every scale is exactly 1 and every blur exactly 0.
- Respect the system's reduced motion setting: short fades of 120 ms, no spring, no blur, no growing.

---

## 7. How we checked it

| Check | Limit |
|---|---|
| Overlay of mockup and reference, same edges measured in both | 1 pt |
| Corner of the running program against Apple's curve | no fixed limit; we got 0.05 px on average, 0.26 at worst |
| Middle of logo, ring and cover in their circle, in many pill widths and scales | 0.1 px |
| Frame strip of each animation, every 16.7 ms, beside the reference's table, looked at row by row | no jump of an edge, no pop, no notch |
| Light along the edge: brightness from pixel to pixel | no visible step |
| Before and after picture of every change, enlarged with whole pixels | only the intended thing changed |

All these pictures can be drawn in memory without showing a window. That is quicker and disturbs nobody.

---

## 8. Where to research

### Apple's own

| Source | What it gives | How to use it |
|---|---|---|
| [Human Interface Guidelines, Live Activities](https://developer.apple.com/design/human-interface-guidelines/live-activities) | the black background, edge line, concentric margins, slot sizes | The page needs JavaScript. The same text is plain data at `https://developer.apple.com/tutorials/data/design/human-interface-guidelines/live-activities.json`. Change the last word for other chapters: `typography`, `motion`, `color`, `materials` |
| [HIG, typography](https://developer.apple.com/design/human-interface-guidelines/typography) | sizes, weights and the tracking table | tracking at 17 pt is -0.43, at 15 pt -0.23, at 12 pt 0 |
| [Design dynamic Live Activities, WWDC23](https://developer.apple.com/videos/play/wwdc2023/10194/) | how Apple lays out compact, minimal and open | video with transcript |
| [Animate with springs, WWDC23](https://developer.apple.com/videos/play/wwdc2023/10158/) | how Apple thinks about springs, duration and bounce | |
| [Designing Fluid Interfaces, WWDC18](https://developer.apple.com/videos/play/wwdc2018/803/) | why motion must be interruptible, the best single talk on the feel | |
| [Apple Design Resources](https://developer.apple.com/design/resources/) | official Figma and Sketch kits with real sizes | read the licence before using anything in a product |
| [Apple Newsroom](https://www.apple.com/newsroom/) | press pictures and short films in high resolution | [iPhone 14 Pro](https://www.apple.com/newsroom/2022/09/apple-debuts-iphone-14-pro-and-iphone-14-pro-max/) for the island |
| [Apple Event of September 2022](https://www.youtube.com/watch?v=ux6zXguiqxM) | the island's motion as Apple drew it | opening near 4366 s, the circle leaving the pill near 4433 s |

### Real devices

| Source | What it gives |
|---|---|
| Reviews with 3x screenshots, for example [compact](https://www.tapsmart.com/wp-content/uploads/2022/09/dynamicisland-01.jpg) and [player](https://www.tapsmart.com/wp-content/uploads/2022/09/dynamicisland-02.jpg), and this [large Apple still](https://m-cdn.phonearena.com/images/articles/394205-image/5.webp) | sizes, corners, the wave. Search news sites of the launch week and open the picture at full size |
| Phone films: [22 animations](https://www.youtube.com/watch?v=ymtRAdfF23c), [14 uses](https://www.youtube.com/watch?v=70pGhT5a5gk), [9to5Mac's test](https://www.youtube.com/watch?v=zc9twRzFnsY), [25 examples](https://www.youtube.com/watch?v=xiSmrqWXSgs) | how it really moves in the hand. Often 30 frames a second, so ±33 ms. A real phone opens faster than the keynote shows: 95 % of the size after 133 ms. If the keynote's spring feels slow, use a response of 0.38 |
| [Mobbin](https://mobbin.com/) | real app screens by pattern, for layouts beyond the island (needs an account) |
| Mac pointer: [60 fps capture](https://www.youtube.com/watch?v=g4GKoPLDI-c), [4K capture](https://www.youtube.com/watch?v=U5n-JE7r_8g) | |

### Formulas and rebuilds

| Source | What it gives |
|---|---|
| [PaintCode: iOS 7 rounded rectangles](https://www.paintcodeapp.com/news/code-for-ios-7-rounded-rectangles) | origin of the corner numbers in section 3. Blocks automated reading, open it in a browser |
| [Figma: Desperately seeking squircles](https://www.figma.com/blog/desperately-seeking-squircles/) | the mathematics behind smooth corners |
| [Metaballs, Varun Vachhar](https://varun.ca/writing/metaballs/) | the neck between two circles |
| [Inter](https://rsms.me/inter/) | the font and its axes |
| [iOS system colours](https://noahgilmore.com/blog/dark-mode-uicolor-compatibility) | light and dark values as hex |
| [DynamicNotchKit](https://github.com/MrKai77/DynamicNotchKit) | an open rebuild for the Mac. Other people's choices, not Apple's: only for things no Apple source shows |

### Taking a video apart

1. Download with `yt-dlp` in the highest resolution, and prefer 60 frames a second.
2. Make an overview: `ffmpeg -i in.mp4 -vf "fps=1,scale=480:-2,tile=4x6" sheet_%02d.jpg`, find the second you want.
3. Cut out every frame around it: `ffmpeg -ss 42 -t 2 -i in.mp4 frame_%03d.png`.
4. Measure width, height and place of the shape in every frame with a small script, and write a table.
5. Correct what the film did: zoom by the editor, stretched picture, normal pointer size not at 1.
6. Fit response and ζ: the share it passes by gives ζ (`exp(-π ζ / √(1-ζ²))`), the time to the peak gives the response.

---

## 9. What is not Apple's, so nobody mistakes it for a rule

- The 4 px line at rest, the running light, opening by resting the mouse, the mouse-over look, the squeeze by the wheel, buttons and lyrics inside the pill. Each had to fit in **without changing the pill's proportions**.
- In the finished program the time bar follows Spotify (4 high, with a dot that can be dragged), because the owner asked for that. The iPhone's bar is in section 4.
- The shadow, the edge line and the fade of cut text are chosen by eye from weak sources.

**Unknown to this day:** which text styles Apple really uses in the player, the exact blur, the press look of its buttons, and the player's layout on later iOS versions. All island measurements are of the iOS 16 design from 2022. If you build a newer Apple look, such as the glass material of iOS 26, measure that again; hardly anything about surfaces carries over.

---

## 10. Mistakes we made, so you do not have to

1. Drew from memory first. Rejected.
2. Added own ideas to the layout, such as an extra band for lyrics, before the copy itself was right. Rejected with it.
3. One set of sizes assumed a phone 393 points wide, but the picture showed one of 430. Everything in it was 10 % too small. Always find out **which device** a number belongs to.
4. Built the leaving circle from a fitted spring without comparing frames. It had almost no swing, and it was stretched at the wrong moment.
5. Rounded a ring and its circle to pixels separately, so the ring sat off centre.
6. Checked mainly the finished states. The ugly moments are between them.
7. Improved the running light three times from words. Showing versions side by side in one picture settled it.

---

## 11. What you may not use

- **SF Pro and SF Symbols**: Apple's platforms only. Use Inter and draw your own icons.
- **Apple's pictures and films**: measure them, but do not ship them or put them into a repository.
- **Apple's logo and product names** as if Apple had made it.
- Open rebuilds: check the licence before copying code. Numbers and ideas are fine, GPL code in a closed program is not.

This is how we worked, not legal advice.

---

## 12. A start for the next conversation

Paste this together with the file, and fill in the brackets:

> Read the attached guide first. I want to build [what] for [platform], and it should look and move like Apple's [component, and which iOS or macOS version]. Work as in section 1: collect real pictures and recordings, measure them, and show me a spec sheet in which every number has its source and how sure it is. Then make a mockup, lay it over the reference and show me both. Do not write the real thing before I have approved that picture. Use the numbers in the guide where they apply, research the rest with section 8, and write "unknown" instead of guessing.
