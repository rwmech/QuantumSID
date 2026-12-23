# Loops on the main board

The looper itself is `common/band_looper.h`, with its rules in the head of that file and in [common/README.md](../../../../common/README.md). Here is what stands between it and the page. In the firmware `../looping.cpp` holds the looper and uses these files. On a PC the page runs against the real looper too.

| File | What it does |
|---|---|
| `loop_json.h`, `loop_json.cpp` | what the page is told about the loops, a loop as bytes, and the check of everything the page asks for |
| `song_json.h`, `song_json.cpp` | the song for the page: a MIDI file that comes in, what is in it and where each part would go, loading it, the file that goes out, play and stop |
| `song_edit.h`, `song_edit.cpp` | every change of the scenes and the order the page can ask for, the song as the page gets it, and what undo keeps of it |
| `loop_json_test.cpp`, `song_edit_test.cpp`, `song_random_test.cpp`, `run.py` | the PC tests of it, the third one with anything at any time from fixed seeds. `run.py` also builds the next one |
| `loop_host.cpp` | the looper and the song as a program for the PC, one question and one answer in a line |
| `../tools/mock_loops.py` | the page with that program behind it, and the made-up band of `mock_main.py` |
| `../tools/loops_test.js`, `../tools/arrange_test.js` | click and type through the page, the Looper and the Arranger |
| `../../web_main/loops.js` | what the page does: copies of the loops, edits, keys, pictures |
| `../../web_main/loops_look.js`, `loops.css` | how it looks, and nothing else |
| `../../web_main/arrange.js`, `arrange.css` | the Arranger, the second view of the song, see "The views of the page" |

```
python main_board/loops/run.py
python main_board/loops/run.py --bugs
python main_board/tools/mock_loops.py --demo
```

- The tests need g++ and the cJSON of ESP-IDF, as those of the main board do. The mock builds its program at every start, so a script that starts it needs g++ on its PATH too. Without it a mock whose program is still up to date runs, and one after a change of the C++ does not come up at all, and its page says only that localhost refused the connection.
- The mock serves `http://localhost:8082/#loops`. For the page test start it without `--demo` and open `/?test#loops`. Start it again before each run. Run it at 1920 and 1180 wide, the second one also with a coarse pointer.
- The page test takes 3 to 4 minutes and writes its result into the page at the end, in `<pre id="test-results">`, with `N of M passed` as the last line. `window.loopTestResults` has the lines so far. A browser started with `--dump-dom` does not wait for that and gives an empty or unfinished page. Instead start headless Brave with `--remote-debugging-port=PORT`, a `--user-data-dir` of its own and `--window-size=1920,1080`, open the page, and ask every half second over the DevTools protocol, with `Runtime.evaluate`, until it answers, for up to 8 minutes. Ask for the `pre` whose text begins with `window.loopTestResults.join('\n')` and ends in `passed`, that is the one of this run, complete, and a check that holds also if another script of the page writes a `pre` of that id. A coarse pointer: `--blink-settings=primaryPointerType=2,availablePointerTypes=2,primaryHoverType=1,availableHoverTypes=1`. Start it with `--autoplay-policy=no-user-gesture-required` too: the test presses nothing a browser counts as a person, so without it the click stays silent and the checks of the click fail. And always with `--mute-audio`: a headless Brave plays the metronome out of the speakers of the PC, which the owner hears (2026-12-22). Muted, the click still runs and its checks pass.
- Several mocks can run from one tree at once: each builds its program as one of 8 `loop_host-N.exe` in `.pio/loop_tests`, held by a lock file while it runs. Before that, a second mock could not write over the program of the first one, which Windows does not allow, and stopped, so its page never got a result.

## Good to know before changing something

