# Screen readers and the keyboard

How the web pages have to be built so that somebody who does not see them, or uses no mouse, can play in the band. First checked on 2026-12-23 at da6af5b. The pages of the SID, the synth and the MIDI bridge, and Live, Knobs and Settings of the main board were mended after that and measured again the same day. The Looper and the Arranger were mended with the Tracker, which was built that way from the start. What is open there is below.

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
| Record to a count-in | Can be started and ended. When the lead-in, the take or the end of it comes is not said | "Lead-in" or "Waits for your first key", "Recording", then nothing until "Recorded 2 notes on Drums", which is what the take has added, or "Nothing recorded on Drums" |
| Fix a note | Hardly. In the steps only "Bar 1, step 1.2" is said and not the note | The steps are a grid. Each cell says where it is and its note, or that it is empty, and Tab leads out |
| Know where one is in a long song | "empty, cell, column 2". Whoever tried it walked 16 rows and took bar 4 for bar 1 | "Bar 4, beat 1, empty", and of the place only what is new, see below |
| Build a song of scenes | Works: blocks and cells have full names and arrow keys | "Block 2 of 3" after a move, what was added, and each row of the table has its heading |
| Save and open a song | Works, but the focus is lost after each answer, and Open says nothing | "Saved as Verse idea", "Opened Verse idea", and the focus stays in the row |

Every control of the Player, Sounds, MIDI and Settings of the SID, of Live, Knobs and Settings of the main board and of both small pages was pressed with a real key, 503 in all. The focus was on the page after each. Before, 18 of them lost it.

What is good already and has to stay: titles, language, landmarks and a heading of level 1 on every screen, a link to skip the header, names for nearly every control, `aria-valuetext` on the faders, the mapping window, the Skin window, the keys of the Arranger.

## Open

The File sheet has nothing open that is known: the focus stays in it, each key of a row names its song, a question starts on Cancel, and Open says what it has opened. main_board/tools/file_sheet_test.py goes through it, over each of the three views.

The steps and the rows of the Tracker:
- Letters write notes from anywhere on the Looper from the start, which breaks WCAG 2.1.4, level A. "Only in the steps" under Assistance ends that. Decided by the owner on 2026-12-23 for all of Assistance: as before from the start.
- After Space the song plays from where it was started before, not from the cursor. Shift and Space does that. Both now say the bar. Whether Space should start at the cursor after a stop is a question for the owner, see docs/plan.md.
- The keys to go by ear were never tried with a screen reader that has a key of its own at the same place, see "Going by ear".

All pages:
- A press of an arrow on the volume is 1 of 255 and is said in percent, so two presses in a row can sound the same.
- The guide says some things only to the eye: "a lit lamp is good", "a hollow red lamp", "the lit key". The state is in the names, so nothing is missing, but the words do not help. Goes with the levels Short, Normal and Full.
- Small keys: the i is 18 px and the small knob 16 by 15 px. WCAG 2.5.8 wants 24 by 24 px, or enough room around a smaller one. That room was not measured. For a finger they are 24 px with a larger edge around them, and 44 px. Bigger ones for the mouse too would change the look for everybody, so that is for the owner to decide.

## The steps and the Tracker as a grid

Both are built this way:

- `role="grid"` with a name, rows with `aria-rowindex`, cells with `aria-colindex`. No `rowheader` and no `columnheader`: the place is in the name of the cell, and a reader that reads headers by itself would say it twice. The names of the instruments stand above the rows as groups with their keys. One cell has `tabindex="0"` and the real focus, all others -1 (source: the grid pattern).
- In a grid NVDA changes to focus mode by itself (source), so arrows and letters reach the page. `role="application"` is then not needed for the steps, only for the piano.
- In: Tab. Out: Tab again, both ways. Escape ends a selection and never holds anybody in. In a control around the steps, in the top of the page, or with the focus nowhere it goes back to the cursor. On the Looper and the Arranger it first ends a selection and puts the panel of the bars away, and the next one goes back. What lies on top closes first: a question, the sheet, a help text that was opened. From nowhere it only takes the focus: nothing scrolls, and the bars that are shown stay as they are, also when the band stops. From a control it shows the cursor. One Escape does one thing: what it closes was seen when the key went down.
- A cell that gets the focus says first what is new about its place, short, and then what is in it. What did not change is not said again:

