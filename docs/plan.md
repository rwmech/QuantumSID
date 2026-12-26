# Plan and queue

Applies to versions: before the first release. Updated 2026-12-20. Open work first, in the order it is meant to be done. What the band is: [band.md](band.md).

## The order of the band

Set by the owner 2026-12-20. Each step is usable before the next one starts.

- First: play this instrument. A keyboard at the main board plays the chosen instrument straight through, with its knob mappings. Works with the SID on real boards since 2026-12-20. Knob mappings work too. Settings from there are still to be tried.
- Second: a simple looper for each instrument. Record, play back, and edit. It is basically one track of the tracker.
- Third: the full tracker. Arrange music across all instruments, load and save .mid files.

Proposed and put to the owner, who has not objected: a song is a standard MIDI file. What MIDI cannot say, such as which instrument, sound and pattern, is inside it as events that other programs skip.

## Being built now

- A radio that looks after itself when the connection drops, on both sides.
- The looper, then the tracker, on the main board. One model for both: a loop and a tracker pattern are the same thing seen in two ways. Look at FOSS trackers, their formats and licenses first (GoatTracker, SID-Wizard, CheeseCutter).
- The song in three views, Looper, Arranger and Tracker, all on the same song (owner 2026-12-22, decisions log in CLAUDE.md, looks in [tracker/tracker-proofs.md](tracker/tracker-proofs.md)). In this order: the part on the board that every view needs (scenes with names, the order, the pattern of a track, each change one undo step), built on lane/song-edit, then the Arranger with the switch between the views, both on the board since 2026-12-23, then the Tracker, on the board since 2026-12-24 with f56d0a6. None of it tried by hand. How the views hang together: host/esp32-web/main_board/loops/README.md, "The views of the page".
- The recorder, an instrument that records loops from a guitar or a microphone and plays them in the band: designed in [recorder.md](recorder.md), wiring drawings and parts being made for the owner. Asked for by the owner 2026-12-21. Nothing built. The band as one file is a recording of the mixer, so a line out on each instrument comes first.
- The MIDI bridge, in `host/midi-unit`. The part that plays the gear is written and starts on a board, no gear has been tried yet. Joining the band comes next: an ESP32-S3 without a sound that passes the notes of the band on to other gear over USB, as host. USB only, decided by the owner 2026-12-20: gear with 5-pin sockets takes a bought USB MIDI adapter. The first gear to try is the owner's piano, which takes MIDI over USB. Its model is not known yet.

## Next on the looper, asked for by the owner 2026-12-21

After he tried it on the board. Details in CLAUDE.md, decisions log.

- Lead-in record of 1 to 4 bars, with the click during the lead-in. Built on lane/looper2, not tried on a board.
- A metronome that clicks whenever the clock runs, switched on the Looper page. Built on lane/looper2, not tried on a board.
- Retry: throw the take away and record again at the same bar. Built on lane/looper2, not tried on a board.
- Drag and drop of recorded bars to any bar on the screen, and a panel on click to quantize, shorten, lengthen and move it off the beat. Built on lane/drag, not tried on a board. Not built: the same for clips of audio, which the recorder needs (docs/recorder.md); the edits are written for spans of time, so that they can take clips.
- The click and the metronome sound in the browser, as a sound file played in time with the band's clock, not on an instrument (owner 2026-12-21). The looper is used from the page anyway. Built on lane/looper2: the page makes the sound itself, no file. Lead-in and Retry from a pad of a keyboard are not built, Record is.
- Songs keep the settings and sounds of each instrument and set them again on load and play. Built on lane/songset, not tried on a board: taken at Save, set at Open and at Play song from the first entry, the rule in `band::in_song()` (common/band_song.h), the picks in host/esp32-web/main_board/README.md. Built on lane/song-edit, not tried on a board: a change of a sound marks the song as not saved (owner 2026-12-22). To look at: while somebody turns a knob of a setting that the song keeps, the song counts as changed all the time, so the recovery copy is written to flash every 30 s, also while somebody plays. What such a write costs a key is to be measured on the board first, and only then decided whether it should wait for a pause. Not built: a bit in the protocol by which an instrument of a maker says which of its own settings belong to a song (today all of 16 and above do, and of the MIDI bridge two are left out by number).
- File handling for songs: a Song button at the top that drops a sheet with the songs, New, Save, Save as new, Upload, Rename, Duplicate, Download and Delete, ask before unsaved changes are lost, and a recovery copy every 30 s (owner 2026-12-21). Since 2026-12-23 the button is called File, with the name of the song beside it, every song has an Open key, and Upload and Download are called Import and Export (owner: "this needs to be file operations in here"). Built on lane/song-file, not tried on a board. Built anew as the File sheet on 2026-12-23 and on the board with d339758.
- Undo and redo of everything in the song, 100 steps in PSRAM (owner 2026-12-21).
- Later: "Record the band", a key that writes every note, setting change and tune start into the song while it is on (owner 2026-12-21: yes, later).
- Later, not designed: controls for the looper without a page, such as keys and lights on the main board.

