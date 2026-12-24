# What a crash leaves

Every firmware for an ESP32 here keeps where it was when it crashed or got stuck, over the restart that follows. `crash.py` turns that into functions and lines. Tried on the main board on 2026-12-24, with all 8 steps below.

## Reading it

Keep `firmware.elf` of every image you flash, from `.pio/build/ENVIRONMENT/`. Without the one that crashed the addresses say nothing, and another build of the same commit does not do.

```
curl http://BOARD/api/stats > stats.json
python tools/crash/crash.py stats.json firmware.elf
```

- The trace stays until the next restart of any kind, an update too. So read it before you flash. On the main board and the SID the page says under Settings or Stats when there is one, with the version that crashed.
- The tool compares the hash of the ELF file with the one in the trace and stops when they differ.
- It takes the `addr2line` that PlatformIO installed, or another one with `--addr2line`.

What is in `/api/stats`, under `board`:

| Field | What it is |
|---|---|
| `restart` | `crash`, `hang`, `power` or nothing, for the page |
| `reset` | `reason`: what ESP-IDF makes of it (`esp_reset_reason_t`). `raw`: the reason of the chip for core 0 and core 1 (`soc_reset_reason_t`) |
| `sensor` | ESP32-S3 only, since this start. `missed`: how often the temperature sensor did not answer within 1 ms. `longest`: the slowest answer that did come, in microseconds |
| `trace` | only if there is one. `build` and `elf` name the firmware, `uptime` is in seconds, 0 for a crash before `app_main()`, whose `build` is `unknown`, `cause` and `flags` are those of `host/esp32-web/main/crash_record.h`, `core` is the one that crashed. For each core the task, the place (`pc`) and up to 8 callers |

It holds addresses in code and names of tasks, no contents of the memory, because anybody on the network can read it.

## What restarted the board

`hang` covers several things. The reason of the chip for core 0 tells them apart, together with the trace. Worked out from the source of ESP-IDF 5.4.0. Seen on the main board: 12, 7 and 1 as written here, and 8 without a trace:

| Raw | With a trace | Without |
|---|---|---|
| 3 or 12 | the panic handler ran to its end. Cause 5 or 6 with flag 1 is the interrupt watchdog | the firmware restarted itself, as after an update |
| 7 | the panic handler got stuck after it had stored this | it got stuck before |
| 8 | not expected | the interrupt watchdog had to reset the chip, the panic handler was not reached |
| 9 or 16 | the panic handler or the restart after it got stuck | the bootloader took over 9 s, or a restart that was asked for got stuck |
| 1 or 15 | the power went after a crash | the power was gone or too low |

There is no trace either when the memory for the code (PSRAM) stopped working: ESP-IDF's part of the panic handler runs from there. Nor, perhaps, for a crash in the very first lines of the start, before the variables are cleared. A crash soon after that has no hash of the ELF file yet, so `crash.py` needs `--anyway`.

## Trying it on a board

There is an image that crashes on purpose. It is no part of a normal build, and nothing over the network sets it off:

```
pio run -d host/esp32-web -e mainboard_fault
```

It is the main board with 8 steps, one 90 s after each start. The page shows its version as `0.1.0-fault`. Record the console, and ask for `/api/stats` within the 90 s after each restart. `faultStep` in there is the step that comes next, 0 after the last. Taking the power away starts again with step 1.

| Step | What it does | What to expect |
|---|---|---|
| 1 | reads a sensor that seems not to answer, 5 times | no restart. `sensor.missed` goes up by 1, the temperature is `null` for up to a minute and then comes back. The console says whether the ready bit stays off without power |
| 2 | writes to address 4 on core 1 | `crash`, raw 3 or 12, EXCCAUSE 29 on core 1 in task `fault_step`: `fault_write`, `fault_crash`, `step` |
| 3 | switches the interrupts off on core 0 for ever | `hang`, raw 3 or 12, cause 5: `fault_hang`. Core 1 has a place as well |
| 4 | crashes with a stack that leads nowhere | `hang`, raw 8, no trace and nothing on the console: probably the registers can not be saved on such a stack, so that the panic handler is never reached |
| 5 | crashes a second time while the first is stored | `crash`, flag 4 is set, the place is `fault_write` and there are no callers |
| 6 | gets stuck in the panic handler | raw 7 after 1 s, with a trace |
| 7 | takes the power from the sensor and calls ESP-IDF's own function | if step 1 said 0: `hang`, cause 5 in `temperature_sensor_ll_get_raw_value`, which is what the restart of 2026-12-24 is suspected to be. If not, the console says that it came back |
| 8 | restarts, and crashes in that start before ESP-IDF has set up its timer | `crash`, flag 4 is not set, `uptime` 0, `build` `unknown`, `fault_write`, `fault_crash` and the start of ESP-IDF on core 0, no task, nothing for core 1 |

On 2026-12-24 the main board did all of this, about 90 s apart, and was back on its network within 10 s each time. Core 1 had no place in steps 5, 6 and 8, nor core 0 in step 2. Probably the panic handler stops the other core before it can say where it is, not looked into. In step 1 the temperature was away for 38 s.

Then flash the normal image again. In the normal image look at `sensor`: `longest` says how much room the limit of 1 ms has, and `missed` whether the fault that is suspected ever happens. Zero for weeks and a new `hang` would mean that it was something else.

`python host/esp32-web/tests/run.py crash` runs the checks on a PC.
