/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <QtIndustrialWidgets/qtindustrialwidgets_global.h>
#include <QtWidgets/QWidget>
#include <QtGui/QColor>
#include <memory>

namespace QtIndustrialWidgets {

class IndustrialKnobPrivate;
namespace internal {
class IndustrialKnobTestAccess;
class IndustrialKnobAccessible;
}

/**
 * \class IndustrialKnob
 * \brief Rotary knob for a continuous value or discrete steps.
 *
 * IndustrialKnob provides an interactive rotary control with a metallic face, a knurled grip ring,
 * continuous or discrete indexed stepping, mouse dragging, keyboard controls and, when enabled, the mouse wheel.
 *
 * The background ticks and scale are cached in a pixmap at the device pixel ratio, so a rotation redraws only the
 * moving parts.
 *
 * Input (#182, the rules for controls in docs/widgets.md):
 * - A press never changes the value. A left press on the dial as it is drawn (within the radius of its scale
 *   geometry), on the scale, starts a drag; a press in the gap between the ends of the scale or outside the dial
 *   starts none (#175). The drag is relative: the value moves by the angle the pointer moves around the centre of
 *   the dial from the press. Past an end the value stays there until the pointer comes back on that end, the way
 *   it came or after a full turn (#175). In Continuous mode the drag goes to the step (#244): the nearest of
 *   minimum() + k·step() inside the limits, or of the two ends of that interval; from a value off the step, the
 *   value stays until that point lies on the side the pointer moves to. A readout with fewer digits than step() is a
 *   configuration to avoid.
 * - Keys: the arrows move by step(), PageUp/PageDown by pageStep(), Home/End go to minimum() / maximum().
 * - valueChanged() is emitted at every change of the value: during a drag, at each key step (auto-repeat too),
 *   from setValue() and when setRange() clamps the value. valueCommitted() is emitted once at the end of an
 *   operator action that changed the value: the release of a drag, or the release of a key (for a held key, once,
 *   at the release that is not an auto-repeat); a drag or a held key also ends when the knob loses focus or is
 *   hidden. setValue() never emits valueCommitted(), so an application that writes committed values to a device
 *   and shows the value read back with setValue() gets no write loop. During an action (isOperatorActive(),
 *   operatorActiveChanged()) setValue() is held, so a value read back meanwhile does not move the knob under the
 *   operator: dropped if the action commits, applied at its end if it does not (#241).
 * - Mouse wheel: off by default (setWheelEnabled()); while it is off, wheel events are ignored and reach the parent,
 *   so a scroll area around the knob scrolls. When it is on, it acts only while the knob has focus: each notch (120
 *   units of QWheelEvent::angleDelta(), summed over the events of a high-resolution wheel or a touchpad) is one
 *   step() and commits at once, with valueChanged() and valueCommitted(). The part of a notch not yet reached is
 *   dropped when the knob loses focus.
 * - Read-only (setReadOnly()): mouse, keyboard and wheel input are ignored and reach the parent; the knob can still
 *   take focus and setValue() still works. The knob is not greyed out: a padlock is drawn at the centre of the cap,
 *   in textColor(), on a flat disc of knobColor() that covers the inner end of the pointer (the mark is 45 % of the
 *   cap, at least 12 px). Turning read-only on during a drag or a held key ends that action without a commit (#243),
 *   as a disable does.
 * - Disabled (setEnabled(false) on the knob or a parent, #243): the operator's input, assistive technology included,
 *   is ignored; setValue() still works. A ⊘ is drawn in place of the padlock, and wins over it. A drag or a held key
 *   running ends without a commit: the value goes back to the value at the start of the action, or to the value held
 *   during it, with valueChanged(), then operatorActiveChanged(false). The focus out that Qt sends to a knob being
 *   disabled is part of the disable.
 * - Value limits (setValueLimits()): they bind the operator's input only. A drag, the keys and the wheel never take
 *   the value outside [valueLimitLow(), valueLimitHigh()], and Home/End go to the limits; from a value outside the
 *   limits, input towards them is applied and input that would take the value further out is ignored. setValue()
 *   is bound by the range only, so a value read back from a device outside the limits is shown as it is. On the
 *   scale the parts outside the limits are hatched and each limit has a radial stop mark. In Discrete mode the
 *   operator reaches only the steps inside the limits. The limits are also the properties valueLimitLow and
 *   valueLimitHigh (#246), for Qt Designer and .ui files, each bound with its own setter and reset
 *   (setValueLimitLow(), resetValueLimitLow(), ...); a bound not set follows the range.
 *
 * Focus and accessibility (#183): the knob takes focus with Tab, Shift+Tab and a click, also in read-only, and
 * draws a solid ring in textColor() just outside the grip while it has focus. Its accessible interface has the role
 * QAccessible::Dial, the readout as value text (also when the readout is hidden; "POS n" in Discrete mode), the
 * value, minimum(), maximum(), the step (step() in Continuous mode, the size of a detent in Discrete mode) and the
 * read-only state. Every change of the value sends a QAccessibleValueChangeEvent, and so does every change of the
 * range; setReadOnly() sends a QAccessibleStateChangeEvent. A value set by assistive technology is operator input:
 * bound by the value limits, ignored in read-only and while disabled, committed with valueCommitted(). The knob has no accessible name
 * of its own: set one with setAccessibleName() (or a QLabel buddy). With value limits set, assistive technology sees
 * the minimum and maximum of the scale, not the limits.
 *
 * Non-finite input (#151, #182): the knob is an input control, so it has no value state (see
 * QtIndustrialWidgets::ValueState for the indicators). setValue() rejects NaN and +Inf / -Inf: the value stays
 * unchanged and a warning is printed (qWarning()). setRange() ignores non-finite bounds.
 *
 * Fonts: the texts use the family, weight and style of the widget font (setFont(), style sheets).
 * Their sizes come from the widget geometry, scaled by the ratio between the size of the widget font and
 * that of the application font (#64, rule (b) of #51); minimumSizeHint() makes room for them.
 *
 * \code
 * auto *knob = new IndustrialKnob(parent);
 * knob->setRange(0.0, 100.0);
 * knob->setValue(50.0);
 * knob->setStep(1.0);
 * knob->setUnit("%");
 * knob->setAccessibleName("Throttle"); // #183: the knob has no name of its own
 * \endcode
 */
class QTINDUSTRIALWIDGETS_EXPORT IndustrialKnob : public QWidget
{
    Q_OBJECT