| Move | Said |
|---|---|
| in from outside | "Bar 4, beat 1, SID, empty" |
| a step down in the bar | "2.3, C 4, velocity 100", on a beat "Beat 3, empty" |
| into another bar | "Bar 5, beat 1, C 4, velocity 100" |
| into another block | "Block 2, Verse, bar 5, beat 1, C 4, velocity 100" |
| to the velocity of the same note | "velocity 100, hex 64, C 4" |
| to another instrument | "Drums, C 2, velocity 118" |
| to an empty cell beside a note of the same instrument | "Beat 2, empty here, D 2 in note 2", in Short only "Beat 2" |
| to a cell where a note goes on, beside one that begins | "Beat 2, held here, C 4 in note 2 and F 5 in note 3", in Short only "Beat 2, held" |
| into a further round of a pattern that is shorter than its block | "Bar 6, beat 1, repeat, C 2, velocity 118", and "repeat" once for the bar |
| with Shift | "2 bars, SID, empty", then only what is new: "2 bars and 1 step". From the first step of a bar Shift with Page up and down takes whole bars |
| where the notes were still being read | all of the place, and once more with the note when it has come |

- All other cells have the full place behind what is in them, "C 4, velocity 100, SID, bar 4, beat 2.3", for whoever goes through the page without the focus. The name changes before the focus comes and after it has gone, never under it, but for a note that is changed there.
- A place is a beat, 2 or 2.3 for the third step of beat 2. A step is a row of the grid, as in "every step", "3 steps long" and "Edit step", and nothing else. For the eye the line of the cursor still says "Bar 1, step 2.3", and has the other word for a screen reader.
- Letters write notes, Delete removes and says what is gone, Shift with arrows selects with `aria-selected`. A note that replaces another says so: "C 4 in place of A 4". In a repeat a note goes to where the pattern plays first, and that is said: "E 4, at bar 5 and in its repeats".
- Another song begins at its first step, in the first column of notes, and the cell says all of its place. The cursor of the song before says nothing about this one, and a melody went into its third column of notes. That is so too when the song was opened while the page had no connection. After a loss or a restart of the board with the same song nothing moves, and a name that comes late moves nobody who has moved or picked something meanwhile. In the Tracker Mute and Only over a column say its number, since the line of the cursor has both too.
- Behind what lies over the page nothing scrolls either: Page up and down, Home, End, the arrows and Space are held back there, also Alt with an arrow up or down, which is a page for the browser. With the focus nowhere the browser scrolls what the mouse was pressed in last, so `scrollsBehind()` in loops.js keeps that. What is open itself scrolls.
- Picking a bar above the notes puts the cursor on its first step and says so, or what is typed next would go somewhere else. A bar of another loop leaves the steps where they are, "The steps stay at SID, pattern 2", and the first note after that says all of its place: "D 4, bar 1, beat 1.2, SID, pattern 2".
- With something over the page no key is for the song behind it: a question, the File sheet, the skins, the window of a knob, a guide or the list of them, and it does not matter whether the focus is in there or nowhere. `isCovered()` in loops.js knows them, so a new kind goes in there. Only the File sheet can have the focus beside it, when a mouse has put it in the steps. The keys are for the steps then, and Escape closes the sheet.
- Follow that goes off because the cursor was moved says so, once.
- Words that are only for a mouse, such as how late a note is, are a `title` on an empty element over the cell with `aria-hidden`. On the cell itself a reader has them as a description and says them a second time.
- After Escape the cell says its place again, and no longer how much was selected.
- The row that plays is a class and nothing else. The page may scroll, the focused cell stays in the page.
- On glass there are no arrows and no letters. "Put a note here", Higher, Lower, Shorter and Longer are buttons already. A tap on a cell by a reader is a click (inferred), and a click moves the cursor there.

### Going by ear

Since 2026-12-24, the same in the Looper, the Arranger and the Tracker. The keys work as the letters do, from anywhere on the page or only in the steps. They go by their place, here as printed on a US keyboard, as the letters for the notes do. The same are keys on the page when "Keys to go by ear" is on Shown.

