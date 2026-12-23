# Why Spectral Temper runs at the project sample rate

**A cut can go deep and still move smoothly.** I got a bigger improvement on music by smoothing the level measurements that drive the cut than by running the audio at two or four times the rate. That’s why there’s no oversampling switch (measured in 1.3.0; a bell on its own still sounds the same in 1.6.1).

**Live adds 0 samples.** It uses the sound up to the current sample, skips Lookahead and needs no sample-rate conversion. The detector still takes time to react. In Efficient, Heron uses 3 ms to separate a steady note from its neighbours. Canopy, Swallow and the shelves add no delay of their own. [Timing and Lookahead](FILTER-DESIGN.md)

## What to listen for

**A note that rings.** Try a narrow Heron point. A brief 18 dB dip on one pitch can leave the words clear. For a whistle that moves, try Swallow. For 18–24 dB of room, check both the main and point Max cut. Listen to the end of each word in Delta. Hearing the whole vowel there is a good reason to narrow the point or raise its threshold.

**A change in balance.** Try a wide Canopy point for a harsh chorus or a high shelf with Sharp at 0% when the cymbals and air should move together. Start with 2 dB of Max cut. Even 4–6 dB across a wide range can take the snap out of a snare. On a master, compare the verse and chorus at matched volume.

**Deep parallel compression.** Set the wet sound first, then bring the dry signal back with Mix. Canopy can pull a whole mix down much further than Heron at the same Max cut. At 50% Mix, a steady 20 dB wet cut leaves about 5.2 dB of reduction if the signals are in phase. The maths is simple. Half the dry level plus half of 0.1 gives 0.55. A real filter can change phase, so listen to the blend.

If a bass note buzzes or the top end flutters, lengthen Release first. Try 70–150 ms. Soften the Knee or back off Depth if the gain still jumps. Max cut limits the requested reduction. It says nothing about peak output level.

[Starting settings for both approaches](WHY-THE-FILTERS.md)

## What changed in the detector

A constant cut simply turns a tone down. If the gain follows individual waves, it adds frequencies on either side of the tone. Those extra frequencies are called **sidebands**. Some fall inside the audio band. Others can fold back into it when they cross half the sample rate. That foldback is **aliasing**. Oversampling can reduce foldback. Sidebands already inside the band can still get through.

- **Swallow** smooths the detected energy over 2 ms before converting it to gain. Its fast level tracker also adapts to pitch, so the low end has more time to settle.
- **Heron Live** compares two estimates of the note. It smooths their energy and disagreement before calculating the correction, then smooths the correction too. A short hold keeps the estimate from dropping abruptly around a zero crossing.
- **Heron Efficient** averages energy over 2 ms and smooths how strongly the two estimates disagree and how much of the note to remove.
- **Canopy** spreads the work over overlapping bands and moves their gains between updates. A **shelf** has its own few filters and moves them with one smooth level.

## Reading the measurements

The music tests start with a low-pass filter at 15.5 kHz. I measure how much sound appears in the nearly empty **17.5–23.2 kHz** band, in dB relative to the output level. More negative means less energy there. This includes modulation, possible foldback and the small amount already present in the test signal. It misses distortion outside that band. **dBc** in the tone tests means dB relative to the remaining test tone. Neither reading tells you on its own what you can hear.

The **1.3.0** tables use the native stereo engine, 64-bit samples, 128-sample blocks and zero Lookahead. Music readings use the left channel from 0.8 to 5.5 seconds, a 4,096-sample Blackman–Harris window and averaged power spectra. All music excerpts were licensed for the tests. The earlier experiments have their own tables below.

### Gentle balance on a full mix · 1.3.0

One funk/electronic mix at 48 kHz, Live, one point at 4.8 kHz, Sharpness 20%, Q or Slope 0.7, Knee 6 dB, Tilt 0%, attack 12 ms, release 70 ms. Threshold +10 dB, point offset −8 dB, Depth and Mix 100%. The high shelf moved its whole side together, as a shelf does now with Sharp at 0%, and listened to the full range above the corner. The input measured −125.1 dB in the empty band.

| Point | Max cut | Change above 8 kHz | Whole mix change | Empty band |
| --- | ---: | ---: | ---: | ---: |
| Canopy bell | 2 dB | −0.88 dB | −0.02 dB | −125.1 dB |
| Canopy bell | 4 dB | −1.47 dB | −0.02 dB | −125.0 dB |
| Canopy bell | 6 dB | −1.86 dB | −0.02 dB | −124.9 dB |
| High shelf | 2 dB | −1.32 dB | −0.04 dB | −124.7 dB |
| High shelf | 4 dB | −2.52 dB | −0.07 dB | −123.5 dB |
| High shelf | 6 dB | −3.54 dB | −0.10 dB | −123.4 dB |

The two level columns use stereo RMS, with a sixth-order high-pass at 8 kHz for the first one. On this mix the shelf moved more of the top end together. The change in overall level was small in both cases.

### Deep cuts on music · 1.3.0

