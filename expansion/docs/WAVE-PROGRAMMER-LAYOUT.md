# WAVE PROGRAMMER layout: grid, tokens and declared exceptions

This note is the design record for the WAVE PROGRAMMER window
(`port/WaveProgrammer.h`, rulers in `port/ProgrammerGrid.h`). It applies the
eurythmy rules: one declared grid, like with like, grouping by function,
proportion, alignment, a short list of tokens, and every exception declared.
An undeclared break is a defect.

## Grid

- Window 688 x 492 at 100 %. Margin 12 on all sides. Module (Unit) 4.
- 12 columns of 48 with 8 gutters (pitch 56), span 664.
- Rows of 20 on a 28 pitch: title 12, target 40, strip 68, canvas 96,
  tools 376, command 1 at 404, command 2 at 432, status 460.
- The canvas is 264 tall and ends 16 (two gutters) above the tools row, so
  the space between the canvas and the controls is larger than the space
  between control rows. The plot inside it is 640 x 240 = 15 text lines.
- Control cells span 2, 4 or 6 columns. Edges inside a row land on even
  column boundaries, except declared pairs (below).

## Tokens

| Token | Value | Used for |
|---|---|---|
| Gutter | 8 | between controls and rows |
| 2 x Gutter | 16 | between the canvas and the control block |
| TextPad | 6 | text inside a 20 px well: buttons, combos (closed and open), value fields, status, POS. 6 = 1.5 units: declared exception, it centres a 7 px cap in 20 px with equal side air at 100 % and stays whole at 150 % (9) |
| Inset | 12 | canvas content inset: readout labels, plot |
| ValueX | 130 | readout value column: margin + 2 x (column + gutter) + TextPad = 12 + 112 + 6, so readout values line up with the text in column-2 controls below (TIME on BAKE, PITCH on IMPORT) |
| LineH | 16 | readout line pitch, COMPARE chart scale is 1.5 lines per 3 dB (24 px) |
| ControlType, CanvasType, TitleType | 10, 12, 16 px Tahoma | controls and status use 10; canvas text uses 12; only the title uses 16 = Row - Unit = 4 Units. Its four-column, 20-px-high cell and the adjacent tab gutter are unchanged. |
| OverviewH | 32 | IMPORT recording overview (2 lines) |
| StackAmplitude, StackLean | 6, 4 | frame stack: trace height = area / 6, lean = plot width / 4 |
| CellW x CellH, MarkerH | 20 x 16, 4 | strip thumbnails and their marker band; thumbnail traces inset 2 on every side |
| Type | Tahoma, regular weight, three sizes: 10 px for controls/status, 12 px for canvas text, 16 px for the title alone | see ControlType, CanvasType, TitleType; sizes are nominal character heights, not ink measurements |
| Chart | 6 lines, 3 dB = 24 = 6 units, 0 dB tick one Unit above the plot bottom so its label stays inside the plot | COMPARE scale, labels centred on their ticks, 0 to 12 DB; the chart starts at ValueX and its labels end one Gutter before it. Its 24 px tick pitch is its own scale, not the 16 px readout rhythm |

## Rows: the same job in the same place on every tab

| Row | BROWSE | EDIT | IMPORT | BAKE |
|---|---|---|---|---|
| Tools | SAMPLE (0,6) FRAME (6,6) | TOOL STAMP POINTS EDITING TABLE (2 each), UNDO REDO (1 each) | CH PITCH, then FRAMES DC LEVEL PHASE | NOTE TIME, then FRAMES DC LEVEL PHASE |
| Command 1 | PREVIOUS (0,6) NEXT (6,6) | NORMALIZE REMOVE DC INVERT REVERSE MIRROR ROTATE +1 | layout choice / AVERAGE / USE VOICED PART (4 each) | MODE (0,4) TAP FREEZE A B |
| Command 2 | EXPORT WAV... (0,4) CLEAR SLOT (4,4) | FOLD QUANTIZE CRUSH LOW-PASS | CHOOSE FILE... (0,4) CLEAR IMPORT NOISE | BAKE (0,4) CLEAR VIEW |
| Command 2, cells 8-11 | TARGET, COPY TABLE | TARGET, COPY FRAME | TARGET, IMPORT | TARGET, STORE |

