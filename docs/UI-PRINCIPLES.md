# Spectral Temper UI Principles

This document records the interface principles behind Spectral Temper and the release inspection checklist used before any UI change ships. It is written for contributors working on the editor (`Effects/Spectral Flex Shaper.jsfx`, `src/UpdatePanel.h`, `src/FeedbackPanel.h`, `src/SfsLookAndFeel.h`, and `src/Plugin.cpp`). For canonical control and component names, see [GLOSSARY.md](GLOSSARY.md).

## Dynamic Shelf

Right-click the graph, use the shape menu, or select a shelf and click `Dyn`. Keep the point in the same strip when it becomes a Dynamic Shelf. Show Slope in the Q position and the trigger level under Thresh. Show Edge only for shelves: dimmed on a plain shelf, where a click points at `Dyn`, and live on a Dynamic Shelf. Click or drag Edge through Off, 50% and 100%. Show the end cut next to the main cut when Edge is on. Keep the gold curve on scale, keep Listens to separate and show gain reduction as the whole shelf moves. Check low and high shelves in Stereo, Mid and Side with all three filter types.

## Core Principles

1. **One glance explains the signal.**
   Four semantic colours carry all live meaning on the canvas: blue (`#5FA8C8`) for shaped sound, pale neutral (`#C9D3DE`) for held peaks, gold (`#F2C45C`) for the trigger curve and editable points, and coral (`#F0776B`) for active gain reduction. The top-strip legend teaches those four roles immediately on first load, and colour is never used decoratively.