- `loops.js` finds everything by `data-do` (what a press does), `data-show` (what is written there), `data-draw` and `data-box`. Another look only needs another `loops_look.js` and `loops.css`.
- The page changes its copy of a loop at once and sends the same change. Edits, undo and all that changes notes go one after the other, so that an undo never overtakes the edit it is for. If the board refuses, because somebody else was faster, the page says so and takes the loop of the board.
- An edit names the notes it takes out by all they have, not by their place in the list. So an old page can not change the wrong one.
- `changed` in the state is another number whenever the notes are. All such numbers, `loops.tracks[t].changed`, `loops.patterns`, `loops.past.changes`, `loops.song.changed` and the `serial` of a file, count up from a number that is another one at each start of the board, drawn at random from 1 to 1073741823. So an edit made on what was there before a restart is refused, and does not hit something else by accident. Before 2026-12-22 they began at 0 each time.
- What a page does after a restart: it needs nothing special if it compares for not equal. The numbers in the first state are others than the ones it has, so it gets the song, the patterns and the loops anew. The new numbers can be lower than the old ones, so compare with "is another one" and not with "is higher", or forget all copies when the connection was lost, as `loops.js` does.
- Every edit and every command that changes notes names the instrument and the `changed` it was made on. One that is meant for another instrument, or for notes that changed meanwhile, is refused. So a second page that chooses another instrument cannot move an edit into the wrong loop. The one exception is the pattern that a take goes into, which changes with each note: while it records, an edit of it is taken with any number. That is the open pattern, `slot` in the state, also while a song plays. The other 15 of that instrument are as strict as ever, since 2026-12-23.
- The board answers an edit with its new `changed`. The page then fetches nothing, and otherwise at most 4 times a second.
- Record, mute, solo and take over say on or off, never toggle. A second press does nothing until the board has answered.
- A request has 5 seconds. One that never answers then counts as failed, and the loop is fetched again.
- A key of the computer that is held down is one step for undo, however often it repeats.
- Undo and redo are of the whole song. The page sends them after what is on its way, with `past`, the number of changes of the past as the last state said it. Before that it waits, up to 400 ms after the last answer, for a state that is fresh: one that came after the last answer, or one that came after the last request with another `past` than before it. The board tells the state a moment after it answers, the mock just before. A state that comes during a request is not enough by itself, since on the board it may be one that is told 4 times a second while something records. A check plants a state that is behind to see this. Undo and redo also send the track that the page shows and get the number of its loop back, as an edit does. Another number means another page or a knob changed the song meanwhile, and the board refuses. The state has `past` with `undos`, `redos`, `changes` and the next `undo` and `redo` as `what` and `track` (-1 for the song), which the keys show in their title.
- More than 256 notes are moved up or down only all together, by the board.
- A key typed on the computer writes a note and does not play it.

## Lead-in, Retry and the click

- `{"do":"record","track":t,"on":true,"lead":true}` records after a lead-in of `leadIn` bars, 1 to 4, counted from the next bar line, whatever `firstKey` says. `{"do":"retry","track":t}` throws the take away and records again, see `retry()` in `common/band_looper.h`. It is refused with words while nothing is recorded yet: during the lead-in, while the take waits for the first key, or when the track does not record.
- `{"do":"options"}` takes `leadIn` (1 to 4) and `metronome` (true or false) beside `firstKey`, `newBars` and `stay`. The board keeps them in `QLO3`, see `../looping.cpp`. `QLO2` and `QLO1` of before are read too: their count-in becomes the lead-in, their click, an instrument that played it, is dropped, and the metronome is off.
- For a track that records and has not begun yet, the state has `origin` at the tick where the take begins, `lead`, its bars of lead-in (0 for none), and `key`, true while it waits for the first key. Plain Record with the clock standing still counts as a lead-in of 1: it starts the clock with a bar to get ready.
- The page clicks, and no instrument: on every beat while the clock runs if `metronome` is on, else only on the beats of a lead-in, that is from `origin - lead` bars to `origin` of a track that is armed and does not wait for a key. The first beat of a bar is higher and louder. The click is never recorded and goes over no radio. `../../web_main/click.js` does it with Web Audio, two pings it makes itself, about 2.4 KB of the page gzipped and no file.

How the click is kept on the beat:

- Every state has the clock as `beat` and `ms` since that beat, on the board at least once a second. A state arrives late by however long it took, never early. So beat 0 is put at the earliest of the times that the states of the last 10 s imply, and a state that was held up does not move it. A clock that drifts is followed by the window. A new tempo, a start or a stop, or a beat 0 that moves by more than half a beat starts afresh.
- Each click is handed to Web Audio 200 ms before it sounds, looked at every 25 ms. Its time is that of the sound card: `getOutputTimestamp()` says which time of the audio is heard at which moment of the page, so the latency of the output is taken off. A browser without it gets `currentTime` less `outputLatency`.
- A click whose time has passed is left out, never played late. So Record with the clock standing still starts it 0.3 s after the press and a bar or the lead-in before the take (`kGetReadyUs` in `common/band_looper.h`): the page needs the state before the first beat. With the 50 ms of before the page test missed the first click on the PC, with the mock and no Wi-Fi in between.
- A browser lets a page sound only after somebody pressed something on it. Every press on the page tries, so the first press of Record, Run or the Metronome is enough. Without a press, for instance when the page was opened with the metronome on, the key says so in its title. Without a click for 30 s the audio is suspended, and the next click resumes it without a press. Inferred, not tried: Safari on an iPad may refuse that resume, so the first clicks after such a pause would stay silent until something on the page is pressed. While the tab is hidden nothing clicks, because a browser then runs timers only once a second.
- Measured on the PC against the mock, headless Brave at 1920, with the clock asked for over `/__beat` between two times of the page: in three runs on 2026-12-21, 17 clicks at 120 bpm were 0.3 to 0.9 ms off at most and 0.3 to 0.4 ms on average, 16 clicks at 150 bpm 0.2 to 0.4 ms at most, with the clock asked within 0.9 to 1.2 ms. `loops_test.js` fails from 10 ms. That is how far the time a click is planned for is from the beat of the board. The way from the board to the PC over Wi-Fi is not in it, nor the sound card. Inferred, not measured: on the board a state leaves on the beat it says, and Wi-Fi adds a few ms that the earliest of 10 s takes out. What `getOutputTimestamp()` reports is taken on trust: whether a click is heard on the beat through the speakers of a tablet has not been listened to.

## Bars: drag, copy and edit

All go as `POST /api/loops` with `track` and `changed` as an edit does, bars counted from 0. Each one is one step of undo, and 0 changes means nothing was done and no step.

- `{"do":"moveBars","track":t,"from":f,"bars":n,"toTrack":u,"to":b,"toChanged":c,"copy":false}` moves bars f to f+n-1 to bar b of track u, `toChanged` the `changed` of that track. What was in the bars there is replaced. Moved within one loop or into another, it is one step for both. `copy` true leaves the bars where they were. A loop that is too short for them grows, up to 64 bars. The notes go to the other instrument unchanged.
- `{"do":"quantiseBars",...,"from":f,"bars":n,"step":s,"strength":p}` moves the starts of the notes towards a grid of s ticks: 960, 480, 240, 120 (1/4 to 1/32), 320 and 160 (triplets of 1/8 and 1/16). p is 1 to 100 percent. Lengths stay.
- `{"do":"nudgeBars",...,"from":f,"bars":n,"by":k,"more":true}` moves all that starts in the bars, knob values too, by k ticks, -959 to 959, round the end of the loop. With `more` it goes on with the last step if that was a nudge and nothing else came between, so that a run of presses is one step.
- `{"do":"sizeBars",...,"from":f,"was":w,"bars":n,"period":p}` makes a selection of w bars n bars long. Shorter empties the bars after n, longer repeats the first p bars of it into the bars after. If the selection ends where the loop ends, the loop gets shorter or longer with it.
- A note belongs to the bar it starts in, or to the next one if it starts at most 120 ticks (1/8 beat) before it.
- On the page every picture of a loop has a key for each bar in its `.loop-bars`: over all of a small picture, a strip at the top of the big one. A click picks a bar and opens the panel beside it, Shift and a click or a long press (500 ms) and a tap pick a run. A drag of 8 px or more moves what is picked to the bar where it is let go, with pointer capture so that a finger may leave the key, and Alt, Ctrl or the Copy switch copies. A finger on a small picture may be scrolling the list (`touch-action: pan-y` there): it drags only after the long press, and a swipe before that ends the press and edits nothing. Escape during a drag ends it. After a drop into another loop the page reads that loop's number from `/api/loop` before its next edit, since the answer carries only the number of the loop the bars came from. A drop where the bars are sends nothing. Nudges of the same bars within a second go with `more`. The grid, the strength, the amount and Copy are kept by the browser.
- `/?test&only=bars#loops` runs only the checks of the bars, in about half a minute, for a planted bug.
- Refused with words while a track that is touched records or waits for its take, and when the bars are not in the loop any more. The `what` of the past is `move` (a copy is `copy`), `quantise`, `nudge` and `length`.

