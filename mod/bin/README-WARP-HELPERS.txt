WingmanQOL Warp helpers, built 22 Dec 2026.

Place: PC local repo E:\Antigravity\WingmanQOL\mod\bin
No commit, push, package, install, or merge done by Muse.

Helpers:
- warp-rubberband input.wav output.wav timeFactor semitones [--timemap file.txt]
  Rubber Band R3 engine, OptionEngineFiner, offline process, setKeyFrameMap().
  Upstream https://github.com/breakfastquay/rubberband
  Commit 4b373f4502b64ce33aaceb7a6b1fe6283e070715 (rebuilt 25 Dec 2026 for --timemap)
  Licence GPL version 2 or later, compatible with GPL-3.0.
  Licence file licences/RUBBERBAND-COPYING.txt
- warp-signalsmith input.wav output.wav timeFactor semitones [--timemap file.txt]
  Signalsmith Stretch, presetDefault, transpose semitones, piecewise crossfade for --timemap.
  Upstream https://github.com/Signalsmith-Audio/signalsmith-stretch
  Commit 88061fd4eda56a2353c5d65c74aa3f4ccf76f9da
  Licence MIT.
  Licence file licences/SIGNALSMITH-STRETCH-LICENSE.txt
  Dependency Signalsmith Linear https://github.com/Signalsmith-Audio/linear
  Commit 7bb1c8f36794d6980080ce817c91f8da8fe56a66
  Licence MIT, file licences/SIGNALSMITH-LINEAR-LICENSE.txt

Build: zig c++ -target aarch64-linux-gnu.2.31 -O2 -s -std=c++17
Helper source in source/ folder.
WAV input: 16-bit PCM or 32-bit float. WAV output: 16-bit PCM.
Host test: 44100 samples 440Hz sine, timeFactor 1.5, both helpers output 66150 samples.
MPC Sample hardware test not done yet.