## Answers at a pace, left from the review of 46a7688 (2026-12-21)

- Each request on a kept-alive socket starts a fresh pace, so one client that keeps asking for the tune list at exactly 4 KB/s holds the only server task about 121 s each time. With 14 sockets a real page can wait about 26 minutes per turn (4.5 with the old 20 s cap). On the main board an errand can be held about 283 s. A limit per client, not per request, would close it. The 4 KB/s floor is an open question for the owner anyway.
- The page path of the panic fix (from_page using what pages_round() returns) has no test, and gets none without a hook inside pages_round(): the old code read g_panics on the line after that call, with nothing of ours in between. Noted in tests/midi_test.cpp. Take it up only if the firmware is to carry test hooks.

## Drag and drop of bars, left from the reviews of lane/drag (2026-12-22)

- At 64 bars a bar key is about 15 px wide. Not changed by lane/tidy2: wider keys need a choice of layout (scroll the bars, or two rows), not tried on a tablet.

## Left from the bug hunt (2026-12-23)

Ten lanes went through the code and about 40 bugs are fixed with cbf4c6c. Found and not fixed:

- The storage of a board is formatted by itself when the mark in its settings is gone and it does not open at the same start. Very unlikely, but every tune, sound, loop and song would be gone. The fix is reviewed on lane/ph2-store: only an empty flash is formatted. It waits for the owner, because a board that had other firmware before then needs an erase by hand, on the main board over USB.
- Held buttons, fixed with 76a2884, left: where letting go would make it louder, a button stays as pressed when its keyboard is unplugged (for the owner). After that a profile may keep such a part as on until the next change is saved. Volume, chip and curve are stored as pressed after 2 s, so power off while a button is held keeps them, and a sound saved while its button is held keeps the pressed value. With one sound on the whole keyboard, two buttons for the same setting of different parts are not seen as the same thing. To try on the board: hold a button mapped to a part, duplicate the profile, let go, the part is off in both.
- Web server: one slow client can still hold the only task. Every fix needs a number from the owner, such as a floor of 4 KB/s or a time that a client may use in all.
- Heap of the main board while a page loads: the lowest value falls as the pages grow, 70 KB with the Looper at cbf4c6c, 54 KB at 2e6e4a0, 51 KB with the Arranger, 48 KB at d339758 (2026-12-23). To be looked at before the pages grow much more. Not proven what takes it: the send buffers of lwIP for each socket and those of the Wi-Fi. Try a smaller `CONFIG_LWIP_TCP_SND_BUF_DEFAULT` on a board, and send the style sheets and scripts one after the other.
- wifi.cpp: `home_tick()` tries again without clearing the reason of the drop, so a network without an address can still be reported as a refused password. `collect_scan()` ends at 24 networks, so a weaker main board behind them is missed. 64 characters that are not hex are taken as a password.
- name_service.cpp: if the hotspot restarts within one round with the same address, the mDNS group may not be joined again.
- web.cpp: `query_number()` turns -1 and 4294967296 into the default. tools/mock_server.py still takes settings one by one, the board takes all or none.
- sound.cpp: a failed save of the next sound number is ignored, so the number of a deleted sound could be given again after a restart.
- player.cpp: a tune picked by hand while the last one of a shuffled round plays is followed by nothing. After the tune that plays was deleted, Next starts at the top of the list.
- library.cpp: a damaged tune file takes up space, and the page neither shows nor deletes it.
- stage.cpp: if a save of the knobs fails just as another keyboard is plugged in, the last changes of the first one are lost. The wiring of stage.cpp has no test.
- conductor.cpp, not proven: a list of settings that changes its length while it is half read could mark the wrong row. `KeySender` joins the held keys of all channels, so a lost note off can hang while the same note is held on another channel.
- Engine: a part moved to another MIDI channel with the wheel up stays bent until a wheel moves there. Any edit of a part forgets a pedal that is down. The better length of long loops only helps new tunes until `kScanVersion` goes up, which works out every tune again: a choice of the owner.
- Looper: a key that does not fit into a full loop leaves a step that does nothing. A pedal held during undo costs the redo at the end of the take. Both as before.
- link.cpp: if the module restarts and is back within 600 ms and its first message is lost, nobody notices. The fix in the module makes that rare.
- Synth: "all notes off" from its own keyboard does not clear the pedal of the band. To look at on the first start of the ESP32, most likely trouble first: memory with Wi-Fi, page and band, Stop with little memory, load with the page open, brownouts with the amplifier on the same USB supply.
- Colors: notes on the playing and the first row of the roll are under 4.5 to 1 in six skins, and check_skins.py counts only the last color of a pair of variables.
- Never read or only skimmed: usb_gear.cpp, commands.cpp, console.cpp and keeper.cpp of the MIDI bridge, half of notation.cpp, most of setups.cpp, crash loops at start.