- FRAMES, DC, LEVEL and PHASE sit in the same cells on IMPORT and BAKE.
- TARGET (the USER slot every tab writes to) is at (8,2) of command 2 on every
  tab, and the commit is at (10,2) right beside it. The commit names the job
  (COPY TABLE, COPY FRAME, IMPORT, STORE); TARGET names the slot. Every status
  line ends with the same clause: `TARGET VCO1, USER 3 HOLDS 'GLASS'` or
  `TARGET VCO1, USER 3 IS EMPTY` (neutral colour; replacing is confirmed by the
  commit button's second press, which names itself: `PRESS COPY TABLE AGAIN ...`).
- CLEAR at (4,2) discards the loaded file or the result, on IMPORT and BAKE.

## Control kinds

- All text is placed by its ink (the pixels it really paints, measured once per
  string): left ink starts TextPad in, centred text puts its ink centre on the
  cell centre, right text ends TextPad in. Text that does not fit ends in `...`
  after a whole glyph.
- Actions are raised buttons with centred text. They are verbs:
  `BAKE`, `CANCEL`, `REMOVE DC`, `USE VOICED PART`, `COPY TABLE`.
- Values are sunken fields with left text at TextPad and always show their
  value as `KEY: VALUE`: every combo, plus the on/off and cycling controls
  `DC: REMOVE/KEEP`, `FREEZE: ON/OFF`, `VIEW: FRAMES/COMPARE`, `AVERAGE: n CYCLES`.
  Combos carry a drop arrow; value buttons don't, because a click steps the value.
- Radio choices (tabs, VCO1/VCO2, the IMPORT layout choice) are buttons; the
  chosen one is latched with the active border. Latched text stays on the
  row baseline; only a transient press moves it down 1 px.
- Menu buttons (`STAMP`, `TABLE`) are raised like actions with a drop
  arrow: picking an item runs it and the button returns to its title.
- TAKE A / TAKE B are actions; whether A and B are taken is shown in the readout.
- An empty choice shows a bare em dash.

## Text formats

- Dimensions: `64 FRAMES × 2048 SAMPLES` (frames first, ×) everywhere.
- Frame numbers: `FRAME 23/64`; the EDIT selector reads `EDITING: 23/64`.
- Status line: `STATE  |  detail  -  detail  |  TARGET ...` (at most two bars: a message with no detail has one; strip traces are 1 px at every DPI; the live plot trace is 1 unit-scaled pixel, 2 px at 150 %; plot traces are clipped to the plot); warnings start with `! ` and use the
  warning colour. Parts inside a readout value are separated by `  -  `; ranges read
  `0.02 TO 1.55 S`. Text that doesn't fit is cut at a whole glyph and ends in `...`.
- One term per concept, in controls and readouts alike: TAP (OUTPUT, OSC, FILTER,
  AMP), FRAMES: AUTO.
- Empty states: one hint line centred in the plot.
- Readouts are two columns: label at the canvas inset, value at ValueX.
- User table names are shown in capitals.

## Colour roles

| Role | Use |
|---|---|
| primaryText | button text, first readout line |
| readoutText | field values, readouts, status, region readout |
| headerText | the window title only |
| secondaryText (hint) | explanations, empty states, chart scale (grey, a different hue from readouts) |
| disabled | primaryText pulled 68 % toward the raised face's lower colour (selectorBottom); one constant on raised and sunken faces |
| warning | amber pulled 60 % from primaryText, always with `! ` |
| activePrimary | latched border and latched text (tabs, VCO1/VCO2, IMPORT layout choice), live traces, COMPARE bars (outlined when over 6 dB) |
| activeSecondary | the strip's played-frame marker only |
| gridPen / zeroPen | plot grid and zero line: primaryText at 12 % and 35 % over the field face (neutral grey); 1 px at every DPI |
| dimPen | everything shown but not in focus: A/B ghost traces, inner traces of the frame stack, unselected strip thumbnails, the overview outside the region: activePrimary at 55 % over the field face; 1 px |

## Fixed small values

Combo list rows 14; combo drop height 220; key marker 4 x 4 at +2; draw handles 5 x 5;
harmonic bar gap 2; overview inset 2; region marker 2 px (1 each side of the time);
region drag tolerance 4; COMPARE bar side gap 1 (64 frames or fewer); stack 128 points
per trace; readouts show at most 8 lines, the keyframe list 7.

## Declared exceptions

1. **Target row** (VCO1, VCO2, bank, table) shows values without a `KEY:`
   prefix: it is the selection header of the window and its position names its
   meaning. POS reads `POS: 35.0%` like every other value. Table entries read
   `3  -  NAME`.
2. **1-column pairs**: VCO1/VCO2 (target row) and UNDO/REDO (EDIT tools row)
   are pairs of 1-column buttons. Each pair spans an even 2-column block;
   the edge between the pair members is the only odd column edge.
3. **Abbreviations**: `CH` (channel), `POS` (position), `TAP` (capture point)
   with values `OSC`, `AMP`, and `DC`. Controls and readouts use the same words.
4. **Mode-dependent labels**: in BAKE KEYFRAMES mode, TAKE A / TAKE B read
   `ADD PANEL` / `ADD FILE...`, because the same cells do the corresponding job
   for a keyframe list.
5. **Title** text starts at the margin (x 12) with no pad: it is not inside a well. Its own 16 px type is centred vertically in the unchanged 20 px row; the other text sizes and controls are unchanged.
6. **IMPORT recording row**: with a recording loaded, command 1 holds the
   recording's own controls: the layout (latched), AVERAGE (a 4-column value,
   the row's cell size) and USE VOICED PART. The tools row is full with the
   options shared with BAKE.
7. **Region readout** on IMPORT is right-aligned to the plot's right edge and
   drawn without clipping so the last glyph's overhang shows. It is one line, not the two-column label/value readout, because it labels the overview band rather than the result.
8. **The frame strip** in IMPORT and BAKE previews the converted table and
   shows no selection; in BROWSE and EDIT it shows the played (marker) and
   edited (border) frame.
9. **VIEW on BAKE** sits at (6,2) of command 2, beside TARGET, because it
   inspects the result before it is stored. On IMPORT that cell is IMPORT NOISE.
10. **DC default**: IMPORT starts at DC: KEEP (a file is kept as it is); BAKE
   starts at DC: REMOVE (patches often carry offset).
