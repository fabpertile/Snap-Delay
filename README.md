# Snap Delay - VST3 plugin

A clean signal plus a second, delayed copy of it. The clean signal is never touched. The delayed copy is added on top, and its delay
time **snaps** between two values you set, driven by an LFO.

* **LO** and **HI** knobs: the two delay times, each 0 - 300 ms (the ten numerals on a knob are 30 ms apart).
* **Snap LFO**: a square LFO that snaps twice per cycle (once to each side).
  * **Rate** knob: 0.05 - 20 Hz, so 0.1 - 40 snaps per second.
  * **ALTERNATE** plate: the time goes LO, HI, LO, HI ...
  * **RANDOM** plate: every snap picks a new random time anywhere between LO and HI. (If LO is turned above HI the range is simply
    the span between the two.)
  * **Snap Time** knob: 0 - 50 ms. Each snap is a crossfade between the old and the new delay time of this length, so it jumps with
    no click and no pitch bend. 0 ms is a hard cut (you will hear a click on most material); the default is 5 ms.
* **SOLO** plate under each of LO and HI: holds the delay at that one time and stops the snapping (the LFO is ignored), so you can tune
  LO and HI to the beat one at a time. Only one solo can be on; press the lit one again to turn it off. The history plot says
  "SOLO LO / HI: HELD AT ..." while it is on. Switching solo on or off crossfades like a normal snap, so it never clicks.
  Solo is a plugin parameter, so it is saved with the project: if the snapping seems to have stopped, check the SOLO plates.
* **Mix** knob (next to Repeats): 0 % = DRY (clean signal only), 50 % = clean and delayed equal, 100 % = WET (delayed signal only).
  It is an equal-power crossfade (dry = cos, wet = sin), so 50 % has both at -3 dB and the overall level stays steady across the knob.
  Bypass is fully dry.
* **Repeats** knob: how much of the delayed signal is fed back into the delay, 0 - 90 %. 0 % is a single echo; at 50 % each repeat is
  half the level of the one before it (-6 dB), at 90 % it rings on for a long time. It is limited to 90 % so it always dies away.
  The repeats pass through the snapping delay, so each repeat can land on a different time. Repeats are not scaled by Mix, only
  heard through it (Mix at DRY = no delay in the output at all, but the delay line is still running).
* **Dry pan** and **Delay pan** knobs (L - C - R): place the clean signal and the delayed signal independently, e.g. clean on the left and
  the snapping echoes on the right. A small stereo-field display shows both. Details:
  * Needs a stereo output. With a mono output the pan knobs do nothing and the display says so.
  * The pan is balance-style: 0 dB at the centre, moving to one side fades the other side out (quarter-cosine). With a mono source
    (copied to both sides) that is a normal pan; with a real stereo source it is a balance control (hard right removes the left channel).
  * Both knobs are neutral when Bypass is on.
* **Bypass**, input / output peak meters and **MASTER RESET ALL**. Each knob also has a RESET button; double-click a knob to reset it too.

Two displays show what is happening: a bar with the delay time right now (white markers = LO and HI), and a plot of the last three
seconds of delay time, drawn from the snaps the engine really made, so in RANDOM mode you see exactly the values you hear.

Panel order, left to right: Delay Range (LO, HI, SOLO), Snap LFO (Rate, Snap Time, mode), Stereo Pan (Dry, Delay), Repeats & Mix (Repeats, Mix,
Bypass, Master Reset), then the input / output meters.

## Notes
* Any mix of mono or stereo in and mono or stereo out:
  * mono -> mono, stereo -> stereo: straight through.
  * mono -> stereo: the mono signal is copied to both sides (dual mono).
  * stereo -> mono: left and right are averaged, (L + R) / 2, before the delay, so a mono-compatible source keeps its level.
  * The input meters always show what the host sent (a mono input on both bars); a mono output shows on both output bars.
  * Both channels use the same delay time (no stereo offset, no feedback).
* The LFO is free-running (not tempo-synced). It starts on LO and first snaps to HI after half a cycle.
* While a snap is in progress the old and new times are mixed with gains that always add up to 1, so if LO = HI the level does not
  change at all. If the two times differ a lot and the material is uncorrelated there is a tiny level dip of a few ms mid-snap.
* The crossfade is limited to 45 % of half a cycle, so at high rates a long Snap Time gets shorter rather than overlapping the next snap.
* Turning LO or HI while it is the active time glides the delay over about 30 ms (tape-style pitch bend, no clicks).
* The delay uses 4-point cubic interpolation. Reports a 300 ms tail so hosts let the last repeat ring out; no latency is reported.
* At 0 ms the delayed signal is identical to the clean one, so the delayed and clean signals add in phase: Mix 50 % is +3 dB (both at -3 dB, summed), DRY and WET are 0 dB.

## Building it without installing anything (GitHub does it for you)

Same routine as Phase Width 4:

1. Create a new public repository on github.com, e.g. `snap-delay`.
2. Upload **everything** from this folder (`Source`, `tests`, `CMakeLists.txt`, `README.md`, `.gitignore`, and the hidden `.github` folder -
   in Finder press **Cmd + Shift + .** to show hidden files).
3. Open the **Actions** tab, choose **Build Snap Delay (macOS VST3)**, click **Run workflow** (it also runs by itself after an upload).
   It takes about 10 - 15 minutes.
4. When the run has a green tick, download **SnapDelay-VST3-mac** from *Artifacts* at the bottom of the run.
5. Unzip it and put `Snap Delay.vst3` in `/Library/Audio/Plug-Ins/VST3/` (or `~/Library/Audio/Plug-Ins/VST3/`).
6. Restart Nuendo and re-scan: **Studio > VST Plug-in Manager**. The plugin is under *Fx > Delay*.

**If macOS says the plugin can't be opened** (it is not notarised): `xattr -cr "/Library/Audio/Plug-Ins/VST3/Snap Delay.vst3"`, then rescan.

**If the build fails:** open the failed run, click the red step, and send the last 30 lines of the log.

## Look
Same interface as AUTO AIUTO and Phase Width 4: hammertone enamel panel with scratches and scuffs, bakelite knobs with engraved
scales, lamp-lit plate buttons, LED meters, recessed windows. It is all drawn in code (`Source/VintageArt.h`, identical to the
Phase Width 4 copy), with no image files. The window resizes from the bottom-right grip (or by the host) and keeps its proportions.
The title strip shows the build time.

## Running the audio tests yourself (optional, needs a C++ compiler)
`cd tests && g++ -O2 -std=c++17 -I../Source test_dsp.cpp -o test_dsp && ./test_dsp`