| Key | Does | Said |
|---|---|---|
| `;` and `'` | the note before, the next note. In the Tracker through the whole song of the instrument, past blocks where it is silent. On a velocity it stays on velocities, on a knob value it goes to the next one of those | the cell, or "No note after this" |
| `[` and `]` | the beat before, the next beat | the cell, or "This is the last beat" |
| `\` | the start of the bar | the cell, or "Start of the bar" |
| `` ` ``, left of the 1 | nothing moves | "Block 2 of 8, Verse. Bar 5 of 52, beat 1. Drums, pattern 1. C 2, velocity 118. The song plays, bar 7", how much is selected, and that the loop is muted |
| Shift and that one | nothing moves | "Bar 5, Drums, F sharp 2, every step. Beat 1, C 2. 2, D 2. 2.3, C 2" and so on |
| Shift and F1, on a step | nothing moves | the help of the keys, a part for each press |

What somebody asks for with these keys is said at once, also during a take, which holds back all else.

What is in the bar comes in the order it sounds. A note that goes through the whole bar in the same distance is said once and first, three or more of the same in a row are one entry, and after 16 entries comes "And 5 more notes". Bars with knob values say how many.

No screen reader may want these keys for itself. Looked at on 2026-12-24:
- NVDA: its single keys in browse mode are letters, digits and the comma. In focus mode, which it takes in a grid by itself, nearly all keys go to the page (source: user guide).
- Narrator: letters, digits, comma and period in scan mode (source: Microsoft). That is why comma and period are not used here.
- JAWS: letters and digits (source: WebAIM. The list of its maker refuses to be read by a tool, so this is second hand).
- VoiceOver: single keys only while Quick Nav is switched on for them, and whoever uses it can change them. Its default list was not found, so this is open.
- On many European keyboards the same places have letters such as ö and ä, or a key that waits for the next letter. The page looks at the place only. `-` and `=` stay the octave wherever they are printed.

Speech in the steps, under Assistance:

| | Short | Normal | Full |
|---|---|---|---|
| A note | "2.3, E 3" | "2.3, E 3, velocity 90" | "2.3, E 3, velocity 90, 3 steps long, with G 3" |
| An empty step | "3.2" | "3.2, empty" | as Normal |
| Coming from outside | the place | the place | the block too |
| The bar | up to 8 entries | up to 16 | up to 64, with the velocities |
| The song in words | "Block 2, Verse. Drums in. Synth out. 2 others change" | "Block 2, Verse, bars 5 to 12. Drums comes in with pattern 1. Synth stops. SID and Piano go on" | also with which pattern they go on |

How long a note is, is said to half a step. The exact number is in the line of the cursor. In Short and Normal a key that makes it longer or shorter says it.

Hear the note: the cursor has to rest for 0.12 s, then the board plays the note on its instrument for 0.3 s and ends it by itself, so that none hangs when the page is closed or the radio drops. Of a quick run only the last one sounds. Nothing is heard while the band runs, something records or is counted in, bars are being selected, or a tune is on there, also a paused one, which a key would end. The page says why, once each time that begins. It is not recorded, no step for undo and no change of the song. A loop that is muted can be heard this way.

The song in words: a list below the lanes of the Arranger and the rows of the Tracker, a line for each block. One stop for Tab, the arrows go through it, Enter goes to the notes of that block. No key writes there.

Tones for a take, from the browser like the metronome: a high one on the first beat of a take after its lead-in, planned with the clicks, and a low one when the take has ended. The low one comes when the board has told it, up to 0.3 s late. No click of the metronome is lost for them: a click that is with the audio already stays there when the plan changes.

## What is only a picture

