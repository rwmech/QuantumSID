# Screen readers and the keyboard

How the web pages have to be built so that somebody who does not see them, or uses no mouse, can play in the band. First checked on 2026-12-23 at da6af5b. The pages of the SID, the synth and the MIDI bridge, and Live, Knobs and Settings of the main board were mended after that and measured again the same day. Of the Looper and the Arranger only the headings, the names, the live regions and the keys that lost the focus when they went off are mended, what is open there is below.

What each statement rests on:
- Measured: read from the accessibility tree, or seen after real key events, with the mocks in Brave, by tools/reader
- Source: the document is linked at the end
- Inferred: follows from the code or from a source, not heard

No real screen reader was in this. What only a person with one can find out has its own list below.

## Rules for whoever builds a page

- Every control has a name that makes sense alone: "Delete Second tune" and not "Delete". The words that are printed on it are part of the name, in their order and at the start if possible: "Play this, SID" and not "Play SID with your keyboard". M, S, + and - need an `aria-label`.
- Use button, input, select, table, dialog. A `role` is a promise to build its keys too.
- State goes in an attribute: `aria-pressed`, `aria-expanded`, `aria-current`, `aria-selected`. The name stays the same while the state changes. "Record, pressed", never "Stop recording, pressed".
- Each screen has one heading of level 1 that says which one it is, hidden for the eye (`class="sr"`) where the look has another one. A title that changes, such as the sound or the tune, is `aria-level="2"`. Each area has a heading of level 2, hidden where the look has none.
- What a page fills in when it opens is not said.
- A value has its unit in words, `aria-valuetext` on a slider.
- Never write `<output>` for a value that a slider or a knob moves without `aria-live="off"`. An output is a live region by itself.
- The focus never falls to nothing. Whoever removes, redraws or disables the control that has it puts it on the next sensible one in the same step.
- Choosing something in a list or typing a value never moves the focus.
- A window takes the focus, keeps Tab inside if it is modal, closes with Escape and gives the focus back. One that is not modal closes when Tab leaves it. The browser does neither for a `popover`: no focus goes in, and it stays open behind.
- Single letters, digits, Space, Enter, Delete and arrows are commands only inside the grid or the piano they belong to. Every one of them has a button too. What worked from anywhere before stays so from the start, and Assistance has the other choice (owner, 2026-12-23).
- What can be dragged can be done with buttons.
- Results and errors are said once, by one `role="status"` that is on the page from the start and never hidden. Beat, counter, scopes and the row that plays are never said. During a count-in and a take the page says nothing.
- A canvas is `aria-hidden`, and what it shows is there in words.
- Look at it with 200 % and 400 % zoom, forced colours and reduced motion.

## What the page has for that

In web/app.js, in the part that both pages load:
- `say(text)` for results, `toast(text)` for what is seen as well, `toast(text, true)` for errors. Nothing else on a page needs `role="status"` for a result.
- `setOff(node, off)` in place of `node.disabled = off`, `setHidden(node, hidden, ...others)` in place of `node.hidden = hidden`, and `drawAgain(list, draw, ...others)` around whatever builds a list again. Each keeps the focus on something: on the same control if it is still there, else on the next one, else on the first of the others that can take it.
- `quietFor(ms)` makes every `role="status"` of the page silent, and `speakFromNow()` ends that. It is so until 1.5 s after the board is connected, and for 1.5 s after each change of the screen: what stands there is no news. `say` is not touched by it.
- `askJoin(name, typed, body)` joins a Wi-Fi, and `wifiNews()` says what has come of it. A page calls that one for each state that comes in.
- `sayFound(count)` says how many a search has found, 0.7 s after the last letter.
- `goTo(node)` and `goToFirst(...nodes)` put the focus somewhere on purpose.
- `assist(name)` reads a setting under Assistance. A new one is one entry in `ASSIST`: name, choices with the default first, one line of help. The event "assist" says that one was changed.