## Song editing, left from the last review of lane/song-edit (2026-12-22)

- Playing from an entry other than the first does not set the sounds of the instruments again. Told to the owner 2026-12-22, no answer yet.
- For the owner: the mute of a loop is not in the file of the song at all, though switching it marks the song as not saved. Save clears the mark, and Open does not bring the mute back. To decide: put it into the file, or leave the mark away.
- Undo back to the saved state still shows the song as not saved, on every view: the board counts changes and does not compare.
- A song opened while one of its instruments is away, then a restart before it is back, and the timing or voices of its loops are not those of the file: it comes back as Untitled with a star at every restart until it is opened or saved once. Fix: do not compare the sound of a track that /fs/s/open has as unknown.
- For the owner: Open does not take the notes at once and the timing ("Earlier") of a loop from the file, though Save writes them. They stay as they are at the instrument. To decide: whether Open sets them.
- A false mark for not saved by the loop alone: an instrument looks every 40 ms for changed values, so a pattern that moves a setting away and back within that time can pass a round with nothing told. The bar then counts as one that leaves the settings alone (`Conductor::by_loop()`), and a later round in which the value is told marks the song. 4 of 560 random stretches in the review, the same before lane/song-edit2.
- A change by hand on an instrument while Play song still sets its sounds, until 3 s after they have arrived, is looked at only then. If the song was saved in between and a loop has turned a setting since, the song is marked once more (`told_` in `Looping`, which a save leaves as it is).
- Stack of the task of the loops, 6,144 bytes since 2026-12-23, 5,120 before. By adding up the frames of the image, not read off a board: 4,432 for the deepest path, undo of a song change by a mapped key that also finds an instrument gone, and about 320 more with logging. It may never happen in one go. A mapped Record key comes to about 3,730. Read `loopStack` after pressing such a key. The list of keys in `Conductor::let_go()`, 512 bytes of that path, is in the conductor itself since cbf4c6c.
- The scenes and the order are lost at a restart unless the song was saved, since it is opened again then, or is in the recovery copy, which is written at most every 30 s. The loops themselves are kept for each instrument.

## Screen readers, approved by the owner (2026-12-23)