| Picture | What a blind user needs | Is it there |
|---|---|---|
| Notes of a loop, large and small | bars, how many notes, and the notes one by one | yes: bars and count in the name, the notes in the grid |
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
| Saved, opened, deleted | polite, once |
| Undo and Redo | what it was, whose and where: "Undone: velocity of 4 notes, Drums, bar 2". The board says only the kind of step, so the page compares the notes and the song before and after. A paste is called one. If the page can not see a difference it says what the board said, and at once if nothing that it shows is still on its way |
| Copy, cut, paste, delete and changes of a selection | what and how much: "6 notes copied, 2 bars", "Pasted 6 notes at bar 5". Into the repeat of a short pattern: the bar where it plays first, "and in its repeats", since that is what is written. For a single cell its new name says it |
| Where it plays from | "Plays from bar 5" and "Stopped at bar 12", with Space, Shift and Space, and the keys on the page. Without a song only "Stopped" |
| Enter on an instrument while the song plays | what it did: "SID stops at the next bar. The song brings it back at bar 5". Pressed again "SID is silent. The song brings it back at bar 5", or "The song does not bring it back" |
| A key that can do nothing | why: "SID is silent here. Give it a pattern in the scene first", "Nothing to change here" |
| Another page has opened a song | polite and as a message on every screen, once and at once: "Night drive was opened on another page". After a loss it comes after "Connected again", and after an error that stands there. Until a second after it, and after the last key that was refused, nothing of the song is changed in any view: no note, bar, block or scene, no Undo and no new take. Who types did not know that the cursor is in another song. Tempo, Beats in a bar and Mute work, and Record ends a take that runs. A page that is hidden, in another tab, says it when it is seen again, and holds the changes until then. If several were opened, that goes for the last one. Not for a song that this page opens: until the board has answered, 30 s at most, a key says "The song is being read. Try again in a moment". Not twice when the next line says it already |
| What that song has taken away | an error: "Another song was opened meanwhile, Night drive, so the last change was not made. Wait a second". Each key that is refused starts that second again. The same words again after 3 s at the earliest while somebody types on, and at once when a song was opened once more, also one of the same name |
| The board has restarted | the same way: "The board has restarted. Night drive is open". Without a saved song it says Untitled. If the song had unsaved changes and the board has a new copy of it: "Untitled is open, and a copy of Night drive is under File", or "a copy of the song before it" if that had no name. It says a copy and not the changes, since the copy can be 30 s older. A restart before the first copy is written has none, and nothing is said of one. Notes are taken at once after a restart, also into a song without a name, which may be another one than before. Only if a song of another name is open they wait as above. If the instruments are not all back yet, the song has no name until then, and "Night drive is open again" follows |
| A copy of a song is about to make room for the next one | after that, and once the last note or result has stood for 1.5 s, but within 5 s for who types on. Then it is read at once like an error, or the next note would take its place. With what to do: "To keep the older copy, of Night drive, open it within 30 seconds or save the open song. The next copy takes its place" |
| A note is typed or deleted in the Tracker before the song is read, after a loss or with another song | an error, not again within 3 s: "The song is being read. Try again in a moment". No note is changed then. While the same song is only read again typing goes on |
| A tune that was started, paused or stopped on this page | polite, once it is so. Not one that starts by itself |
| A key that is refused because the board is not connected or something is still being read | an error, at once and in place of the one before it. One that waits its turn is dropped at a new connection and when a later key has changed something |
| A result that comes back at once, with another one between | both: it waits until the other one has stood for 100 ms, or a screen reader would find that nothing has changed |
| "Stopped by a key" and what is wrong with the sound module | polite, on every screen |
| The keyboard is unplugged or connected | polite. Left out with "Results only" |
| An instrument has joined, gone for 5 s or come back | polite. Left out with "Results only" |
| An error | `role="alert"`. During a take it waits until that is over, and none is lost |
| The connection is lost | `role="alert"`, once it is gone for 5 s, also during a take. That it is back only if the loss was said, and with the first message: a board without a place for one more page opens a connection and closes it at once, and that is still lost. The notice on the page is there at once. A page that gets no connection from the start has both after 5 s, and what fills it when the board answers is not read out |
| How many networks or instruments were found, and what has come of joining a Wi-Fi | polite, once. A refusal is an error |
| A value while a fader is moved with the keys | by the fader itself, no live region |
| A value while a knob of the keyboard is turned | nothing. One hears it |
| Which knob was turned while mapping | polite, as it is today |
| Beat, bar, counter, time of a tune, scopes, load, the row that plays | never |
| Lead-in and take | that they begin, once each. Then nothing while they last, see below |

A take, so that no word falls on the music:
- Record is pressed: the reader says "pressed" by itself.
- Lead-in: the page says "Lead-in", or "Waits for your first key" if it does. Then only the clicks, which are there and have a higher first beat of the bar.
- The take starts with the first beat after the clicks: "Recording", once. A high tone on that beat if tones are on.
- The loop is full and starts over: nothing. With "then stop recording" a low tone if tones are on (Assistance, below).
- When recording has ended and no other take is on: what the take has added, "Recorded 12 notes on SID 2", with the bars in front if the loop was empty, or "Nothing recorded on SID 2", polite. If a song that is opened, here or on another page, has ended the take, nothing is said of it but the song, and what waited comes after that. The low tone comes.
- Messages that came meanwhile wait: the last of the results is said after it, and every error.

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
| Letters write notes, on the main board | from anywhere on the Looper, the Arranger and the Tracker | only in the steps. Goes for letters, digits, signs, Delete, Backspace and Insert, not for the arrows, Ctrl and the F keys |
| Fewer stops for Tab | off | on: the small knobs, the i and the guide marks are left out |
| Speech in the steps, on the main board as the next four | Normal | Short or Full, see "Going by ear" |
| Hear the note | off | on: moving onto a note plays it while the band stands still |
| Keys to go by ear | hidden | shown: seven keys on the page, in the line below the steps. The keys of the computer for that work either way, wherever letters write notes |
| The song in words | hidden | shown, on the Arranger and the Tracker |
| Tones for a take | off | on: a high one where it begins after a lead-in, a low one when it has ended |

