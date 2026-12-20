# Loops on the main board

The looper itself is `common/band_looper.h`, with its rules in the head of that file and in [common/README.md](../../../../common/README.md). Here is what stands between it and the page. It is not joined to the firmware yet: the page runs on a PC, against the real looper.

| File | What it does |
|---|---|
| `loop_json.h`, `loop_json.cpp` | what the page is told about the loops, a loop as bytes, and the check of everything the page asks for |
| `loop_json_test.cpp`, `run.py` | the PC tests of it. `run.py` also builds the next one |
| `loop_host.cpp` | the looper as a program for the PC, one question and one answer in a line |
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

## Good to know before changing something

- `loops.js` finds everything by `data-do` (what a press does), `data-show` (what is written there), `data-draw` and `data-box`. Another look only needs another `loops_look.js` and `loops.css`.
- The page changes its copy of a loop at once and sends the same change. Edits, undo and all that changes notes go one after the other, so that an undo never overtakes the edit it is for. If the board refuses, because somebody else was faster, the page says so and takes the loop of the board.
- An edit names the notes it takes out by all they have, not by their place in the list. So an old page can not change the wrong one.
- `changed` in the state is another number whenever the notes are, and it starts again when the board does. The page forgets its copies when the connection was lost.
- Until the looper is in the firmware, `PATCHES` in `mock_loops.py` is what has to go into `index.html` and `main.js`. The mock stops with a message if one of the places is not there any more.
- A key typed on the computer writes a note and does not play it.