## The views of the page

Looper and Arranger are two views of one screen, and share all that is not special to one. For whoever adds the Tracker:

- `view` in `loops.js` is the one that is shown, and `data-view` of the screen says it to the style sheet. A new view gets a key in `views()` of `loops_look.js`, its name in `VIEWS` of `loops.js`, and its parts a class that `arrange.css` hides in the others, as `.arr` and `.loop-only`. `#looper` and `#arranger` as address go to a view, `showScreen()` in `main.js` takes them from `VIEWS`.
- The pattern in the editor is `slotOf(track)`: the one that was picked with `pickPattern()`, or the open one. Never call `openPattern` to look at a pattern: it is a step of undo and turns what plays. `use()` does it, for the key, for Record and for Play.
- Copies of patterns are kept by `loopId(track, slot)`. `onPage()` says which ones are shown, and only those are fetched, one after the other. `GET /api/patterns` is asked when its number in the state changes, once a second at most.
- `arrange.js` hangs into `loops.js` at five places: `build` once, `show` with each state, `frame` with each frame, `newNotes` when the notes of a pattern are other ones, `wentBack` after undo and redo.
- Edits of the song go through `edit()` in `arrange.js`: made on the copy of the page at once, sent in the same line as the edits of notes (`inLine`), each with the number of the answer before. A refusal, an answer that does not come and an undo give the copy up, and the song is read again. Edits that were made on that copy and are not sent yet are dropped, and the page says so.
- While a key, a block or a lane of the Arranger is pressed or dragged, nothing there is made again and no other song is taken in (`pressed`). Else the browser makes no click of the press, and a drag has the number of another block. If the song was changed elsewhere meanwhile, what comes of the press is refused by the board. A drag also remembers which copy of the song it began on (`made`), and a drop on another one does nothing and says so.
- When the song is another one, `keepPicks()` finds where the picked block, the focus and the scene that is being named are now. What it cannot find is not picked any more, and a name for it is dropped.
- A key that is held makes one edit: `hold()` puts it in the line at once, and it goes out with its last value when the key is up. All that comes after it waits for that.
- A key of the computer that went down in the Arranger never gets to the notes, also when what had the focus is gone (`firstKey()`). A view that has keys of its own needs the same.
- The lanes are drawn on one canvas as wide as the window, which stays while the rest scrolls, with a picture of each pattern that is made once. Measured in headless Brave with 128 blocks: 0.5 to 1.1 ms at most for one picture.
- The colours of the scenes are `--s1` to `--s8`, by the number of the scene, with `--on-scene` on them. Every skin has its own, and `check_skins.py` looks at them.

## Scenes and the order

The song beside its loops, for every view that shows or edits it. A scene says for each of the 12 tracks what it plays: one of its 16 patterns, nothing, or that what is on goes on. The order is a list of entries, each a scene and how many bars of it. Track t is the instrument at place t + 1 of the band, tracks 8 to 11 have none yet. Everything counts from 0.

What the page gets:

- The state has in `loops.song`, beside the rest: `changed`, another number after each change of the scenes, the order, repeat, or of which instrument is at a place; `scenes` and `entries`, how many there are; `repeat`; `bars` of the whole order; `playing`; `entry`, the one that plays or -1; and `began`, the tick at which it began. The scenes themselves are not in it.
- `GET /api/song` has them: `{"changed":7,"repeat":true,"scenes":[{"name":"Intro","cells":[0,-1,-2,...]}],"order":[[0,2],[1,4]]}`. `cells` are always 12: a pattern 0 to 15, -1 for silent, -2 for goes on. `order` has scene and bars of each entry. Ask at the start, and again when `loops.song.changed` is not the `changed` of the last answer. 32 scenes and 128 entries are about 3.8 KB with plain names and up to 4.5 KB if every character of the names has to be escaped.
- `loops.patterns` in the state is another number after each change of any pattern. `GET /api/patterns` says which have notes: `{"changed":n,"beats":4,"tracks":[[[slot,bars,events,changed],...],...]}`, 12 tracks, each with its patterns that have something in them, `beats` in a bar. A pattern that is not listed is empty. While something records, the number moves up to 4 times a second.
- `GET /api/loop?track=t&slot=p` gives the notes of any pattern, not only of the open one, as bytes, see `loop_json.h`. `POST /api/loop` edits any of them too: the slot is in its head, and `changed` there is the number of that pattern. So nobody has to open a pattern to show or to edit it. 404 if there is no such pattern. The `changed` in its head is that of `/api/patterns`, so only what has another number there has to be fetched again.
- The bar of the entry that plays is `floor((tick - began) / (beats * 960))`, with tick the time of the band now: `(beat + ms * tempo / 6000000) * 960` from the `clock` of the state, `tempo` in 1/100 beats a minute. It is negative before the song begins. `loops.tracks[t].slot` is the pattern that is open, the one the looper records into and the edits of notes are for.

