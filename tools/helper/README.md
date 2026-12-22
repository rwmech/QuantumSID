<!--
README.md
The helper: a script the owner runs that stops test processes and rejoins the band's Wi-Fi for Claude sessions.
Status: complete.
Requires: Windows PowerShell 5.1.
Copyright Robert Mech
SPDX-License-Identifier: GPL-3.0-or-later
-->

# The helper

Claude sessions on the bench PC may not list or stop processes, or run netsh. That is right, and the guard enforces it. Some jobs still need it: a headless Brave or a mock server that a session started has to be stopped, and after a main board restarts the PC has to rejoin its hotspot. The helper does these few jobs for the sessions, within tight limits. The owner starts it in a window of his own and leaves it running. Sessions drop request files, the helper carries them out and writes an answer.

What it does:
- Stops a brave.exe, python.exe or pythonw.exe process by its pid, with its children, when its command line points into the dev folder.
- Lists those processes.
- Joins a QuantumBand-xxxx or QuantumSID-xxxx network that already has a saved profile, and can keep rejoining it.

What it never does:
- Stop a process by name, or any process whose command line does not point into the dev folder, or any other program, even when asked.
- Stop itself or a process above it.
- Join any other network, create or change a profile, or disconnect an interface that it was not told to use.
- Tell a session about other networks, other processes, MACs or IP addresses.

## Start

From the main checkout, not from a worktree:

```
powershell -ExecutionPolicy Bypass -File tools\helper\helper.ps1
```

It takes the folder two levels above the script as the dev folder, and refuses to start if that has no .git and CLAUDE.md, or is a worktree. Only one helper runs at a time. It prints what it watches and every action, with the time, and writes the same lines to helper.log. Ctrl+C stops it.

## Folders

All under `.claude/scratch/helper/` in the dev folder, which git ignores:

- `inbox/`: requests come in here
- `outbox/`: answers go out here
- `done/`: handled requests
- `helper.log`: every action
- `keep.json`: the network that "keep" looks after, kept over a restart of the helper

## Requests

A request is a JSON file `inbox/<id>.json`. The id is 1 to 64 letters, digits, `_` or `-`; any other file name is refused. Write the file as `inbox/<id>.tmp` first and rename it to `.json` when it is complete: the helper takes only `*.json` and looks every 2 s. A request over 64 KB is refused. Bad JSON, a "do" it does not know or a field of the wrong type gives `ok: false` and nothing is done.

Stop a process and its children:

```
{"do": "stop", "pid": 12345, "why": "headless Brave of the page tests"}
```

The pid has to be a JSON number. Each child (found by its parent pid, and younger than its parent) is checked the same way as the process itself. Children that pass are stopped first, deepest first, and the ones that do not are left running and named in the answer.

List the processes that "stop" would accept:

```
{"do": "list"}
```

Join the band's network:

```
{"do": "wifi", "ssid": "QuantumBand-1A2B"}
{"do": "wifi", "ssid": "QuantumBand-1A2B", "interface": "Wi-Fi 2"}
```

The ssid must match `^Quantum(Band|SID)-[0-9A-Fa-f]{4}$`. If an interface is on it already, the answer is "already". Otherwise the helper needs a saved profile of the same name (join it once by hand to make one). Without "interface" it takes the first interface that has the profile and is not connected; it will not switch an interface away from another network. With "interface", which must be a name netsh lists, it uses that one, also when it is on another network. It waits up to 15 s and says whether it got connected.

Keep rejoining it, for example while a main board restarts:

```
{"do": "keep", "ssid": "QuantumBand-1A2B", "on": true}
{"do": "keep", "ssid": "QuantumBand-1A2B", "on": true, "interface": "Wi-Fi"}
{"do": "keep", "on": false}
```

While on, it looks every 20 s. When the network is in sight and no interface is on it, it joins under the rules of "wifi". On a PC with one Wi-Fi interface that Windows moves to the home network when the hotspot goes away, give "interface", or keep will not move it back.

## Answers

The answer is `outbox/<id>.json`, written as `.tmp` and renamed, in UTF-8 without a byte order mark:

```
{"id": "stop-brave-1", "do": "stop", "ok": true, "said": "stopped brave.exe 12346, brave.exe 12345", "time": "2026-12-21T22:00:00",
 "stopped": [{"pid": 12346, "name": "brave.exe"}, {"pid": 12345, "name": "brave.exe"}], "refused": [], "failed": []}
```

- Always: id, do, ok, said, time. A file name that is not a valid id is answered as `bad-id-<time>.json`.
- stop: stopped, refused and failed, each with pid and name, and why where it applies.
- list: list, each with pid, parent, name, started and cmd. In cmd the dev folder reads `<dev>` and the user's home folder `<home>`.
- wifi: interface, and wifi with interface, state and network. network is the band's ssid, "another network" or empty.

A session waits for the answer by looking for the file, for example from Git Bash:

```
for i in $(seq 1 60); do [ -f .claude/scratch/helper/outbox/stop-brave-1.json ] && break; sleep 1; done
cat .claude/scratch/helper/outbox/stop-brave-1.json
```

Wait up to 60 s: a "wifi" takes up to 15 s, and the helper may be busy with a "keep" for as long. No answer after that means the helper is not running; ask the owner.

## Limits, plainly

- Stops only brave.exe, python.exe and pythonw.exe. The command line, read from Win32_Process, must contain the dev folder's path, in any case, with `\` or `/`, or in the Git Bash form `/c/...`, and the path must end there: a folder QuantumSID2 next to it does not count.
- A process whose command line cannot be read is refused.
- Never itself or any process above it.
- Joins only QuantumBand-xxxx and QuantumSID-xxxx, only with a profile that exists, only on an interface netsh lists.
- Reads the English output of netsh. On a Windows in another language "wifi" answers that it found no interface, and does nothing.
- The profile has to have the name of the network, which is what Windows gives it when the network is joined by hand.
- Anyone who can write to the inbox can use it. That is every program running as the owner, the same programs that could stop those processes themselves.

## For Claude sessions and lanes

Write a request only for a process you started yourself, or that the owner named. Never for anything else, not even one that the list shows. Ask for a network only when the work needs the band's network. If a request is refused, report the answer word for word; do not try another way.

## Tests

```
powershell -ExecutionPolicy Bypass -File tools\helper\test_helper.ps1 -StateDir .claude\scratch\helper-test
```

It dot-sources helper.ps1, which then defines its functions and does not start, and replaces the five functions that touch the system (process table, stop, netsh, wait, own pid) with fakes before the first check. So it reads, stops and joins nothing real. The exit code is the number of failed checks. Every check of the limits was seen to fail against a copy of helper.ps1 with that limit taken out.

Traps of Windows PowerShell 5.1 met while writing it:
- In `@(a + b, c + d)` the comma binds tighter than `+`: write `@((a + b), (c + d))`.
- `$home` is read-only (it is `$HOME`).
- `@(f)` does not wrap a single array that `f` returns, so a pair returned as an array falls apart; return objects.
- ConvertTo-Json writes `<` and `>` as `\u003c` and `\u003e`.
