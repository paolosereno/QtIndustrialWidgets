<!--
SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>

SPDX-License-Identifier: MIT
-->

# WaveformGenerator

A signal generator built from QtIndustrialWidgets controls:

- an `IndustrialSwitch` with three positions selects the waveform (sine, triangle, square);
- an `IndustrialKnob` sets the frequency, 0.5–10 Hz in steps of 0.5 Hz, repeated on a `SevenSegmentDisplay`;
- a second `SevenSegmentDisplay` shows the last generated value, a `LedIndicator` the generator state;
- a `StripChart` in time mode plots the last 4 s of the signal, amplitude −1 to +1.

When running, the generator produces 500 samples per second (10 samples every 20 ms, timestamps 2 ms apart). Changing
the waveform clears the chart and restarts the phase.

It is built with the library when `QTINDUSTRIALWIDGETS_BUILD_EXAMPLES` is on (the default
when the library is the top-level project):

```bash
./build/bin/WaveformGenerator                      # generator stopped, press "ACTIVATE GENERATOR"
./build/bin/WaveformGenerator --wave tri --freq 2 --active
./build/bin/WaveformGenerator --wave sqr --screenshot out.png   # 2.4 s of signal, saves the window and exits
```

Options: `--wave sine|tri|sqr`, `--freq <hz>`, `--active` (start with the generator running), `--screenshot <png>`.