What the page asks for, each as `POST /api/loops` with the header `X-QuantumSID`. A song edit has `"changed"`, the number of the song it was made on:

| `do` | with | what it does |
|---|---|---|
| `setCell` | `scene`, `track`, `play` | what that track does in that scene: 0 to 15, -1 or -2 |
| `addScene` | `name` and `cells`, may be left out | a scene behind the last one. `cells` are 12 numbers as `GET /api/song` has them, without them it is silent |
| `copyScene` | `scene`, `name`, may be left out | a copy of it behind the last one, with the same name if there is none in the request. Refused with `cells` |
| `deleteScene` | `scene` | takes it out, and in the same step all its entries out of the order. The scenes behind it move up by one, and the order with them |
| `nameScene` | `scene`, `name` | up to 23 bytes of UTF-8, `""` for none. Longer is refused. Control characters and broken UTF-8 are left out |
| `addEntry` | `scene`, `bars`, `at`, may be left out | an entry before entry `at`, or at the end |
| `copyEntry` | `entry` | the same again right behind it |
| `deleteEntry` | `entry` | takes it out |
| `moveEntry` | `entry`, `to` | it is entry `to` afterwards |
| `setEntry` | `entry`, and `scene`, `bars` or both | another scene, or 1 to 255 bars |
| `repeatSong` | `on` | true: from the first entry again after the last |

`{"do":"openPattern","track":t,"unit":"id","slot":p,"was":q}` chooses the pattern that is open on a track: the one the looper records into, that Play starts, and that the Looper page shows. It is no edit of the song: it names the instrument, as `play` does, and `was`, the pattern that was open as the page saw it, and has no `changed`.

- Send it only when the player wants to record or play another pattern, not to look at one or to edit its notes. Each one is a step of undo, and like every step it drops what redo had.
- A track that plays by itself turns to the pattern on the next bar line, until the song says something else about it. One that is silent stays silent, also in a silent part of a song that plays.
- Undo and redo of it go from the one pattern to the other. If the song or somebody has turned the track to a third one since, that one plays on and nothing changes.

`{"do":"song","play":e,"bar":n,"changed":c}` plays the song from entry e, `bar` and `changed` only if wanted:

- `bar` is the bar of that entry, from 0, for the ruler of an arranger or for "play from the cursor". It is refused if the entry has fewer bars. Without it the entry begins at its start.
- `changed` is the number of the song the page has seen, as in a song edit. With another one the song is not started: "The song has changed meanwhile, so it was not started. Look and try again". Without it the request is taken as it is.
- It begins on the next bar line, for all tracks together, or with the clock if that stands still. Until then `entry` is -1. After that `began` is where the entry would have begun, up to `bar` bars before that line and below 0 if the clock was started for it. So the bar that plays is worked out as always.
- Every track plays what the scene says, at the place it would have reached there: a pattern of 4 bars in an entry started at bar 6 comes in at its bar 2, and a track that goes on plays what the last entry before gave it, also at its place. Nothing is played late: a note that would have begun before that bar line is left out, and so are the knobs, bends and pedals before it. A knob that the pattern turns in its first bar is therefore turned only in the next round.
- When the clock is stopped and started again, the song begins at that bar again. If the entry goes away or gets shorter than that by an edit, the start of the entry counts, or of the one behind it.
- The sounds of the instruments are set as before: if `play` is 0, also with a `bar`, and else not.

About the answers and the rules:

