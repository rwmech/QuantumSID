# Tracker page: proofs of the look

Made 2026-12-22 for the owner to pick from, as for the looper (look B) and the logo (g2). Nothing of this is built. The Tracker page is the third step of the band (docs/plan.md, "The order of the band"): arrange music across all instruments, load and save .mid files.

All four show the same made-up song, "Night Drive": 4 instruments (SID, Synth, Piano and Drums on a MIDI bridge), 5 scenes, an order of 8 entries and 52 bars, playing in entry 3 at bar 14. They follow the model as it is in common/band_song.h: 12 tracks, 16 patterns (slots) on each, 32 scenes in which each track plays a pattern, is silent or goes on with what it plays, and an order of up to 128 entries, each a scene and a length in bars. The notes of a pattern are the loops the looper records, so every proof edits the same thing.

Each proof is the page's own header and default skin (web/app.css, web_main/main.css, loops.css) with docs/tracker/proofs.css and proofs.js on top, drawn by make_proofs.py in headless Brave at 1920 x 1080 and at 1024 x 768 with a touch pointer. All side by side, small: [proofs-sheet.png](proofs-sheet.png).

```
python docs/tracker/make_proofs.py --scratch .claude/scratch/tracker-proofs
```

The owner's answer, 2026-12-22: not one of them but several views of the same song, by how it is used, as a looper, an arranger and a tracker. What was taken from that is in the decisions log of CLAUDE.md.

## A: Arranger

![A at 1920](proof-a-1920.png)

The song over time, as in a sequencer program. A row of coloured blocks is the order, one block per entry, as long as its bars. Under it a lane per instrument shows the pattern it plays in each entry, with a small picture of its notes; dashed is silent, an arrow goes on. Below: the scenes as a small table (rows scenes, columns instruments, a number per cell), and the picked pattern as a piano roll with a velocity lane.

- Make a scene: + Scene, then a cell of the table picks the pattern of each instrument.
- Put scenes in order: drag a scene from the table onto the order row, drag blocks to move them.
- Length of an entry: drag its right edge, it snaps to bars.
- Change a note: click a block, the piano roll below shows its pattern; drag notes, drag their end, draw with a click.
- Play from here: click the bar ruler.
- 1920: the whole song of 52 bars fits at 30 px a bar, all 4 lanes and a piano roll of 4 bars. 1024 with touch: 34 px a bar, the timeline scrolls sideways, the M and S keys go, the roll shrinks to 250 px.
- Good: the song is seen at a glance, the shape of every part in it. Weak: blocks of 1 bar are 30 px wide, small for a finger; two editors (roll and table) and drag on a timeline are the most code; a song of 128 entries needs zoom.
- Cost: about 2,000 lines of page code. The timeline with drag, snap, scroll and zoom about 900, the piano roll with velocity about 900, the table 200. The roll could start as the step sheet of the looper, which halves it.

## B: Pattern rows

![B at 1920](proof-b-1920.png)

A classic tracker, after GoatTracker, SID-Wizard and CheeseCutter: one column per instrument, one row per step, note, velocity and a knob value in hex, the playing row lit in the middle while the song runs. On the left the order as a numbered list (scene, bars, bar it starts at) and the scenes as a grid of two-digit pattern numbers, -- for silent and >> for goes on. The rows are the song: at bar 14 every column shows the pattern its instrument plays there.

- Make a scene: + Scene, then type numbers into its row, as in the order list of those trackers.
- Put scenes in order: Insert, Copy, Delete, Up, Down on the list, or type the scene number.
- Length of an entry: - and + on the row of the entry.
- Change a note: move the cursor and type, as on the Looper page today (Z to M and Q to P for notes, hex for velocity), the bar at the bottom for touch.
- Play from here: Play from the cursor.
- 1920: 4 instruments with their 10 note columns side by side and 40 rows, room for 2 more. 1024 with touch: SID, Synth and part of Piano, the columns scroll sideways, rows are 28 px high, the bar of the note goes to the bottom of the screen.
- Good: fastest with a computer keyboard, densest, the look SID musicians know, close to the step sheet the looper has. Weak: the weakest on touch; the song is only seen as numbers; with 12 instruments it scrolls a lot sideways.
- Cost: about 1,200 lines of page code. The rows of several tracks at once, with which pattern plays where (cue_at() of band_song.h, ported to the page or asked from the board), 600; the order list and scene grid with typing 450; the rest comes from loops.js.

## C: Scene grid

![C at 1920](proof-c-1920.png)

The model drawn as it is: instruments as columns, scenes as rows, a cell is the pattern that instrument plays in that scene, with a picture of its notes. A key on each scene plays it from the next bar and loops it, which suits playing live. The order is a strip of coloured entries on top, a scene number and its bars, the one that plays with a bar of progress. A cell that is picked opens its pattern on the right: 16 keys for the slots (orange where there are notes), Silent and Goes on, a roll and the step sheet of the looper.

