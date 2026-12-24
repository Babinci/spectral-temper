# Two ways to use Spectral Temper

Loop the change you want to hear. Does one pitch hang on after a word, or does the entire chorus lean too bright? Listen to the verse as well. You want the cut to let go when the problem goes away.

## Starting settings

These are starting points by ear. Use the main **Sharpness** slider. Leave **Sharp** centred on a bell. On a shelf, Sharp at 0% moves the whole side together. Set **Max cut** on the selected point, **Lookahead** to zero and **Mix** to 100%. Use **Timing** for the attack and release values shown under **Speed**.

| Control | Resonance control | Gentle spectral balance |
| --- | --- | --- |
| Filter | Heron for one pitch, Swallow for a small bend | Canopy for a range, a shelf with Sharp at 0% for one move across the range |
| Sharpness | 80% | 20% |
| Width | Q 10 on the note | Q 0.7 on a wide bell or 12 dB/oct on the shelf |
| Max cut | 6 dB to start | 2 dB to start |
| Knee | 6 dB | 6 dB |
| Tilt | 50% | 0% to keep the change in tone |
| Attack / Release | 12 / 70 ms | 25 / 150 ms |
| Mode | Efficient for mixing or Live for zero added delay | Live, or Efficient if you want Lookahead |

### Resonance control

Hold **Listen** and sweep across the peak. Let go, then pull the point down until the ring recedes. A few dB can take the edge off a vowel. If the note still hangs in the gaps, raise **Max cut** in steps. At 18 dB on a narrow peak I’m listening for the consonants and the body of the word to stay put. If **Delta** carries the whole melody, narrow the point or raise its threshold.

### Gentle spectral balance

On a vocal or bus, try a wide bell around the low mids when the loud notes sound boxy. On a full mix, try a **High shelf** around 5 kHz with **Sharp** at 0% if the hats push the whole top end forward. Ease the point down until the loud section settles. For mastering, listen for a 1–2 dB move that releases in the verse. At 4–6 dB, check the snare and the air around the voice. If the chorus sounds smaller, reduce **Max cut**.

Turn **Delta** off, match the level with **Output** and compare in the mix. [Sound quality and measurements](WHY-NO-OVERSAMPLING.md) shows how much these cuts can change the overall level.

Choose the filter from **FILTER** at the top of the window.

![The filter list open: Heron, Canopy and Swallow](../screenshots/guide.png)

## Heron (default)

*Tame the note that keeps ringing.*

Use **Heron** when the same frequency sticks out on different notes. It works on its own: pull **Threshold** down and it cuts whatever sticks out. Add a point where you want more or less of that.

**Sharpness** sets the width. At 0% the sound around the peak comes down with it, like a wide, gentle bell. At 100% only the peak goes. Turn it up while the song plays and watch the coral curve get narrow.

**Live** adds zero delay. **Efficient** uses less processor and your DAW makes up for the delay. Both cut the same.

In the bass the cut can’t get as narrow as higher up. Below about 300 Hz it can also go much deeper than a high **Max cut**, and the curve does not show it, so trust your ears there. For a low-end buildup, also try **Canopy**.

## Canopy

*Ease a buildup across a whole range.*

Use **Canopy** when a whole range sounds hard, even as the notes change. Start with a broad point and a small **Max cut**. Several peaks can come down together. If the vocal loses body or the mix gets dull, back off the cut or switch to **Heron**. A high **Q** shapes what triggers **Canopy**, but it can still affect a wide area.

## Swallow

*Catch a whistle as it slides.*

Use **Swallow** when a thin whistle moves with the note. Place a point near the middle of the slide and set **Q** above `5` to let the cut move — try `10` to `12` first. The filter can follow a small bend without lowering the whole range, leaving pitch alone. A fast jump or a wide slide can still get past it.

## Knee and Tilt

**Knee** (main bar) sets how gently the cut starts above **Threshold**. At `0 dB` the cut starts firmly. At `6 dB` (default for **Heron**) it builds gradually over the first `6 dB` above the line. Raise **Knee** if the cut jumps out at you. Lower it if sharp peaks still slip through. **Max cut** sets the limit.

**Tilt** (**Advanced**) gives back some of the balance between lows and highs after a cut. Start at `50%`, and turn it down if you want to keep more of the change in tone.

## Timing

Your DAW compensates for plug-in delay automatically. In **Live** mode, all three filter types report `0` samples of delay, and **Advanced → Lookahead** (`0–40 ms`, `0.1 ms` steps) is remembered for **Efficient** and skipped in **Live**.


## One peak or the whole top end?

If an S jumps out, aim a point at the S. If the entire top end gets bright together on a loud line, try a **High shelf** with **Sharp** at 0%. Leave **Listens to** at its starting value to hear the full range above the corner. Set it to one octave at 5 kHz and the 5–10 kHz band drives the whole high shelf. The air above 10 kHz moves with it.

For a heavy bass note, choose a **Low shelf** and drag the corner left towards the fundamental until the upper bass keeps its definition. Raise **Sharp** and the shelf goes after the booming notes instead of the whole bottom end.

[Filter design and timing](FILTER-DESIGN.md) · [Control guide](GLOSSARY.md)