- Fewer stops, measured: 119 in place of 254 on Sounds, 74 in place of 114 on Live.
- What is left out is reached from its control: Shift and F1 reads its help, Shift and F2 opens the window that maps a knob to it. Without Shift these keys choose an instrument on the Looper. Every guide is behind Guide at the top. A long help, that of the keys, is read in parts: Shift and F1 again, or Enter on its i, goes on to the next one. If more than one i is near, Shift and F1 then goes on to the next, 3 at most, and each begins with its name. Those of a control that is off are left out with it. An i or a knob that no control leads to stays a stop. The page test goes through all of them.
- WCAG 2.1.4 asks that single letters can be switched off or work only in their part. With "Only in the piano", "Only in the list" and "Only in the steps" they do, from the start they do not. That was decided on 2026-12-23, so that nothing changes for whoever plays with the letters.

For people with low vision who use the skins:
- High contrast is enough as a skin. The build holds it at 7 to 1 for text, which is what level AAA asks for (source: check_skins.py and WCAG 1.4.6).
- A skin with larger text and keys is not worth it. The zoom of the browser does that for every skin, and it keeps working on new pages. A skin of that kind would need its own look at each page, 80 to 150 lines and the upkeep.
- What the zoom needs is room. In a window under 600 px high, which is what 200 % leaves, the bar of the Player, the piano, the folded panel and the clock scroll along and no longer cover the page.
- Measured at 200 % and at 400 %, windows of 640 by 450 and 320 by 256: nothing sticks out at the side on Player, Sounds, MIDI, Settings, Live and Knobs, nor on the two small pages. The Looper is open, at 100 % and 1280 px wide it stuck out by 14 px with "Take over" in the list.
- Contrast themes of Windows: a key that is pressed and what is chosen have the colour of the theme for that, a key that is off its grey. Measured in Brave with forced colours. The keys of the Looper and the Arranger that are no `.key` were not looked at.
- Reduced motion: respected by the page where it has animations. The line that runs over the notes and the pages of the steps that turn go on, they are the display itself. Follow switches the turning off.

What somebody with a real reader should check first in the grids, since none of it was heard:
- NVDA can read the row and the column of a cell by itself (Report table headers and Cell coordinates, under Document formatting). The grids have no headers, so only numbers can come, "row 53, column 2", which say nothing here. If they come after each arrow, turn Cell coordinates off and write down whether that helped. If it does not, `aria-rowindex` and `aria-colindex` are what to take out.
- The place is said once, and before the note. If a reader says "cell" or "selected" between the two or after each cell, note where.
- With Shift and an arrow the size is part of the name of the cell. Is it heard, or does "selected" cut it off?
- After Undo the message is polite and the cell under the cursor may get another name at the same moment. Are both heard, and which first?
- JAWS and Narrator read grids in their own way. The same four questions.

## Keeping it that way

Both tools need Python and Brave, and the Looper's mock needs g++. They open no window and make no sound.

- `python tools/reader/check_pages.py` starts the mocks and goes over every screen, tab, sheet and window. It ends with 1 if something is wrong. Parts can be run alone:
  - `names`: a control, a graphic or a table without a name, something without a role that takes the focus, no title or language, not one heading of level 1 with the name of the screen, a heading of an area that is missing or stands there twice, a name without the words that are printed on the control, more than 1 message when it opens. 4 minutes with `sounds`
  - `press`: presses every control with a real key, the three views of the song and the File sheet too, and the focus must not be on `body` after it. 12 minutes
  - `sounds`: choosing a sound gives at most 2 messages
  - `tasks`: adding an instrument, one that goes and comes back, the guide, the help, the digits, the tempo, a question, the tune that plays, the volume, the keyboard, the search, leaving the first setup, joining a Wi-Fi, a scan that nobody asked for, a connection that drops, the window that maps a knob, stopping the song
  - `assist`: each setting under Assistance on and off, after a reload, and in a browser that refuses localStorage
  - `--only sid`, or band, looper, bridge, synth. `--width 1024 --height 768 --touch` for a tablet