All scripts of a page share one space of names. A function that two of them have is the one of the later script, without a word: loops.js has an `offline` of its own, so one in app.js would never have said "Lost the connection" on the main board. tools_test.py looks for such pairs.

An element that is wrapped or moved while it has the focus loses it, also if it is back in the page at once. `addMark` does that to a control that gets its small knob, so it puts the focus back.

In a form, Enter in a text field presses the first submit key, and a `<button>` without a type is one. In the questions that was Cancel: whoever typed a name and pressed Enter had cancelled. Keys that do not submit get `type="button"`.

## How far a blind user gets today

| Task | Before | Now, measured |
|---|---|---|
| Add an instrument | The focus was gone after Add, nothing said that it joined | "1 instrument found", "SID 2 has joined as instrument 5", and the focus is on its card |
| Notice that one is gone | Nothing said it | Said after 5 s, and that it is back. A gap of 3 s is not said |
| Choose a sound on the SID | 39 messages for Piano, 28 for Upright Bass | At most 2 |
| Map a knob | Worked | Works, and with Shift and F2 from the control if there are fewer stops for Tab |
| Know which screen it is | The heading was "You play SID" or the name of the sound | Live, Player and so on |
| Open a screen | Sounds said 3 bits, Live 6 | At most 1, on every screen. The Looper says nothing |
| Open the list of guides | The focus stayed outside, and Tab left it open behind | The focus is on its heading, Escape goes back to the key, Tab out closes it |
| Join a Wi-Fi | Neither success nor what was wrong was said plainly, and the focus was gone | "Joining Example network", then that it has joined and the address. If it is refused, why, and the focus is in the password |
| Know which instruments are near | "No instruments found" while one stood under "Wants to join" | Both lists are in what is said |
| Follow the guide | Next said nothing, Tab fell off the page | Each step is read from its heading, Tab stays in the card |
| Save a sound under a name with Enter | Enter was Cancel | Saved |
| Play a SID tune | Worked, but it was not said which one plays | "Plays Second tune", also after Play, Next and a song. One that starts by itself is not said |
| Play the piano on Sounds | Tab never reached it, and a reader keeps the letters | A stop for Tab with the role application, so a reader passes the letters on (source, not heard) |
| Remove an instrument | The question had no name, and the focus went to Remove of the next instrument | The question is read, and the focus goes to the heading of the list |
| Know that the keyboard is unplugged | Nothing said it | Said after 1.5 s, and that it is connected |
| Record to a count-in | Can be started and ended. When the lead-in, the take or the end of it comes is not said | Not touched |
| Fix a note | Hardly. In the steps only "Bar 1, step 1.2" is said and not the note | Not touched |
| Build a song of scenes | Works: blocks and cells have full names and arrow keys | Not touched |
| Save and open a song | Works, but the focus is lost after each answer, and Open says nothing | Not touched |

Every control of the Player, Sounds, MIDI and Settings of the SID, of Live, Knobs and Settings of the main board and of both small pages was pressed with a real key, 503 in all. The focus was on the page after each. Before, 18 of them lost it.

What is good already and has to stay: titles, language, landmarks and a heading of level 1 on every screen, a link to skip the header, names for nearly every control, `aria-valuetext` on the faders, the mapping window, the Skin window, the keys of the Arranger.

## Open

Files are in host/esp32-web. Sizes are guesses in lines of code. Line numbers are those of da6af5b.

