# Loops on the main board

The looper itself is `common/band_looper.h`, with its rules in the head of that file and in [common/README.md](../../../../common/README.md). Here is what stands between it and the page. In the firmware `../looping.cpp` holds the looper and uses these files. On a PC the page runs against the real looper too.

| File | What it does |
|---|---|
| `loop_json.h`, `loop_json.cpp` | what the page is told about the loops, a loop as bytes, and the check of everything the page asks for |
| `song_json.h`, `song_json.cpp` | the song for the page: a MIDI file that comes in, what is in it and where each part would go, loading it, the file that goes out, play and stop |
| `loop_json_test.cpp`, `run.py` | the PC tests of it. `run.py` also builds the next one |
| `loop_host.cpp` | the looper and the song as a program for the PC, one question and one answer in a line |
| `../tools/mock_loops.py` | the page with that program behind it, and the made-up band of `mock_main.py` |
| `../tools/loops_test.js` | clicks and types through the page |
| `../../web_main/loops.js` | what the page does: copies of the loops, edits, keys, pictures |
| `../../web_main/loops_look.js`, `loops.css` | how it looks, and nothing else |

```
python main_board/loops/run.py
python main_board/loops/run.py --bugs
python main_board/tools/mock_loops.py --demo
```

- The tests need g++ and the cJSON of ESP-IDF, as those of the main board do.
- The mock serves `http://localhost:8082/#loops`. For the page test start it without `--demo` and open `/?test#loops`. Start it again before each run. Run it at 1920 and 1180 wide, the second one also with a coarse pointer.
- The page test takes 3 to 4 minutes and writes its result into the page at the end, in `<pre id="test-results">`, with `N of M passed` as the last line. `window.loopTestResults` has the lines so far. A browser started with `--dump-dom` does not wait for that and gives an empty or unfinished page. Instead start headless Brave with `--remote-debugging-port=PORT`, a `--user-data-dir` of its own and `--window-size=1920,1080`, open the page, and ask every half second over the DevTools protocol, with `Runtime.evaluate` of `document.getElementById('test-results')?.textContent`, until it answers, for up to 8 minutes. A coarse pointer: `--blink-settings=primaryPointerType=2,availablePointerTypes=2,primaryHoverType=1,availableHoverTypes=1`.
- Several mocks can run from one tree at once: each builds its program as one of 8 `loop_host-N.exe` in `.pio/loop_tests`, held by a lock file while it runs. Before that, a second mock could not write over the program of the first one, which Windows does not allow, and stopped, so its page never got a result.

## Good to know before changing something

- `loops.js` finds everything by `data-do` (what a press does), `data-show` (what is written there), `data-draw` and `data-box`. Another look only needs another `loops_look.js` and `loops.css`.
- The page changes its copy of a loop at once and sends the same change. Edits, undo and all that changes notes go one after the other, so that an undo never overtakes the edit it is for. If the board refuses, because somebody else was faster, the page says so and takes the loop of the board.
- An edit names the notes it takes out by all they have, not by their place in the list. So an old page can not change the wrong one.
- `changed` in the state is another number whenever the notes are, and it starts again when the board does. The page forgets its copies when the connection was lost.
- Every edit and every command that changes notes names the instrument and the `changed` it was made on. One that is meant for another instrument, or for notes that changed meanwhile, is refused. So a second page that chooses another instrument cannot move an edit into the wrong loop.
- The board answers an edit with its new `changed`. The page then fetches nothing, and otherwise at most 4 times a second.
- Record, mute, solo and take over say on or off, never toggle. A second press does nothing until the board has answered.
- A request has 5 seconds. One that never answers then counts as failed, and the loop is fetched again.
- A key of the computer that is held down is one step for undo, however often it repeats.
- Undo and redo are of the whole song. The page sends them after what is on its way, with `past`, the number of changes of the past as the last state said it. Before that it waits, up to 400 ms after the last answer, for a state that is fresh: one that came after the last answer, or one that came after the last request with another `past` than before it. The board tells the state a moment after it answers, the mock just before. A state that comes during a request is not enough by itself, since on the board it may be one that is told 4 times a second while something records. A check plants a state that is behind to see this. Undo and redo also send the track that the page shows and get the number of its loop back, as an edit does. Another number means another page or a knob changed the song meanwhile, and the board refuses. The state has `past` with `undos`, `redos`, `changes` and the next `undo` and `redo` as `what` and `track` (-1 for the song), which the keys show in their title.
- More than 256 notes are moved up or down only all together, by the board.
- A key typed on the computer writes a note and does not play it.