- The answer to every `POST /api/loops` is 200 with `{"changed":n,"song":m}`, or 400 with `{"error":"..."}` in words for the player. `song` is the number the song has now, whatever was asked, so after undo and redo too the page knows which one to send next. `changed` is that number too for a song edit, else that of the pattern the request names as `slot`, or of the open one of the track without a `slot`, or 0 if it names no track. `POST /api/loop` answers with `{"changed":n}` alone, the number of the pattern. A song edit with another `changed` than the one there is: "The song has changed meanwhile, so nothing was changed. Look and try again". The page then gets the song anew. Send one edit after the other, each with the number of the answer before.
- Each is one step of undo, for the whole song with all else. The `what` of the past is the word of the request, `track` is that of the cell or -1, for `openPattern` that of the instrument. An edit that changes nothing, such as the name it has, is accepted: no step, and the same number.
- Undo and redo change the number of the song only if the step was one of the song.
- At most 32 scenes and 128 entries. One more is refused with words.
- Undo or redo of `openPattern` is refused while that instrument records, since a take keeps its pattern open.

What a song that plays does when it is edited, see `Looper::song_changed()`:

- It never stops for an edit, unless nothing is left in the order. The entry that plays stays the one that plays, wherever it moves, and began when it began.
- A song that was just started and has not begun yet begins as it is now. An instrument that gets its notes early and has begun already goes to the place that holds now.
- A track changes over at once if the entry that plays now wants another pattern of it, or silence, and what sounds there is cut off with its notes let go. All other tracks play on. A track that somebody has taken over, or that records, is left alone.
- If the entry that plays goes away, or gets shorter than what has been played of it, what sounds goes on to the next bar line. There the entry behind it begins, or the first one if the song repeats and there is none, or the song ends. `entry` is -1 until then.
- If the order is empty, everything the song plays stops at the next bar line. Undo brings the order back and does not start it again.

What goes into the file, in the `N` record of our chunk: the names of all scenes, only if one of them has a name.

- A file from before 2026-12-22 opens, and its scenes have no names. A song without names is written byte for byte as before.
- Firmware from before 2026-12-22 opens a file with names and plays it as it is. It passes over the names, so a save there loses them.
- Names that are broken in the file count as no names, and the song opens.
- A song with scenes and no notes at all can be saved, and one with a loop of knobs only. A song with nothing in it can not.

Of the memory: a step of a song edit takes one of the 127 patterns of the past, like a step of the tempo, and nothing more. What undo keeps of the song is at most 1,667 bytes, see `song_edit::kKept`.

## A song as a MIDI file

The page talks to the board like this, all in `../web_band.inc`:

- `POST /api/song` with the file as its body, 512 KB at most. The answer says what is in it: its `serial`, title, tempo, beats, bars, whether it is one of ours (`ours`) and whether another program has changed its notes (`changed`), and its parts with channel (1 to 16), notes, lowest and highest key, notes at once, program, and `to`, the track it would go to, -1 for none.
- `POST /api/song/load` with `{"serial": n, "to": [track for each part], "programs": true}`. The serial is the one of the answer above, so that of two people who each send a file neither loads the other one's. A part goes only to a place with an instrument in it now. For one of ours `to` is not looked at, and what it has for a place without an instrument is left out and counted as a part, so that it never mixes with the loops an instrument brings along when it joins later. It stops all that plays and puts the song in place of all loops, which are then stored for each instrument as usual. The answer says what was left out, see `Left` in `common/band_midi_file.h`. Not while the loops of an instrument are still being read, nor while those of one that left are still to be stored, since the song would empty them first. If an instrument came or went while the file was read, which takes up to half a second, the load is refused and can be tried again. Only once for each file that was sent.
- `GET /api/song.mid?date=N` makes the file of all loops and the song, N in seconds since 1970 as the page knows it, 0 to keep the date the song has. It changes nothing on the board, not even a file that was sent and not loaded yet, so another site that makes a browser fetch it gains nothing. It goes out in pieces of 4 KB with 20 s for all of it, so that a client that reads slowly cannot hold the only task of the server.

## Songs kept on the board