- Done and on the boards since 2026-12-23 (2e6e4a0): the pages of the SID, Live, the guide, the small pages, the headings of Looper and Arranger, and the section Assistance with the settings that do not need the steps. How it works and what is open: docs/screen-readers.md.
- Done and on the board since 2026-12-24 (f56d0a6): the steps as one grid with real focus for Looper, Arranger and Tracker.
- Done and on the board since 2026-12-25 (7102aea): keys from note to note, from beat to beat and to the start of the bar, where am I, what is in this bar, speech Short, Normal and Full, hear the note, the song in words, tones for a take. All under Assistance, all as before from the start. The keys and what they say: docs/screen-readers.md, "Going by ear".
- Then the blind QA does the same task at each level of speech and counts what is said. Not known until somebody listens to it: what NVDA, JAWS, Narrator, VoiceOver and TalkBack make of it.
- The eight points of the second blind run and the review of the Tracker are mended on the same lane: Enter in a song, the bar at a stop, a key for the start of the bar, a paste into a repeat, the undo of a paste, the help of F9, what was said too much or twice, and a song without an order. What its own review and blind run found is mended there too: a bar that is picked takes the cursor along, Shift with Page up and down takes whole bars, Escape goes back to the steps in all views, an answer during a take comes at once, and a place is called a beat, a row a step. From a third run: no key of the song acts through what lies over the page, one Escape does one thing, Escape with the focus nowhere scrolls nothing, and what is said of an empty cell beside a note, a note in place of another, undo of a mute, a bar of another loop and Follow.
- Left from the third blind run: in the rows of the Tracker "Mute SID, column 1" counts instruments, while the cells count all columns ("column 8" for the first of the drums). The first opening of the Tracker says "being read" and then the cell again. Text typed in Save as and Rename is dropped by Escape without a word.
- For the owner: the line of the cursor shows "Bar 1, step 2.3", while a screen reader is told "beat 2.3" there as everywhere else. Proposed: write beat for the eye too. Not done, since nothing may look different for now.
- For the owner: a bar of another instrument, picked on its small picture, leaves the steps where they are, and the page says so. Taking the steps there would turn the keyboard to that instrument.
- What Enter does while the song plays, tried with the real looper: the instrument stops at the next bar, and the song cues it at once for the next block that has a pattern for it. Until then Enter does nothing more. It was right to press it once, only the words were wrong, so the board does what it did.
- For the owner: after a stop, Space starts the song where it was started last, also when the cursor was moved. It says the bar now, and Shift and Space plays from the cursor. Proposed: with the cursor in the rows of the Tracker, Space starts there if it was moved since the stop. Not built.
- For the owner: Enter on an instrument that is silent until the song brings it back could bring it back at the next bar. Not built.
- For the owner: Alt and Left in the rows moves the note earlier, while a browser means Back with it. Not changed.
- A page gives up its place on the board when it is left, at `pagehide`. MDN calls that event unreliable on phones, so there a place can stay taken until the board drops the connection. Not tried on a phone.
- When the board has restarted, a saved song has its name and its scenes again only once all of its instruments are back. The page then puts the cursor and the picked block back, but not what was selected: until the name is there nobody can tell whether it is the same song. The first move, pick or change of view ends that, and then nothing is put back. A song that was never saved has no name to tell it by.
- The number of the open song begins anywhere after a restart. If it happens to be less than 1000 above the one before, which is one start in a million, the page takes it for another song that was opened: the cursor goes to the first step, and the message says another page instead of a restart. Nothing is lost by that.
- When the name comes late after a restart and somebody has moved meanwhile, the rows of the Tracker still go to their first step as they change from the loops to the song. It was so before, and the blind run of 2026-12-25 met it.
- "Don't save" on another page loses nothing: the board writes a full copy of the open song first, also of a note typed a second before, tried on 2026-12-25 with the stand-in. Only when the board has no room for a copy the notes since the last one are gone, and the question says so before. A request that somebody writes by hand with "lose" leaves the last copy, up to 30 s old.
- Left from the reviews and the blind runs of a2cf232 and b0550ec, the rest is done:
  - Two songs that others open about a second apart while nobody types: the second is told 3 s after the first, since each message is left that long. Changes wait until then.
  - Play with another pattern picked, in the seconds before a song of another page is told, opens that pattern in the new song. The board does not count that as unsaved.
  - An own Open whose answer is lost on the way is told as that of another page.
  - Save in those seconds saves the song of the other page under its name.
  - When another page opens a song and records at once, and this page gets both in one state, the opening is shown at once but spoken only after the take, and not at all if this page stops the clock. Changes are taken a second after it was shown. `nextNews()` would have to lift `hush()` as `sayInTake()` does.
  - A page in a hidden tab, another page opens a song, then the board restarts into that song: nothing holds a change until the restart is told. Rare.
  - A take that ends because another song was opened is not mentioned, only the song. Its notes are in the copy under File.
  - Record in the Tracker opens the pattern under the cursor first, as meant, but does not say so. Who can not see it hears "Nothing recorded on SID" and finds another pattern open and the song not saved. It could say "Recording into pattern 2".