## A song as a MIDI file

The page talks to the board like this, all in `../web_band.inc`:

- `POST /api/song` with the file as its body, 512 KB at most. The answer says what is in it: its `serial`, title, tempo, beats, bars, whether it is one of ours (`ours`) and whether another program has changed its notes (`changed`), and its parts with channel (1 to 16), notes, lowest and highest key, notes at once, program, and `to`, the track it would go to, -1 for none.
- `POST /api/song/load` with `{"serial": n, "to": [track for each part], "programs": true}`. The serial is the one of the answer above, so that of two people who each send a file neither loads the other one's. A part goes only to a place with an instrument in it now. For one of ours `to` is not looked at, and what it has for a place without an instrument is left out and counted as a part, so that it never mixes with the loops an instrument brings along when it joins later. It stops all that plays and puts the song in place of all loops, which are then stored for each instrument as usual. The answer says what was left out, see `Left` in `common/band_midi_file.h`. Not while the loops of an instrument are still being read, nor while those of one that left are still to be stored, since the song would empty them first. If an instrument came or went while the file was read, which takes up to half a second, the load is refused and can be tried again. Only once for each file that was sent.
- `GET /api/song.mid?date=N` makes the file of all loops and the song, N in seconds since 1970 as the page knows it, 0 to keep the date the song has. It changes nothing on the board, not even a file that was sent and not loaded yet, so another site that makes a browser fetch it gains nothing. It goes out in pieces of 4 KB with 20 s for all of it, so that a client that reads slowly cannot hold the only task of the server.

## Songs kept on the board

`song_list.h` keeps up to 64 songs in the partition of the tunes: each one a MIDI file as `GET /api/song.mid` writes it, at `/fs/s/N.mid` with N its place, and their names in `/fs/s/list` with a CRC. A name comes from the page and is never part of a path. Names are 1 to 47 bytes of UTF-8 without control characters, without a space or dot at either end, and unique ignoring the case of A to Z. A list that is broken counts as empty and the files stay until songs are saved in their places. A save is refused if less than two copies of the song would be left free after it, by the count of `storage::usage()`.

- `GET /api/songs`: `{"songs": [{"name", "size", "date"}, ...], "free": bytes}`, by name.
- `POST /api/songs` with `{"do": ...}`: `save` into the open song (with `name` when it has none), `saveAs` with `name`, `open` with `name`, `new`, `rename` with `name` and `to`, `duplicate` with `name` (the copy is "Name 2" and so on), `delete` with `name`, `recover` opens the recovery copy, `forget` drops it. `date` in seconds since 1970 goes with a save. The answer has the `name` of what was made or opened.
- `GET /api/songs/file?name=` downloads one.
- The state has in `song`: `name` of the open song, "" for a new one, `unsaved`, and `copy`, the name in a recovery copy from before the restart, or null for none. Copies made since are of what is open and are not shown.