Three instances in series at 48 kHz. Mix was **100% → 50% → 50%**. I restored the input RMS between stages, up to 24 dB. Five wide points at 100, 400, 1,600, 6,000 and 14,000 Hz, Q 0.3, Sharpness 33%, Depth 100%, Tilt 50%, Max cut 24 dB. The first stage aimed for 20 dB of wet reduction. When that was out of reach, the test used the lowest threshold. The next stages kept those settings. There were no shelves.

Every pair below reads **vocal / electronic mix**. The first column of figures shows the actual first-stage change in stereo RMS. The other columns measure the empty band after all three stages. Input floors were −123.2 / −124.3 dB.

| Filter | First stage, standard (dB) | Standard timing (dB) | Fastest timing (dB) |
| --- | ---: | ---: | ---: |
| Heron Live | −5.06 / −1.92 | −115.7 / −115.8 | −113.1 / −104.9 |
| Heron Efficient | −4.66 / −1.94 | −114.0 / −111.4 | −111.7 / −101.0 |
| Canopy Live | −19.88 / −20.03 | −86.9 / −91.0 | −88.3 / −79.6 |
| Swallow Live | −9.98 / −7.34 | −101.1 / −91.7 | −100.5 / −87.7 |

In the earlier full-engine test on 20 December (a development build with the Swallow detector fix), the standard vocal result was −63.6 dB for Heron Live and −78.6 dB for Efficient. With the same test in 1.3.0 those readings fell by 52.1 and 35.4 dB.

Standard used 12/70 ms attack/release, Knee 6 dB, Balanced resolution, Lows slower and Protect attacks at 60%. Fastest used 0.1/1 ms, Knee 0 dB, Low resolution and both protections at zero. These are two groups of settings. Several controls changed together.

**Where Heron falls short.** Across three excerpts (vocal, electronic mix and metal mix), two modes and two sample rates, Heron met a −110 dB empty-band target in **12 of 12** standard runs and **8 of 12** fastest runs. The same electronic mix missed at both rates. At 96 kHz, Live measured −105.4 dB and Efficient −102.5 dB. The counts held with the 20 dB target and with the threshold fully down at 24 dB Max cut. The −110 dB target is specific to this Heron stress test. Audibility depends on the sound and the listening level.

### What 2× and 4× changed · 1.3.0

I put one pair of half-band IIR converters (HIIR) around the whole three-stage Heron chain for this test. The chain took 48 kHz in and returned 48 kHz. Fastest settings, minimum threshold, 24 dB Max cut. The last column is a separate **12,137.3 Hz** sine test with one point at the tone, Q 0.7. It shows the strongest component below 16 kHz outside a 20 Hz margin around the tone.

| Mode | Rate | Vocal (dB) | Electronic mix (dB) | Tone test (dBc) |
| --- | ---: | ---: | ---: | ---: |
| Live | 1× | −113.1 | −104.9 | −138.6 |
| Live | 2× | −116.7 | −107.4 | −138.6 |
| Live | 4× | −119.0 | −100.3 | −182.9 |
| Efficient | 1× | −111.7 | −101.0 | −102.3 |
| Efficient | 2× | −114.1 | −105.1 | −138.6 |
| Efficient | 4× | −113.7 | −105.9 | −183.5 |

The pure tone benefited most. At 4× its first-stage cut also grew from 22.46 to 24.00 dB. On the electronic mix even 4× missed the target, and Live measured worse than at 1×. Raising the rate changes the detector’s behaviour as well as foldback. The converter alone moved the impulse peak by **5 samples at 2×** and **6 at 4×**. IIR delay varies with frequency.

### CPU and delay · 1.3.0

One instance on a six-second electronic mix, fastest settings, five wide points as above, point offsets −24 dB, Threshold −12 dB, Mix 100%. Median thread CPU time over five passes after warm-up on an Intel Core i5-13600KF under Linux. Times are **milliseconds per second of audio**, excluding conversion. Delay is the engine’s reported sample count at each rate.

| Filter | 48 kHz | 96 kHz | 192 kHz | Delay at those rates |
| --- | ---: | ---: | ---: | --- |
| Heron Live | 11.2 | 18.3 | 35.6 | 0 / 0 / 0 |
| Heron Efficient | 12.3 | 20.6 | 40.9 | 144 / 288 / 576 |
| Canopy Live | 13.9 | 21.9 | 41.8 | 0 / 0 / 0 |
| Swallow Live | 10.0 | 16.6 | 32.6 | 0 / 0 / 0 |

Heron Efficient’s delay is **3 ms** at all three rates. The converter delay above would be extra. A higher project rate alone needs no such converter.

## How the decision was tested

### A 17 kHz tone and a hard clipper

A hard clipper flattens peaks on each cycle. It gives a useful reference for a source of harmonics that readily fold into the audio band.

The 20 December test used an earlier development build of the native engine at 48 kHz, 64-bit samples, Sharpness parameter 100, High resolution, attack 0.1 ms, release 1 ms, Lows slower zero, Knee 0 dB and Max cut 24 dB. The single-point Heron reading was **−98.0 dBc for the strongest modulation sideband**. That is a different measurement from the sum below 16 kHz, so I’ve left the earlier Heron cells blank.

