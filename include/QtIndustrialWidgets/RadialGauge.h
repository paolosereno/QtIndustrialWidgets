/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <QtIndustrialWidgets/qtindustrialwidgets_global.h>
#include <QtIndustrialWidgets/ValueState.h>
#include <QtWidgets/QWidget>
#include <memory>
#include <QtGui/QColor>
#include <QtGui/QPixmap>

namespace QtIndustrialWidgets {

class RadialGaugePrivate;
namespace internal {
class RadialGaugeTestAccess;
}

/**
 * \class RadialGauge
 * \brief Circular dial gauge with a needle, threshold bands and a digital readout.
 *
 * RadialGauge draws a circular dial with an antialiased needle, a configurable angular span (270° by
 * default, 180° for a half circle, etc.), major and minor graduation ticks, warning and error arc bands,
 * and a digital readout pod.
 *
 * The digital readout pod sits below the pivot and is sized from the scale labels: it is narrowed so that it
 * does not cover any scale label, and the value font shrinks to fit the widest value of the range (minimum or
 * maximum at the current precision) down to the size of the scale labels (8 px at least). The pod is placed
 * either at its usual height or lower, below the end-of-arc labels, whichever allows the larger value font
 * (the usual height on a tie). The value has precedence over the labels: if it does not fit even at that size,
 * the pod grows to hold the whole value and may then cover part of a label. The value is never clipped or
 * abbreviated. The scale radius and the scale label font do not depend on the pod.
 *
 * Every major tick is drawn, but only every k-th scale label: k is the smallest divisor of majorTicks for
 * which the drawn labels keep max(4 px, half the label font height) between each other; the first and last
 * labels are always drawn. On a span of 360° or more the maximum lies on the minimum: there the label of the
 * minimum is drawn and that of the maximum is not.
 *
 * Value state (valueState(), #151): the last input is kept unclamped (rawValue()) and classified against the
 * range; a range change classifies it again. Before the first setValue() there is no input: the initial value
 * (0) follows the range, clamped to it at each range change, and the state stays \c Valid.
 *
 * Before the first setValue() the gauge reports valueState() \c Valid, no valueStateChanged(), and value() ==
 * rawValue() == 0 clamped to the range: the minimum for a range from 0 up (the default 0–100, or 10–100), 0
 * for a range across 0, the maximum for a range below 0 (as before #151). The readout shows that value.
 * - \c Valid: the needle and the readout show the value.
 * - \c Overrange / \c Underrange (a finite input outside the range, or ±Inf): the needle rests at the stop and
 *   value() is the bound. The readout shows the input itself (e.g. 8350 on a 0–8000 scale), or ">max" / "<min"
 *   for ±Inf, preceded by a triangle pointing up (above the range) or down (below it), painted as a shape (it does
 *   not depend on the fonts installed), so that the state is not told by colour alone. The text is made
 *   smaller, if needed, to fit the pod of the valid values.
 * - \c Invalid (NaN): the needle is not drawn, the readout shows "---" and value() is NaN; the last valid
 *   value is never shown. warningExceeded() and errorExceeded() are not emitted for an invalid input; use
 *   valueStateChanged() to detect it.
 *
 * The dial scale, graduation ticks, numbers, and threshold bands are rendered into a QPixmap at the device pixel ratio
 * that is rebuilt only when geometry or visual properties change; a value change redraws only the needle and the readout.
 *
 * Fonts: the texts use the family, weight and style of the widget font (setFont(), style sheets). Their sizes come
 * from the widget geometry, times the ratio of the widget font to the application font (#64): with a larger font the
 * texts grow where the layout has room for them, and none is smaller than with the application font at the same size.
 *
 * \code
 * auto *gauge = new RadialGauge(parent);
 * gauge->setRange(0.0, 100.0);
 * gauge->setValue(42.5);
 * gauge->setUnit("bar");
 * gauge->setWarningThreshold(70.0);
 * gauge->setErrorThreshold(85.0);
 * \endcode
 */
class QTINDUSTRIALWIDGETS_EXPORT RadialGauge : public QWidget
{
    Q_OBJECT