Looper, web_main/loops.js:
- 2059 and 1984. The keys are listened for on the whole window. Measured: with the focus on "Choose Piano", Q wrote a note into the loop, without a word. Breaks WCAG 2.1.4, level A. Fix: letters, digits, Delete, Backspace and arrows only while the focus is in the steps. A click with the mouse puts it there already. F keys and Ctrl stay as they are. 4 lines.
- 2011. After any choice in a list or a typed tempo the focus jumps to the steps. Measured: one arrow down in "Bars of the lead-in" and the reader is in the steps, so a value two further takes two journeys. Breaks WCAG 3.2.2, level A. Fix: only after a press with the pointer. 3 lines.
- 1812 and loops_look.js:124. The steps are one `role="application"` that has the focus as a whole, and the cursor is a class. What is in the cell is never said. Quick fix: the line at 1860 says it all, "Bar 1, step 1.1, A 3, velocity 80" or "empty". 6 lines. Right fix: a grid, see below. 60 to 90 lines.
- 1014. The song sheet is built again after every answer and every list, and the focus goes with it. Measured after Save, Rename with Escape, Delete with Escape and Open. Fix: `drawAgain`, after Delete the next row. The new sheet should do this from the start.
- 1005. Rename, Duplicate, Download and Delete have the same name in every row. Fix: `aria-label` with the name of the song. 4 lines.
- 712 and 961. "Delete? This can not be undone" starts on Delete. The source says the least harmful key gets the focus. Fix: Cancel. 1 line.
- 707. Open says nothing. Fix: "Opened First tune, 52 bars". 1 line.
- 1044 and 1144. Armed, recording, full and stopped are words in the list that nobody reads out. Fix: see "What is said and what is not". 12 lines.
- 1151. Record changes its name and its state: "Stop recording SID 2, pressed". Fix: the name stays. 3 lines, also at 1167.
- 290. Two takes in a row are both "Undo the take of SID 2", so an undo that worked sounds like one that did not. Fix: say "Undone: take of SID 2". 3 lines.
- 1851. The outputs of the note line are made again when the cursor goes from a note to an empty step, and with them the message. Goes with the grid.
- loops_look.js:67. The counter is plain text that changes with every step. It is not said, but a reader that stands on it loses its place. Fix: `role="img"` with a name for bar and beat, as on the Live page. 2 lines.

Mended there: the heading of level 1 is the name of the view, and that of the instrument is of level 2. The clock, the song, the loops and the pattern have a heading, hidden for the eye. Stop, Stop song, Clear, Half and the keys for the length of bars keep the focus when they go off. The place in the steps is said only while the focus is in them. A view that is added gets its heading from its name in `VIEWS`. The values of the note line, of the bars and of a block are no longer read out at each change.

Arranger, web_main/arrange.js:
- 426. Earlier and Later move the block and say nothing. Fix: say "Block 3 of 9". 2 lines.
- + Block, + Scene, From loops and To the order say nothing. Fix: "Block 9 added, Outro". 4 lines.
- 433. "Play from bar" has no upper end in words. Fix: `aria-valuetext` "bar 3 of 52, Intro". 2 lines.
- 449. The first cell of a row of the table of scenes is no heading of its row. Fix: `<th scope="row">`. 2 lines.
- 577. The name of a scene says "Drag it onto the order". Add "or press To the order". 1 line.

All pages:
- A press of an arrow on the volume is 1 of 255 and is said in percent, so two presses in a row can sound the same.
- The guide says some things only to the eye: "a lit lamp is good", "a hollow red lamp", "the lit key". The state is in the names, so nothing is missing, but the words do not help. Goes with the levels Short, Normal and Full.
- Small keys: the i is 18 px and the small knob 16 by 15 px. WCAG 2.5.8 wants 24 by 24 px, or enough room around a smaller one. That room was not measured. For a finger they are 24 px with a larger edge around them, and 44 px. Bigger ones for the mouse too would change the look for everybody, so that is for the owner to decide.

## The steps and the Tracker as a grid

