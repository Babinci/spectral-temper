# Spectral Temper v1.6.0

**A shelf now reacts by itself.** Add a low or high shelf, drag it where you want it and pull it down. It cuts when the sound on its side goes over the threshold and lets go when it drops. There is no button to turn that on. The gold line, the coral curve and the sound agree.

**Q and Steepness are two separate things now.** Q sets how far the flat side of a shelf reaches past the dot. Steepness sets how fast the line comes back to the main threshold. New points start at 12 dB/oct and keep it when you change Q.

**A point can go down to -60 dB.** The graph makes room for it.

**Several points keep their proportions.** Select a few and change Freq, Threshold, Q or Steepness. All of them stop when the first one reaches its limit.

**Sharp works on shelves.** At 0% the whole side comes down together. At 100% it mostly cuts the peaks on its side. In between you get some of both. A ringing note that stands out of noise comes down further as you raise Sharp: 3.7 dB at 0% and 5.4 dB at 100% in my test. A loud note that is already close to Max cut gets about the same at every setting. The sound between the peaks usually comes back. With a very low threshold on a dense track it can get darker instead. A shelf can hold several peaks at once.

**Edge is a normal control.** It adds cut at the very bottom of a low shelf or the very top of a high shelf, from 0 to 100%. It still does that with Sharp all the way up. New shelves start at 50%. In the VST3 and CLAP you can automate it for every point.

**Max cut covers all of it.** The broad move, the peaks and Edge together stay inside the point's Max cut. Edge used to go past it.

**The coral curve shows the real cut of a shelf** with Heron, Canopy and Swallow. You can also use as many shelves as you have points.

**Lift turns up what is too quiet.** Click **Lift** at the lower left of the graph and raise **Max lift**. Quiet words and endings come up, loud words stay. Six green points set how much each range may rise. **Give back** returns some of the body a cut took away. Each lift point can add **Saturation**, soft harmonics of the part it lifts. Lift is off until you turn it up.

**Heron and Swallow cut only at your points.** Without a point they leave the sound alone, apart from a little Tilt. Canopy also works without points.

**Sharpness in Heron and Swallow** narrows the coral curve and changes how deep the cut goes. The cut you hear keeps nearly the same width, so use Q to make it narrower or wider. In Canopy, Sharpness changes the width of the sound too. With points, all three filters sound the same as in 1.4.0.

**The window is tidier than in 1.4.0.** Filter sits beside Efficient and Live, and Steepness is under Q.

**Your older projects sound the same.** A shelf saved in 1.5.0 or earlier keeps its old sound when you open it. When you change that shelf in the window, it becomes a new one. Undo brings the old one back. Bells have not changed. A VST3 or CLAP project saved with 1.6.0 needs 1.6.0. An older version opens the plug-in with its starting values.

Double-clicking a held peak adds a point there again. After any drag, that double-click used to do nothing.

A shelf that reacts needs more processor than the old one. On my PC the whole plug-in takes about 1.5% of one core with one shelf and 2.7% with six. Bells cost the same as before.

If you added a copy after **Update** and before restarting the host, the host closed. That is fixed.

Updating from 1.4.0 replaces the whole plug-in. Restart the host when it asks you to.

In the REAPER JSFX, Edge, thresholds below -36 dB and the lift points are saved with the project but have no envelope. REAPER allows 256 sliders for each script and all of them are in use.

[Edge](https://github.com/Babinci/spectral-temper/blob/v1.6.0/docs/EDGE.md) · [Steepness](https://github.com/Babinci/spectral-temper/blob/v1.6.0/docs/STEEPNESS.md) · [Installation](https://github.com/Babinci/spectral-temper/blob/v1.6.0/docs/INSTALL.md)
