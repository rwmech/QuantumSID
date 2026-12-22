# tests

PC tests for `common/`, `engine/` and the changes to reSID. Plain C++17 with a small runner, no libraries.

Run from the repo root, with g++ on the PATH:

```
mkdir -p build
g++ -std=c++17 -O2 -ffp-contract=off -static -Icommon -Iengine -Ithird_party/resid16 tests/*.cpp common/*.cpp engine/*.cpp third_party/resid16/*.cc -o build/qsid_tests
./build/qsid_tests
```

- `./build/qsid_tests synth_` runs only the tests with `synth_` in the name.
- The exit code is 0 only if every test passed.
- `-ffp-contract=off` keeps the compiler from joining a multiplication and an addition into one step that rounds differently. Without it the hashes of `test_golden.cpp` can differ on processors that have such an instruction, ARM64 for example.
- Add `-Wall -Wextra -ftrapv -D_GLIBCXX_ASSERTIONS` when you change something. Our own files build without a warning.

The code of the ESP32 boards and of the RP2350 firmware has tests of its own: [host/esp32-web](../host/esp32-web/README.md#tests-on-the-pc), [the main board](../host/esp32-web/main_board/README.md#working-on-it) and [firmware](../firmware/README.md#tests).

What is where:

- `test_common.cpp`: frames, CRCs, field tables, names of presets.
- `test_band.cpp`: the messages between boards, hostile input, held keys over a radio that loses and repeats, bars and beats.
- `test_looper.cpp`: patterns and loops. An hour of playing against a slow and simple reference, random edits and keys while it plays, recording to the tick, two people at once, undo, and bars moved, copied, quantised, nudged, cut and repeated, against a slow reference and with undo after every one.
- `test_cpu.cpp`: every 6502 opcode.
- `test_player.cpp`: files that must be refused, call rates, interrupts, broken tunes.
- `test_length.cpp`: the length of tunes that loop, stop, crash or never repeat.
- `test_sid.cpp`: the changed filter, the short cuts of the envelope against the loop they skip, and the helpers added to reSID.
- `test_golden.cpp`: hashes of the sound itself, sample for sample: the demo tune, all factory sounds, filter sweeps on every curve, random registers and small tunes, about 5 seconds in all. The hashes are in `golden_hashes.inc`. A change for speed must leave them as they are. If a change of sound is meant, print the new ones with `QSID_GOLDEN_PRINT=1 ./build/qsid_tests golden_` and say in the commit why. `QSID_GOLDEN_SIDS=folder` prints hashes for `000.sid` to `999.sid` in a folder of your own, to compare before and after. Those stay out of the repo.
  - The hashes also depend on the compiler, its flags and the math library: `exp2f` and `powf` come from the platform, and no flag changes that. So these tests can be red on another system with nothing wrong. Then print the table on the unchanged engine first, put it into `golden_hashes.inc`, make your change and compare with that. Do not commit a table made for that reason.
- `test_synth.cpp`: the keyboard synth, read from the SID registers.
- `test_presets.cpp`: level, soft keys, pitch, release and clipping of every factory sound, on both chips where it matters.
- `test_engine.cpp`: the commands, and pitch, filter and clicks measured in the audio.
- `test_demo.cpp`: the demo tune, through its loop.

## The 6502 functional test

`cpu_functional_test_binary` runs Klaus Dormann's test program for the 6502. It is not in this repo. Download `bin_files/6502_functional_test.bin` from https://github.com/Klaus2m5/6502_65C02_functional_tests and point to it:

```
QSID_6502_TEST=path/to/6502_functional_test.bin ./build/qsid_tests functional
```

Without the variable that test says it was skipped.

## Proving the tests can fail

`python3 tests/mutate.py` plants one known bug at a time in a copy of the source and checks that the test made for it goes red. Add a line to its `BUGS` list with every new test. Use `--cxx` if g++ is not on the PATH, and a name to run only some of them. All of them take several minutes.

A test that gives no answer in two minutes is listed as not proven, and not as caught: it may be slow or hang without any check that would see the bug.