- The page of the main board has 12 bytes left. The next thing on it needs another 64 KB of PSRAM (`kImagePages`), of which 327 KB were free with 7102aea. The owner is asked first.
- Undo in the seconds before a lost connection is noticed says that the song has changed meanwhile, though nobody else changed it. Seen with the stand-in, not on a board.
- A letter typed in the column of the knob values does nothing and says nothing.
- Undo right after a change can say "The song has changed meanwhile, so nothing was taken back" though nobody else changed it. The page waits 400 ms (`PUSH_MS`) for the state after its own change and then names the number of before. Seen with mock_loops.py when that state came 1 s late or not at all, as on a connection that is about to drop. A real board can do the same (read, not seen on one): the words come from loops/loop_json.cpp, which runs there too, and web.cpp keeps a state back while the socket of the page takes no data, while a request goes over another connection. Nothing is lost, and Undo works again once the state is here. Not changed.
- Without `loops` in its state the Looper stays an empty heading with dead keys and no word. Only mock_main.py does that. The board always sends them: without the memory for them it does not start (`loops::start()`, and stage.cpp where the state is written). So nothing was built.

## The Arranger, left from its reviews (2026-12-23)

- Loading the page takes the free heap of the main board from 115 KB down to 63 KB with the Looper and 48 KB with the Arranger, for a moment, with one song pattern and one page, read from the board. Look at what the page asks for at the same time, and ask for it one after the other, The Tracker does not add to it: 52 KB with all three views at f56d0a6 (2026-12-24). Not measured: a full song, two pages loading at once.
- 12,396 bytes are left in the last page of constants of the main board image. After that it takes a 20th page of 64 KB of the external memory.
- On the page: a map icon stands alone where a stopped loop has no Stop key; with many lanes the notes are below the fold; the i beside Retry is out of line; at 1440 px Step wraps alone; From loops can make a silent scene when all loops are empty. On the Looper the guide icon of the list touches the S key of the first instrument.
- Never tried: a page of the Arranger left open for hours. 12 minutes with 5,175 changes had steady timers and listeners, and a heap that went from 2.99 to 3.60 MB.
- The page tests of the SID have two checks that fail at 1024 px with touch, older than the Arranger: "the live view and the filter take its room" and "the dialog is always on the screen, and never over its control".

## A hang of the main board (2026-12-24)

- d339758 restarted by itself on 2026-12-24 at about 10:42, 12 hours after its flash, and `restart` in `/api/stats` said "hang". Seen on the network of the bench PC too: gone at 10:42, back at 10:43:40. No other such restart is on file, so it is not known whether it is new or rare. By the settings of the image only the interrupt watchdog (300 ms) or the one of the RTC can do that, the task watchdog only prints. No trace was left: there is no core dump and nobody listened on the console. The console is recorded since f56d0a6, and the code is being searched.
- Suspected, not proven: ESP-IDF 5.4.0 waits for the temperature sensor without a limit and with the interrupts off, and the Wi-Fi asks for it once a second. Since 2026-12-24 (98ae6cb) that wait has an end after 1 ms, and `sensor.missed` in `/api/stats` counts how often it was needed. Above 0 would speak for the suspicion. A new `hang` with 0 against it.
- Since the same image a crash leaves a trace over the restart, read with `tools/crash/crash.py`. Tried on the main board on 2026-12-24 with the image `mainboard_fault`, 8 steps in tools/crash/README.md: seven came out as written there, and the crash with a broken stack left no trace, only the reset reason 8. A sensor without power hangs ESP-IDF's own wait, and the board restarts with the same `hang` as in the morning. With the limit it goes on. That shows how such a hang would look, not that it was one. Answers took 1 to 2 us, so 1 ms is plenty.
- Not built: resetting the sensor after it did not answer. Somebody at Espressif names `temperature_sensor_ll_reset_module()` in issue 18392, for after changes of the Wi-Fi's power, and nobody has shown that it helps.
- Not built either: asking the sensor a second time within the 1 ms. Two functions of the Wi-Fi library change the same register (0x60008850) without the lock and clear the request. Read from the disassembly of f56d0a6: `tsens_read_init_new` runs only when the radio starts, and for `ram_tsens_code_read`, which is in a table of functions, no caller was found. In the register dump of issue 18392 the request is still set, so nobody had cleared it there.