`song_list.h` keeps up to 64 songs in the partition of the tunes: each one a MIDI file as `GET /api/song.mid` writes it, at `/fs/s/N.mid` with N its place, and their names in `/fs/s/list` with a CRC. A name comes from the page and is never part of a path. Names are 1 to 47 bytes of UTF-8 without control characters, without a space or dot at either end, and unique ignoring the case of A to Z. A list that is broken counts as empty and the files stay until songs are saved in their places. A list that can not be read at all, an error of the file system and not a bad CRC, is tried again with each request, 12 times, and then counts as empty too until the next start, so that a board with a bad partition does not try for ever. A save is refused if less than two copies of the song would be left free after it, by the count of `storage::usage()`.

- `GET /api/songs`: `{"songs": [{"name", "size", "date"}, ...], "free": bytes}`, by name. With `"error"`, a line for the page, when the list could not be read or was lost. The sheet shows it.
- `POST /api/songs` with `{"do": ...}`: `save` into the open song (with `name` when it has none), `saveAs` with `name`, `open` with `name`, `new`, `rename` with `name` and `to`, `duplicate` with `name` (the copy is "Name 2" and so on), `delete` with `name`, `recover` opens the recovery copy, `forget` drops it. `date` in seconds since 1970 goes with a save. The answer has the `name` of what was made or opened.
- `GET /api/songs/file?name=` downloads one.
- The state has in `song`: `name` of the open song, "" for a new one, `unsaved`, and `copy`, the name in a recovery copy from before the restart, or null for none. Copies made since are of what is open and are not shown. `sounds` is how many instruments the song keeps the sounds of, from the `S` records of its file or the last Save (see `song_json.h` and `Looping::write_song()`).

A song is not saved once anything that its file holds has changed since it was saved or opened: the past of undo, notes recorded in the same round of a take after a save, the tempo and beats from a knob or Tap tempo (which are no step of undo), and the settings of the instruments that go into the file. Also when it came from elsewhere (an upload) or its file was deleted. A rename of the song keeps it saved, and a rename of an instrument does not, since the names of the instruments are in the file. An instrument that is removed and added again, or that comes back after a restart, keeps it saved: what goes with it and what it brings along count for nothing. The file has the tempo and beats of the band, and loading one sets them on the band, the beats only while the clock stands still, as on the page. While that is so, the housekeeping task writes a recovery copy, at most every 30 s and only after a change: `/fs/s/copy.mid` and its name in `/fs/s/copy`. Save, open, new and `forget` drop a copy made since the start. A copy from before the restart stays until it is answered, also through save, save as, open and new: `recover` opens it, and then copies of it are made again until it is saved, or `forget` drops it. The line above the loops offers it until then. Writing a song uses one buffer, so the web server and the copy take turns: the web server holds it for a whole request (`hold_file()`), and the copy skips a turn while the web server has it. A song without a loop and without a scene can not be written, as a MIDI file has nothing to say then: save says so.

A sound or a setting of an instrument that changes makes the song not saved too, at the instrument, on its page, by a knob or here, if the song keeps that setting (`band::in_song()`) and the instrument has a loop or kept sounds in the song. What does not count, see `Looping::heed()`:

- What the song itself sets, at Open, at Play song or when an instrument comes back. What the instruments tell meanwhile is only looked at once all has arrived and 3 s have gone by: if one is then set to something else than the song says, somebody changed it, and the song is not saved.
- The list of settings an instrument tells when it joins or starts again, however slowly it comes in, and so what was changed on it while it was out of reach.
- What a loop turns itself with a knob, a pedal, a bend, pressure or a program that is recorded in it. If such a controller moves a setting that the song keeps, the song stays as saved as it was, however often the loop goes round. Save then keeps the value the setting has at that moment, and Open sets that one.
- How the board tells that from a change by somebody, see `../loop_turns.h`: it does not know which controller moves what, since the map of knobs belongs to the instrument. But once bars of a pattern have been played and a setting has stayed as it was, nothing in those bars moves it from there. If it moves after that, and what the loop has just sent comes from such bars, somebody has changed it, and the song is not saved. It goes by bars, so a song that cuts the pattern off each time, such as 4 bars in an entry of 2, is no exception.
- So a change at the instrument is missed in these cases, and only if the pattern that plays there has such controllers in it: while bars of it play for the first time since it was edited or since the setting last moved, up to 1 s after the round they are in has ended or was cut off; within 1 s after it was cut off while a pedal was down or a bend was on; and always for a setting that the pattern itself moves. A change on the main board's page is never missed.
- A value that is set to what it was. One that is turned and turned back does count.

