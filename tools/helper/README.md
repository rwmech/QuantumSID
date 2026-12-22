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
- Stops, by pid, a headless Brave whose profile folder is in the dev folder's scratch or manual build folder, and a Python that runs a script of the dev folder, with those of their children that pass the same checks.
- Lists those processes.
- Joins a QuantumBand-xxxx or QuantumSID-xxxx network that already has a saved profile, and can keep rejoining it.

What it never does:
- Stop a process by name, the owner's own Brave, PlatformIO, esptool, a debugger, or anything else that does not pass the checks below, even when asked.
- Stop itself or a process above it.
- Join any other network, create or change a profile, or move an interface off another network unless a one-shot request names that interface.
- Tell a session about other networks, other processes, MACs or IP addresses.

## Start

From the main checkout, not from a worktree:

```
powershell -ExecutionPolicy Bypass -File tools\helper\helper.ps1
```

It takes the folder two levels above the script as the dev folder, and refuses to start if that has no CLAUDE.md or no .git folder (a worktree has a .git file). Only one helper runs at a time. It prints what it watches and every action, with the time, and writes the same lines to helper.log. Ctrl+C stops it.

This folder is one that sessions can edit. Before starting a new version, look at what changed with `git log -p tools/helper`, or compare the commit hash with the one you were told.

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

The pid has to be a JSON number. Each child (found by its parent pid, and younger than its parent) is checked the same way as the process itself. Children that pass are stopped first, deepest first, and the ones that do not are left running and named in the answer. The child processes of a stopped Brave normally end with it within seconds; ask for a list to see what is left.

List the processes that "stop" would accept:

```
{"do": "list"}
```

Join the band's network:

```
{"do": "wifi", "ssid": "QuantumBand-1A2B"}
{"do": "wifi", "ssid": "QuantumBand-1A2B", "interface": "Wi-Fi 2"}
```

The ssid must match `^Quantum(Band|SID)-[0-9A-Fa-f]{4}\z`. If an interface is on it already, the answer is "already". Otherwise the helper needs a saved profile of the same name on that interface (join it once by hand to make one). Without "interface" it takes the first interface that has the profile and is disconnected. Connected, connecting, authenticating and any other state counts as busy. With "interface", which must be a name netsh lists, it uses that one, also when it is busy: this is the only way the helper moves an interface off another network. It waits up to 15 s and says whether it got connected.

Keep rejoining it, for example while a main board restarts:

```
{"do": "keep", "ssid": "QuantumBand-1A2B", "on": true}
{"do": "keep", "ssid": "QuantumBand-1A2B", "on": true, "interface": "Wi-Fi"}
{"do": "keep", "on": false}
```

While on, it looks every 20 s. When the network is in sight of a disconnected interface (of the named one, if one is given) and no interface is on it, it joins. Keep never switches an interface that is connected or connecting to anything, named or not. On a PC whose only Wi-Fi interface Windows moves to the home network when the hotspot goes away, keep therefore waits; a session then needs a one-shot "wifi" with "interface".

## Answers

The answer is `outbox/<id>.json`, written as `.tmp` and renamed, in UTF-8 without a byte order mark:

```
{"id": "stop-brave-1", "do": "stop", "ok": true, "said": "stopped brave.exe 12346, brave.exe 12345; the child processes of a stopped Brave ...", "time": "2026-12-21T22:00:00",
 "stopped": [{"pid": 12346, "name": "brave.exe"}, {"pid": 12345, "name": "brave.exe"}], "refused": [], "failed": []}
```

- Always: id, do, ok, said, time. A file name that is not a valid id is answered as `bad-id-<time>.json`.
- stop: stopped, refused and failed, each with pid and name, and why where it applies.
- list: list, each with pid, parent, name, started and cmd. In cmd the dev folder reads `<dev>` and the user's home folder `<home>`, in all three path forms.
- wifi: interface, and wifi with interface, state and network. network is the band's ssid, "another network" or empty.

The JSON writes `<` and `>` as `\u003c` and `\u003e`; any JSON reader turns them back.

A session waits for the answer by looking for the file, for example from Git Bash:

```
for i in $(seq 1 60); do [ -f .claude/scratch/helper/outbox/stop-brave-1.json ] && break; sleep 1; done
cat .claude/scratch/helper/outbox/stop-brave-1.json
```

Wait up to 60 s: a "wifi" takes up to 15 s, and the helper may be busy with a "keep" for as long. No answer after that means the helper is not running; ask the owner.

## Limits, plainly

A process is stopped only when all of these hold:
- It is not the helper or a process above it.
- Its name is brave.exe, python.exe or pythonw.exe, and its command line, read from Win32_Process, can be read. The command line is split the way Windows programs split it.
- brave.exe: it has `--headless` (or `--headless=...`) and exactly one `--user-data-dir=` with a folder inside `<dev>\.claude\scratch\` or `<dev>\docs\manuals\build\`. So the owner's Brave, also one opened on a file of the repo, never passes. Since Chromium on Windows takes switches with `-`, `--` or `/`, lets the last value win and reads everything after a bare `--` as plain arguments, a Brave line is refused if it has `--single-argument`, a bare `--`, a user-data-dir switch written with one dash or a slash, or more than one user-data-dir switch.
- python.exe and pythonw.exe: the command line names none of debugpy, platformio and esptool (which covers everything under .platformio). No `-c`. Either the script, the first argument that is not an option, is a file inside the dev folder given with its full path, or it runs `-m <module>` with a later argument (or the part after `=` of one) that is a path inside the dev folder. The modules debugpy, platformio, pio and esptool are refused.
- Inside means below the dev folder after `..` is resolved, in any case, with `\` or `/`, or in the Git Bash form `/c/...`. A folder QuantumSID2 next to it does not count, and a relative path never does.
- Right before it is stopped, the process of that pid must still have the start time the walk saw, read through the same open handle that is then used to kill it, so a pid that was reused is not hit.

What the checks cannot tell: a Python that the owner starts himself on a script of the repo with its full path, such as Run Python File in VS Code (without the debugger) or pytest on a repo folder, passes them. Only the rule for sessions below keeps such a process safe: a session asks only for pids it started itself.

Wi-Fi:
- Joins only QuantumBand-xxxx and QuantumSID-xxxx, only with a profile that exists on that interface, only on an interface netsh lists.
- Reads the English output of netsh. On a Windows in another language "wifi" answers that it found no interface, and does nothing.
- The profile has to have the name of the network, which is what Windows gives it when the network is joined by hand.

Anyone who can write to the inbox can use it. That is every program running as the owner, the same programs that could stop those processes themselves.

## For Claude sessions and lanes

Write a request only for a process you started yourself, or that the owner named. Never for anything else, not even one that the list shows: the owner's own Python runs on repo scripts pass the checks too, so this rule is what protects them. Start Python with the full path of its script, or the helper cannot stop it. Ask for a network only when the work needs the band's network. If a request is refused, report the answer word for word; do not try another way.

## Tests

```
powershell -ExecutionPolicy Bypass -File tools\helper\test_helper.ps1 -StateDir .claude\scratch\helper-test
```

It dot-sources helper.ps1, which then defines its functions and does not start, and replaces the five functions that touch the system (process table, the live process to kill, netsh, wait, own pid) with fakes before the first check. So it reads, stops and joins nothing real. Start-Helper is tested with made-up folders, its own mutex name and one round of the loop. The exit code is the number of failed checks. Every check of the limits was seen to fail against a copy of helper.ps1 with that limit taken out or with the code before the review.

Traps of Windows PowerShell 5.1 met while writing it:
- In `@(a + b, c + d)` the comma binds tighter than `+`: write `@((a + b), (c + d))`.
- `$home` is read-only (it is `$HOME`).
- `@(f)` does not wrap a single array that `f` returns, so a pair returned as an array falls apart; return objects.
- ConvertTo-Json writes `<` and `>` as `\u003c` and `\u003e`.
- In a double-quoted string `$Root:` reads as a drive-qualified variable: write `${Root}:`.
- `$` in a .NET regex also matches before a final newline; use `\z`.