## Stacks and memory, read from the boards at 8d1bd33 (2026-12-22)

- On the SID's ESP32 the task `sys_evt` of ESP-IDF never had more than 584 bytes of its stack left after 5 minutes, under the margin of 1 KB. On the main board 1,596. Since cbf4c6c it has 1 KB more on both. By reading, the deep part is the log line of ESP-IDF when a network has given an address. Read on 2026-12-23 after the flash: 1,600 left on the SID, 2,612 on the main board. To read again on the SID once it has joined a home network.
- To read after an evening of use: `stacks`, `keyLockWait` and `radioLockHold` in `/api/stats` of both boards. After 17 minutes without a key the longest hold of the lock by the radio was 779 us, the slowest round of the loops 1,806 us.
- An image of the SID's ESP32 failed once more with the compiler crash in esp_lcd_panel_rgb.c and built the second time. Read the exit code of every image before a push, not only that the script ended.

## Settings lists, lane/listfix (2026-12-22)

- Fixed on lane/listfix: the unit of tests/both.h with the SID's 254 settings that was never given its list again after 9 s away. It was the test radio, with a value above the span of its row, which `decode()` refused with the whole page. The boards were not affected, see host/esp32-web/main_board/README.md. A main board now takes such a value as the highest and keeps the rest of the page, for instruments of makers that have that bug.

## Skins over the radio and undo, left from the reviews of lane/skinpush and lane/undofix (2026-12-22)

- For the owner: Clear, then record a new loop with a lead-in and an open length, then undo the Clear during the lead-in. The notes come back but the loop keeps the new take's 1 bar, so a note in bar 2 is past the end and is not heard. Retry keeps that. Suggested: undo puts back the old length too, and the take goes on as one recorded onto that loop. Not built, since it changes what the take does.

## Settings of a unit, songs and the bench tool, left from the reviews of lane/songset and lane/tidy2 (2026-12-22)

- A skin set through the SID's /api/settings after a WELCOME is set back to the band's skin within about 0.3 s, since the main board answers a CHANGED 7 that is not the band's skin by sending its own again, once. With the band's skin at 0 the SID's own pick goes back to 0. Fits "the band skin wins". No page sets it today.
- tools/bench/runner.js: a MAC joined to 20 or more further hex digits makes a run of 32 or more, which is kept as a hash. Any 12 to 31 digit run, such as a time in ms as text, becomes an alias. No firmware string carries either.
- main.js: `sharesKnown` is never pruned, a few bytes for each unit ever seen in a page's life.
- No page test covers a "-dirty" build in the header since the mock's build is clean.
- The first image build of lane/songset's last round died once with a gcc internal compiler error in an ESP-IDF file (esp_lcd_panel_rgb.c), and passed when built again. Watch for it again.

## Tune list and manual shots, left from their reviews (2026-12-21)

- The 404 path of errand.cpp has no PC test, only the mock. It needs a check on the boards with an instrument that cannot list.

## Songs and undo, left from the reviews of lane/mb-fix (2026-12-21)

- Done on lane/looper2: the flaky check of a kept song (it compares with the file at the date of the Save now), loading a song sets the tempo of the band and its beats while the clock stands still, renaming an instrument makes the song unsaved, removing one and adding it again does not, and use() of setups refuses while a change of the one in use waits to be stored.
- The wiring of still() and keep_clock in stage.cpp has no PC test, since stage.cpp is not in the PC build. The error line of the song sheet has no page test.

## Pages and manuals, asked for by the owner 2026-12-21

Details in CLAUDE.md, decisions log.

