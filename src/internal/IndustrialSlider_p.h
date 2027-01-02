/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Private state of IndustrialSlider (d-pointer), #180. Internal: never installed.

#include <QtIndustrialWidgets/IndustrialSlider.h>
#include "internal/StepGrid.h"

#include "internal/PanelFonts.h"
#include "internal/IndustrialSliderLayout.h"
#include "internal/LimitBounds.h"

#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QAccessible>
#include <QtGui/QColor>
#include <QtGui/QFont>

#include <algorithm>
#include <functional>
#include <limits>

namespace QtIndustrialWidgets {

class IndustrialSliderPrivate
{
public:
    Qt::Orientation m_orientation{Qt::Horizontal};
    double m_minimum{0.0};
    double m_maximum{100.0};
    double m_setpoint{0.0};
    bool m_hasFeedback{false};
    double m_feedback{std::numeric_limits<double>::quiet_NaN()};    // m_rawFeedback clamped to the range
    double m_rawFeedback{std::numeric_limits<double>::quiet_NaN()}; // Last input, unclamped (#151)
    ValueState m_feedbackState{ValueState::Invalid};
    double m_deviationThreshold{0.0};
    IndustrialSlider::DeviationState m_deviationState{IndustrialSlider::DeviationState::Off};
    int m_precision{1};
    QString m_unit{QStringLiteral("%")};
    int m_majorTicks{5};
    int m_minorTicks{4};
    double m_warningThreshold{std::numeric_limits<double>::quiet_NaN()};
    double m_errorThreshold{std::numeric_limits<double>::quiet_NaN()};
    bool m_readoutVisible{true};
    bool m_feedbackReadoutVisible{true};
    QColor m_handleColor{QColor(0, 188, 212)};
    QColor m_feedbackColor{QColor(255, 159, 67)};
    QColor m_trackColor{QColor(30, 36, 45)};
    QColor m_scaleColor{QColor(200, 208, 218)};
    QColor m_textColor{QColor(240, 244, 248)};
    QColor m_readoutColor{QColor(240, 244, 248)};
    QColor m_normalColor{QColor(46, 204, 113)};
    QColor m_warningColor{QColor(241, 196, 15)};
    QColor m_errorColor{QColor(231, 76, 60)};
    // Logical DPI of the last minimumSizeHint() (0: none since the last updateGeometry()), #177
    mutable double m_minimumDpi{0.0};
    // Minimum width of a readout panel used by the last minimumSizeHint(), read by the tests
    mutable double m_minimumPodWidth{0.0};

    // #180 part 2, the rules of #182: steps, read-only, wheel, setpoint limits
    double m_step{1.0};
    double m_pageStep{0.0}; // pageStep() once set; until then 5 x m_step
    bool m_pageStepSet{false};
    bool m_readOnly{false};
    bool m_wheelEnabled{false};
    int m_wheelRemainder{0}; // angleDelta() summed towards the next notch (120); dropped at focus out
    internal::LimitBounds m_limits; // Each bound as set (#246); read within the range
    // An operator action (a drag or a key) runs from its start to its end, where setpointCommitted() is emitted
    bool m_dragging{false};
    double m_dragStartAlong{0.0}; // Along coordinate of the anchor of the drag: the press, or the last move (#241)
    double m_dragLastAlong{0.0};  // Along coordinate of the last press or move
    internal::SliderLayout m_dragLayout; // The layout at the press, used for the whole drag
    double m_dragStartSetpoint{0.0};     // The setpoint at the anchor of the drag
    bool m_keyAction{false};
    int m_actionKey{0}; // The key whose release that is not an auto-repeat ends the key action
    double m_actionStartSetpoint{0.0}; // The setpoint at the start of the action, drag or key: the commit compares it
    // #241: a setSetpoint() from the application during an action, as given (finite); clamped when it is applied
    bool m_heldSet{false};
    double m_held{0.0};

    // What the last paint drew, read by the tests (IndustrialSliderTestAccess)
    internal::SliderLayout m_lastLayout;
    QString m_lastSetpointReadout; // The texts of the setpoint panel, in order, joined by spaces; empty: not drawn
    QString m_lastFeedbackReadout; // The same for the feedback panel; "Δ" and "?" stand for the deviation marks
    int m_lastReadoutPx{0};        // Pixel size of the setpoint readout as drawn
    int m_lastFeedbackReadoutPx{0}; // Pixel size of the feedback readout as drawn
    QRectF m_lastFocusRing;          // The focus ring drawn (its centre line); empty: not drawn

    struct Changes {
        bool setpoint{false};
        bool feedback{false};
        bool feedbackState{false};
        bool deviation{false};
    };

    // Recomputes the setpoint clamp, the feedback value and state and the deviation state. Emits nothing.
    Changes apply();
    // Emits the signals of \a changes, in the documented order
    void emitChanges(IndustrialSlider *q, const Changes &changes) const;