- Play and stop go with the loops: `POST /api/loops` with `{"do":"song","play":entry}`, see above for `bar` and `changed`, `{"do":"song","stop":true}` or `{"do":"song","title":"..."}`. The state has `"song"` beside `"tracks"`: title, entries, bars, playing, entry and the tick it began.
- A file that is too large or empty is answered before its body is read, and the connection is closed, so that nobody holds the board with a slow body. Every request has the time of `Patience` in `main/web.cpp`.
- The file is read in the task of the web server, outside the lock of the loops: only the instruments are asked for inside it. Loading is in two steps: the file is read into a looper that nothing plays, outside the lock, and then inside it all stops and the patterns that were used are copied over. Making a file copies the patterns one by one inside the lock, as storing them does, and writes the file from the copy outside it, so that no note of a loop waits for it.
- Measured on the PC at -O1, the worst files of 512 KB: from another program, 12 tracks of notes 10 ticks apart, 8.1 ms to open, 5.3 ms to read in outside the lock and 0.03 ms inside it. One of ours with 320 events in each of the 192 patterns, 1.7 ms outside and 0.06 ms inside. On the board, estimated from the speed of the PC and not measured: about 0.3 to 0.7 s outside the lock and a few ms inside it, the copy of up to 480 KB in the external memory. Making a file from 8 tracks of 1,800 notes took 7.4 ms.
- Decided here and open for the owner: loading a song replaces the loops of all instruments, like opening a project. The scenes and the order are kept only until the board restarts. A sampler counts as drums when parts are given out.
- All of it takes 3,222,952 bytes, about 3.1 MB, of the external memory: 512 KB for the file that comes in and 512 KB for the one that goes out, 481 KB to load one from another program, 1.54 MB for the looper a file is made from and read into, and 31 KB for each of the two readers. That looper has no undo and so no past of 127 patterns (1 MB): `band::LoopRoom` and not `band::LoopStore`. With a past the rooms came to more than the board has and it restarted at boot, because `in_psram()` stops the board when the memory is not there. `tests/rooms_test.cpp` fails once the rooms leave less than 192 KB free, counted from the figure of the board at 1b0f39d as main_board/README.md says.

On the Looper page the Song key at the top, first in the bar of the clock, has the name of the open song and a * while it is not saved. It opens a sheet from the top: New, Save, Save as new, Upload MIDI file, Download MIDI file, how many songs and how much room, and a row for each song with Rename, Duplicate, Download and Delete. Questions are asked in the sheet itself and not in a window of the browser, with keys large enough for a finger: a name, Delete (it can not be undone), and Save, Don't save or Cancel before New, Open, Load or Open of a recovery copy would take the place of a song that is not saved. Save of a song without a name asks for one. Enter is the first answer and Escape the last, or closes the sheet. A recovery copy from before a restart is offered in a line above the loops: Open or Throw away. Closing the page while the song is not saved makes the browser ask, in its own words. Under the clock a line has Play song and Stop song. An uploaded file shows its parts in a box above the loops, each with the instrument it goes to, and Load. A file of ours shows no parts, it goes back where it came from. The page refuses a file over 512 KB itself, before it is sent. Names from a file or from the board are only put on the page as text.

- Decided here and open for the owner: the box for the name of the song in the line under the clock is gone. The name is the one a song is saved under, and goes into the file. A file from elsewhere keeps its own name inside until it is saved here, and Save as new offers that name. Upload asks before Load and not before the file is picked, as a browser opens its file picker only straight from a click.

- Decided here and open for the owner: Play song starts the clock of the band if it stands still, and the song from its first scene. "Take its sounds too" is off from the start, so the instruments keep their sounds. Loading asks nothing more than the Load key in that box.
- The page tests are in `../tools/loops_test.js`, the part about songs at its end. Those of the Arranger are in `../tools/arrange_test.js`, opened as `/?test=arranger#loops`. The mock keeps the songs in its memory and has `/__restart` and `/__room?bytes` for the recovery copy and a full board. Every check of it was seen to fail against a bug planted in `web_main/loops.js`.