- `role="grid"` with a name, rows with `aria-rowindex`, cells with `aria-colindex`, the names of the instruments as `columnheader`, the step as `rowheader`. One cell has `tabindex="0"` and the real focus, all others -1 (source: the grid pattern).
- In a grid NVDA changes to focus mode by itself (source), so arrows and letters reach the page. `role="application"` is then not needed for the steps, only for the piano.
- In: Tab. Out: Tab again, both ways. Escape ends a selection and never holds anybody in.
- A cell says "A 3, velocity 80, 3 steps long" or "empty". The reader adds row and column itself.
- Letters write notes, Delete removes, Shift with arrows selects with `aria-selected`.
- The row that plays is a class and nothing else. The page may scroll, the focused cell stays in the page.
- On glass there are no arrows and no letters. "Put a note here", Higher, Lower, Shorter and Longer are buttons already. What is missing is a way to a step: a tap on a cell by a reader is a click, which has to move the cursor there. 3 lines, inferred.

## What is only a picture

| Picture | What a blind user needs | Is it there |
|---|---|---|
| Notes of a loop, large and small | bars, how many notes, and the notes one by one | bars and count yes, the notes only with the grid |
| Lanes of the Arranger | who plays what in which bar | yes, in the names of the blocks and in the table of scenes |
| Scopes and live view | nothing, it is what one hears | wave, note and mute of each voice are there in words |
| Filter curve | type, cutoff, resonance | yes, in the three controls beside it |
| Wave of an oscillator, attack and decay | the settings | yes, in the faders |
| Lights of the beat, piano keys that light up | nothing | the click and the sound say it |
| Lamps in the header | connected or not | yes |
| Colours of scenes and voices | the name | yes |

Everything that can be dragged has another way: bars through Copy, Paste and Move, blocks through Alt with the arrows and the buttons, scenes through "To the order". WCAG 2.5.7 asks for that too. Bars get to another instrument by Copy, choosing that one, and Paste (read from the code, not tried).

## What is said and what is not

| What | How |
|---|---|
| Saved, opened, deleted, undone, copied | polite, once |
| A tune that was started, paused or stopped on this page | polite, once it is so. Not one that starts by itself |
| "Stopped by a key" and what is wrong with the sound module | polite, on every screen |
| The keyboard is unplugged or connected | polite. Left out with "Results only" |
| An instrument has joined, gone for 5 s or come back | polite. Not kept until a take is over yet. Left out with "Results only" |
| An error | `role="alert"`. It is meant to wait until a take is over, which is not built yet |
| The connection is lost | `role="alert"`, once it is gone for 5 s, also during a take. That it is back only if the loss was said. The notice on the page is there at once |
| How many networks or instruments were found, and what has come of joining a Wi-Fi | polite, once. A refusal is an error |
| A value while a fader is moved with the keys | by the fader itself, no live region |
| A value while a knob of the keyboard is turned | nothing. One hears it |
| Which knob was turned while mapping | polite, as it is today |
| Beat, bar, counter, time of a tune, scopes, load, the row that plays | never |
| Lead-in and take | nothing while they last, see below |

A take, so that no word falls on the music:
- Record is pressed: the reader says "pressed" by itself. Nothing more from the page.
- Lead-in: only the clicks, which are there and have a higher first beat of the bar.
- The take starts with the first beat after the clicks. No sound of its own.
- The loop is full and starts over: nothing. With "then stop recording" a short low tone if tones are on (Assistance, below).
- When recording has ended and no other take is on: "Recorded 4 bars, 12 notes on SID 2", polite.
- Messages that came meanwhile are kept, at most the last 3, and said after it.

## Assistance: a skin or a mode for blind users

No skin and no page of its own for blind users. The reasons:
- A page is not told that a reader is running. The ARIA documents describe how to work with readers and give no way to ask for one (inferred from their silence, not a quote).
- A switch would have to be found first, by the person who can not find things.
- WCAG allows a second version only as a fallback, and calls it the preferred way to make the content itself accessible (source).
- A skin changes colours. Nothing in the findings above is a matter of colour, so a skin could mend none of them.
- The normal page is most of the way there.

A few settings are worth it, for everybody. They are under Settings, with the name Assistance, on the SID and on the main board. Each browser remembers its own, and a browser that keeps nothing takes them until the page is loaded again:

