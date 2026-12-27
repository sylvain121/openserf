# Game data (not included)

The original Sierra game data files are **not tracked** in this repository
because they are proprietary. To build the Android APK with data bundled,
copy your own legally obtained DOS data files (`SPAE.PA`, `BLOCK1.PA`,
`BLOCK2.PA`, `SOUNDS.PA`, etc.) into this directory:

```bash
cp /path/to/SETTLERS/* android/app/src/main/assets/data/
```

These files are ignored by Git and must not be committed.