| Processor | 20 December, below 16 kHz (dBc) | 1.3.0, below 16 kHz (dBc) | 1.3.0, actual tone change (dB) |
| --- | ---: | ---: | ---: |
| Heron Live | — | −162.7 | −23.95 |
| Heron Efficient | — | −164.2 | −23.95 |
| Canopy | −144.4 | −144.3 | −17.69 |
| Swallow | −70.1 | −139.1 | −23.95 |
| Hard clipper | −7.8 | −7.8 | −21.91 |

The 1.3.0 test used a 0.9 peak sine, one Q 1 point at 17 kHz, minimum threshold, Depth and Mix 100%, Sharpness about 67% on the current display and Protect attacks off. Canopy and Swallow used Live. A separate hard clipper limited peaks to 24 dB below the input peak. I summed the spectrum below 16 kHz relative to the carrier from 1.0 to 2.0 seconds with a Blackman–Harris window. The amount of reduction varied across processors. A steady sine is an easy case for a settled detector. A pair of bright notes or a moving pitch can give a different result.

### Three stages at 20, 25 and 30 dB · 20 December

**The plug-in stops at 24 dB Max cut.** The 25 and 30 dB columns come from standalone filter experiments and ReaComp. They are useful for testing the effect of depth. You can’t dial them into one Spectral Temper instance.

These are requested amounts per stage, at 48 kHz with the same 100/50/50% blend. The test added the requested gain back between stages, allowing for the dry blend. Each cell gives the empty-band result in dB on the **vocal / electronic mix**. The standalone filters were based on the 20 December development build `6061bae`. They used a fixed cut request, a single 3 kHz region at Q 0.5 for the selective filters and a uniform request across Canopy. ReaComp ran in REAPER 7.86 at infinite ratio with 0 dB knee and no pre-comp. 4× refers to REAPER’s chain oversampling.

| Test | 20 dB | 25 dB | 30 dB |
| --- | ---: | ---: | ---: |
| Heron Live, smoothed prototype | −123.1 / −124.6 | −123.1 / −124.6 | −123.1 / −124.6 |
| Heron Efficient, smoothed prototype | −122.1 / −122.5 | −122.1 / −122.4 | −122.1 / −122.4 |
| Canopy | −123.0 / −124.7 | −122.7 / −124.6 | −122.3 / −124.0 |
| Swallow, smoothed prototype | −122.9 / −119.8 | −122.9 / −119.6 | −122.9 / −119.5 |
| ReaComp default, 1× | −113.6 / −94.2 | −113.9 / −95.2 | −114.1 / −95.9 |
| ReaComp default, 4× | −114.5 / −94.3 | −114.9 / −95.4 | −115.0 / −96.0 |
| ReaComp fast, 1× | −37.2 / −37.6 | −37.4 / −37.7 | −37.4 / −37.7 |
| ReaComp fast, 4× | −39.4 / −39.2 | −39.5 / −39.3 | −39.6 / −39.4 |

ReaComp default used 3/100/5 ms attack/release/RMS. Fast used 0/1/0 ms. With a 20 dB request, switching the fast chain to 4× improved the vocal by 2.2 dB. Changing timing at 1× moved it by 76.4 dB. The default 1× chain’s net level change after makeup was −7.23 / −8.90 dB. A broadband compressor, a single filter and the complete spectral engine cut different amounts of the music. Use the rows to compare settings within each test.

### Smoothing or a higher rate? · 20 December

The same standalone Heron experiments at 20 dB. Music figures are for three stages. CPU is the median of five runs of **one mono filter** on the electronic mix, in ms per second of audio. Delay is the measured impulse peak at 48 kHz.

| Prototype | Vocal (dB) | Electronic mix (dB) | CPU (ms/s) | Delay (samples) |
| --- | ---: | ---: | ---: | ---: |
| Live, original | −71.1 | −74.7 | 0.514 | 0 |
| Live, 2× HIIR | −85.3 | −81.3 | 1.432 | 5 |
| Live, 4× HIIR | −77.5 | −87.7 | 2.411 | 8 |
| Live, 1× smoothed | −123.1 | −124.6 | 0.290 | 0 |
| Live, 2× HIIR plus smoothing | −122.7 | −124.7 | 1.150 | 5 |
| Efficient, original | −115.9 | −109.4 | 2.777 | 144 |
| Efficient, 2× HIIR | −118.6 | −110.2 | 5.541 | 149 |
| Efficient, 1× smoothed | −122.1 | −122.5 | 2.726 | 144 |

The Live prototype smoothed the level estimates and removed a fast clamp. The final engine keeps a guard that releases more gradually. The 8-sample figure is for the complete 4× prototype. The converter alone measured 6. These experiments explain the design choice. Use the 1.3.0 tables above for what to expect from the plug-in today.

[Choosing a filter](WHY-THE-FILTERS.md) · [Filter design](FILTER-DESIGN.md) · [Back to Spectral Temper](../README.md)