| Setting | From the start | Other choice |
|---|---|---|
| Spoken messages | results, and who joins or leaves | results only: what comes of one's own keys, also that the added instrument has joined. Errors and a lost connection are always said |
| Letters play notes, on the SID | from anywhere | only in the piano: after a click on it, or once Tab has reached it. B, which folds the list of sounds, does the same |
| Digits choose an instrument, on the main board | from anywhere on Live | only while the focus is in the list of instruments |
| Fewer stops for Tab | off | on: the small knobs, the i and the guide marks are left out |

- Fewer stops, measured: 119 in place of 254 on Sounds, 74 in place of 114 on Live.
- What is left out is reached from its control: Shift and F1 reads its help, Shift and F2 opens the window that maps a knob to it. Without Shift these keys choose an instrument on the Looper. Every guide is behind Guide at the top. If more than one i is near, Shift and F1 again goes on to the next, 3 at most. Those of a control that is off are left out with it. An i or a knob that no control leads to stays a stop. The page test goes through all of them.
- WCAG 2.1.4 asks that single letters can be switched off or work only in their part. With "Only in the piano" and "Only in the list" they do, from the start they do not. That was decided on 2026-12-23, so that nothing changes for whoever plays with the letters.

Later, once the Tracker is in: how much is said, the note as a sound while the cursor moves, questions such as "where am I", the song in words, and tones at the end of a lead-in and of a take.

For people with low vision who use the skins:
- High contrast is enough as a skin. The build holds it at 7 to 1 for text, which is what level AAA asks for (source: check_skins.py and WCAG 1.4.6).
- A skin with larger text and keys is not worth it. The zoom of the browser does that for every skin, and it keeps working on new pages. A skin of that kind would need its own look at each page, 80 to 150 lines and the upkeep.
- What the zoom needs is room. In a window under 600 px high, which is what 200 % leaves, the bar of the Player, the piano, the folded panel and the clock scroll along and no longer cover the page.
- Measured at 200 % and at 400 %, windows of 640 by 450 and 320 by 256: nothing sticks out at the side on Player, Sounds, MIDI, Settings, Live and Knobs, nor on the two small pages. The Looper is open, at 100 % and 1280 px wide it stuck out by 14 px with "Take over" in the list.
- Contrast themes of Windows: a key that is pressed and what is chosen have the colour of the theme for that, a key that is off its grey. Measured in Brave with forced colours. The keys of the Looper and the Arranger that are no `.key` were not looked at.
- Reduced motion: respected by the page where it has animations. The line that runs over the notes and the pages of the steps that turn go on, they are the display itself. Follow switches the turning off.

## Keeping it that way

Both tools need Python and Brave, and the Looper's mock needs g++. They open no window and make no sound.

- `python tools/reader/check_pages.py` starts the mocks and goes over every screen, tab, sheet and window. It ends with 1 if something is wrong. Parts can be run alone:
  - `names`: a control, a graphic or a table without a name, something without a role that takes the focus, no title or language, not one heading of level 1 with the name of the screen, a heading of an area that is missing or stands there twice, a name without the words that are printed on the control, more than 1 message when it opens. 4 minutes with `sounds`
  - `press`: presses every control with a real key, and the focus must not be on `body` after it. 6 minutes
  - `sounds`: choosing a sound gives at most 2 messages
  - `tasks`: adding an instrument, one that goes and comes back, the guide, the help, the digits, the tempo, a question, the tune that plays, the volume, the keyboard, the search, leaving the first setup, joining a Wi-Fi, a connection that drops, the window that maps a knob, stopping the song
  - `assist`: each setting under Assistance on and off, after a reload, and in a browser that refuses localStorage
  - `--only sid`, or band, looper, bridge, synth. `--width 1024 --height 768 --touch` for a tablet
