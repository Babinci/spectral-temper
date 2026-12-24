# Why Spectral Temper runs at the project sample rate

**A cut can go deep and still move smoothly.** I got a bigger improvement on music by smoothing the level measurements that drive the cut than by running the audio at two or four times the rate. That’s why there’s no oversampling switch (measured in 1.3.0).

**Live adds 0 samples.** It uses the sound up to the current sample, skips Lookahead and needs no sample-rate conversion. The detector still takes time to react. In Efficient, Heron adds about 21 ms at 48 kHz. Canopy and Swallow add none of their own. [Timing and Lookahead](FILTER-DESIGN.md)

## What to listen for

**A note that rings.** Try a narrow Heron point. A brief 18 dB dip on one pitch can leave the words clear. For a whistle that moves, try Swallow. For 18–24 dB of room, check both the main and point Max cut. Listen to the end of each word in Delta. Hearing the whole vowel there is a good reason to narrow the point or raise its threshold.

**A change in balance.** Try a wide Canopy point for a harsh chorus or a high shelf with Sharp at 0% when the cymbals and air should move together. Start with 2 dB of Max cut. Even 4–6 dB across a wide range can take the snap out of a snare. On a master, compare the verse and chorus at matched volume.

**Deep parallel compression.** Set the wet sound first, then bring the dry signal back with Mix. At 50% Mix, a steady 20 dB wet cut leaves about 5.2 dB of reduction if the signals are in phase. The maths is simple. Half the dry level plus half of 0.1 gives 0.55. A real filter can change phase, so listen to the blend.

If a bass note buzzes or the top end flutters, lengthen Release first. Try 70–150 ms. Soften the Knee or back off Depth if the gain still jumps. Max cut limits the requested reduction. It says nothing about peak output level.

[Starting settings for both approaches](WHY-THE-FILTERS.md)

## What changed in the detector

A constant cut simply turns a tone down. If the gain follows individual waves, it adds frequencies on either side of the tone. Those extra frequencies are called **sidebands**. Some fall inside the audio band. Others can fold back into it when they cross half the sample rate. That foldback is **aliasing**. Oversampling can reduce foldback. Sidebands already inside the band can still get through.

- **Swallow** smooths the detected energy over 2 ms before converting it to gain. Its fast level tracker also adapts to pitch, so the low end has more time to settle.
- **Heron** changes its whole filter in small steps and fades from one to the next.
- **Canopy** spreads the work over overlapping bands and moves their gains between updates. With Canopy and Swallow, a **shelf** has its own fixed filters and moves their gains the same way. With Heron it is part of the one filter.

## Reading the measurements

The music tests start with a low-pass filter at 15.5 kHz. I measure how much sound appears in the nearly empty **17.5–23.2 kHz** band, in dB relative to the output level. More negative means less energy there. This includes modulation, possible foldback and the small amount already present in the test signal. It misses distortion outside that band. **dBc** in the tone tests means dB relative to the remaining test tone. Neither reading tells you on its own what you can hear.

The tables cover **Canopy**, **Swallow** and the shelves. I haven’t measured Heron’s filter this way. The **1.3.0** tables use the native stereo engine, 64-bit samples, 128-sample blocks and zero Lookahead. Music readings use the left channel from 0.8 to 5.5 seconds, a 4,096-sample Blackman–Harris window and averaged power spectra. All music excerpts were licensed for the tests. The earlier experiments have their own tables below.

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
| Canopy Live | −19.88 / −20.03 | −86.9 / −91.0 | −88.3 / −79.6 |
| Swallow Live | −9.98 / −7.34 | −101.1 / −91.7 | −100.5 / −87.7 |

Standard used 12/70 ms attack/release, Knee 6 dB, Balanced resolution, Lows slower and Protect attacks at 60%. Fastest used 0.1/1 ms, Knee 0 dB, Low resolution and both protections at zero. These are two groups of settings. Several controls changed together.

### CPU and delay · 1.3.0