    Q_PROPERTY(double minimum READ minimum WRITE setMinimum NOTIFY rangeChanged)
    Q_PROPERTY(double maximum READ maximum WRITE setMaximum NOTIFY rangeChanged)
    // #246: after minimum and maximum, the order in which Designer writes them and a .ui file applies them
    Q_PROPERTY(double valueLimitLow READ valueLimitLow WRITE setValueLimitLow RESET resetValueLimitLow
                   NOTIFY valueLimitsChanged)
    Q_PROPERTY(double valueLimitHigh READ valueLimitHigh WRITE setValueLimitHigh RESET resetValueLimitHigh
                   NOTIFY valueLimitsChanged)
    Q_PROPERTY(double value READ value WRITE setValue NOTIFY valueChanged)
    Q_PROPERTY(double step READ step WRITE setStep NOTIFY appearanceChanged)
    Q_PROPERTY(double pageStep READ pageStep WRITE setPageStep RESET resetPageStep NOTIFY appearanceChanged)
    Q_PROPERTY(int precision READ precision WRITE setPrecision NOTIFY appearanceChanged)
    Q_PROPERTY(QString unit READ unit WRITE setUnit NOTIFY appearanceChanged)
    Q_PROPERTY(double startAngle READ startAngle WRITE setStartAngle NOTIFY appearanceChanged)
    Q_PROPERTY(double spanAngle READ spanAngle WRITE setSpanAngle NOTIFY appearanceChanged)
    Q_PROPERTY(int majorTicks READ majorTicks WRITE setMajorTicks NOTIFY appearanceChanged)
    Q_PROPERTY(int minorTicks READ minorTicks WRITE setMinorTicks NOTIFY appearanceChanged)
    Q_PROPERTY(KnobMode mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(int discreteSteps READ discreteSteps WRITE setDiscreteSteps NOTIFY appearanceChanged)
    Q_PROPERTY(bool trackVisible READ isTrackVisible WRITE setTrackVisible NOTIFY appearanceChanged)
    Q_PROPERTY(bool valueDisplayVisible READ isValueDisplayVisible WRITE setValueDisplayVisible NOTIFY appearanceChanged)
    Q_PROPERTY(QColor knobColor READ knobColor WRITE setKnobColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor pointerColor READ pointerColor WRITE setPointerColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor scaleColor READ scaleColor WRITE setScaleColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor trackColor READ trackColor WRITE setTrackColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor textColor READ textColor WRITE setTextColor NOTIFY appearanceChanged)
    Q_PROPERTY(bool readOnly READ isReadOnly WRITE setReadOnly NOTIFY readOnlyChanged)
    Q_PROPERTY(bool wheelEnabled READ isWheelEnabled WRITE setWheelEnabled NOTIFY appearanceChanged)
    Q_PROPERTY(bool operatorActive READ isOperatorActive NOTIFY operatorActiveChanged DESIGNABLE false)

public:
    /** \brief Operating mode for the knob adjustment behavior. */
    enum class KnobMode {
        Continuous, ///< Continuous value, as a potentiometer
        Discrete    ///< Stepped indexed selector switch
    };
    Q_ENUM(KnobMode)

    /**
     * \brief Constructs a IndustrialKnob widget with default [0, 100] range.
     * \param parent Optional parent widget.
     */
    explicit IndustrialKnob(QWidget *parent = nullptr);
    ~IndustrialKnob() override;

    /** \brief Returns the minimum dial value. */
    [[nodiscard]] double minimum() const;
    /** \brief Returns the maximum dial value. */
    [[nodiscard]] double maximum() const;
    /** \brief Returns the current rotary value. */
    [[nodiscard]] double value() const;
    /** \brief Returns the increment step size. */
    [[nodiscard]] double step() const;
    /**
     * \brief Returns the large step of PageUp and PageDown (#182).
     *
     * 5 x step() until setPageStep() is called, and again after resetPageStep().
     */
    [[nodiscard]] double pageStep() const;
    /** \brief Returns the decimal display precision. */
    [[nodiscard]] int precision() const;
    /** \brief Returns the measurement unit label. */
    [[nodiscard]] QString unit() const;
    /** \brief Returns the start angle in degrees (default: -135°). */
    [[nodiscard]] double startAngle() const;
    /** \brief Returns the sweep span in degrees (default: 270°). */
    [[nodiscard]] double spanAngle() const;
    /** \brief Returns the major ticks count. */
    [[nodiscard]] int majorTicks() const;
    /** \brief Returns the minor subdivisions count. */
    [[nodiscard]] int minorTicks() const;
    /** \brief Returns the operating mode (Continuous or Discrete). */
    [[nodiscard]] KnobMode mode() const;
    /** \brief Returns the number of discrete detent positions. */
    [[nodiscard]] int discreteSteps() const;
    /** \brief Returns true if the active value arc track is visible. */
    [[nodiscard]] bool isTrackVisible() const;
    /** \brief Returns true if the center numeric readout is displayed. */
    [[nodiscard]] bool isValueDisplayVisible() const;

    /** \brief Returns the knob cap metal color. */
    [[nodiscard]] QColor knobColor() const;
    /** \brief Returns the pointer dot/line indicator color. */
    [[nodiscard]] QColor pointerColor() const;
    /** \brief Returns the scale ticks color. */
    [[nodiscard]] QColor scaleColor() const;
    /** \brief Returns the active progress arc track color. */
    [[nodiscard]] QColor trackColor() const;
    /** \brief Returns the label and numeric text color. */
    [[nodiscard]] QColor textColor() const;

    /** \brief Returns true if the operator's input is ignored (#182). Default: false. */
    [[nodiscard]] bool isReadOnly() const;
    /** \brief Returns true if the mouse wheel steps the value while the knob has focus (#182). Default: false. */
    [[nodiscard]] bool isWheelEnabled() const;
    /**
     * \brief Returns true while an operator action runs: a drag, from the press on the dial to its end, or a held
     * key, from its first press to its end (#241). A wheel notch and a value set by assistive technology are not
     * actions. While it is true, setValue() is held (see setValue()).
     */
    [[nodiscard]] bool isOperatorActive() const;
    /**
     * \brief Returns the low value limit of the operator's input (#182).
     *
     * The limit set with setValueLimits() or setValueLimitLow(), within the range: a limit below minimum() reads
     * minimum(). Not set, minimum().
     */
    [[nodiscard]] double valueLimitLow() const;
    /**
     * \brief Returns the high value limit of the operator's input (#182).
     *
     * The limit set with setValueLimits() or setValueLimitHigh(), within the range: a limit above maximum() reads
     * maximum(). Not set, maximum().
     */
    [[nodiscard]] double valueLimitHigh() const;

    [[nodiscard]] QSize sizeHint() const override;
    /**
     * \brief Returns the smallest supported size.
     *
     * It depends on the configuration: it is computed from the widget font, the range, the precision, the major
     * ticks, the discrete steps, the mode and the start and span angles, and it changes with them (updateGeometry()
     * is called). It also depends on the device pixel ratio, since the labels are measured on the pixels they draw:
     * when the window moves to a monitor of another ratio, updateGeometry() is called at its next repaint.
     * From this size up, the scale labels that are drawn stay inside the widget and out of the value display, the
     * first and last ones are drawn (where they lie on each other at 160 x 180 only the first one is), the widest
     * readout fits the value display at 7 pt, and a third of the pointer stays visible beyond the disc of the
     * read-only and disabled mark (#226). It is never below 80 x 90 and never above 4096 px wide, where the search
     * stops with a warning; sizeHint() is never below it. The height is (9 x width + 7) / 8.
     *
     * Below this size the labels that are drawn still keep their gap, but the last one can be left out or a label can
     * reach the edge of the widget.
     */
    [[nodiscard]] QSize minimumSizeHint() const override;

public Q_SLOTS:
    /**
     * \brief Sets the value, clamped to the range (and to the nearest step in Discrete mode).
     *
     * Emits valueChanged() if the value changes, never valueCommitted(). NaN and +Inf / -Inf are rejected: the value
     * stays unchanged and a warning is printed (#182).
     *
     * During an operator action (isOperatorActive()), the value is held, not applied: the knob stays as the operator
     * has it, with no valueChanged(), and a later call replaces the held value. When the action ends, the held value
     * is dropped if the action emitted valueCommitted(), and applied as by this function if it did not (#241).
     */
    void setValue(double value);
    /** \brief Sets the minimum value. */
    void setMinimum(double min);
    /** \brief Sets the maximum value. */
    void setMaximum(double max);
    /** \brief Sets both minimum and maximum scale bounds. */
    void setRange(double min, double max);
    /** \brief Sets the stepping increment for wheel and arrow keys. */
    void setStep(double step);
    /** \brief Sets the large step of PageUp and PageDown; non-finite and non-positive values are ignored (#182). */
    void setPageStep(double step);
    /** \brief Makes pageStep() 5 x step() again (#182). */
    void resetPageStep();
    /** \brief Sets the decimal display precision. */
    void setPrecision(int precision);
    /** \brief Sets the measurement unit label. */
    void setUnit(const QString &unit);
    /** \brief Sets the start angle in degrees. */
    void setStartAngle(double angle);
    /** \brief Sets the sweep span angle in degrees. */
    void setSpanAngle(double span);
    /** \brief Sets the number of major graduation intervals. */
    void setMajorTicks(int count);
    /** \brief Sets the number of minor subdivisions between major intervals. */
    void setMinorTicks(int count);
    /** \brief Sets continuous or discrete operation mode. */
    void setMode(KnobMode mode);
    /** \brief Sets the number of discrete steps (when mode is Discrete). */
    void setDiscreteSteps(int steps);
    /** \brief Toggles visibility of the progress arc track. */
    void setTrackVisible(bool visible);
    /** \brief Toggles visibility of the center digital readout. */
    void setValueDisplayVisible(bool visible);

    /** \brief Sets the rotary knob body color. */
    void setKnobColor(const QColor &color);
    /** \brief Sets the pointer dot/line indicator color. */
    void setPointerColor(const QColor &color);
    /** \brief Sets the scale tick marks color. */
    void setScaleColor(const QColor &color);
    /** \brief Sets the progress arc track color. */
    void setTrackColor(const QColor &color);
    /** \brief Sets the text labels color. */
    void setTextColor(const QColor &color);

    /**
     * \brief Ignores the operator's input while \a readOnly is true (#182).
     *
     * Mouse, keyboard and wheel events are ignored and reach the parent; focus and setValue() still work. A drag or a
     * held key running when read-only is turned on ends without a commit (#243): the value goes back to the value at
     * the start of the action, or to the value held during it. Emits readOnlyChanged() if the state changes.
     */
    void setReadOnly(bool readOnly);
    /** \brief Lets the mouse wheel step the value while the knob has focus (#182); off by default. */
    void setWheelEnabled(bool enabled);
    /**
     * \brief Sets the limits of the operator's input (#182).
     *
     * Non-finite limits and \a low >= \a high are ignored. The limits are kept as given and read within the range
     * (valueLimitLow(), valueLimitHigh()), so they apply again in full when the range grows back. The value is not
     * changed: setValue() is bound by the range only. Emits valueLimitsChanged() if the limits read change.
     */
    void setValueLimits(double low, double high);
    /** \brief Removes the value limits: they are the range again (#182). Emits valueLimitsChanged() if they change. */
    void clearValueLimits();
    /**
     * \brief Sets the low value limit alone (#246), as the property valueLimitLow does.
     *
     * A high limit not set stays not set: it reads maximum() and follows the range, whatever \a low. A high limit
     * set, at or below \a low, moves to \a low plus the previous span (with minimum() for a low limit not set), so
     * that the order of the two calls does not matter: limits 20–40, then setValueLimitLow(60), give 60–80.
     * When that span is not positive (the high limit kept below a minimum that went up), the high limit goes to
     * \a low, so the limits are never inverted. Non-finite values are ignored. The limit is kept as given and read
     * within the range, so valueLimitLow() gives back \a low when it is inside the range.
     * Emits valueLimitsChanged() if the limits read change.
     */
    void setValueLimitLow(double low);
    /** \brief Sets the high value limit alone (#246): the rule of setValueLimitLow() the other way round. */
    void setValueLimitHigh(double high);
    /**
     * \brief Clears the low value limit only (#246, the RESET of the property): it reads minimum() and follows the
     * range; the high limit keeps its state. Emits valueLimitsChanged() if the limits read change.
     */
    void resetValueLimitLow();
    /** \brief Clears the high value limit only (#246): it reads maximum(); see resetValueLimitLow(). */
    void resetValueLimitHigh();

Q_SIGNALS:
    /** \brief Emitted at every change of the value, from the operator or from the application. */
    void valueChanged(double value);
    /**
     * \brief Emitted once at the end of an operator action that changed the value: the release of a drag or of a
     * key, or the loss of focus or a hide during one (#182). Never emitted by setValue().
     */
    void valueCommitted(double value);
    /** \brief Emitted when the scale range changes. */
    void rangeChanged(double min, double max);
    /** \brief Emitted when isReadOnly() changes (#182). */
    void readOnlyChanged(bool readOnly);
    /**
     * \brief Emitted when isOperatorActive() changes (#241): true at the start of an action, before its first
     * valueChanged(); false at its end, after valueCommitted() or the held value of setValue().
     */
    void operatorActiveChanged(bool active);
    /**
     * \brief Emitted when valueLimitLow() or valueLimitHigh() change (#182): from setValueLimits(),
     * clearValueLimits(), the setter or reset of one bound (#246), or a range change that moves the limits read.
     */
    void valueLimitsChanged(double low, double high);
    /** \brief Emitted when the knob mode changes. */
    void modeChanged(KnobMode mode);
    /** \brief Emitted when visual styling properties change. */
    void appearanceChanged();

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void hideEvent(QHideEvent *event) override;

private:
    void invalidateCache();
    void renderStaticScale(const QSize &size);
    [[nodiscard]] double valueToAngle(double val) const;
    [[nodiscard]] double angleToValue(double angle) const;
    void updateValueFromPoint(const QPointF &pos);

    std::unique_ptr<IndustrialKnobPrivate> d_ptr;
    Q_DECLARE_PRIVATE(IndustrialKnob)
    friend class internal::IndustrialKnobTestAccess; // test-only access; defined in src/internal/, not installed
    friend class internal::IndustrialKnobAccessible; // accessible interface (#183); defined in src/internal/, not installed
};

} // namespace QtIndustrialWidgets