- The version in the header of every page.
- A logo of the band's own, proofs first.
- Skins for every page, pushed from the main board to the band. Built on both sides, tested on a PC, not yet on the boards.
- A guided tour per area, and a printed manual per board from the same text.

## Next on the main board, in this order

Asked for by the owner 2026-12-20. Adding instruments with one key press came first and is on the boards. The list of the tunes on a SID is on main too (2026-12-20, song keys 2026-12-21), not tried on boards.

- Several MIDI devices through a USB hub, and a mapper for all that is not a key. Designed, see [mapper.md](mapper.md). The owner has pads to try it with. The notation and named setups on the board are built (lane/mapper-link, 2026-12-21).
- To find out for it: whether two devices on a hub work with the stock USB driver, as reading ESP-IDF 5.4.0 says, and whether the instruments should pass on what is plugged into them.

## On the board since 2026-12-20, to be tried out

- The SID tells the main board 253 settings: volume, voices of the tune, chip and the whole sound editor.
- The voices of a tune can be switched off, remembered for each song.
- The keyboard at the main board gets its own profile on the SID.
- On the main board's network each SID answers to a name of its own.
- About 30 KB less internal memory in fixed use on the ESP32-S3 of the SID.

## Next: the rest of the test with two boards

On 2026-12-20 the owner played the SID from a keyboard at the main board, over ESP-NOW. Firmware then: 7fece48 on the main board, e5c5b7e on the ESP32 of the SID. About 1,000 messages with the boards next to each other: none lost, 1.5 ms on average and 19.6 ms at worst until the radio confirms, 17 ms for the slowest key from USB to the radio. Still to do:

- Take the SID out of the band and add it again, and switch either board off and on while a key is held.
- Measure the time from a key on the main board to the sound, average and worst, with the page open and with a tune uploading.
- Count lost messages across a room, through a wall and at the distance of a stage.
- Find out how many devices the hotspot of the main board takes.
- Let the home Wi-Fi drop and come back while the band plays.

## Next: the rest of the bring-up of the SID

The steps and all numbers so far are in [firmware/README.md](../firmware/README.md), under "Flash and first sound". Still to do:

- Filter sweeps by ear, on the 8580 and the 6581.
- Crash handling, the load of Reed Organ with three notes, and the demo timed over a full minute.
- A real knob: mapping it, and the Filter and Knobs tabs while it moves.
- Joining a Wi-Fi network from the page.
- "Slowest key" under Settings while the lengths of tunes are worked out.

## Next: the synth on a board