    Q_PROPERTY(double minimum READ minimum WRITE setMinimum NOTIFY rangeChanged)
    Q_PROPERTY(double maximum READ maximum WRITE setMaximum NOTIFY rangeChanged)
    Q_PROPERTY(double value READ value WRITE setValue NOTIFY valueChanged)
    Q_PROPERTY(int precision READ precision WRITE setPrecision NOTIFY appearanceChanged)
    Q_PROPERTY(QString unit READ unit WRITE setUnit NOTIFY appearanceChanged)
    Q_PROPERTY(double startAngle READ startAngle WRITE setStartAngle NOTIFY appearanceChanged)
    Q_PROPERTY(double spanAngle READ spanAngle WRITE setSpanAngle NOTIFY appearanceChanged)
    Q_PROPERTY(int majorTicks READ majorTicks WRITE setMajorTicks NOTIFY appearanceChanged)
    Q_PROPERTY(int minorTicks READ minorTicks WRITE setMinorTicks NOTIFY appearanceChanged)
    Q_PROPERTY(double warningThreshold READ warningThreshold WRITE setWarningThreshold NOTIFY thresholdChanged)
    Q_PROPERTY(double errorThreshold READ errorThreshold WRITE setErrorThreshold NOTIFY thresholdChanged)
    Q_PROPERTY(bool thresholdBandsVisible READ thresholdBandsVisible WRITE setThresholdBandsVisible NOTIFY appearanceChanged)
    Q_PROPERTY(bool digitalDisplayVisible READ digitalDisplayVisible WRITE setDigitalDisplayVisible NOTIFY appearanceChanged)
    Q_PROPERTY(QColor needleColor READ needleColor WRITE setNeedleColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor normalColor READ normalColor WRITE setNormalColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor warningColor READ warningColor WRITE setWarningColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor errorColor READ errorColor WRITE setErrorColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor dialColor READ dialColor WRITE setDialColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor scaleColor READ scaleColor WRITE setScaleColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor textColor READ textColor WRITE setTextColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor readoutColor READ readoutColor WRITE setReadoutColor NOTIFY appearanceChanged)
    Q_PROPERTY(QColor bezelColor READ bezelColor WRITE setBezelColor NOTIFY appearanceChanged)
    Q_PROPERTY(double rawValue READ rawValue)
    Q_PROPERTY(QtIndustrialWidgets::ValueState valueState READ valueState NOTIFY valueStateChanged)

public:
    /**
     * \brief Constructs a RadialGauge widget with the default appearance.
     * \param parent Optional parent widget.
     */
    explicit RadialGauge(QWidget *parent = nullptr);
    ~RadialGauge() override;

    /** \brief Returns the minimum scale value. */
    [[nodiscard]] double minimum() const;
    /** \brief Returns the maximum scale value. */
    [[nodiscard]] double maximum() const;
    /**
     * \brief Returns the indicated value: the last input clamped to [minimum(), maximum()], or NaN when
     * valueState() is \c Invalid.
     */
    [[nodiscard]] double value() const;
    /**
     * \brief Returns the last input passed to setValue(), unclamped (may be ±Inf or NaN): the number the
     * readout shows for a finite input. Before the first setValue(), the initial value clamped to the range.
     *
     * Not notified separately: valueChanged() reports changes of value(), valueStateChanged() of the state.
     */
    [[nodiscard]] double rawValue() const;
    /**
     * \brief Returns the classification of rawValue() against the current range; \c Valid before the first
     * setValue().
     */
    [[nodiscard]] ValueState valueState() const;
    /** \brief Returns the decimal precision for the digital readout display. */
    [[nodiscard]] int precision() const;
    /** \brief Returns the measurement unit label (e.g. "bar", "PSI", "RPM"). */
    [[nodiscard]] QString unit() const;
    /** \brief Returns the starting angle in degrees (default: -135°). */
    [[nodiscard]] double startAngle() const;
    /** \brief Returns the total angular sweep span in degrees (default: 270°). */
    [[nodiscard]] double spanAngle() const;
    /** \brief Returns the number of major graduation intervals. */
    [[nodiscard]] int majorTicks() const;
    /** \brief Returns the number of minor subdivisions per major tick interval. */
    [[nodiscard]] int minorTicks() const;
    /** \brief Returns the warning threshold value. */
    [[nodiscard]] double warningThreshold() const;
    /** \brief Returns the error threshold value. */
    [[nodiscard]] double errorThreshold() const;
    /** \brief Returns true if colored arc threshold bands are displayed. */
    [[nodiscard]] bool thresholdBandsVisible() const;
    /** \brief Returns true if the digital readout pod is displayed. */
    [[nodiscard]] bool digitalDisplayVisible() const;

    /** \brief Returns the needle pointer color. */
    [[nodiscard]] QColor needleColor() const;
    /** \brief Returns the normal operating arc band color. */
    [[nodiscard]] QColor normalColor() const;
    /** \brief Returns the warning arc band color. */
    [[nodiscard]] QColor warningColor() const;
    /** \brief Returns the critical error arc band color. */
    [[nodiscard]] QColor errorColor() const;
    /** \brief Returns the dial face background color. */
    [[nodiscard]] QColor dialColor() const;
    /** \brief Returns the graduation tick marks color. */
    [[nodiscard]] QColor scaleColor() const;
    /** \brief Returns the numeric label font color. */
    [[nodiscard]] QColor textColor() const;
    /**
     * \brief Returns the colour of the digital readout in the normal zone and of "---" (#159).
     *
     * Independent of textColor(), since the readout pod is dark in every theme. Default QColor(245, 246, 250).
     */
    [[nodiscard]] QColor readoutColor() const;
    /** \brief Returns the outer rim bezel color. */
    [[nodiscard]] QColor bezelColor() const;

