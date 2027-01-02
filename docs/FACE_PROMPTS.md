# Clock faces from an image AI

Ready prompts for image generators such as ChatGPT, Gemini, Midjourney, Firefly, FLUX or Z-Image, and
the way from the picture to the clock. Every prompt makes **one sheet with all digits**, because
digits made one by one rarely match each other in size, colour and light.

## Step by step

1. **Generate.** Copy a prompt from below, as it is. Choose a wide format (16:9 or 3:2; Midjourney:
   add `--ar 16:9`) and the highest quality.
2. **Check** before you go on: 0 to 9 once each and in the right order, no digit mirrored or
   doubled, nothing touching, the same background everywhere. If not, generate again. Image AIs
   make mistakes, two or three tries are normal.
3. **Upload.** Open the web page of the clock, *Faces*, *Create a face from images*, and pick the
   sheet. The page cuts it and shows which digit is which; a wrong one can be changed below its
   image. AM and PM are made from the digits. This needs a firmware newer than v0.0.4; with an
   older one, or for images you want to work on, cut the sheet first.
4. **Cut, if needed.** This needs [Python](https://www.python.org) and this repository:

   ```sh
   pip install pillow numpy
   python tools/face_sheet.py sheet.png my-face
   ```

   The tool finds the digits by the gaps between them, so they need not sit in an exact grid. It
   writes `0.png` to `9.png`, `colon.png` and `blank.png`. Look at `my-face/preview.png`.
   Any image editor does it as well: cut upright pictures of the same size (9:16) with the digit in
   the middle and use these file names.
   Then pick all files except `preview.png` on the web page.

## Change a prompt

Only touch the lines `Style:` and `Background:`; the others keep the sheet in order.

- **Colour and material:** swap the words, e.g. "red neon" for "ice blue neon".
- **Shape of the digits:** "rounded", "slender", "bold", "serif", "seven-segment", "handwritten".
- **Background:** one plain colour. The tool needs it to find the digits, and pictures, patterns or
  gradients would differ from tube to tube. Black looks best on the panels: it hides the edge of the
  display and does not light up the room at night.
- **Contrast:** bright digits on dark, or dark ones on light. Fine detail is lost, the panels have
  only 135×240 or 80×160 pixels.
- **Avoid** the words "clock", "tube", "display" and "cell" where you can: many AIs then draw
  housings, frames or seven-segment digits.

## When something goes wrong

| Problem | Add to the prompt, or do |
|---------|--------------------------|
| Digit missing, doubled or wrong | Generate again; in a chat: "The second row must be 6 7 8 9 : – keep everything else." |
| Boxes or lines around the digits | "All characters float on one single surface without any boxes." |
| Digits touch (`... characters found`) | "Make the characters smaller, with twice the space between them." |
| Glow reaches the next digit | "Very narrow glow." |
| Digits of different size | "All digits have exactly the same height and stand on the same line." |
| Background not even | "The background is one single flat colour, no gradient, no vignette." |

## Single pictures

For scenes that fill the whole panel, such as a flip card, ask for one upright picture (9:16) per
digit. This works best in a chat that can change its last picture:

```text
One single character fills a tall 9:16 picture: the digit 0.
The digit is centred, upright, seen straight from the front, about 75 percent of the picture height.
Style: a white bold sans-serif digit printed on a matt black split-flap card, with a thin horizontal gap across the middle of the card, soft light from above.
The card fills the picture from edge to edge. No second digit, no other text, no frame, no watermark.
```

Then, in the same chat, for each of the other digits:

```text
The same picture again with exactly the same card, light, size and position. Only change the digit to 1.
```

At the end ask for "the same card without a digit" as `blank.png`.

## Rights

Use your own descriptions, not names of brands, games, films or living artists. The terms of the AI
service decide what you may do with the pictures. For a face you want to share, note how it was made.

## Prompts

All 28 were tried on 2027-01-02 with one free model (Z-Image-Turbo, 4-bit, 1024×576): every sheet had
the right digits in the right order and could be cut, most with the first wording. Nine were reworded
to match their style better. Other AIs were not tried, their pictures will look different. This
model does not draw hairlines: 3 and 28 came out thicker than described. Of the section *Single
pictures* only the first prompt was tried.

![Result of every prompt, cut with tools/face_sheet.py](images/face-prompts.jpg)

### Light and displays

**1. Neon tube, red**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: rounded numerals bent from a single thin glowing red neon glass tube, white-hot core, soft narrow red glow.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**2. Neon outline, two colours**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: bold rounded numerals drawn only as a thin glowing neon outline, hollow inside, the colour of the line changes from cyan to magenta, soft narrow glow.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**3. Warm glowing lines**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: slender numerals drawn with one single very thin glowing orange line like a hot filament, one line per stroke, hollow, not filled, without serifs, warm soft glow.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**4. Vacuum fluorescent**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: slanted digital numerals as on an old pocket calculator, built only from separate straight bars, three horizontal and up to four vertical ones, no curves, glowing teal-green, small dark gaps where the bars meet, very soft glow.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**5. Seven segments, red**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: digital seven-segment numerals as on an alarm clock, built only from separate straight bars with pointed ends, three horizontal and up to four vertical ones, no curves, evenly lit bright red, thin dark gaps where the bars meet, unlit bars invisible.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**6. Dot matrix**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: numerals built from a coarse raster of round glowing amber light dots, five dots wide and seven dots high, only the lit dots are visible.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**7. Hologram**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: translucent light blue numerals made of glowing horizontal scan lines with a brighter outline, science-fiction look.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

### Materials

**8. Oak wood**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: thick numerals carved from warm light oak wood with visible grain and slightly rounded edges, soft light from the top left.
Background: plain very dark brown, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**9. Brushed steel**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: bold sans-serif numerals cut from thick brushed stainless steel with bevelled edges and crisp highlights.
Background: plain very dark blue-grey, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**10. Gold, art deco**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: tall art deco numerals in polished gold with fine parallel inlay lines and elegant geometric curves.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**11. Brass, steampunk**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: ornate Victorian numerals in aged brass with small rivets along the strokes and a dark patina in the corners.
Background: plain very dark brown, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**12. White marble**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: bold serif numerals carved from white marble with fine grey veins and thin gold edges.
Background: plain dark green, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**13. Ice**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: chunky numerals carved from clear blue ice with frosted edges, small cracks and cold light shining through.
Background: plain very dark navy blue, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**14. Lava**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: rough numerals of bright glowing orange and yellow molten lava with patches of dark cooled crust, glowing edges.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**15. Stained glass**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: bold numerals made of stained glass pieces in red, yellow, green and blue, held by thick black lead lines, lit from behind.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**16. Copper traces**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: numerals drawn with three parallel shiny copper lines like the traces of a circuit board, with small round solder pads at the ends.
Background: plain dark green, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

### Toys and sweets

**17. Toy bricks**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: blocky numerals built from glossy plastic toy bricks with round studs, every numeral in one bright colour, different colours for different numerals.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**18. Foil balloons**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: inflated numerals like shiny pink foil balloons with soft wrinkles at the seams and bright reflections.
Background: plain deep purple, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**19. Knitted wool**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: soft numerals knitted from thick red wool with clearly visible stitches.
Background: plain dark grey, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**20. Gingerbread**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: thick gingerbread biscuit numerals with a wavy white icing line along the edge.
Background: plain dark red, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

### Drawn and printed

**21. Ink on paper**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: elegant old-style serif numerals in solid black ink with high contrast between thick and thin strokes.
Background: plain warm cream colour, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**22. Chalk**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: hand-drawn white chalk numerals, one rough stroke of a chalk stick per line, grainy with small gaps and dust, slightly uneven.
Background: plain very dark slate grey, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**23. Watercolour**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: loosely brushed watercolour numerals flowing from blue to violet, soft pigment edges, no splashes.
Background: plain white, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**24. Paper cut**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: bold numerals made of three stacked layers of coloured paper, a wide coral layer at the bottom, a narrower orange one on it and a thin yellow one on top, visible stepped edges with small soft shadows.
Background: plain dark teal, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**25. Pixel art**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: chunky 8-bit video game numerals made of large square pixels, bright green with a darker green shade on the right side.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**26. Comic**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: fat comic book numerals in bright yellow with a thick black outline and a red drop shade to the lower right.
Background: plain royal blue, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**27. Blackletter**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: gothic blackletter numerals with broken angular strokes and sharp diamond-shaped ends, as written with a broad pen, in bright gold.
Background: plain very dark brown, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```

**28. Plain white**

```text
A font specimen with large characters in two straight rows of six, evenly spaced, filling a wide 16:9 image.
First row: 0 1 2 3 4 5
Second row: 6 7 8 9 : and then an empty space where nothing is drawn.
Every character appears exactly once, upright, seen straight from the front, all with the same height, the same stroke width and the same style. Wide empty space around every character; nothing touches or overlaps, not even glow or shadows.
Style: extremely thin hairline numerals, every line as fine as a pencil line, modern geometric shapes without serifs, pure white, completely flat.
Background: plain pure black, one continuous even surface behind everything, without boxes, frames, lines or dividers.
No other text, no labels, no watermark.
```