It is in [host/synth-unit](../host/synth-unit/README.md) and passes its PC tests. The wiring is in [hardware/README.md](../hardware/README.md#synth).

- Hear its 15 sounds and the piano.
- Measure how many notes each of them holds.

## Next: the Wi-Fi setup that opens by itself, on real phones

Joining the board's own network, which has no password, is to open the Wi-Fi choice by itself (a captive portal). How it works is in [host/esp32-web/README.md](../host/esp32-web/README.md), under "First connection" and "Things learned the hard way".

To try: an iPhone, a Samsung, another Android phone, a tablet and a Windows PC. For each:

- Does the page open by itself, and does the list of networks fill?
- Does the page survive the moment the board joins, and can the new address be read?
- If it does not open: what does the phone say, and is Private DNS set to a fixed provider? The board only answers a list of known names, so an unlisted one is another reason.
- A Windows PC with the internet on another adapter: does it stay online, do web sites open as before, and does the browser open only once?
- With the router off and a phone left on the board's network, page closed: does the board return to the home Wi-Fi within about 6 minutes of the router coming back?

Then play a tune and a keyboard while a phone joins, and look at "Slowest key" under Settings.

## After the current round, in this order

- The framework for instruments. What every instrument needs (joining, radio, keys, settings, page, light, updates) comes out of the firmware of the SID and becomes a part of its own. The synth and the MIDI bridge are its first two users. [make-an-instrument.md](make-an-instrument.md) has the proposal and what is in the way.
- An example instrument as a template: the smallest one that makes a sound, to copy and change.
- Finish [make-an-instrument.md](make-an-instrument.md) against the real thing.
- A timing offset for each instrument, with a click to set it by. Gear behind the MIDI bridge answers later than our own boards.
- Loops on the instruments themselves, so that they also loop without a main board, and loops that go both ways.
- The WAV player with a drum kit, then with a piano, bass and so on.
- Speed tests: SIDs on the RP2350 at 150 and 300 MHz, SID on an ESP32-S3 alone.
- Line out with a PCM5102A, see "Hardware to settle" in [band.md](band.md).

## Queued, ask before starting

- Per-key touch: polyphonic aftertouch and MPE moving one voice and not the whole sound. Needs engine work. Today the hardest pressed key sets the value for the whole keyboard.
- Engine additions that would help the imitated instruments most: volume wobble (vibraphone, tremolo strings), oscillators that keep a fixed pitch (bagpipe drones), a level for each oscillator, attack steps on oscillators 2 and 3, vibrato that fades in. Noted 2026-12-19.
- Drum loops started from a keyboard button on the SID alone, playing along with live notes. Needs a sequencer in the engine and a rule for sharing three voices. The looper of the band may cover it.
- Sound effects over a playing tune. A stated goal, not in protocol 1. The plan is that an effect takes voice 3.
- Second emulated SID for 6 voices. Measure CPU load with one first.
- Chained modules for more voices. The protocol already carries a SID index.
- Tunes in the module's own flash over USB mass storage.
- I2C slave with the same messages.
- Keys borrowing voices from a running tune instead of stopping it. Offered 2026-12-19; the owner chose stopping.
- Ready-made firmware files. Before any are offered: add a list of the third-party code in them with the licence texts, and settle how ESP-IDF's Wi-Fi libraries, which come as binaries without source, fit with the GPL.

Ideas for the Sounds page, not asked for yet:

- Favourites, kept on the board.
- Next and previous sound on a MIDI button go through all sounds. They could follow the filter on the page.
- Compare: one key that switches between the changed sound and the saved one.
- A demo of the sound with its unsaved changes.
- Take away Duplicate. It does the same as Save as, only the suggested name differs.
- Show on the piano which keys suit the loaded sound. The numbers are in `help.js` already.

## For the final PCB

- Series resistors on the UART and BUSY lines. Without them a powered board feeds current into an unpowered one through the signal pins (2026-12-19, inferred). On the bench, power both boards at about the same time once wires 7 to 9 are on.
- Keep tune storage out of the last 4 KB of flash. The errata RP2350-E10 block in the UF2 may overwrite it on A2 chips (inferred).

## Done

On real boards:

- The SID, first sound 2026-12-19: engine, RP2350 firmware, serial link, web page, tune library.
- MIDI keyboard on the USB port: it plays, and a key of it can be mapped (2026-12-20).
- The length of every tune, worked out on the board in the background (2026-12-20).
- Sounds page: a list with search, filters and one line for each sound, a demo of each, live scopes, help texts, 112 factory sounds. The Stats tab reads both boards.
- The light on the ESP32 board, with a brightness from 0 to 100.
- First version of the main board and of band mode on the SID: a keyboard at the main board plays the SID by radio (2026-12-20).

Spec of the MIDI mapping (asked for by the owner 2026-12-19), for whoever changes it:

- Sources: controllers, keys and pads, aftertouch, pitch bend, mod wheel.
- Targets: every sound setting of each part, output volume, chip model, 6581 filter curve, transpose, octave up and down, preset next, previous or a fixed one, part on and off, and the player: play, pause, stop, next, previous, next song.
- Map from where the control is, with the knob icon beside it. The Knobs tab and the MIDI page list all mappings and can edit them.
- Each mapping has a lowest and highest value, and can run backwards. Buttons are press or toggle. A knob takes over only once it passes the current value, so a sound does not jump when a preset changes.
- Mappings belong to a keyboard profile, found again by USB vendor and product number. Name, duplicate, reset, export and import as a file. An unknown keyboard starts with the standard profile.
- The goal in the owner's words: any MIDI keyboard becomes a SID synth. Plug it in and play, with no page open. The profile also keeps the sounds and the key split last used with that keyboard.
- Standard profile: mod wheel and aftertouch give vibrato, pitch bend bends, pedal sustains, controllers 7, 71 and 74 as in the protocol.