2. **Speak studio English, never DSP internals.**
   Controls and help copy describe what a mix engineer hears and controls (`Speed` as attack and release times, `Tilt`, `Trigger line`, `Peaks vs broad`, `Protect attacks`, `Listens to` in octaves, set in the point's right-click menu or with `Alt+wheel`), not implementation terms. Every control has a concise hover tooltip and a structured four-row `?` guide (`Hear / Up / Down / Start`). Implementation jargon (`samples`, `FFT`, `detector`, `filter length`, `crossfade`, `prominence`, and narrow resonance-only phrasing) stays out of user-facing help copy and is checked automatically by `tests/help.py`.

3. **Essential controls stay visible; depth stays one click away.**
   The 8-card main bar (`Depth`, `Threshold` | `Speed`, `Max cut`, `Sharpness` | `Knee`, `Mix`, `Output`) never disappears. Opening `Advanced` inserts a five-group drawer *above* the main bar instead of replacing it. Utility actions stay visible in the header (`Advanced`, `Updates`, `?`), each with a single responsibility: `?` is strictly Help, `View` is strictly display and window scale, `Advanced` is strictly DSP, and `Updates` is strictly version and update management.

4. **Nothing covers what you are judging — and overlays never overlap each other.**
   Selecting one or more points populates the top strip above the graph with the per-point controls (`FREQ`, `THRESH`, `Q` with Steepness under it, `EDGE` on a shelf, `SHARP`, `DEPTH`, `MAX CUT`, the shape buttons with `Dyn`, `St | M | S`, Listen, Bypass, Delete), linked straight to the active disc(s) by gold carets and faint vertical hairlines. No permanent floating box sits over the spectrum or neighbouring points. Transient overlays are limited to a compact drag-only value pill (which disappears on release) and dismissible help, update, or feedback cards that stay clear of the active focal point and right-edge threshold handle. Popup menus are always rendered 100% opaque (as child overlays inside the plugin editor rather than compositor-translucent desktop popups), strictly above all other chrome, and opening any menu immediately closes any open help card, tooltip, update card, or feedback form so two layers of text can never bleed through each other.

5. **Show cause and effect on one canvas.**
   The trigger curve sits directly over the live spectrum, held peaks can be dragged straight down to create a point at that frequency, active cuts hang from the top edge (or switch to a carved spectrum with one click on `MAX CUT`), `Max cut` previews a dashed coral ceiling on hover, and a point's cut zone and optional wider listening zone draw directly behind its disc.

6. **One control, one place, one mental model.**
   Every user action lives in exactly one control in one clear home — never duplicated across drawers, menus, and help cards. For example, version management, update checking, and the **Feedback...** action live solely inside the always-visible top-right **Updates** header chip (and its card): they are not repeated in **Advanced** or the **View** menu, and **?** Help may only point to **Updates** rather than adding duplicate buttons. Likewise, **Speed** on the main bar and **Attack** / **Release** inside **Advanced** drive one unified timing model and stay synchronised in both directions. Per-point **Threshold** (`0.0 dB`), **Sharpness** (`50%`), **Depth** (`100%`), and **Max cut** (`Off`, following the global ceiling) each have an exact neutral value (`EDGE`, `SHARP`, `DEPTH`, and `MAX CUT` share equal horizontal sliders in the top strip — `MAX CUT` runs left-to-right from `Off` at far left through `0.5–24.0 dB` with a gentle power taper — and `CH` uses a compact 3-state `St | M | S` segmented chip), while setting a point's **Depth** to `0%` or **Max cut** to `0.0 dB` cleanly prevents cutting in its zone.

7. **Quiet chrome lets the signal lead.**
   Surfaces use flat dark neutrals (`#0F1217` ground, `#0B0E12` plot well, `#171B22` surface, `#202630` raised, `#2A313D` hover) on a 4 px whole-pixel grid with one corner-radius family (`4 / 6 / 10 px`), zero bevels, zero gradients on chrome, and borderless resting controls. UI symbols (chevrons, undo/redo arrows, power, bell/shelf shapes, headphones, update tray) are drawn as crisp 1.5 px anti-aliased vector strokes rather than typed Unicode glyphs.

8. **Make every active state and mode impossible to forget.**
   Monitoring and bypass states (`Bypass`, `Delta`, `Listen`) align button tint, top-strip status badge, and graph frame outline in one colour (`gold`, `coral`, or `mint`). Collapsed containers show subtle status cues: `Advanced` shows a gold dot when any inner parameter differs from default, `Custom` shows a gold dot when modified from a factory preset, and the quiet `Updates` chip morphs in place (`Update`, `Updated live`, `Restart REAPER`) only when action or confirmation applies. Inactive labels are removed rather than left appearing clickable.

9. **Direct gestures first, with a visible equivalent for every shortcut — and quasi-mode auditioning.**
   Dragging discs, rubber-band marquee selection on empty graph space, scrolling `Q`, pulling held peaks, and dragging band width grips (`Q` sideways, `Point sharpness` vertically) make fast edits effortless, while every edit also has a visible top-strip control and a headphone solo button directly below the selected disc.
   - **Quasi-mode rule (Headphones Listen):**
     - **Short click** (`< 4 px`, `<= 400 ms`) on the headphone icon (or strip `Listen`) **latches** solo ON or OFF.
     - **Press and drag** (`>= 4 px`) enters **momentary** solo: audio solos immediately while the point follows horizontally (`Shift` = 0.1x fine, wheel = `Q`, threshold steady), and releasing the mouse automatically ends solo — **unless** solo was already latched before the press, in which case it stays latched.
     - **Long hold without moving** (`< 4 px`, `> 400 ms`) also acts as **momentary** solo and ends on release (again staying latched if it was already latched before the press).
     - **Visual distinction:** filled mint headphone icon = **latched**; pulsing mint outline = **momentary**.
     - Dragging the point body while latched keeps solo active; while not latched it moves the point normally. Pressing `Esc` or clicking empty graph space ends any solo, and only one point can be soloed at a time.
   - **Click-to-type vs drag vs reset convention (JSFX, VST3, and CLAP):**
     - **Single-click** (press and release with `< 4 px` pointer movement, no modifiers) on any numeric value in the top per-point strip (`FREQ`, `THRESH`, `Q`, Steepness, `SHARP`, `DEPTH`, `MAX CUT`), the 8-card main bar (`Depth`, `Threshold`, `Speed`, `Max cut`, `Sharpness`, `Tilt`, `Mix`, `Output`), the right-hand gold Threshold pill, or numeric rows inside `Advanced` opens the anchored inline text field without moving the value.
     - **Drag** (`>= 4 px` travel) adjusts the slider or field smoothly (`Shift` = 0.1x fine) and commits one Undo step on release without opening typing.
     - **Double-click** (a second click on the same control before typing anything, tolerating minor click jitter), `Alt`-click, and `Ctrl/Cmd`-click cancel typing and reset the control straight to its default. Right-click (`Type value...`) and `Shift+double-click` continue to open typing as well.
     - Typed input accepts numbers with or without units (`51`, `51%`, `3k`, `3.2 kHz`, `-20`, `-20 dB`, `1.5 oct`, `off`, and musical pitches like `A4` or `F#7`); `Enter` commits, `Tab` steps across strip fields, `Esc` cancels, out-of-range values clamp cleanly, and invalid input leaves the previous value unchanged.

10. **Honest units, real numbers, smooth motion.**
    Controls display physical units (`Hz`, `dB`, `ms`/`s`, `oct`) formatted to clean precision rather than opaque ratios. Linear sliders track 1:1 with horizontal pointer travel (`Shift` scales to 0.1x fine control). Hovering `Efficient | Live` reports the exact current delay in samples and milliseconds (including Lookahead). When playback stops, spectrum bars, held peaks, cut curtains, and `MAX CUT` fade smoothly to empty instead of freezing stale data (unless `Freeze` is active).

11. **Safe, musical first load; never silently break saved projects.**
    A new instance and Init should agree. Check the filter choice, point positions, Depth, Knee and Threshold against the running editor.

12. **One product across formats, sizes, and privacy boundaries.**
    Native VST3 and CLAP builds bundle IBM Plex Sans (Regular and Bold) and run height calibration (`cal_font()`) so optical text sizes match the REAPER JSFX across every window scale (`720x440` through `2240x1360` and 4K). Neighbouring controls are placed from measured string widths so platform font metrics never collide. Network checks never run without an explicit user click or opt-in (`Check when the plugin opens` defaults to off); clicking the header `Updates` chip only opens the card. The **Feedback** form shows the user the exact text before opening a prefilled GitHub issue or copying to the clipboard, never sends background telemetry, and ships zero secrets in the plug-in.

## Surface & Semantic Tokens

| Role | Token | Hex | Use |
| --- | --- | --- | --- |
| Ground | `c_ground` | `#0F1217` | Window frame, outer margins, badge text on bright fills |
| Plot well | `c_well` | `#0B0E12` | Recessed spectrum canvas background |
| Surface | `c_surf` | `#171B22` | Resting cards, buttons, top-strip tray, Advanced rows |
| Raised | `c_raised` | `#202630` | Hovered cards, floating help/entry cards, secondary actions |
| Hover / Active | `c_hover` | `#2A313D` | Active segmented pills, button hover fills, slider fills |
| Hairline | `c_hair` | `#2C333F` | Subtle dividers, slider tracks, floating card outlines |
| Primary text | `c_text` | `#E9EDF2` | Values, headings, active labels (`>= 13:1` on surface) |
| Secondary text | `c_dim` | `#98A3B3` | Micro-labels, axis ticks, quiet utility text (`>= 6.5:1`) |
| Disabled text | `c_dis` | `#5A6475` | Unavailable actions, dimmed controls during Bypass/Delta |
| Trigger / Point | `c_gold` | `#F2C45C` | Trigger curve, discs, Threshold readout, Bypass, Update CTA |
| Shaped sound | `c_sound` | `#5FA8C8` | Post-cut spectrum fill/stroke, Mid pills, wider listening value |
| Held peaks | `c_peak` | `#C9D3DE` | Held peak trace and peak-grab highlight |
| Gain reduction | `c_cut` | `#F0776B` | Hanging cut curtain, carved spectrum, Delta, MAX CUT |
| Listen / Live | `c_listen` | `#6CD9BE` | Band solo Listen active state, `Updated live` confirmation |
| Side channel | `c_side` | `#B9A0F0` | Side-only point pills and channel switch highlight |

## Interaction & Gesture Table

All graph and top-strip gestures work identically in JSFX, VST3, and CLAP, and every multi-point change records as a single Undo step:

| Where | Gesture | Action |
| --- | --- | --- |
| **Empty graph** | Click-drag | Draw rubber-band marquee rectangle; selects all points inside |
| **Empty graph** | `Shift` + click-drag | Marquee add: adds enclosed points to the current selection |
| **Empty graph** | `Ctrl/Cmd` + click-drag | Marquee toggle: toggles enclosed points in/out of selection |
| **Empty graph** | Click (or `Esc`) | Clear selection (and stop Listen / dismiss cards) |
| **Empty graph** | Double-click | Add a new point at cursor frequency and offset (`Q 0.8`, `Depth 100%`) |
| **Empty graph** | Right-click | Graph context menu (add point, clear peaks, freeze, view options) |
| **Gold trigger line** | Click-drag | Move global `Threshold` up or down |
| **Held peak summit** | Click-drag down / double-click | Create a point at that peak frequency (`Q 2.0`) |
| **Headphones icon / Strip `Listen`** | Short click (`< 4 px`, `<= 400 ms`) | Latch toggle: band solo Listen ON or OFF (solid mint icon when latched) |
| **Headphones icon / Strip `Listen`** | Long hold (`< 4 px`, `> 400 ms`) | Momentary solo while held (pulsing mint outline); stops on release unless already latched |
| **Headphones icon / Strip `Listen`** | Press and drag (`>= 4 px`) | Momentary Listen sweep sideways by ear (`Shift` = 0.1x fine; wheel = `Q`; threshold steady; stops on release unless already latched; single-step Undo) |
| **Point disc** | Click-drag | Move point in frequency and threshold; if part of a multi-selection, moves the whole group together (`Shift` = 0.1x fine; keeps latched Listen on) |
| **Point disc** | Click (in multi-selection, no drag) | Narrow selection to that single point |
| **Point disc** | `Shift` + click | Add point to selection |
| **Point disc** | `Ctrl/Cmd` + click (`< 4 px`) | Toggle point in/out of selection |
| **Point disc** | `Ctrl/Cmd` + drag (`>= 4 px`) | Vertical drag adjusts `Q`; horizontal drag moves frequency only |
| **Point disc** | `Alt` + click (`< 4 px`) | Toggle point bypass |
| **Point disc** | `Alt` + drag (`>= 4 px`) | Momentary Listen sweep along frequency |
| **Point disc** | Double-click | Reset point threshold offset to `0.0 dB` (all selected if multi) |
| **Point disc** | Mouse wheel | Adjust `Q` (`Ctrl+wheel` Depth, `Alt+wheel` Listens to, `Ctrl+Alt+wheel` Sharpness; relative across multi-select) |
| **Point disc** | Right-click | Point menu (bypass, listen, Q presets, shape, slope, channel, `Listens to`, delete) |
| **Band width grips** | Drag sideways / up-down | Sideways scales `Q`; up/down shifts `Point sharpness` (relative across multi-select) |
| **Top strip (`SHARP`, `DEPTH`, `MAX CUT`, `THRESH`, `Q`, Steepness, `FREQ`)** | Drag (`>= 4 px`) | Relative offset for all selected points, keeping their differences (`Shift` = 0.1x fine); `MAX CUT` runs left (`Off`) to right (`0.5–24.0 dB`) |
| **Any numeric value (top strip, main bar, `Advanced`, Threshold pill)** | Plain click (`< 4 px`), right-click `Type value...`, or `Shift` + double-click | Open anchored inline text field (`51`, `51%`, `3k`, `3.2 kHz`, `-20`, `off`, `A4`; `Enter` commits, `Tab` steps strip, `Esc` cancels, out-of-range clamps, invalid keeps old value; sets all selected points on multi-select) |
| **Top strip (`EDGE`)** | Click, drag or wheel | Step through Off, 50% and 100% on a Dynamic Shelf; on a plain shelf nothing changes and `Dyn` lights up |
| **Top strip (`Dyn`)** | Click | Turn the selected shelf into a Dynamic Shelf and back (one Undo step) |
| **Top strip (`SHAPE`, `CH`)** | Click segment (`Bell`/`Low`/`High`, `St`/`M`/`S`) | Set shape or channel for all selected points in one click |
| **Any slider / strip field** | Double-click, `Alt`-click, or `Ctrl/Cmd`-click | Reset to default value without leaving typing open (applies to all selected points on strip controls) |
| **Keyboard (point(s) selected)** | Arrows (`Shift` = fine), `B`, `S`, `Delete`/`Backspace`, `Ctrl+Z`/`Ctrl+Y` | Nudge freq/thresh, bypass, solo Listen, delete selected point(s), single-step Undo/Redo |

## Release UI Inspection Checklist

Check every item below at 1:1 rendered pixels before shipping a UI change:

- **Layout & grid:** Shared outer `pad` and aligned left/right edges across header, top strip, plot, Advanced drawer, and main bar. Whole-pixel coordinates everywhere. At most two gap sizes per row (inner-group `g_in` and between-group `g_out`). `Efficient | Live` takes the spare width, so the header has no hole. Place text by its measured width: REAPER draws the same font a little wider than the VST3 and CLAP. Inspect at `720x440`, `860x540`, `1120x680`, and `2240x1360` — including multi-point selection (`"3 points"` / `"3 pts"`), equal sliders for a bell, a shelf and a Dynamic Shelf, and compact `CH [St|M|S]`.
- **Typography, overlays & collisions:** Place neighbours after `gfx_measurestr()` so platform font differences never collide. Zero text-to-text or text-to-button overlap (`sfs_twin` checks label bounds and same-layer text overlap every frame automatically; rendered screenshots pass text-overlap image checks). Verify opening any popup menu closes open help/update cards and renders 100% opaque with zero bleed-through or corner artefacts. Test longest real value strings (`-12.5 dB`, `0.1ms / 5.00s`, `Vocal resonance`, `Restart REAPER`, `Lookahead +40 ms`, `3 points`). Minimum readable optical height holds even at `720x440`.
- **States & affordance:** Buttons, segmented switches, chevron menus, sliders, and plain readouts are visually distinct. Hover, active, disabled, and mode-active states (`Bypass`, `Delta`, `Listen`, `Freeze`, `Advanced` modified dot, `Custom` modified dot) are obvious. No dead controls. Opening any drawer or card never hides main controls or blocks the focal point.
- **Visual craft & contrast:** Flat fills without bevels or glossy chrome gradients; consistent 1.5 px anti-aliased vector icons; colour-blind-safe separation between sound, peaks, trigger line, and cuts; body and label contrast `>= 4.5:1`.
- **Copy & help:** Plain studio words only; `tests/help.py` passes (all 55 cards, length bounds, zero forbidden jargon); every new or moved control updates its hover tooltip, `?` guide card, `tests/hover.cpp`, and `README.md` / `docs/INSTALL.md`.
- **Interactions:** Verify direct drag (`>= 4 px`), single-click-to-type (`< 4 px` on every numeric value in the top strip, 8-card main bar, and `Advanced`, accepting `51`, `51%`, `3k`, `3.2 kHz`, `-20`, `off`, `A4`, clamping out-of-range, keeping old value on invalid input, `Enter` commit, `Tab` step, `Esc` cancel), headphones quasi-mode (short click latch toggle, long hold momentary release, press-drag-release 1-octave sweep ending solo automatically unless already latched, latched + drag keeping solo on, filled vs pulsing outline icon states, `Shift` fine, single-step undo, latched Listen preserved while dragging the point disc, `Esc` and empty-graph click clearing solo), per-point `MAX CUT` horizontal slider (`Off` far left default bit-identical, dragging right through `0.5–24.0 dB`, capped cut <= `min(global, point)`, multi-select relative drag, typed set-all, reset to `Off`, single-step undo), plain click-drag rubber-band marquee (`Shift` add, `Ctrl/Cmd` toggle, `Esc`/empty click clear), multi-select relative drag vs typed set-all and single-step undo, wheel (`Q`, `Ctrl+wheel` Depth, `Alt+wheel` Listens to, `Ctrl+Alt+wheel` Sharpness), double/Alt/Ctrl-click reset (including minor pointer jitter), right-click menus, undo/redo, A/B banks, and Feedback form preview/URL/clipboard without background network calls.
- **Cross-format parity & privacy:** Compare JSFX, VST3, and CLAP side by side at 1:1 in a clean REAPER test session (`real_host.py` plus visual inspection of screenshots). Confirm zero network traffic occurs until the user explicitly requests an update check or enables opt-in check-on-open.