- It was run on the pages as they were at a076da2 first and failed 26 times there.
- `python host/esp32-web/main_board/tools/reader_test.py` goes through the three views of the song with the real looper behind them: what each cell says, takes, the keys to go by ear, the levels of speech, hear the note, the song in words and the tones. 5 minutes.
- What is known and not mended yet is in `KNOWN` in that script. Take the line out with the fault. It is empty today.
- `python tools/reader/reader.py` is the blind reviewer's tool: it shows a page only as a reader gets it, and presses keys. `check URL` runs the check of names on one page. Same names in one place, names of one letter, headings that skip a level and sliders without a unit are listed and do not fail it.
- The blind reviewer is somebody who gets the tasks of the table above, the address of a mock and this tool, and is told not to open the source, the styles or a picture. The report is what could not be found out from what was said. Every new view goes through it before the review of the code.
- Do not edit a page while a check runs: the mocks read the files at each request.

## Test by hand with Narrator, 17 minutes

For the bench, with headphones and eyes closed. Narrator is part of Windows. Ctrl, the Windows key and Enter start and end it. Ctrl alone makes it silent. Caps Lock is its own key. If a key below does something else, its own help is Caps Lock and F1.

- Before: open the Live page of the main board, one SID in the band, a keyboard plugged in. Put a hand on Tab and on Ctrl. Start Narrator, close your eyes.
- 2 minutes, Live. Press H until you hear "You play", or Tab if H does nothing. Then go on with Tab. Do you know at each stop what the key would do, and for which instrument?
- 1 minute. Turn a knob of the keyboard that is mapped. Does it start to talk? It should not.
- 3 minutes, Looper. Find "Record after a lead-in" with Tab, press Space, play four bars, press Space again. Did a voice talk over the clicks or the take? Did you know when the take began and that it had ended?
- 3 minutes. Go on with Tab to "Steps of the loop". Arrows down. Do you hear which note is there, and in which bar and step you are? Is the place said twice, or is a "row 5, column 2" of the reader said on top of it? Press Delete on one. Do you know that it is gone? Get out with Tab.
- 2 minutes. In the same steps press `'` a few times, then the key left of the 1, then that one with Shift. Did each of them arrive at the page, or did the reader do something of its own? Could you repeat what is in the bar? Switch on Hear the note under Settings, Assistance, and go on: do the note and the voice get in each other's way?
- 2 minutes. Find the File key, save under a new name, open another song. Were you told that it was saved and what is open? Where are you afterwards, does Tab go on from the sheet?
- 2 minutes, page of the SID, Sounds. Type "bass" in the search, arrow down, Enter. How long does it talk before you can go on?
- 1 minute. Pull the power of the SID. Are you told on the main board?
- 1 minute. Anything you had to open your eyes for: write down where.

## What only a person with a reader can find out

- Whether NVDA, JAWS and Narrator really speak each of the many messages, or drop some
- Whether a toast that appears together with its text is spoken
- Whether speech and the click get in each other's way, and how loud either should be
- The delay of a key in focus mode, and whether typing notes is any fun
- VoiceOver and TalkBack: the faders with swipes, the grid, the piano. The source warns that sliders of one's own may not work there. Safari was not tried at all
- Whether a press by a reader counts as a press of the pointer, which decides if the focus goes to the steps (web_main/loops.js)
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
- Read on 2026-12-24 for the keys: the user guide of NVDA, https://download.nvaccess.org/documentation/userGuide.html, the keys of Narrator, https://support.microsoft.com/help/22809, the keys of JAWS by WebAIM, https://webaim.org/resources/shortcuts/jaws, and Quick Nav of VoiceOver, https://support.apple.com/guide/voiceover/vo27943/mac
- WebAIM Screen Reader User Survey 10: https://webaim.org/projects/screenreadersurvey10/

- Keys of Narrator: https://support.microsoft.com/, "Narrator keyboard commands and touch gestures". That H jumps to the next heading while scan mode is on is listed there only for the legacy layout, so it may be another key on the bench PC
