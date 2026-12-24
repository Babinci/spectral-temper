# Where the pictures come from

Every picture is the real plug-in window, recorded by [`tools/capture_demos.py`](../tools/capture_demos.py) with the VST3 in REAPER on Linux. The animations are silent. The moving pictures were recorded in 1.6.1. The ones with Heron, the default filter, look different now, because Heron cuts deeper at the same settings since 1.6.2. `spectrum.png`, `controls.png`, `edge-low.png` and `edge-high.png` are from 1.6.1 too. The recordings themselves are not in this repository.

## Recordings

| Pictures | Recording | Licence | Changes |
| --- | --- | --- | --- |
| `demos/voice-harsh.webp`, `demos/group-q.webp` | Sung scales from [VocalSet 1.1](https://zenodo.org/records/1442513) by Julia Wilkins, Prem Seetharaman, Alison Wahl and Bryan Pardo (file `f1_scales_belt_a`) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) | Shortened and played 8 dB lower. Only the picture of its spectrum is shown |
| `first-opening.png`, `demos/mix-balance.webp`, `demos/shelf-gentle.webp` | “2U” by File Under Toner, from [hr082](https://archive.org/details/hr082) | [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/) | Shortened. Played 7 dB lower in the first picture. Only the picture of its spectrum is shown |

All other pictures use made-up sound from the capture script. The singers and musicians have nothing to do with Spectral Temper and do not endorse it.

SHA-256 of the files I used:

```
471b3e5f1f4dfbc793ebb917ba0914f9d28256f61baa573af573de61f74c0d5d  voice
08d84047a694a8d2b2c38efa1984c32bc9526b7d81f22f3d0afce8941e90bcfa  mix
```

## Take them again

```sh
tools/capture_demos.py --vst3 "path/to/Spectral Temper.vst3" --voice voice.wav --mix mix.wav \
    --out demo-out --anim-webp-dir screenshots/demos --screenshots-dir screenshots
```

Without `--voice` and `--mix` the script uses made-up sound instead. Add `--only voice-harsh` for one scene.