- Make a scene: + Scene, then a cell and a slot key, or record into a cell with the looper as now.
- Put scenes in order: drag a scene onto the strip, drag entries along it.
- Length of an entry: tap it, - and + beside the strip, Copy, Delete.
- Change a note: tap a cell, the step sheet on the right, typed or with the bar for touch as on the Looper page.
- Play from here: the key of a scene, or Play song from an entry.
- 1920: 5 scenes of 4 instruments with cells of 230 x 112 px, 2 bars of steps beside them. 1024 with touch: the grid takes the width with cells of 210 x 66 px, the pattern slides up from the bottom as a sheet (210 px in the proof, larger when dragged), the strip scrolls.
- Good: every job is one or two taps on big targets; scenes, patterns and the order each have one obvious place; the note editor is the one that exists. Weak: the song over time is only the strip; 12 instruments make 12 narrow columns, so past 6 the grid scrolls sideways.
- Cost: about 900 lines of page code (grid with pictures 350, strip with drag and the entry keys 250, slot keys and sheet 300). Playing a scene from its key, looped, is new on the board: about 200 lines and tests, the rest of playing is there.

## D: Looper with a song

![D at 1920](proof-d-1920.png)

The Looper page as it is (look B), with the song added on top: keys for the scenes, the order as a bar of entries over the song's length with the playhead, + Entry. Each instrument's row in the list gets 16 slot keys, Silent and Goes on, lit where it plays in the chosen scene. Pick a scene key, then a slot key in each row, and that is the scene.

- Make a scene: + beside the scene keys, then the slot keys of each row.
- Put scenes in order: + Entry adds the chosen scene, drag entries along the bar.
- Length of an entry: tap it, - and + (not shown).
- Change a note: as today, the roll and the step sheet on the right.
- Play from here: tap the order bar, or Play song.
- 1920: as the looper today, rows are 100 px with the slot keys. 1024 with touch: as the looper on a tablet, two instruments beside each other, the small rolls of the rows dropped for room.
- Good: cheapest by far, one page for loops and song, nothing new to learn. Weak: a scene is only seen one at a time, through lit keys; the slot keys are 24 px high, small for touch; with 12 instruments the list gets long; it is the looper with more on it, not a tracker.
- Cost: about 400 lines of page code: another loops_look.js and loops.css, as loops_look.js says another look is, plus the strip and the slot keys.

## What every proof needs first

Common to all, on the board, about 500 lines of C++ and 300 of tests: the page cannot change scenes, the order or the slot of a track yet (main_board/README.md). Requests to set a cell of a scene, add, move and delete entries and scenes, set the bars of an entry, each one undo step like the edits of loops, and the song in the state the page gets.

Things the proofs show that the model does not have, each a question:

- Names of scenes (Intro, Verse, Chorus): there is no field for it. 24 bytes for each of 32 scenes, kept in our chunk of the .mid file. Without it scenes are numbers and colours only.
- Colours of scenes: 4 of the 5 are the stripes of the skin, the fifth (green) is new. Every skin would need about 8 scene colours, cycling for 32 scenes.
- The order shows the entry that plays with a bar of progress: the state the page gets has the entry already (songPlace on the Looper page), the progress follows from the clock.

## Inspiration and licences

- GoatTracker 2: GPL (its readme; the version is in its COPYING, not read). Three channels, an order list per channel with transpose and repeat, patterns of up to 128 rows of note, instrument, command and data. B takes its columns and two-digit numbers. Source: its readme.txt, read 2026-12-22.
- SID-Wizard: listed as Public Domain on its SourceForge page, other sources only say open source; its own files not read. An order list per track and sequences.
- CheeseCutter: GPL-2.0 as listed for its GitHub repository, its own files not read.
- Our model differs from all three: a scene sets every track at once, where those trackers keep an order list per channel. A per-channel list is a scene with every other track set to Goes on.
- Ideas only. No code, artwork, fonts or names of these programs are in the proofs.

## Recommendation

C, the scene grid. It draws the model as it is, so what a cell does is plain; every main job is a tap or two on targets that stay large at 1024 with touch, the second screen of the project; playing a scene from its key fits a band that plays with loops; and the notes are edited in the step sheet that exists and is tested, which keeps it at about 900 lines plus the common part. The song over time is its weak side: the arranger of A can come later as a second view of the same data, without the piano roll. If the cost decides, D is a quarter of it and can be built first, but its scenes are hidden behind lit keys and it does not grow to 12 instruments well. B is the best with a computer keyboard and the worst on a tablet.