A song is not saved once the past of undo has changed since it was saved or opened, or when it came from elsewhere (an upload) or its file was deleted. While that is so, the housekeeping task writes a recovery copy, at most every 30 s and only after a change: `/fs/s/copy.mid` and its name in `/fs/s/copy`. Save, open, new and `forget` drop it. A copy from before the restart is not written over until it is answered: `recover` opens it, and then copies of it are made again until it is saved, or `forget` and the others drop it. Writing a song uses one buffer, so the web server and the copy take turns: the web server holds it for a whole request (`hold_file()`), and the copy skips a turn while the web server has it. A song without notes can not be written, as a MIDI file has nothing to say then: save says so.

- Play and stop go with the loops: `POST /api/loops` with `{"do":"song","play":entry}`, `{"do":"song","stop":true}` or `{"do":"song","title":"..."}`. The state has `"song"` beside `"tracks"`: title, entries, bars, playing, entry and the tick it began.
- A file that is too large or empty is answered before its body is read, and the connection is closed, so that nobody holds the board with a slow body. Every request has the time of `Patience` in `main/web.cpp`.
- The file is read in the task of the web server, outside the lock of the loops: only the instruments are asked for inside it. Loading is in two steps: the file is read into a looper that nothing plays, outside the lock, and then inside it all stops and the patterns that were used are copied over. Making a file copies the patterns one by one inside the lock, as storing them does, and writes the file from the copy outside it, so that no note of a loop waits for it.
- Measured on the PC at -O1, the worst files of 512 KB: from another program, 12 tracks of notes 10 ticks apart, 8.1 ms to open, 5.3 ms to read in outside the lock and 0.03 ms inside it. One of ours with 320 events in each of the 192 patterns, 1.7 ms outside and 0.06 ms inside. On the board, estimated from the speed of the PC and not measured: about 0.3 to 0.7 s outside the lock and a few ms inside it, the copy of up to 480 KB in the external memory. Making a file from 8 tracks of 1,800 notes took 7.4 ms.
- Decided here and open for the owner: loading a song replaces the loops of all instruments, like opening a project. The scenes and the order are kept only until the board restarts. A sampler counts as drums when parts are given out.
- All of it takes about 3.5 MB of the external memory: 512 KB for the file that comes in and 512 KB for the one that goes out, 481 KB to load one from another program, 1.94 MB for the looper a file is made from and read into, and 31 KB for each of the two readers.

On the Looper page the Song key at the top, first in the bar of the clock, has the name of the open song and a * while it is not saved. It opens a sheet from the top: New, Save, Save as new, Upload MIDI file, Download MIDI file, how many songs and how much room, and a row for each song with Rename, Duplicate, Download and Delete. Questions are asked in the sheet itself and not in a window of the browser, with keys large enough for a finger: a name, Delete (it can not be undone), and Save, Don't save or Cancel before New, Open, Load or Open of a recovery copy would take the place of a song that is not saved. Save of a song without a name asks for one. Enter is the first answer and Escape the last, or closes the sheet. A recovery copy from before a restart is offered in a line above the loops: Open or Throw away. Closing the page while the song is not saved makes the browser ask, in its own words. Under the clock a line has Play song and Stop song. An uploaded file shows its parts in a box above the loops, each with the instrument it goes to, and Load. A file of ours shows no parts, it goes back where it came from. The page refuses a file over 512 KB itself, before it is sent. Names from a file or from the board are only put on the page as text.

- Decided here and open for the owner: the box for the name of the song in the line under the clock is gone. The name is the one a song is saved under, and goes into the file. A file from elsewhere keeps its own name inside until it is saved here, and Save as new offers that name. Upload asks before Load and not before the file is picked, as a browser opens its file picker only straight from a click.

- Decided here and open for the owner: Play song starts the clock of the band if it stands still, and the song from its first scene. "Take its sounds too" is off from the start, so the instruments keep their sounds. Loading asks nothing more than the Load key in that box.
- The page tests are in `../tools/loops_test.js`, the part about songs at its end. The mock keeps the songs in its memory and has `/__restart` and `/__room?bytes` for the recovery copy and a full board. Every check of it was seen to fail against a bug planted in `web_main/loops.js`.
