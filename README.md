OpenSerf
========

OpenSerf is an open-source reimplementation of *The Settlers* (Settlers 1),
based on the [FreeSerf](https://github.com/freeserf/freeserf) project and
enhanced with free, public-domain HD assets (CC0 1.0).

Many thanks to Jon Lund Steffensen and all the FreeSerf contributors for
their original work, which made this project possible.

Build status
------------
[![Windows Build Status](https://github.com/sylvain121/openserf/workflows/windows/badge.svg)](https://github.com/sylvain121/openserf/actions/workflows/windows.yml)
[![Linux Build Status](https://github.com/sylvain121/openserf/workflows/linux/badge.svg)](https://github.com/sylvain121/openserf/actions/workflows/linux.yml)
[![macOS Build Status](https://github.com/sylvain121/openserf/workflows/macos/badge.svg)](https://github.com/sylvain121/openserf/actions/workflows/macos.yml)

Play
------
Copy the data file(s) from the original game to the same directory as freeserf. Alternatively you can put the data file in `~/.local/share/freeserf`. You may use data file(s) from DOS or Amiga game version.

The original game data is **not included** in this repository (it is proprietary). The web build uses the free Open HD asset pack in `open_hd/`; desktop and Android builds require you to provide your own legally obtained data files.

HD assets (free, public domain, CC0 1.0):
- `open_hd/`: ready-to-run Open HD texture pack for the game (CC0 1.0).
- `assets/`: original HD source assets, metadata and manifests (CC0 1.0, see `assets/LICENSE`).

* DOS data file is called `SPAE.PA`, `SPAD.PA`, `SPAF.PA` or `SPAU.PA`, depending on the language of the game.
* Amiga files `gfxheader`, `gfxfast`, `gfxchip`, `gfxpics`, `sounds`, `music`.

Keyboard gameplay controls:

* `1`, `2`, `3`, `4`, `5`: Activate one of the five buttons in the panel.
* `b`: Toggle overlay showing possibilities for constructions.
* `TAB`/SHIFT-`TAB`: Open next notification message; or return from last message.
* `+`/`-`: Increase/decrease game speed.
* `0`: Reset game speed.
* `p`: Pause game.
* `j`: Switch player.

Other keyboard controls:

* `F10`: Return to main menu to start a new game
* `s`: Enable/disable sounds playback
* `m`: Enable/disable music playback
* CTRL+`f`: Switch fullscreen mode on/off.
* CTRL+`z`: Save game in current directory.
* `[`/`]`: Zoom -/+


Audio
-----

To play back the sound track that is included in the original data files,
SDL2_mixer has to be enabled at compile-time and a set of sound patches
for SDL2_mixer has to be available at runtime. See the SDL2_mixer
documentation for more information.


Save games
----------
To load a save game file:

`$ freeserf -l FILE`

OpenSerf will (try to) load save games from the original game, as well as saves from OpenSerf/FreeSerf itself.
The game is paused after loading so press `p` to start the game.

Run `freeserf -h` for more info on command line options.


Web version (Docker)
--------------------
A self-contained web build is provided via the `Dockerfile`: it builds the
Open HD Emscripten client together with the dedicated signaling/lobby server
(no game simulation runs on the server) and serves the client with nginx.

The image is built by GitHub Actions and published to Docker Hub as
`sylvain121/openserf`.

Pull and run:

```bash
docker pull sylvain121/openserf:latest
docker run -d --name openserf -p 8095:8095 -p 4000:4000 sylvain121/openserf:latest
```

Or build locally:

```bash
docker build -t openserf-web .
docker run -d --name openserf -p 8095:8095 -p 4000:4000 openserf-web
```

Then open `http://<host>:8095/` (or `/index.html`). The lobby Server field defaults
to `<page-host>:4000`, which is the exposed signaling port.

Optional environment variables passed to the signaling server:

* `FREESERF_STUN_URL`: STUN server URL (defaults to Google STUN).
* `FREESERF_TURN_URL`, `FREESERF_TURN_USER`, `FREESERF_TURN_PASS`: TURN relay configuration for clients behind NAT.
* `SIGNALING_PORT`: signaling port inside the container (default `4000`; if changed, users must edit the Server field).


Bugs
----
Please report bugs at <https://github.com/sylvain121/openserf/issues>.


Development
-----------
The main source repository for this project is at <https://github.com/sylvain121/openserf>. See the HACKING document in the source code root for information on how to compile and how to contribute.

Credits
-------
OpenSerf is based on [FreeSerf](https://github.com/freeserf/freeserf), an
open-source reimplementation of *The Settlers* by Jon Lund Steffensen.
Thank you to Jon Lund Steffensen and all FreeSerf contributors for their
work.

The HD assets in `open_hd/` and `assets/` are released under CC0 1.0
(public domain dedication, see `assets/LICENSE`).
