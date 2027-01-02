<!--
SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>

SPDX-License-Identifier: MIT
-->

# Widgets {#widgets}

One section per widget: what it shows, its main properties and how it is driven. All classes live in namespace
`QtIndustrialWidgets` (short alias `qiw`). The images are the gallery showcases (`--export-gallery`, dark theme, see
[gallery_images.md](gallery_images.md)). The colour properties of each widget are listed in [theming.md](theming.md);
the complete API is in the class documentation.

**Scale labels** (#208), the same for `RadialGauge`, `LinearGauge`, `IndustrialKnob`, `TankDisplay` and
`IndustrialSlider`: all the labels of a scale have the same decimals, chosen from `precision`:
- the fewest decimals, up to `precision`, that write every tick exactly (0–100 in 10 divisions: `0 10 … 100` at any
  precision);
- otherwise `precision` itself (0–0.5 in 4 divisions at precision 2: `0.00 0.13 0.25 0.38 0.50`);
- when two adjacent labels would be equal at `precision`, more decimals: the fewest, up to 6, that write every tick
  exactly (0–1 in 4 divisions at precision 0: `0.00 0.25 0.50 0.75 1.00`), or else the fewest that make the labels
  distinct (thirds of 0–1 at precision 0: `0.0 0.3 0.7 1.0`), at most 12.

No label shows a negative zero. `IndustrialKnob` in `Discrete` mode labels its positions 1…N.

**Text size and the widget font** (#51, rule (b)), the same for `LinearGauge`, `StripChart`, `AnalysisChart`,
`ValveIndicator`, `TankDisplay`, `IndustrialSlider`, `ThumbwheelSwitch` (#227), `IndustrialKnob`, `RadialGauge`,
`Compass` and `CircularBargraph` (#64): the texts that these widgets size
from their geometry are scaled by the ratio between the pixel size of the widget font and that of the application
font. Both are measured at the logical DPI of the widget (#227), so a widget with the application font keeps the sizes
of its geometry on every screen, including a screen whose logical DPI differs from that of the primary screen, and a
font set by pixel size is compared with the application font at that DPI. Family, weight and style always come from
the widget font. Only the preferred sizes and their caps are scaled; the floors (7 pt, 7 px) are not. In the four
widgets of #64 a larger font never makes a text smaller than the application font does at the same size, and never
leaves out a label or a part of the readout that the application font shows.

How much the texts of the four widgets of #64 grow is bounded by the room their layout leaves, which does not follow the
font. The criterion each one is tested against, with a font twice as large as the application font, where the font has
the glyphs (DejaVu Sans 9 pt in the tests; without fonts Qt draws boxes, and only "never smaller" is required):

| Widget | Criterion with a 2× font | Details |
|---|---|---|
| `IndustrialKnob` | label and readout fonts at least 1.5 times as large (default knob, 220 × 240) | [IndustrialKnob](#industrialknob) |
| `RadialGauge` | tallest label glyph at least 1.25 times as tall from `sizeHint()` up, on the configurations of the tests (0–100.0 bar, 0–8000 RPM) | [RadialGauge](#radialgauge) |
| `Compass` | cardinals at least 1.5 times as large from 560 px of side | [Compass](#compass) |
| `CircularBargraph` | glyphs of the readout at least 1.25 times as tall from `sizeHint()` up, in the configuration of the widget as created | [CircularBargraph](#circularbargraph) |

**Readout of the value states** (#151), the same for `RadialGauge`, `LinearGauge` and `CircularBargraph` (#167):
- an invalid (NaN) input reads `---`;
- an input outside the range reads the input itself, or `>max` / `<min` for ±Inf, after a triangle pointing up or
  down, painted as a shape (it does not depend on the installed fonts); the text is made smaller, if needed, to fit
  the display;
- the unit is shown in every state where it is shown for a valid value: `RadialGauge` keeps its unit label on the
  dial, the vertical `LinearGauge` display keeps the unit after the readout (`--- °C`, `▲ 135.4 °C`). The
  horizontal `LinearGauge` display shows no unit, in any state. `CircularBargraph` keeps the text at 7 pt or more
  and, when the pod is too small, leaves out the unit, then the number, never `---` or the triangle (see its
  section).

**Readout colours** (#159): the readout pods of `RadialGauge`, `LinearGauge`, `Compass`, `IndustrialKnob` and
`IndustrialSlider` are opaque and dark in every theme. Their readout is drawn in `readoutColor` (`RadialGauge`: normal
zone and `---`; `LinearGauge`: `---`; `Compass` and `IndustrialSlider`: always), or in the colour of its zone, never
in `textColor`, which colours the scale labels and is dark in a light theme. `IndustrialKnob` draws its readout in
`pointerColor`; the `CircularBargraph` pod follows `dialColor` and its readout `textColor`. With the default readout
and zone colours, in the gallery's dark and light styling, every readout state has a contrast of at least 4.5:1
(WCAG 2.x) against its pod (`tests/tst_ReadoutContrast.cpp`).

**Setting the range** (#204), the same for `RadialGauge`, `LinearGauge`, `CircularBargraph`, `TankDisplay`,
`LevelMeter` and `StripChart` (`setYMinimum()`, `setYMaximum()`): the range needs `minimum < maximum`, and
`setMinimum()` and `setMaximum()` give the same range in either order, as in `QAbstractSlider`, so a `.ui` file or a
style sheet may set them in any order:
- a minimum at or above the maximum moves the maximum, and a maximum at or below the minimum moves the minimum, both
  keeping the span in force: on 0–100, `setMinimum(200)` gives 200–300 and `setMaximum(-50)` gives −150 to −50, so
  `setMinimum(200)` then `setMaximum(300)` and `setMaximum(300)` then `setMinimum(200)` both give 200–300;
- the new range goes through `setRange()` (`setYRange()`), with its effects: the value is classified again against it
  and clamped, peak hold and limit states follow, and `rangeChanged()` is emitted once;
- a call whose moved range is not finite, or has lost its span to rounding, is ignored, as a non-finite bound (NaN,
  ±Inf) and `setRange()` with `minimum >= maximum` are: on 0–100, `setMinimum(1e308)` and `setMinimum(DBL_MAX)` change
  nothing.

## Controls {#controls}

Rules shared by the widgets that set a value (#182). They apply to `IndustrialKnob`, `IndustrialSlider` and
`ThumbwheelSwitch` (`IndustrialSwitch` follows the disabled, focus and accessibility items, with the details in
[its section](#industrialswitch)).
- **Names.** The rules use the names of `IndustrialKnob`. `IndustrialSlider` names the same things after its setpoint,
  with the same meaning: `setpoint` and `setSetpoint()` for the value, `setpointChanged()` and `setpointCommitted()`
  for `valueChanged()` and `valueCommitted()`, and `setSetpointLimits()`, `clearSetpointLimits()`,
  `setpointLimitLow()`, `setpointLimitHigh()`, `setSetpointLimitLow()`, `setSetpointLimitHigh()`,
  `resetSetpointLimitLow()`, `resetSetpointLimitHigh()`, `setpointLimitsChanged()` for the value limits.
- **ThumbwheelSwitch** (#154) follows the rules with these differences, since a decade selector changes one digit at a
  time (see [its section](#thumbwheelswitch)):
  - the value limits are `minimum` and `maximum` (`setRange()`, `rangeChanged()`), with the meaning of the value
    limits below. In `Immediate` a step, a digit or a sign that would take the value outside them, or further out
    from a value outside them, is rejected, never stopped on the limit, which would change digits the operator did not
    touch. In `OnConfirm` they are checked when the pending value is applied, not at each step (#242);
  - there is no drag: a press on a + or − button arms it and its release on the same button makes one step;
  - the arrows Up/Down step the current decade and Left/Right move it; Home/End move the current decade to the first
    and the last drum, not the value to the limits; PageUp/PageDown are not used; 0–9 type the digit of the current
    decade;
  - `applyMode` is `OnConfirm` by default: the operator's input changes a pending value, applied with Enter or the
    SET button (`valueChanged()` and `valueCommitted()` then) and discarded with Escape. Intermediate values can be
    far from the one wanted (1999, 2999, 2000, one decade at a time), and real thumbwheel panels load the value with a
    separate button. So in `OnConfirm` the pending value can go outside the limits on the way, and it can be applied
    when it is inside them, or closer to them from a value outside them. In `Immediate` each step is applied at once
    and committed as in the rules;
  - a value the drums cannot show is rejected by `setValue()` with a warning and shows an overflow mark; while it is
    shown, every operator input that would change the value is rejected.
- **A press never changes the value.** The value changes only by dragging or with the keyboard. `IndustrialKnob`
  starts a drag only on its dial as it is drawn, and the drag is relative: the value moves by the angle the pointer
  moves, never jumps to the point pressed.
- **A drag goes to the step** (#244). The value a drag gives is the nearest of the points `minimum + k·step` inside
  the interval the operator may reach (the limits, or the ends of the scale) and the two ends of that interval, which
  a drag reaches even when they are not on the step, as the keys and Home/End do. So the value committed is on the
  step, as with the keys. From a value off the step (one read back from a device, say 57.31 with step 1), the value
  stays until the nearest point lies on the side the pointer moves to, then follows the step (58, 59, … or 57,
  56, …): it never moves against the pointer. `IndustrialKnob` in Discrete mode keeps its positions.

  The drag rounds to `step` only. A `step` finer than the readout shows (step 0.01 with `precision` 1) gives values
  with more digits than the readout: a configuration to avoid, since the operator would commit a value they cannot
  read.
- **Keyboard:** the arrows move by a small step, PageUp/PageDown by a large step, Home/End go to the ends. Both steps
  are properties (`step`, `pageStep`).
- **Two signals.** `valueChanged()` is emitted at every change of the value, from the operator or from the
  application. `valueCommitted()` is emitted once at the end of an operator action that changed the value:
  - the release of a drag;
  - the release of a key: for a key held down, each auto-repeat step emits `valueChanged()` and `valueCommitted()`
    comes once, at the release that is not an auto-repeat;
  - a drag or a held key that loses the focus, or whose widget is hidden, ends there and is committed.

  An action ended by the application, by disabling the control or turning read-only on, is not committed (#243): see
  *Disabled* below.

  A programmatic `setValue()` emits `valueChanged()`, never `valueCommitted()`. An application can therefore write
  the committed value to a PLC and show the value read back with `setValue()` without a write loop.
- **A value set during an operator action is held** (#241). An action is a drag, from the press to its end, or a
  held key, from its first press to its end; `isOperatorActive()` is true meanwhile, and `operatorActiveChanged()`
  is emitted at its start and at its end. A wheel notch, a button of `ThumbwheelSwitch` and a value set by assistive
  technology are not actions. During an action, `setValue()` (`setSetpoint()` on `IndustrialSlider`) does not move
  the control under the operator: the value is checked (NaN and ±Inf are rejected as always) and held, with no
  `valueChanged()` and no accessibility event, and a later call replaces it. When the operator's action ends (a
  release, a focus out, a hide):
  - if it changed the value, `valueCommitted()` is emitted and the held value is dropped: the application writes the
    committed value, and the read-back that follows the write shows the device;
  - if it did not, the held value is applied as `setValue()` would apply it, clamped to the range in force then,
    with `valueChanged()` and no `valueCommitted()`: the operator changed nothing, so the read-back is news from the
    device.

  `isOperatorActive()` is already false in the slots of `valueCommitted()`, so a `setValue()` made there is applied
  at once; `operatorActiveChanged(false)` comes last. A change of configuration during an action (`setRange()`, the
  limits) is applied at once and acts on the operator's value, from which the action goes on. `ThumbwheelSwitch`
  holds only in `applyMode` `Immediate`: in `OnConfirm` its drums show the pending value, and `setValue()` changes
  the applied value at once, as before.
- **Non-finite input:** `setValue()` with NaN or ±Inf is rejected. The value stays unchanged and a warning is printed
  (`qWarning()`).
- **Mouse wheel: off by default** (`wheelEnabled`). While it is off, a wheel event is ignored and goes to the parent,
  so a scroll area around the control scrolls. When it is on, the wheel acts only while the control has focus: each
  notch is one `step`, with `valueChanged()` and `valueCommitted()` at once. A notch is 120 units of
  `QWheelEvent::angleDelta()`, summed over the smaller events of a high-resolution wheel or a touchpad; the part of a
  notch not yet reached is dropped when the control loses focus.
- **Read-only** (`readOnly`, `readOnlyChanged()`). Mouse, keyboard and wheel input are ignored and go to the parent.
  The control can still take focus, and `setValue()` still works. It is not greyed out: a padlock, drawn as a path
  in `textColor` (at least 3:1 against the control in both gallery themes), shows the state without relying on
  colour. Turning read-only on during a drag or a held key ends that action without a commit, as a disable does (#243).
- **Disabled** (#243; `setEnabled(false)` on the control or on a parent). Disabling is a decision of the application,
  often an interlock, so:
  - the control takes no operator input: mouse, keys, wheel and assistive technology (its value and its actions).
    `setValue()` still works;
  - it is not greyed out: a ⊘ (a ring crossed by a bar) drawn as a path in `textColor`, at least 3:1 against what is
    under it in both gallery themes, shows the state without relying on colour. It is drawn where the padlock of
    read-only is, and it wins over it: a control both disabled and read-only shows only the ⊘, and the padlock comes
    back when it is enabled again;
  - a drag or a held key running ends **without a commit**: the value goes back to the value at the start of the
    action, or to the value held during it (a read-back, see above), with `valueChanged()` and no `valueCommitted()`;
    `operatorActiveChanged(false)` comes last. Qt takes the focus away from a control being disabled: that focus out is
    part of the disable, not a loss of focus that commits. A wheel remainder is dropped; `ThumbwheelSwitch` also
    discards a pending value and clears an armed button;
  - assistive technology reads the disabled state (Qt's `disabled` state), and the read-only state on its own.
- **Value limits** (`setValueLimits()`, `clearValueLimits()`, `valueLimitLow()`, `valueLimitHigh()`,
  `valueLimitsChanged()`). They bind the operator's input only:
  - a drag, the keys and the wheel never take the value outside the limits, and Home/End go to them; a step that
    would cross a limit stops on it;
  - `setValue()` is bound by the range only. A value inside the scale but outside the limits (a value read back from
    a device, for example) is kept as it is and shown where it is, in the hatched part of the scale;
  - from such a value, input towards the limits is applied, and input that would take the value further out is
    ignored;
  - setting the limits does not change the value. Invalid limits (non-finite, or low ≥ high) are ignored. The limits
    are kept as set and read within the range, so they apply in full again when the range grows back; without limits
    they are the range;
  - on the scale, the parts outside the limits are hatched and each limit has a radial stop mark, so the limits do not
    rely on colour.
- **Value limits as properties** (#246): `valueLimitLow` and `valueLimitHigh` (`setValueLimitLow()`,
  `setValueLimitHigh()`, with a reset each), so they can be set in Qt Designer, in a `.ui` file and with
  `setProperty()`. They are declared after `minimum` and `maximum`, the order in which Designer writes them and a
  `.ui` file applies them, so the range is in place before the limits:
  - each bound is set or not. A bound not set reads the end of the range on its side and follows it when the range
    changes; the reset of a property (Designer's reset arrow, `resetValueLimitLow()`) clears that bound only.
    `setValueLimits()` sets both bounds and `clearValueLimits()` clears both;
  - an other bound that is not set stays not set and keeps following the range, whatever the value written: on
    0–100 with only the low limit set, `valueLimitLow` 150 gives a low limit of 150 (read 100) and a high limit that
    still reads the maximum;
  - an other bound that is set, at or past the value written, moves by the previous span (with the end of the range
    for the bound written, if it was not set), so the two can be written in either order: limits 20–40, then
    `valueLimitLow` 60, give 60–80, and `valueLimitHigh` 10 gives −10–10. When that span is not positive (the other
    bound kept past an end of the range that moved), the other bound goes to the value written, so the limits are
    never inverted. Non-finite values are ignored;
  - a property reads the limit within the range, as the getters do: `setProperty()` then `property()` gives back the
    value written when it is inside the range. A value outside the range is kept and reads the end of the range
    until the range grows back to it.
- **Focus** (#183). The control takes focus with Tab and Shift+Tab and with a click, also in read-only. While it has
  focus it draws a solid ring in `textColor`, which contrasts with the background like the labels: at least 3:1
  against the background in both gallery themes (`tests/tst_ReadoutContrast.cpp`).
- **Accessibility** (#183). The control has an accessible interface (`QAccessibleInterface`) with a role, a value
  text, the value, the minimum and maximum, the step and the read-only state. The value text tells, in words, what
  the control shows, also when a readout is hidden; each control's section says what it contains (the slider adds
  the position and the deviation, `ThumbwheelSwitch` the pending value, the limits and the overflow). A change of what
  it reports (the value, the range, and the states listed in each control's section) sends a value-change event to
  assistive technology (a screen reader), whatever its source. A change of configuration alone that changes the text
  (the unit, the precision or the decimals, the number of drums, the sign drum, the labels of the positions of
  `IndustrialSwitch`) does not (#231). A change of read-only sends a state-change event. A value set by assistive
  technology is operator input: it is bound by the value limits, ignored in read-only and while disabled, and emits
  `valueCommitted()` when it changes the value.

  **The control has no accessible name of its own**: the unit or the readout is not a name. Set one, as for any Qt
  widget, or give the control a label with `QLabel::setBuddy()`:
  ```cpp
  auto *throttle = new qiw::IndustrialKnob(parent);
  throttle->setAccessibleName(QStringLiteral("Throttle"));
  throttle->setAccessibleDescription(QStringLiteral("Target engine speed")); // Optional
  ```
  Known limitation: with value limits set, assistive technology sees the minimum and maximum of the scale, not the
  limits, since the Qt value interface has no place for them.

## RadialGauge

<img src="images/radial-gauge-warning.png" alt="RadialGauge" width="300">

Circular gauge for speed, pressure, temperature and similar values (`qiw::RadialGauge`).
- **Sweep**: `startAngle` and `spanAngle` set the arc, for example 270°, 240° or 180°.
- **Scale**: `majorTicks` and `minorTicks`, with numeric labels at the major ticks.
- **Thresholds**: `warningThreshold` and `errorThreshold`, shown as coloured arc bands (`thresholdBandsVisible`);
  `warningExceeded(bool)` and `errorExceeded(bool)` report crossings.
- **Digital display**: optional (`digitalDisplayVisible`), with `precision` and `unit`; it is sized and placed clear
  of the scale labels and never covers the scale. The value is drawn at 7 pt or more, never cut nor shortened. The
  value has precedence over the labels (#43), the first and last ones included: a label the display would cut is not
  drawn. Without room the unit goes first, then the number; `---` and the triangle are always shown, so only a valid
  readout may disappear (#60): below `minimumSizeHint()`, a valid value with no room leaves the pod empty.
- **Minimum size** (#60): `minimumSizeHint()` depends on the configuration. It is computed from the widget font, the
  range, the precision, the major ticks, the angles, the unit and the visibility of the display, and it changes with
  them. From that size up, the state indicator is drawn at 7 pt or more clear of the scale, and the first and last
  labels are drawn (on a span where they lie on each other, the first one). It is never below 90 × 90 and never above
  `sizeHint()`; the widest scales may not keep both ends even there.
- **Scale labels off the ticks and the pivot** (#290): each label is centred at the label radius, or nearer the centre
  where the farthest corner of its box would come closer to the ticks than the gap max(2 px, 2 % of the dial radius),
  the margin the digital display keeps from the labels and the scale. The corner is measured against the circle of the
  inner end of the major ticks with their round cap, so a wide label keeps the gap from every tick, not only from the
  one at its angle. `minimumSizeHint()` also requires every label drawn to keep that gap from the pivot cap with its
  outline, which a label pulled inward could reach. That condition also keeps the labels off the ticks: a label is
  nearer the centre than the label radius only as far as its box needs, and only a label too wide for the circle even
  at the centre is left there, on the pivot, where it fails the condition.
  Below the minimum a label can come nearer than the gap. The labels move inward near the minimum and meet the display
  sooner, so the minimum is larger than before #290: the default gauge goes from 98 to 125 px with DejaVu Sans 9 pt at
  96 dpi. #289 is about bringing it down.
- **Text size** (#64, rule (b) at the top of this page): the labels are 0.082 of the dial radius, the value at most
  0.15 of it and the unit 0.07 of it, each times the ratio between the widget font and the application font. The
  floors (7 px for the labels and the unit, 7 pt for the value) are not scaled. With the application font the sizes
  are those of #290. A larger font never makes a text smaller than with the application font at the same size:
  - the value is limited by its pod, whose place, 0.28 of the radius in height and at most 0.68 in width between the
    labels, does not follow the font. It grows where the pod has room for it (`100` grows, `100.0` less) and no growth
    is required of it at a given size: larger labels leave it less room;
  - the unit grows if its line fits the 0.14 r band above the pod and the layout keeps all it keeps with the unit of
    the application font; otherwise it keeps its size of the application font;
  - the labels grow by the largest factor up to that ratio whose layout keeps all that the layout of the application
    font keeps at that size: both ends of the scale, the display off the scale, every label off the pivot, the value
    and the unit shown, the value at least as large. On scales with long numbers the labels may not grow at all: an end
    label grown would be cut by the display, and the value has precedence (#43).

  The criterion is that of `CircularBargraph`: with a font twice as large, from `sizeHint()` up, the tallest label
  glyph of the default gauge (0–100.0 bar) and of 0–8000 RPM is at least 1.25 times as tall (1.7 to 1.9 times with
  DejaVu Sans 9 pt, at device pixel ratios 1 to 2), since the ends and the display, not the font, limit the labels
  near the preferred size. `minimumSizeHint()` is computed with the larger texts, so it can change either way: larger
  labels move the display below the end labels sooner, and the default gauge goes from 125 to 113 px with a font
  twice as large, at 96 dpi with DejaVu Sans 9 pt. Every guarantee of the minimum holds from it up.
- **Rendering**: the static scale is cached in a pixmap and rebuilt on geometry or appearance changes; a value change
  redraws the needle and the display.
- **Range order** (#204): `setMinimum()` and `setMaximum()` give the same range in either order; a bound past the
  other moves it, keeping the span (setting the range, at the top of this page).
- **Value state** (#151): `valueState()` reports `Valid`, `Underrange`, `Overrange` or `Invalid` (the
  `QtIndustrialWidgets::ValueState` enum), with `valueStateChanged()`; `rawValue()` keeps the unclamped input, and a
  range change classifies it again. Before the first `setValue()` there is no input: the initial value (0) follows
  the range, so a range that does not hold 0 shows its minimum, in the `Valid` state.
  - An input outside the range (finite or ±Inf) puts the needle at the stop and `value()` at the bound. The display
    shows the input itself (for example `8350` on a 0–8000 scale), or `>max` / `<min` for ±Inf, after a triangle
    pointing up (above the range) or down (below it), so the state is not shown by colour alone.
  - A NaN input is `Invalid`: no needle, display `---`, `value()` NaN. The last valid value is not shown, and
    `warningExceeded()` / `errorExceeded()` are not emitted for an invalid input: use `valueStateChanged()` to
    detect it.

<img src="images/radial-gauge-invalid.png" alt="RadialGauge with an invalid (NaN) input" width="300">

## LinearGauge

<img src="images/linear-gauge-thermometer.png" alt="LinearGauge" width="120">

Bar gauge and thermometer (`qiw::LinearGauge`).
- **Orientation**: `Qt::Vertical` or `Qt::Horizontal`.
- **Thermometer mode** (`thermometerMode`): a bulb at the bottom (vertical) or on the left (horizontal); otherwise a
  plain bar.
- **Liquid colour**: fixed (`liquidColor`), following the warning and error thresholds (`dynamicLiquidColor`), or a
  gradient fill (`gradientLiquid`).
- **Scale and display**: major and minor ticks with labels (`scaleVisible`), optional digital display with `precision`
  and `unit`. On a horizontal gauge the end labels stay inside the scale; on a vertical one every label is centred on
  its tick, and the end labels move only to stay off the display and inside the widget (#37).
- **Range order** (#204): `setMinimum()` and `setMaximum()` give the same range in either order; a bound past the
  other moves it, keeping the span (setting the range, at the top of this page).
- **Value state** (#151): `valueState()` reports `Valid`, `Underrange`, `Overrange` or `Invalid`, with
  `valueStateChanged()`; `rawValue()` keeps the unclamped input, and a range change classifies it again. Before the
  first `setValue()` the initial value (0) follows the range, as in `RadialGauge`.
  - An input outside the range (finite or ±Inf) fills the tube to its end and puts `value()` at the bound. The
    display shows the input itself (for example `135.4 °C` on a 0–120 scale), or `>max` / `<min` for ±Inf, after a
    triangle pointing up (above the range) or down (below it), so the state is not shown by colour alone.
  - A NaN input is `Invalid`: the tube and the bulb are empty and hatched with diagonal lines in `scaleColor`, the
    display shows `---` and `value()` is NaN. The last valid value is not shown.

<img src="images/linear-gauge-invalid.png" alt="LinearGauge with an invalid (NaN) input" width="120">

## SevenSegmentDisplay

<img src="images/seven-segment-display-value.png" alt="SevenSegmentDisplay" width="300">

Vector seven-segment display for numeric readouts (`qiw::SevenSegmentDisplay`).
- **Vector segments**: the segments are painted as polygons and scale with the widget.
- **Format**: `digitCount`, `decimalPlaces`, `showLeadingZeros`, `showDecimalPoint`; a value that rounds to zero is
  shown without a minus sign.
- **Shape**: `skewAngle` (italic slant) and `segmentWidthRatio` (segment thickness).
- **Colours**: `activeSegmentColor` for lit segments and `inactiveSegmentColor` for unlit ones.
- **Text** (`setText()`): digits, `-`, `_`, `=`, space and the letter patterns A, b, C, c, d, E, F, H, L, o, P, r, U.
  Upper- and lower-case input give the same pattern, except `C`/`c` (two patterns) and `r` (lower case only); any
  other character is shown blank.

## LedIndicator

<img src="images/led-indicator-on.png" alt="LedIndicator" width="140">

LED indicator lamp (`qiw::LedIndicator`).
- **Shape**: `LedShape::Circular` or `LedShape::Rectangular`, with an optional bezel (`bezelVisible`) and glow
  (`glowEffect`).
- **State**: `on`, with `toggle()`, and blinking (`blinking`) at `blinkRateMs`.
- **Label**: `labelText`, drawn in `textColor` (or the palette's window text colour when `textColor` is not set).
- **Interaction**: optional (`clickable`), emitting `clicked()`.
- **Size** (#221, #223): without a label the lamp is the largest square that fits 2 px inside the widget;
  `minimumSizeHint()` is 16 × 16 and `sizeHint()` 28 × 28. With a label the lamp is on the left and the label after it,
  8 px apart, with 2 px margins:
  - `minimumSizeHint()` holds the whole label, never elided: 2 + 12 (the lamp of the 16 × 16 minimum) + 8 + the width
    of the label + 2 px, rounded up. The width of the label is that of the box `drawText()` lays out for it
    (`QFontMetricsF::boundingRect()` with the flags of the paint), not `horizontalAdvance()`: it is wider where the last
    glyph overhangs its advance (about 1 px for "FAULT" with DejaVu Sans). The height is max(16, line height of the
    font). "RUN" needs 51 × 16 with DejaVu Sans 9 pt at 96 dpi, "AUX PUMP"
    87 × 16. The minimum follows the text, the font and the logical DPI, and the layout is told (`updateGeometry()`).
    A row of labelled LEDs cannot be made narrower than its labels.
  - `sizeHint()` reserves a 28 px lamp: 28 + 8 + text width + 4 by the larger of 28 and the line height + 4.
  - The lamp is as large as the height allows (height − 4, at most 36 px), but no larger than the room the label leaves
    before the right edge, and never under 12 px where the height allows it; its side is a whole number of pixels. A
    widget taller than its `sizeHint()` keeps the label whole: the lamp stops growing where the label needs the room.
  - From `minimumSizeHint()` up, at every height, the label is drawn whole, inside the widget, and the lamp does not
    reach it. Below the minimum (a fixed size smaller than it) the label can be cut at the right edge.

## IndustrialKnob

<img src="images/industrial-knob-continuous.png" alt="IndustrialKnob" width="220">

Rotary knob (`qiw::IndustrialKnob`).
- **Modes**: `KnobMode::Continuous` (any value in the range, with `step`) or `KnobMode::Discrete` (`discreteSteps`
  positions, for selectors).
- **Scale**: arc set by `startAngle` and `spanAngle`, major and minor ticks with labels, an active track
  (`trackVisible`) and a value display (`valueDisplayVisible`). Every tick is drawn; labels are drawn every k-th tick,
  with the smallest k that keeps the free space between them, in both modes (#60). The first and last labels are
  always drawn, unless they would overlap each other (an arc of about 360°): then the last one is left out.
- **Size** (#170, #226): the dial is as large as the labels drawn allow: long labels make it smaller, down to half of
  the full radius, with the centre fixed, so that the labels stay inside the widget and out of the value pod.
  `minimumSizeHint()` is computed from the font, the configuration, the device pixel ratio and the logical DPI: the
  smallest width, never under 80 × 90, at which the labels drawn are inside the widget and out of the pod, the first
  and last ones are drawn (with the same exception), the widest readout fits the pod at 7 pt, and a third of the
  pointer stays visible beyond the disc of the state mark (read-only and disabled, below). With the pod the labels keep
  out of it and the dial is smaller: the pod and the pointer fix the minimum of the default knob, 86 × 97 to 89 × 101
  with DejaVu Sans 9 pt at 96 dpi, depending on the platform and the device pixel ratio (80 × 90 without the pod). With a
  larger widget font the minimum makes room for the larger texts (#64): 105 × 119 and 114 × 129 for the default knob with
  that font at 1.5 and 2 times its size (device pixel ratio 1). The height is
  (9 × width + 7) / 8. The search goes down from 160 px; a readout too wide for the pod at 160 px takes it up, to the
  smallest width at which the readout fits and then the labels, and so do labels that do not fit at 160 px, to the
  smallest width above it at which they fit; the search goes up to 4096 px, where it stops with a warning. Each width
  is checked at two heights: that of the minimum, and the one from which the dial no longer grows (its side is the
  width). In between a taller widget gives the same dial or a larger one, and labels that do not fit reach the top first
  at the lower height and the sides first at the taller one. A larger size is not always better (the labels grow in
  steps), so the search keeps the smallest width from which every larger width up to 160 px fits. `sizeHint()` is
  160 × 180, or `minimumSizeHint()` where that is larger.
- **Text size** (#64, rule (b) at the top of this page): the label font is 0.12 of the dial radius, at most 11 px,
  and the readout font at most 11 px; both the factor and the caps are multiplied by the ratio between the widget font
  and the application font. The floors (7 px for the labels, 7 pt for the readout) are not scaled. With the
  application font the sizes are those of #226.
- **Value display** (#159, #226): an opaque pod, 22 px high, 2 px above the bottom edge, 0.65 of the width, at least
  50 px and at most 110 px, or, for a readout wider than that at 7 pt, its ink with 1 logical px on each side and the
  border. The readout font goes down from 11 px (times the font scale, #64) to 7 pt until the widest readout (the ends
  of the range with the unit, or `POS N`) fits the pod with 1 logical px on each side for the rasterizer (`Compass`,
  below); below 7 pt the minimum grows instead, so from `minimumSizeHint()` up the number is always drawn.
  - **Pod height** (#64): for a readout larger than 11 px (only with a widget font larger than the application font)
    the pod grows with the line height of the readout font, 22 px times the ratio between that line and the line at
    11 px. It grows only where the labels still keep out of it at some radius of the dial; elsewhere the readout goes
    down, to a size whose pod leaves the labels clear, or to 11 px, where the pod is 22 px again. With the application
    font the pod is always 22 px high. The search of `minimumSizeHint()` applies the same rule, so from the minimum up
    the labels keep out of the pod, also where the widget is wider than the proportions of the minimum. The readout is centred on its ink, measured
  on a raster once per text: the margins to the left and to the right differ by 2 device px at most, 3 on Windows at a
  fractional device pixel ratio, where the text drawn with full hinting lands 1 device px to the right of where it is
  measured (#274).
- **Labels** (#226): each label has its own radius, 4 px beyond the end of the ticks plus the extent of its box along
  the radius (|sin θ| · w / 2 + |cos θ| · h / 2), so a wide label at 3 or 9 o'clock keeps the same gap as a narrow one
  at 12. These distances, and the gap between labels, are measured on the metrics of Qt (`QFontMetricsF`), and the ink
  can come into them: measured in the CI probe of #226, the glyphs leave the box of the metrics by up to about
  1.7 logical px with CoreText (macOS), 1.3 px on Windows (FreeType with full hinting, #274) and
  1.5 px with Qt 6.2.4. The tests check that the ink of every label keeps at least one device pixel clear of
  the pod, of the ticks, of the edge of the widget and of the other labels. With letter spacing, a label is centred on
  its box without the spacing after its last character, which `Qt::AlignCenter` would count, and its box is at most as
  wide as the advance without it.
- **Known limitation, letter spacing with Qt 6.2** (#226): Qt 6.2 leaves the letter spacing out of
  `QFontMetricsF::boundingRect()` and `tightBoundingRect()`, while `horizontalAdvance()` and the drawing apply it
  (measured with Qt 6.2.4; Qt 6.4.2 counts it). With a letter-spaced font on Qt 6.2 the knob measures its labels and
  its readout narrower than they are drawn: the labels can reach each other, the ticks or the pod, and the readout
  can leave the pod. A font without letter spacing is not affected.
- **Known limitation, bold readout with Qt 6.2** (#64): Qt 6.2 can also measure a bold text narrower with
  `QFontMetricsF::tightBoundingRect()` than it draws it, without letter spacing: `-1000.00 bar` in bold DejaVu Sans at
  12 px measures 85 px and draws 87 to 88 px (Qt 6.4.2 measures 87 px; the ink is the same). The readout is fitted on
  that measure, so with Qt 6.2 it can leave the pod border by 1 device px, as for −1000 to 1000 bar with 2 decimals and
  a widget font 1.5 or 2 times the application font, 20 × 23 px above `minimumSizeHint()`. Qt 6.3 and later are not
  affected.
- **Input** (the [rules for controls](#controls), #182): relative mouse drag, the keys arrows (`step`), PageUp/PageDown
  (`pageStep`, 5 × `step` until it is set), Home/End, and the mouse wheel when it is enabled (`wheelEnabled`, off by
  default; only with focus).
  - A press changes nothing. A left press on the dial as it is drawn (within the radius of its scale), on the scale,
    starts a drag. The value then moves by the angle the pointer moves around the centre of the dial.
  - A press in the gap between the ends of the scale, or outside the dial, starts no drag (#175).
  - During a drag the value stops at the end it reaches and never jumps to the other one: it moves again when the
    pointer is back on that end (#175).
  - `valueCommitted()` at the release of a drag or of a key, as in the rules.
  - Read-only (`readOnly`) and disabled (#243): the padlock, or the ⊘, is drawn at the centre of the cap, on a flat
    disc of `knobColor`: 45 % of the diameter of the cap, never under 12 px nor over 80 % of the cap. The disc covers
    the inner end of the pointer. From `minimumSizeHint()` up at least a third of the pointer (by area) stays visible
    beyond the disc and one logical px of its antialiased edge, at every angle (#226): the search of the minimum checks
    it with the size of the dial. Below `minimumSizeHint()` the mark keeps its 12 px (or 80 % of the cap) and its disc
    can cover most of the pointer.
  - Value limits (`setValueLimits()`): the band of the ticks is hatched outside them, and each limit inside the range
    has a radial stop mark longer and thicker than a tick. Past a limit a drag holds the value there until the pointer
    comes back, as at an end of the scale. In Discrete mode the operator reaches only the steps inside the limits:
    Home/End go to the first and last of them.
- **Focus and accessibility** (the [rules for controls](#controls), #183): a solid focus ring in `textColor`, just
  outside the grip. Accessible role `Dial`; the value text is the readout, `POS n` in Discrete mode; the step is
  `step` in Continuous mode and the size of a detent in Discrete mode. A value set by assistive technology goes to
  the step as a drag does (#204): the nearest of `minimum + k·step` inside the interval allowed and the two ends of
  that interval, a point of the step on a tie with an end (step 5: 43 gives 45; on 0–98, 97 gives 98). A value off
  the step proposed again goes to the nearest point, unless it is an end. In Discrete mode it goes to the nearest
  position, as before.
- **Rendering**: the knob has a serrated grip of 32 teeth; ticks and scale are cached, so a rotation redraws only the
  moving parts.
- **Non-finite input** (#151, #182): the knob is an input control and has no value state. `setValue()` rejects NaN and
  ±Inf with a warning: the knob keeps its position.

## IndustrialSlider

<img src="images/industrial-slider-tracking.png" alt="IndustrialSlider" width="282">

Linear setpoint control with position feedback (`qiw::IndustrialSlider`, #180): the command to an actuator (a valve, a
damper, a speed reference) and the position the actuator reports, on one scale.
- **Scale**: `orientation` (`Qt::Horizontal` by default; vertical with the maximum at the top), `minimum` and
  `maximum`, `majorTicks`, `minorTicks`, `precision`, `unit`, and the zones of `warningThreshold` and
  `errorThreshold` (NaN, the default, disables a threshold). The labels follow the rules of `LinearGauge`.
- **Setpoint**: a handle with its tip on the track. `setSetpoint()` takes a finite value and clamps it to the range;
  NaN and ±Inf are rejected with a warning and the setpoint stays unchanged.
- **Feedback**: a bar across the track, on the other side of it from the handle, so that the two do not rely on
  colour. A new slider has no feedback (`hasFeedback()` is false) and draws no bar, no position readout and no
  deviation; `setFeedback()` gives it one, `clearFeedback()` removes it. The input is classified as for the gauges
  (#151, `feedbackState`): out of range or ±Inf the bar stops at the end of the scale with a triangle past it; NaN
  draws no bar, hatches the track and reads `---`. The last valid position is never shown.
- **Deviation**: with a feedback and `deviationThreshold` above 0 (0 or NaN turns it off, the default),
  `deviationState` is `Off`, `Unknown` (the feedback is NaN or ±Inf; never `Normal`), `Normal` or `Deviating`
  (|setpoint − feedback| above the threshold, with a feedback outside the range taken as it is). `Deviating`
  cross-hatches the track between the handle and the bar and puts an outlined Δ in the position readout; `Unknown`
  puts a `?` there. The feedback lags the setpoint, so every change of the setpoint larger than the threshold shows
  `Deviating` until the actuator reaches it: an application that raises an alarm on the deviation must filter it.
- **Readouts**: the setpoint (`SP`) and the position (`POS`, `feedbackReadoutVisible`) on opaque panels in
  `readoutColor` (#159). Never below 7 pt; without room the unit goes first, then the number, never the tag, the Δ or
  `?` mark, the triangle, `---` or the padlock. `minimumSizeHint()` is computed from the font and the configuration.
- **Input** (the [rules for controls](#controls), #182): a drag of the handle, relative (a press on the track or the
  scale does nothing); Left/Down and Right/Up by `step`, PageDown/PageUp by `pageStep`. Home/End go to the limits;
  from outside the limits, a key that would move the setpoint further out is ignored. The mouse wheel when it is
  enabled (`wheelEnabled`, off by default; only with focus).
  - Read-only (`readOnly`): the padlock is drawn before `SP` in the setpoint readout. Disabled (#243): a ⊘ in its
    place, in the same colour; `minimumSizeHint()` keeps room for it as for the padlock.
  - Setpoint limits (`setSetpointLimits()`): the band of the ticks is hatched outside them, and each limit inside the
    range has a stop mark across the zone band and the ticks.
- **Focus and accessibility** (the [rules for controls](#controls), #183): a solid 2 px focus ring in `textColor`
  along the edge of the widget. Accessible role `Slider`; the value of the value interface is the setpoint, with the
  range and `step`. The value text has the setpoint, the position and the deviation state, in words rather than the
  marks of the readouts: `60.0 %, position 15.0 %, deviation`; `60.0 %, position invalid, deviation unknown` for a NaN
  feedback; `position over range 120.0 %` or `position under range` (±Inf has no number) outside the range; the
  position is left out without a feedback, and the deviation when it is `Off` or `Normal`. Value-change events follow
  the setpoint, the range and the states: a change of `deviationState` or `feedbackState`, or a feedback that appears
  or goes, sends one, with the setpoint, since the value text changed (`QAccessible::State` has no flag for them;
  #240); a new position that leaves both states as they are sends none, so a position updated at a high rate does not
  flood assistive technology. Known limitation: assistive
  technology reads the position and the deviation from the value text only, since the Qt value interface has a single
  value, the setpoint. A setpoint set by assistive technology goes to the step as a drag does (#204): the nearest of
  `minimum + k·step` inside the interval allowed and the two ends of that interval, a point of the step on a tie with
  an end; a setpoint off the step proposed again goes to the nearest point, unless it is an end.

## ThumbwheelSwitch

<img src="images/thumbwheel-switch-value.png" alt="ThumbwheelSwitch" width="239">

Push-wheel numeric selector (`qiw::ThumbwheelSwitch`, #154), as the thumbwheel switches of calibration racks and manual
setpoint panels: one digit drum per decade, each with a + button above it and a − button below it.
- **Value**: `digitCount` drums (1 to 9) and a fixed decimal point, `decimals` digits after it, so the resolution is
  10^−`decimals`. The value is kept as an integer count of the resolution, so no rounding error builds up between
  decades; `setValue()` rounds a finite value to the resolution. Every drum shows its digit, leading zeros included.
  With `signDrumVisible` the value can be negative: the first drum shows + or −, and 0 is always +.
- **Rejected input**: NaN and ±Inf (#182), and a value the drums cannot show (more digits than `digitCount`, or a
  negative value without the sign drum), with a warning; `value` stays unchanged. A value the drums cannot show turns
  on the overflow mark, a dash on every drum and an `OVF` tag (`overflow`, `overflowChanged()`), until `setValue()`
  gives a value they can show.
- **Limits** (`minimum`, `maximum`, `setRange()`): they bind the operator's input, not `setValue()`. A value outside
  them that the drums can show is kept and shown with a filled triangle in the tag column, ▲ above the maximum and ▼
  below the minimum, so that it does not rely on colour.
- **Buttons**: a filled arrow when its step would be applied, an outlined arrow when it would be rejected. A digit
  neither wraps around nor carries into the next decade: + on a 9 and − on a 0 are rejected. In `Immediate` a step that
  would take the value outside the limits or further out from a value outside them is rejected too; in `OnConfirm`
  the limits are checked when the pending value is applied (#242), so those arrows are filled.
- **Input** (the [rules for controls](#controls), with the differences listed there): a click on a + or − button
  (the release acts); with focus, Left/Right and Home/End move the current decade, shown by a bar under its drum,
  Up/Down step it, 0–9 type its digit and move to the next decade, and on the sign drum + and − select the sign. The
  mouse wheel when it is enabled (`wheelEnabled`, off by default; only with focus, on the decade under the pointer).
  - `applyMode` `OnConfirm` (default): the drums show the pending value with a dashed outline in `pendingColor`, the
    applied value stays on a line under them (`SET?  now 0125.0 V`), and the SET button after the tag column is
    filled. Enter, SET or `applyPending()` apply it; Escape or `discardPending()` discard it; a loss of focus never
    applies it. The limits are checked then, not at each step (#242): the pending value can be applied when it is
    inside them, or closer to them from a value outside them, so that a value read back outside the limits can be
    brought back towards them and confirmed. Until then the tag column marks it (▲ / ▼), SET is an outline, Enter is
    consumed without effect (it does not reach the parent), SET and `applyPending()` do nothing, and Escape still
    discards it. A change of `digitCount`, `decimals`, the sign drum, the limits or `applyMode` discards it (#239).
    `hasPendingValue`, `pendingValue` and `pendingValueChanged()` follow it.
  - `applyMode` `Immediate`: each step is applied at once, and `valueCommitted()` comes at the end of the action.
  - Read-only (`readOnly`): the input is ignored and a padlock is drawn under the drums; a pending value is discarded.
  - Disabled (#243): a ⊘ in place of the padlock, on the status line under the drums (shown in `Immediate` too), the
    + and − buttons drawn as outlines; a pending value is discarded and an armed button cleared, so a release after
    the switch is enabled again makes no step.
  - Overflow: every operator input that would change the value is rejected, and turning the mark on discards a
    pending value; the current decade can still be moved.
- **Focus and accessibility** (the [rules for controls](#controls), #183): a solid 2 px focus ring in `textColor`
  along the edge of the widget. Accessible role `SpinBox`; the value interface has `value`, `minimum`, `maximum` and
  the resolution as the step. The value text is the value as the drums show it, with the sign, the decimal point and
  the unit, and tells in words what the marks show: `0125.0 V`; `3000.0 V, above maximum` or `below minimum`;
  `pending 0130.0 V, set 0125.0 V` while a value is pending; `overflow`. A value set by assistive technology is
  operator input, rounded to the resolution and rejected when it could not be applied (outside the limits, further out
  from a value outside them), when the drums cannot show it, in read-only, while disabled and in overflow; in
  `OnConfirm` it becomes the pending value, and the actions `Apply` and `Discard` do what Enter and Escape do. `Apply` is offered only while
  the pending value can be applied (#242). Value-change events follow the value, the pending value, the overflow mark
  and the limits. Known limitation: the current decade is not exposed to assistive technology.
- **Size**: the drums keep the size of their digit font (never below 7 pt) and the group is centred in the widget;
  `minimumSizeHint()` is computed from the font and the configuration and follows a change of screen (#177).

## StripChart

<img src="images/strip-chart-channels.png" alt="StripChart" width="640">

Live, scrolling multi-channel chart for acquisition data (`qiw::StripChart`). Guide: [strip_chart.md](strip_chart.md).
- **Time axis**: `std::chrono::nanoseconds` timestamps, 1-2-5 tick steps, labels relative (`-10 s … 0 s`) or absolute
  wall-clock time (`HH:mm:ss.zzz`); a sample-index axis is also available.
- **M4 decimation**: with more samples in the window than device pixel columns, each column draws the first, minimum,
  maximum and last sample of its bucket (at most 4 vertices per column per channel), with a cosmetic 1-device-pixel pen
  without antialiasing. Buckets are anchored to absolute time (or sample index), so they keep their contents while the
  window scrolls. Peaks are kept, except in a column that holds a non-finite sample: that column is left blank so a
  dropout stays visible.
- **Gaps and dropouts**: a non-finite value breaks the trace, and so does a time gap larger than `gapThreshold`
  (default: 4 × an exponential moving average of the sampling interval).
- **Value axis** (#208): lines and labels on a 1-2-5 step, with the decimals of the step (0–1: `0.0 0.2 … 1.0`).
  `horizontalDivisions` is a hint: at most that many divisions, on the smallest round step not below
  span / `horizontalDivisions`, and fewer when the plot is too short for a label per division. The lines at the
  minimum and the maximum frame the plot and have a label only when they fall on the step.
- **Range order** (#204): `setYMinimum()` and `setYMaximum()` give the same range in either order; a bound past the
  other moves it, keeping the span (setting the range, at the top of this page).
- **Autoscale**: optional; the range grows at once to include new values and shrinks only after 30 consecutive
  recomputations in which the data spans less than half of it.
- **Channels**: independent channels with name, colour, pen width and visibility, and a legend (`legendVisible`).
- **Performance**: measured paint and insertion times, with the targets and their results, are in the
  [Benchmark Report](benchmarks.md).

## IndustrialSwitch

<img src="images/industrial-switch-guarded-toggle.png" alt="IndustrialSwitch" width="180">

Toggle or rocker switch (`qiw::IndustrialSwitch`).
- **Types**: `SwitchType::ToggleLever` or `SwitchType::Rocker`.
- **Positions**: 2 (`labelOff` / `labelOn`) or 3 (`labelOff` / `labelCenter` / `labelOn`), via `positionCount`.
  A new `positionCount` that clamps the position (3 to 2 at position 2) or changes `isChecked()` (the last position)
  is told as by `setPosition()` (#204): `positionChanged()` when the position changes, `toggled()` when the position
  or `isChecked()` changes, and the accessibility event; a lever moving to the position removed stops on the clamped
  one.
- **Safety guard**: optional cover (`hasSafetyGuard`) that has to be opened (`isGuardOpen`, `guardToggled(bool)`)
  before the switch can be operated.
- **Orientation**: `Qt::Vertical` or `Qt::Horizontal`.
- **Details**: optional status LED (`hasLed`), animated movement (`animated`), mouse click and drag, and the keys
  Space, Return and the arrows.
- **Disabled** (#243, the [rules for controls](#controls)): the switch takes no operator input, and a ⊘ in
  `textColor` is drawn at the centre of its body, over the lever, the rocker or the guard, on a disc of `plateColor`:
  the ⊘ is 30 % of the smaller side of the body, never under 12 px nor over 80 % of it. The switch has no action to
  commit: a drag stops at the disable, and the positions it already took stay, each one already signalled with
  `positionChanged()`.
- **Focus** (#183): the switch takes focus with Tab, Shift+Tab and a click, also with the guard closed. While it has
  focus it draws a solid 2 px ring in `textColor`, the colour of the labels on the plate, along the inside of the
  plate (2.25 to 4.25 px in from its edge, between the bevel and the corner screws): at least 3:1 against the plate in
  both gallery themes (`tests/tst_ReadoutContrast.cpp`). Where a label, the LED or the open guard comes into that
  band (the centre label of a vertical 3-position switch reaches 1 px from the edge), the ring leaves a gap 1 px
  around it, so it never covers them. The ring changes neither the layout nor the size hints.
- **Texts and screens** (#282): the title and the position labels are measured, and drawn into a cached background, at
  the logical DPI of the widget, also on a screen whose logical DPI differs from that of the primary screen. The size
  hints follow a change of screen, and the layout is told.
- **Accessibility** (#183), with the general notes in [Controls](#controls):

  | | 2 positions | 3 positions |
  |---|---|---|
  | Role | `CheckBox`, checkable, checked in the ON position | `Slider` |
  | Value text | the label of the position (`labelOff` / `labelOn`) | `labelOff` / `labelCenter` / `labelOn` |
  | Value | — | the position, 0 to 2, step 1 |
  | Actions | toggle (as Space) | increase, decrease (as the arrows) |
  | Event at every change of position | state change (checked) | value change |

  - A label left empty gives the number of the position as value text.
  - **Name**: `accessibleName()`, otherwise the title (`label()`). A change of the title that serves as name is
    notified. The gallery switches all have a title.
  - **Guard**: while it is closed the switch is read-only for assistive technology, and its only action of its own is
    "Open guard"; open, it also has "Close guard". The actions and a value set by assistive technology follow the
    guard like the keys: they move nothing while it is closed. A state-change event (read-only) is sent when the guard
    opens, closes or is fitted.
  - **Disabled** (#243): the actions are not offered, and they and a value set by assistive technology move nothing,
    nor open or close the guard.
  - The role follows `positionCount`, and Qt has no event for a change of role: set `positionCount` before the switch
    is shown, or a screen reader may keep the old role until the focus moves.

## LevelMeter

<img src="images/level-meter-stereo-db.png" alt="LevelMeter" width="170">

Multi-channel level meter (`qiw::LevelMeter`).
- **Channels**: any number (`channelCount`), with labels (`setChannelLabels()`).
- **Display**: `DisplayMode::Segmented` (LED segments, `segmentCount`) or `DisplayMode::Continuous` (bar).
- **Zones**: normal, warning and error, set by `warningThreshold` and `errorThreshold`; `overloadOccurred(int)` reports
  a channel entering the error zone.
- **Peak hold**: optional (`peakHoldEnabled`), held for `peakHoldTimeMs`, then falling at `peakDecayRate` units per
  second.
- **Orientation and scale**: vertical or horizontal, optional scale (`scaleVisible`) with a `unit` such as dB.
- **Texts and screens** (#282): the title, the channel labels, the scale labels and the unit are measured, and drawn
  into a cached background, at the logical DPI of the widget, also on a screen whose logical DPI differs from that of
  the primary screen. The size hints follow a change of screen, and the layout is told.
- **Range order** (#204): `setMinimum()` and `setMaximum()` give the same range in either order; a bound past the
  other moves it, keeping the span (setting the range, at the top of this page).
- **Value state, per channel** (#151): `valueState(int)` reports `Valid`, `Underrange`, `Overrange` or `Invalid`, with
  `valueStateChanged(int, ValueState)`; `rawValue(int)` keeps the unclamped input, and a range change classifies it
  again. Before the first `setValue()` of a channel its initial value follows the range. A channel that does not
  exist reports `Invalid` and a NaN `rawValue(int)`; its `value(int)` stays `minimum()` for compatibility.
  - An input outside the range (finite or ±Inf) fills the bar to its end and puts `value(int)` at the bound. On a dB
    scale, -Inf (digital silence) stays at the minimum, with the state `Underrange`.
  - A NaN input is `Invalid`: the bar is empty and hatched with diagonal lines in `textColor`, the peak marker is
    hidden, and `value(int)` and `peakValue(int)` are NaN. The last valid value is not shown. A NaN never signals an
    overload; the first valid value after it starts a new peak, and signals an overload if it is in the error zone.

## AnnunciatorPanel

<img src="images/annunciator-panel-alarms.png" alt="AnnunciatorPanel" width="640">

Alarm annunciator grid with automatic-reset and manual-reset sequences (`qiw::AnnunciatorPanel`).
- **Grid**: `rows` × `columns` tiles, each with a text and a severity (`Severity::Critical`, `Warning` or `Advisory`).
- **Sequences**: `SequenceA_AutomaticReset` and `SequenceM_ManualReset`, with the states `Normal`, `Unacknowledged`
  (fast flash), `Acknowledged` (steady) and `Ringback` (slow flash).
- **Operator actions**: `acknowledge()` / `acknowledgeAll()`, `silence()`, `reset()` / `resetAll()` and
  `setLampTest()`; `audibleHornChanged(bool)` reports the horn state. Clicking an unacknowledged tile acknowledges it
  (`tileClicked(int)`).

## Compass

<img src="images/compass-heading-up.png" alt="Compass" width="300">

Heading indicator (`qiw::Compass`).
- **Modes**: `DisplayMode::HeadingUp` (the card rotates with the heading) or `DisplayMode::NorthUp` (fixed card,
  rotating needle).
- **Heading bug**: target heading (`targetHeading`), optionally set with the mouse (`headingBugInteractive`); the
  difference from the heading is `courseDeviation`.
- **Card**: cardinal (N, E, S, W) and intercardinal (NE, SE, SW, NW) labels and three-digit degree numbers. The
  labels are drawn with the widget font at the logical DPI of the widget, 3 px from each other, clear of the readout
  pod and of the `HDG` flag, and 4 px inside the circle of the major ticks (#226). When the card is too small for them,
  in this order until they fit: the fonts go down to 7 pt; every other number is dropped (030, 120, 210 and 300
  stay), then all of them; then the intercardinals. N, E, S and W are always drawn. The readout font goes down to
  7 pt until the widest readout (any heading and `---°`) fits the pod, and the readout is centred on its ink to within
  1 device px; `HDG` is never below 7 pt, inside its flag. On Windows with full hinting at a fractional device pixel
  ratio the readout can be off centre by up to 1.5 device px: the text is drawn 1 device px to the right of where it
  is measured (#274).
- **Text size** (#64, rule (b) at the top of this page): the preferred sizes of the ring labels (cardinals 0.13 of the
  card radius, at most 22 pt; intercardinals 0.08, at most 14 pt; numbers 0.07, at most 12 pt) and of the readout
  (0.48 of the pod height, at most 20 pt) and their caps are multiplied by the ratio between the widget font and the
  application font; the 7 pt floor is not. With the application font the card is laid out as before. A larger font:
  - **never drops a label** that the application font shows at the same size: the thinning is only the one the
    application font needs there;
  - **never makes a text smaller**: the labels shown with the application font grow together, from their sizes with
    the application font, by the largest factor up to that ratio that still fits; the readout takes the scaled size of
    the pod font, or the largest that fits its pod (on a grid of 1/8 pt), never below its size with the application
    font.
  What limits the labels is the radial room between the circle of their centres (0.78 of the radius, less 3 px) and
  the circle of the major ticks (0.88 of the radius, less 3 px), with the 4 px gap: with the application font the
  cardinals already fill it up to about 400 px of side, so there a larger font cannot make them larger. With a font
  twice as large they are at least 1.5 times as large from 560 px of side (measured: 1.53 at 560 px, DejaVu Sans,
  Linux), and twice as large from about 700 px. `minimumSizeHint()` does not change with a larger font: the last
  layout (N, E, S, W and the readout at 7 pt) does not depend on it. The `HDG` flag is not scaled: its text is sized
  from the flag (0.6 of its height, never below 7 pt), whose size does not follow the font.
- **Minimum size** (#226): `minimumSizeHint()` is the smallest square from which the card fits: N, E, S, W and the
  readout at 7 pt, and the `HDG` flag 3 px from the pod. Above it the layout only gets richer: what fits at one size
  fits at every larger one. It is computed from the widget font and follows a change of font or of logical DPI
  (#177); `sizeHint()` is never smaller. The widget no longer sets a fixed minimum size of its own. At 96 dpi it is
  184 px with DejaVu Sans 9 pt, and 227 px with DejaVu Serif 9 pt at 150 % letter spacing.
- **Rasterization margin** (#226): the layout measures the texts with the metrics of Qt (`QFontMetricsF`), and the
  glyphs are drawn beyond the tight box those report: measured, by up to about 0.8 logical px per side with CoreText
  (macOS) and 0.5 px on Windows; with FreeType and full hinting (the offscreen platform on Windows, #274) the centres
  of the drawn pixels of a ring label lie up to 0.99 logical px beyond its box (0.66 px on Linux with fontconfig), and
  the glyph moves inside its box by up to about 1.1 logical px more than on Linux. So the pod and the `HDG` flag hold the measured ink with 1 logical px more on each
  side, at the minimum and at every larger size. The gaps around the ring labels (3 px between labels, 4 px to the
  circle of the major ticks, one margin to the pod and the flag) are measured on the metrics of Qt: the drawn ink can
  come into them by at most that margin.
- **Known limitation, synthesized italic** (#226): with an italic font whose family has no italic face installed, Qt
  synthesizes the slant, and draws rotated text with that slant in screen space instead of along the text (observed
  with Qt 6.4.2). The rotated ring labels then lean the wrong way and leave the space that the layout measured for
  them (by up to about a fifth of their height), so they can come closer to each other or to the ticks than stated
  above. A family with a real italic face, or an upright font, is not affected; the readout and `HDG` are not rotated.
- **References**: lubber line (`lubberLineVisible`) and digital heading readout (`digitalReadoutVisible`).
- **Value state** (#151): a heading has no range, so `valueState()` is only `Valid` or `Invalid`, with
  `valueStateChanged()`. NaN and ±Inf have no direction: `heading()` and `courseDeviation()` are NaN, a red `HDG`
  failure flag is drawn on the dial and the readout shows `---°`. North-up draws no needle and keeps the lubber
  line, which marks the fixed north of its card, not the heading; heading-up draws the card at 0° with dimmed
  colours and no lubber line, so that it is not read as a heading of 000, and dims the heading bug with it (its
  place from 12 o'clock would read as a course deviation). A non-finite target heading is ignored.

## CircularBargraph

<img src="images/circular-bargraph-valid.png" alt="CircularBargraph" width="260">

Bargraph of curved segments on an arc (`qiw::CircularBargraph`).
- **Modes**: `DisplayMode::Bar` (segments lit up to the value) or `DisplayMode::Dot` (one segment).
- **Geometry**: arc set by `startAngle` and `spanAngle` (e.g. 180°, 270° or 360°), `segmentCount` segments.
- **Threshold zones by position**: each segment takes the colour of the zone (normal, warning, error) containing its
  centre; unlit segments show a dimmed tint of their zone over `ghostColor`. The setters keep
  `warningThreshold <= errorThreshold`.
- **Peak hold**: optional, held for `peakHoldTimeMs`, then decaying at `peakDecayRate`.
- **Digital display**: optional, with `precision` and `unit`, in a round pod inside the arc. The value is drawn at
  7 pt or more and never cut nor shortened; what does not fit in the pod is left out, the unit first, then the
  number (#167). `---` and the triangle are always shown, so only a valid readout may disappear.
  `minimumSizeHint()` is the smallest size at which `---` and the triangle fit in the pod at 7 pt, computed from the
  widget font. At that size the state indicator is always visible and the number appears only if there is room: the
  room depends on the font and on the length of the text (range, precision, input). A larger widget is needed to
  show the whole readout.
- **Text size** (#64, rule (b) at the top of this page): the preferred size of the value, 0.36 of the inner radius of
  the segments in points, is multiplied by the ratio between the widget font and the application font, and the unit
  stays at 0.52 of the value; the floors (7 pt for the value, 5.5 pt for the unit) are not scaled, so
  `minimumSizeHint()` does not change with a larger font. The pod, 0.9 of the inner radius of the segments, does not
  follow the font: the pod and the preferred size of the value both scale with that radius, and the ring of segments,
  which is the main indication, does not get thinner to make room for the text. So the readout grows until it fills the
  pod, then the fit of #167 takes it down. A larger font never makes the readout smaller nor leaves out a part of it:
  where the fit from the larger preferred size ends below the readout of the application font at the same size, or
  without the unit or the number, the readout of the application font is drawn.
  The criterion (decision of the maintainer) is that with a font twice as large, from `sizeHint()` up, the glyphs of
  the readout of the bargraph as created (`0.0` and `%`) are at least 1.25 times as tall: measured at least 1.50 times
  (1.53 at device pixel ratio 1) with DejaVu Sans 9 pt on Linux, at device pixel ratios 1 to 2, over every side from
  180 to 700 px. A longer readout fills the pod sooner and grows less: `50.0 %` at least 1.16 times, `2400 RPM` at
  least 1.05 times, `10000.00 %` and `▲ 120.0` not at all (they already fill the pod with the application font).
  Without fonts the boxes that Qt draws fill the pod with the application font, and the readout hardly grows.
- **Range order** (#204): `setMinimum()` and `setMaximum()` give the same range in either order; a bound past the
  other moves it, keeping the span (setting the range, at the top of this page).
- **Value state**: `valueState()` reports `Valid`, `Underrange`, `Overrange` or `Invalid`. Out-of-range inputs
  (including ±Inf) are shown at the range bound with the end segment blinking; the readout follows the common rule
  above (`▲ 120.0`, `>100.0` for +Inf). A NaN input is shown as `Invalid` (all segments unlit, readout `---`).
  `rawValue()` keeps the unclamped input.

## TankDisplay

<img src="images/tank-display-limits.png" alt="TankDisplay" width="160">

Level indicator for tanks and silos (`qiw::TankDisplay`, #152).
- **Vessel**: `shape` is `TankShape::VerticalCylinder`, `HorizontalCylinder`, `Hopper` (a cylinder with a conical
  bottom) or `Sphere`; `content` is `Content::Liquid` (a flat fill) or `Content::Granular` (a fill with a grain
  texture). The vessel keeps the proportions of its shape and is centred in the space left by the readout, the scale
  and the limit tags.
- **Scale and fill**: the scale runs from the bottom of the vessel (`minimum`) to its top (`maximum`), with
  `majorTicks`, `minorTicks` and labels that keep a minimum gap. The fill height is linear in the value. The widget
  converts nothing: it shows the value the application passes, on the scale the application sets. In a horizontal
  cylinder or a sphere the volume is not linear in the height, so a volume scale would put the surface at the wrong
  height there: pass the level (in % or in m) instead.
- **Limits**: `lowLowLimit`, `lowLimit`, `highLimit`, `highHighLimit`, each disabled by NaN (the default). The enabled
  limits must keep `lowLow ≤ low < high ≤ highHigh`; `setLimits()` and the single setters reject a change that breaks
  the order, or a limit of ±Inf, and change nothing: `setLimits()` returns `false`, a single setter (and a property
  write) emits a `qWarning()` that names the limit and the reason.
- **Limit state**: `limitState()` is `Unknown`, `Normal`, `Low`, `LowLow`, `High` or `HighHigh`, with
  `limitStateChanged()`. It is computed on the input, not on the value shown, so +Inf gives `HighHigh` when that
  limit is enabled. A high limit is entered at `input >= limit` and left below `limit − limitHysteresis`; a low limit
  is entered at `input <= limit` and left above `limit + limitHysteresis` (default hysteresis 0). A NaN input gives
  `Unknown`, never `Normal`.
- **Markers**: each enabled limit inside the range has a dashed line across the vessel and a triangle on its left;
  the triangle of the limit in force is filled and tagged `HH`, `H`, `L` or `LL`, so the state is not told by colour
  alone. A limit outside the range has no marker while it is not in force; in force, its filled and tagged triangle
  stands at that end of the scale, with a small triangle past it pointing away from the scale (the limit lies beyond
  it). So every limit state other than `Normal` and `Unknown` is visible. The widget only shows and reports the
  limits: acknowledgement and latching stay in the application.
- **Readout**: optional, above the vessel, on an opaque panel in `readoutColor()` (#159). The text is never below
  7 pt; without room the unit goes first, then the number, never the triangle or `---`. `minimumSizeHint()` is
  computed from the font, the logical DPI and the configuration (shape, scale labels, limit tags, readout).
- **No value until the first `setValue()`**: unlike the gauges, which start at their minimum as `Valid`, a new
  `TankDisplay` starts `Invalid` (`value()` and `rawValue()` NaN, the vessel hatched, the readout `---`) with
  `limitState()` `Unknown`, so that a level that was never read is never shown as a level.
- **Range order** (#204): `setMinimum()` and `setMaximum()` give the same range in either order; a bound past the
  other moves it, keeping the span (setting the range, at the top of this page).
- **Value state**: as the other gauges (#151). Out-of-range inputs and ±Inf fill to the end of the scale and the
  readout shows the input after a triangle; a NaN input empties the vessel, hatches it and shows `---`.
- **Colours**: `contentColor`, `vesselColor` (the wall; the empty inside is a dark shade of it in every theme),
  `scaleColor`, `textColor`, `readoutColor`, `limitColor`. The content colour carries no meaning of its own. The
  hatch of an invalid input is derived from the inside, mixed toward white or black (whichever contrasts more) up to
  4.5:1 against it, so it keeps at least 3:1 (WCAG 2.x, graphical objects) for any `vesselColor`. The limit lines
  are aligned to device pixels, so they reach their colour at every device pixel ratio.
- **Contrast is guaranteed only for the hatch**, which the library computes. `contentColor` and `limitColor` are
  drawn on the inside as given: whoever changes `vesselColor` (and so the inside) or these colours must check
  their contrast against the inside (3:1 for graphical objects). For example, with `vesselColor` (235, 235, 235)
  the inside is (59, 59, 59), and the default `limitColor` measures 2.93:1 against it.

## ValveIndicator

<img src="images/valve-indicator-control.png" alt="ValveIndicator" width="160">

Valve symbol that shows the status of a valve and, optionally, its opening (`qiw::ValveIndicator`, #153). An
indicator only: it shows what the application tells it and sends no command.
- **Symbol**: the symbols follow common P&ID practice. `valveType` is `ValveType::Gate` (two triangles tip to tip),
  `Ball` (with a circle at the centre), `Butterfly` (with a line through the centre, the disc) or `Control` (with a
  stem and a diaphragm actuator). `orientation` is `Qt::Horizontal` (flow from left to right, actuator on top) or
  `Qt::Vertical` (flow from the top down, actuator on the right). `pipeStubsVisible` adds a short pipe on both
  sides (off by default).
- **Status**: `status` is told by the shape first, the colour second, so no status depends on colour (#167):
  - `Unknown` (the default of a new widget): the body hatched with diagonal lines, and a `?` tag;
  - `Closed`: the body filled;
  - `Open`: the body outlined, empty;
  - `Transit`: the upstream half of the body filled, and a dashed outline;
  - `Fault`: a cross over the body, and a `FAULT` tag.
- **Opening**: `opening` (0 to 100 %) is shown by an opening bar and a readout under the symbol. A control valve
  always shows them; the other types show them when `openingVisible` is true (false by default). The input is
  classified as for the gauges (#151): `rawOpening` keeps it, `openingState` is its `ValueState`. Out of range or
  ±Inf, the bar stops at the bound and the readout shows the input after a triangle; NaN gives no bar and `---`. A
  new `ValveIndicator` has no opening: it starts `Invalid` until the first `setOpening()`. The readout is on an
  opaque panel in `readoutColor` (#159), never below 7 pt; without room the unit goes first, then the number, never
  the triangle or `---`. `precision` sets its decimals (default 0).
- **Status and opening are independent**: the widget never derives one from the other. It shows, for example, a
  `Closed` status with a 40 % opening if it is told so; keeping them consistent is the application's job.
- **Colours**: `openColor`, `closedColor`, `transitColor`, `faultColor` and `unknownColor` draw the body in each
  status; `outlineColor` the stubs, the marks of the type and the opening bar; `textColor` the status tags;
  `readoutColor` the readout. The default status colours are only a default choice: the conventions for open and
  closed differ between sectors (green for open and red for closed in some, the reverse in others), so pick the
  colours of the plant. The meaning is carried by the shape, never by the colour alone. The library checks the
  contrast of the readout (4.5:1 against its panel) and of the status tags in the gallery styling
  (`tests/tst_ReadoutContrast.cpp`); the status colours are drawn as given, so whoever changes them or the
  background must check their contrast (3:1 for graphical objects). On white the default open, transit and unknown
  colours are below 3:1 (2.10, 1.66 and 2.56:1); the light theme of the gallery uses the same hues, darker:
  (36, 160, 89), (170, 138, 10) and (125, 145, 146).
- **Size**: `minimumSizeHint()` is computed from the font, the logical DPI and the configuration (type,
  orientation, stubs, opening), and follows a change of screen (#177). The status and the opening do not change it.

## AnalysisChart

<img src="images/analysis-chart-review.png" alt="AnalysisChart" width="640">

Offline review of recorded multi-channel data (`qiw::AnalysisChart`). Guide: [analysis_chart.md](analysis_chart.md).
- **Recorded data**: per-channel copies of absolute `std::chrono::nanoseconds` timestamps and `double` values, at
  different or irregular rates; decreasing timestamps are rejected and the previous data kept.
- **Zoom and pan**: wheel zoom around the pointer (Ctrl+wheel for values), drag to pan, box zoom, keyboard navigation,
  double-click or Home to reset.
- **Cursors**: two cursors with nearest-sample readouts (no interpolation), Δt and Δy, in a readout band of up to 6
  channels that is part of the minimum size.
- **Same rules as StripChart**: non-finite values and time gaps break the trace, and M4 decimation draws one bucket
  per device column with dropout columns left blank; a min/max pyramid built by `setChannelData()` (at most 2.125
  bytes per sample on top of the 16 of the data) supplies the buckets.
- **Performance**: the target of #25 (redraw after a zoom or pan step ≤ 16.7 ms for 4 channels × 10 M samples at
  1920 px) is not met; tables, method and cause in the
  [Benchmark Report](benchmarks.md#analysischart-performance-benchmarks).