    [[nodiscard]] QSize sizeHint() const override;
    /**
     * \brief Returns the smallest size that keeps the scale and the state indicator readable (#60).
     *
     * It depends on the configuration: it is computed from the widget font, the range, the precision, the
     * major ticks, the start and span angles, the unit and the visibility of the digital display, and it changes
     * with them (updateGeometry() is called). From this size up, the state indicator ("---", the triangle) is
     * drawn at 7 pt or more without touching the scale, and the first and last scale labels are drawn,
     * except that on a span where they lie on each other only the first one is. Every scale label drawn keeps a gap of
     * max(2 px, 2 % of the dial radius) from the inner end of the major ticks and from the pivot cap (#290). With a
     * larger widget font it is computed with the larger texts, and can be smaller or larger (#64). It is
     * never below 90 x 90 and
     * never above sizeHint(): when the widest scales cannot keep both ends even there, the result is sizeHint().
     *
     * Below this size the display overlaps nothing, and what has no room is left out: the labels the pod would cut,
     * then the unit, then the number. The state indicator is never left out. The value has precedence over the
     * labels, the first and last included (#43): below this size a number can take the place of an end label.
     * Without an indicator to show, a valid value with no room leaves the pod empty. Below this size a scale label
     * can come nearer the ticks or the pivot than the gap.
     */
    [[nodiscard]] QSize minimumSizeHint() const override;

public Q_SLOTS:
    /**
     * \brief Sets the input value.
     *
     * The input is stored unclamped (rawValue()) and classified against the range (valueState()); value()
     * is the input clamped to the range, or NaN for a NaN input. Entering the \c Invalid state emits
     * valueChanged() once with NaN; a repeated NaN emits nothing.
     */
    void setValue(double value);
    /** \brief Sets the minimum scale value. */
    void setMinimum(double min);
    /** \brief Sets the maximum scale value. */
    void setMaximum(double max);
    /** \brief Sets both the minimum and maximum scale range; the last input is classified again. */
    void setRange(double min, double max);
    /** \brief Sets the decimal precision for digital display readout. */
    void setPrecision(int precision);
    /** \brief Sets the measurement unit label string. */
    void setUnit(const QString &unit);
    /** \brief Sets the starting angle in degrees. */
    void setStartAngle(double angle);
    /** \brief Sets the total sweep span in degrees. */
    void setSpanAngle(double span);
    /** \brief Sets the number of major graduation intervals. */
    void setMajorTicks(int count);
    /** \brief Sets the number of minor subdivisions between major intervals. */
    void setMinorTicks(int count);
    /** \brief Sets the warning threshold value. */
    void setWarningThreshold(double threshold);
    /** \brief Sets the critical error threshold value. */
    void setErrorThreshold(double threshold);
    /** \brief Toggles visibility of the colored threshold arc bands. */
    void setThresholdBandsVisible(bool visible);
    /** \brief Toggles visibility of the digital readout box (see the class description for its layout). */
    void setDigitalDisplayVisible(bool visible);

    /** \brief Sets the needle pointer color. */
    void setNeedleColor(const QColor &color);
    /** \brief Sets the normal operating zone color. */
    void setNormalColor(const QColor &color);
    /** \brief Sets the warning zone color. */
    void setWarningColor(const QColor &color);
    /** \brief Sets the critical error zone color. */
    void setErrorColor(const QColor &color);
    /** \brief Sets the dial face background color. */
    void setDialColor(const QColor &color);
    /** \brief Sets the graduation scale marks color. */
    void setScaleColor(const QColor &color);
    /** \brief Sets the numeric text labels color. */
    void setTextColor(const QColor &color);
    /** \brief Sets the colour of the digital readout in the normal zone and of "---" (#159). */
    void setReadoutColor(const QColor &color);
    /** \brief Sets the outer rim bezel color. */
    void setBezelColor(const QColor &color);

Q_SIGNALS:
    /** \brief Emitted when the indicated value changes. */
    void valueChanged(double value);
    /** \brief Emitted when the scale range changes. */
    void rangeChanged(double min, double max);
    /** \brief Emitted when warning or error thresholds change. */
    void thresholdChanged(double warning, double error);
    /**
     * \brief Emitted when the indicated value enters or leaves the warning zone.
     *
     * Not emitted for an invalid (NaN) input: the zone state of the last valid value is kept. Use
     * valueStateChanged() to detect an invalid input.
     */
    void warningExceeded(bool exceeded);
    /**
     * \brief Emitted when the indicated value enters or leaves the critical error zone.
     *
     * Not emitted for an invalid (NaN) input: the zone state of the last valid value is kept. Use
     * valueStateChanged() to detect an invalid input.
     */
    void errorExceeded(bool exceeded);
    /** \brief Emitted when visual appearance properties change. */
    void appearanceChanged();
    /** \brief Emitted when valueState() changes, after valueChanged() when both change. */
    void valueStateChanged(QtIndustrialWidgets::ValueState state);

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    void invalidateCache();
    void renderStaticScale(const QSize &size);
    double valueToAngle(double val) const;

    std::unique_ptr<RadialGaugePrivate> d_ptr;
    Q_DECLARE_PRIVATE(RadialGauge)
    friend class internal::RadialGaugeTestAccess; // test-only access; defined in src/internal/, not installed
};

} // namespace QtIndustrialWidgets