One instance on a six-second electronic mix, fastest settings, five wide points as above, point offsets −24 dB, Threshold −12 dB, Mix 100%. Median thread CPU time over five passes after warm-up on an Intel Core i5-13600KF under Linux. Times are **milliseconds per second of audio**, excluding conversion. Delay is the engine’s reported sample count at each rate.

| Filter | 48 kHz | 96 kHz | 192 kHz | Delay at those rates |
| --- | ---: | ---: | ---: | --- |
| Canopy Live | 13.9 | 21.9 | 41.8 | 0 / 0 / 0 |
| Swallow Live | 10.0 | 16.6 | 32.6 | 0 / 0 / 0 |

## How the decision was tested

### A 17 kHz tone and a hard clipper

A hard clipper flattens peaks on each cycle. It gives a useful reference for a source of harmonics that readily fold into the audio band.

The 20 December test used an earlier development build of the native engine at 48 kHz, 64-bit samples, Sharpness parameter 100, High resolution, attack 0.1 ms, release 1 ms, Lows slower zero, Knee 0 dB and Max cut 24 dB.

| Processor | 20 December, below 16 kHz (dBc) | 1.3.0, below 16 kHz (dBc) | 1.3.0, actual tone change (dB) |
| --- | ---: | ---: | ---: |
| Canopy | −144.4 | −144.3 | −17.69 |
| Swallow | −70.1 | −139.1 | −23.95 |
| Hard clipper | −7.8 | −7.8 | −21.91 |

The 1.3.0 test used a 0.9 peak sine, one Q 1 point at 17 kHz, minimum threshold, Depth and Mix 100%, Sharpness about 67% on the current display and Protect attacks off. Canopy and Swallow used Live. A separate hard clipper limited peaks to 24 dB below the input peak. I summed the spectrum below 16 kHz relative to the carrier from 1.0 to 2.0 seconds with a Blackman–Harris window. The amount of reduction varied across processors. A steady sine is an easy case for a settled detector. A pair of bright notes or a moving pitch can give a different result.

### Three stages at 20, 25 and 30 dB · 20 December

**The plug-in stops at 24 dB Max cut.** The 25 and 30 dB columns come from standalone filter experiments and ReaComp. They are useful for testing the effect of depth. You can’t dial them into one Spectral Temper instance.

These are requested amounts per stage, at 48 kHz with the same 100/50/50% blend. The test added the requested gain back between stages, allowing for the dry blend. Each cell gives the empty-band result in dB on the **vocal / electronic mix**. The standalone filters were based on the 20 December development build `6061bae`. They used a fixed cut request, a single 3 kHz region at Q 0.5 for the selective filters and a uniform request across Canopy. ReaComp ran in REAPER 7.86 at infinite ratio with 0 dB knee and no pre-comp. 4× refers to REAPER’s chain oversampling.

| Test | 20 dB | 25 dB | 30 dB |
| --- | ---: | ---: | ---: |
| Canopy | −123.0 / −124.7 | −122.7 / −124.6 | −122.3 / −124.0 |
| Swallow, smoothed prototype | −122.9 / −119.8 | −122.9 / −119.6 | −122.9 / −119.5 |
| ReaComp default, 1× | −113.6 / −94.2 | −113.9 / −95.2 | −114.1 / −95.9 |
| ReaComp default, 4× | −114.5 / −94.3 | −114.9 / −95.4 | −115.0 / −96.0 |
| ReaComp fast, 1× | −37.2 / −37.6 | −37.4 / −37.7 | −37.4 / −37.7 |
| ReaComp fast, 4× | −39.4 / −39.2 | −39.5 / −39.3 | −39.6 / −39.4 |

ReaComp default used 3/100/5 ms attack/release/RMS. Fast used 0/1/0 ms. With a 20 dB request, switching the fast chain to 4× improved the vocal by 2.2 dB. Changing timing at 1× moved it by 76.4 dB. The default 1× chain’s net level change after makeup was −7.23 / −8.90 dB. A broadband compressor, a single filter and the complete spectral engine cut different amounts of the music. Use the rows to compare settings within each test.

[Choosing a filter](WHY-THE-FILTERS.md) · [Filter design](FILTER-DESIGN.md) · [Back to Spectral Temper](../README.md)