- It was run on the pages as they were at a076da2 first and failed 26 times there.
- What is known and not mended yet is in `KNOWN` in that script. Take the line out with the fault. It is empty today.
- `python tools/reader/reader.py` is the blind reviewer's tool: it shows a page only as a reader gets it, and presses keys. `check URL` runs the check of names on one page. Same names in one place, names of one letter, headings that skip a level and sliders without a unit are listed and do not fail it.
- The blind reviewer is somebody who gets the tasks of the table above, the address of a mock and this tool, and is told not to open the source, the styles or a picture. The report is what could not be found out from what was said. Every new view goes through it before the review of the code.
- Do not edit a page while a check runs: the mocks read the files at each request.

## Test by hand with Narrator, 15 minutes

For the bench, with headphones and eyes closed. Narrator is part of Windows. Ctrl, the Windows key and Enter start and end it. Ctrl alone makes it silent. Caps Lock is its own key. If a key below does something else, its own help is Caps Lock and F1.

- Before: open the Live page of the main board, one SID in the band, a keyboard plugged in. Put a hand on Tab and on Ctrl. Start Narrator, close your eyes.
- 2 minutes, Live. Press H until you hear "You play", or Tab if H does nothing. Then go on with Tab. Do you know at each stop what the key would do, and for which instrument?
- 1 minute. Turn a knob of the keyboard that is mapped. Does it start to talk? It should not.
- 3 minutes, Looper. Find "Record after a lead-in" with Tab, press Space, play four bars, press Space again. Did a voice talk over the clicks or the take? Did you know when the take began and that it had ended?
- 3 minutes. Go on with Tab to "Steps of the loop". Arrows down. Do you hear which note is there? Press Delete on one. Do you know that it is gone? Get out with Tab.
- 2 minutes. Find the Song key, save under a new name, open another song. Were you told that it was saved and what is open? Where are you afterwards, does Tab go on from the sheet?
- 2 minutes, page of the SID, Sounds. Type "bass" in the search, arrow down, Enter. How long does it talk before you can go on?
- 1 minute. Pull the power of the SID. Are you told on the main board?
- 1 minute. Anything you had to open your eyes for: write down where.

## What only a person with a reader can find out

- Whether NVDA, JAWS and Narrator really speak each of the many messages, or drop some
- Whether a toast that appears together with its text is spoken
- Whether speech and the click get in each other's way, and how loud either should be
- The delay of a key in focus mode, and whether typing notes is any fun
- VoiceOver and TalkBack: the faders with swipes, the grid, the piano. The source warns that sliders of one's own may not work there. Safari was not tried at all
- Whether a press by a reader counts as a press of the pointer, which decides if the focus jumps to the steps (loops.js:2011)
- Braille, and voice control
- Whether the texts are too long. Most blind users have opinions on that, and theirs counts

By the survey of WebAIM (number 10) JAWS with Chrome and NVDA with Chrome are the two most common pairs, Narrator is the main reader of under 1 %, and on phones VoiceOver leads. So the test above finds the coarse faults, and a user of NVDA has to try it after that. NVDA is free.

## Sources

Read on 2026-12-23, through a tool that shortens long pages:
- WCAG 2.2: https://www.w3.org/TR/WCAG22/ and the pages on 2.1.4, 2.5.7, 3.2.2, 4.1.3 and conformance under https://www.w3.org/WAI/WCAG22/Understanding/
- ARIA Authoring Practices Guide: grid, dialog, slider, keyboard interface, read me first, https://www.w3.org/WAI/ARIA/apg/
- ARIA 1.2, roles status and timer: https://www.w3.org/TR/wai-aria-1.2/
- `output` is a status: https://www.w3.org/TR/html-aria/
- When NVDA changes its mode: source/browseMode.py in https://github.com/nvaccess/nvda
- WebAIM Screen Reader User Survey 10: https://webaim.org/projects/screenreadersurvey10/

- Keys of Narrator: https://support.microsoft.com/, "Narrator keyboard commands and touch gestures". That H jumps to the next heading while scan mode is on is listed there only for the legacy layout, so it may be another key on the bench PC
