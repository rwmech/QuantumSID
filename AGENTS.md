# For coding tools

Copyright (C) 2026 Robert Mech. Licensed GPL-3.0-or-later, see `LICENSE`. `hardware/` is CERN-OHL-S-2.0.

Read what fits your task before you write anything:

- Building a new instrument for the band: [docs/make-an-instrument.md](docs/make-an-instrument.md). It is complete on its own and has an example that builds.
- Changing this project: [CLAUDE.md](CLAUDE.md) has the state, the decisions and the working rules. They hold for every tool and every person.
- What there is and how to build it: [README.md](README.md). How the parts fit: [docs/architecture.md](docs/architecture.md).
- What the boards say to each other: [docs/band-protocol.md](docs/band-protocol.md) by radio, [docs/protocol.md](docs/protocol.md) over the wire to the sound module of the SID.

In short:

- If a document and the code differ, the code is right. Say so, and do not guess.
- Check every value that comes from outside.
- Do not flash a board unless its owner says so, and identify the board first.
- Nothing private goes into this repository: no addresses, host names, local paths or passwords.
- Files name Robert Mech alone as author of this project. No tool gets a credit, in files or in commits. In an instrument of your own, your name goes on the files you write.