    [[nodiscard]] IndustrialSlider::DeviationState evaluateDeviation() const;

    // The setpoint limits as read: those set, within the range; a bound not set, the end of the range (#246)
    [[nodiscard]] double limitLow() const { return m_limits.readLow(m_minimum, m_maximum); }
    [[nodiscard]] double limitHigh() const { return m_limits.readHigh(m_minimum, m_maximum); }
    // #246: applies \a change to the limits; true if the limits as read change (then the caller emits the signal)
    template <typename Change>
    bool changeLimits(Change &&change)
    {
        const double lowBefore = limitLow();
        const double highBefore = limitHigh();
        change(m_limits);
        return limitLow() != lowBefore || limitHigh() != highBefore;
    }
    // Where operator input that asks for \a proposed takes the setpoint (#182): inside the limits; from a setpoint
    // outside them (set with setSetpoint()), only towards them: the interval allowed is the limits widened to the
    // setpoint, so input further out leaves it where it is
    [[nodiscard]] double operatorTarget(double proposed) const
    {
        const double low = std::min(limitLow(), m_setpoint);
        const double high = std::max(limitHigh(), m_setpoint);
        return std::clamp(proposed, low, high);
    }
    // #204: where assistive technology that asks for \a proposed takes the setpoint: operatorTarget(), then the nearest
    // point of the step grid or end of the interval allowed (internal::valueOnTheStep()), as a drag (#244)
    [[nodiscard]] double accessibleTarget(double proposed) const
    {
        return internal::valueOnTheStep(operatorTarget(proposed), m_minimum, m_step, std::min(limitLow(), m_setpoint),
                                        std::max(limitHigh(), m_setpoint));
    }
    // Ends the drag or the key action that is running, if any, and emits setpointCommitted() if the setpoint is not
    // the one it started from
    void endAction(IndustrialSlider *q);
    // #243: the application ends the action (disabled, setReadOnly(true)): no commit. The setpoint goes back to where
    // the action started, or to the setpoint held during it (#241), with setpointChanged() if it changes; then
    // operatorActiveChanged(false). isOperatorActive() is already false in the slots of these signals
    void cancelAction(IndustrialSlider *q);
    // #241: a drag or a held key is running
    [[nodiscard]] bool operatorActive() const { return m_dragging || m_keyAction; }
    // #182, #241: an action starts; the caller has set m_dragging or m_keyAction
    void startAction(IndustrialSlider *q);
    // #241: the setpoint set, clamped to the range, with its signals and the accessibility event if it changes.
    // Operator input comes here directly; setSetpoint() from the application comes here when no action runs
    void applySetpoint(IndustrialSlider *q, double setpoint);
    [[nodiscard]] QStringList majorLabelTexts() const;

    // #183: every accessibility event of the slider goes through here. The observer is set by tests only
    // (IndustrialSliderTestAccess): under QT_QPA_PLATFORM=offscreen Qt drops the events before any update handler
    std::function<void(QAccessibleEvent *)> m_accessibleObserver;
    void sendAccessible(QAccessibleEvent *event) const
    {
        if (m_accessibleObserver) {
            m_accessibleObserver(event);
        }
        QAccessible::updateAccessibility(event); // Nothing while no assistive technology is active (#214)
    }
    // #183: the setpoint, or the range around it, changed
    void notifySetpoint(IndustrialSlider *q) const
    {
        QAccessibleValueChangeEvent event(q, m_setpoint);
        sendAccessible(&event);
    }
    // #183, #240: the deviation state, the feedback state or the presence of a feedback changed while the setpoint did
    // not (setSetpoint() and setRange() send their own event). QAccessible::State has no flag for them, so this is one
    // value-change event with the setpoint: the value text, which tells the position and the deviation, changed. A
    // new position in the same state sends none
    void notifyFeedback(IndustrialSlider *q, const Changes &changes, bool presenceChanged) const
    {
        if (changes.deviation || changes.feedbackState || presenceChanged) {
            notifySetpoint(q);
        }
    }
    // #183: the read-only state changed
    void notifyReadOnly(IndustrialSlider *q) const
    {
        QAccessible::State changed;
        changed.readOnly = true;
        QAccessibleStateChangeEvent event(q, changed);
        sendAccessible(&event);
    }

    // Fonts of a widget font at a logical DPI
    using Fonts = internal::PanelFonts;

    static Fonts fontsFor(const QFont &widgetFont, const QPaintDevice *device);

    // \a disabled: the slider is disabled (#243), so the setpoint panel holds the ⊘
    [[nodiscard]] internal::SliderLayoutInput layoutInput(double w, double h, const Fonts &fonts, bool disabled) const;
};

} // namespace QtIndustrialWidgets
