/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Private state of IndustrialKnob, in a header of its own so that IndustrialKnobTestAccess can read it (#177).
// Internal: never installed.

#include <QtIndustrialWidgets/IndustrialKnob.h>

#include "FontScale.h"
#include "LimitBounds.h"
#include "NumberFormat.h"
#include "RadialGaugeLayout.h"
#include "StepGrid.h"
#include "TextMetricsTable.h"

#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QSize>
#include <QtCore/QSizeF>
#include <QtCore/QString>
#include <QtCore/QtGlobal>
#include <QtGui/QAccessible>
#include <QtGui/QColor>
#include <QtGui/QFont>
#include <QtGui/QPixmap>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace QtIndustrialWidgets {

class IndustrialKnobPrivate {
public:
    double m_minimum{0.0};
    double m_maximum{100.0};
    double m_value{25.0};
    double m_step{1.0};
    int m_precision{0};
    QString m_unit{QStringLiteral("%")};

    double m_startAngle{-135.0};
    double m_spanAngle{270.0};
    int m_majorTicks{10};
    int m_minorTicks{3};

    IndustrialKnob::KnobMode m_mode{IndustrialKnob::KnobMode::Continuous};
    int m_discreteSteps{5};
    bool m_trackVisible{true};
    bool m_valueDisplayVisible{true};

    QColor m_knobColor{QColor(42, 48, 60)};
    QColor m_pointerColor{QColor(0, 229, 255)};
    QColor m_scaleColor{QColor(190, 200, 215)};
    QColor m_trackColor{QColor(0, 229, 255)};
    QColor m_textColor{QColor(240, 244, 250)};

    QPixmap m_cachePixmap;
    bool m_cacheDirty{true};
    int m_cacheDpi{0}; // #64: the logical DPI the cache was drawn at (the pod is as wide as the readout at 7 pt)
    double m_cacheFontScale{0.0}; // #64: the font scale the cache was drawn at

    double m_pageStep{0.0};      // pageStep() once set; until then 5 x m_step (#182)
    bool m_pageStepSet{false};

    bool m_isDragging{false};
    QPointF m_lastMousePos;
    // Angle of the value during a relative drag (#182), in degrees from the start of the scale. Not wrapped: out of
    // [0, span] it has gone past an end, and the value stays there (#175)
    double m_dragAngle{0.0};
    double m_lastPointerAngle{0.0}; // Pointer at the last press or move, in [0, 360) from the start of the scale

    // #182: an operator action (a drag or a key) runs from its start to its end, where valueCommitted() is emitted
    // if the value is not the one it started from
    bool m_keyAction{false};
    int m_actionKey{0};           // The key whose release that is not an auto-repeat ends the key action
    double m_actionStartValue{0.0};
    // #241: a setValue() from the application during an action, as given (finite); clamped when it is applied
    bool m_heldSet{false};
    double m_held{0.0};

    // #182, PR 2: read-only, mouse wheel and value limits
    bool m_readOnly{false};
    bool m_wheelEnabled{false};
    int m_wheelRemainder{0};      // angleDelta() summed towards the next notch (120); dropped at focus out
    internal::LimitBounds m_limits; // Each bound as set (#246); read within the range
    int m_minimumWidth{0};   // minimumSizeHint().width(), computed when asked for; 0: to compute
    double m_minimumWidthDpr{0.0};
    int m_minimumWidthDpi{0}; // #226: the readout floor of 7 pt depends on the logical DPI
    double m_minimumWidthFontScale{0.0}; // #64: the text sizes follow the widget font
    // #170: ink of each label text at each font size, measured on a raster. Kept across resizes and changes of the
    // scale and never measured by a repaint of the same scale: dropped when the font or the DPR changes
    // #226: with the ink, the shift of the label text to the right that keeps the letter spacing after its last
    // character out of the centring (labelShift()); the ink is that of the shifted text, around the centre of the box
    struct LabelInk {
        internal::TextInkBox ink;
        double shift{0.0};
    };
    mutable std::map<std::pair<QString, int>, LabelInk> m_labelInk;
    // #226: labelBoxWidth() of each label text at each font size, with letter spacing only (without it the width is
    // boundingRect()); dropped with m_labelInk
    mutable std::map<std::pair<QString, int>, double> m_labelBoxWidths;
    mutable double m_labelInkDpr{0.0};
    mutable quint64 m_labelInkMeasures{0}; // Calls of measureCenteredTextInk(), for IndustrialKnobTestAccess (#177)

    // Scale at the current configuration: the same for the static scale, the paint and the mouse (#170)
    struct ScaleLayout {
        internal::KnobScaleGeometry geometry;
        QFont font;
        std::vector<QString> texts;
        std::vector<double> angles; // Of each label, in degrees (0 = 12 o'clock, clockwise)
        std::vector<internal::LayoutRect> boxes;
        std::vector<internal::LayoutRect> ink; // Where each label really draws, for the edge of the widget
        std::vector<double> shifts;            // labelShift() of each label, where paintEvent() draws its text
        internal::RadialScaleLabels labels;
        QRectF pod;          // The value pod at this size (#226), drawn when the value display is visible
        int readoutPixelSize{0}; // Pixel size of the readout font at this size (#226)
    };
    ScaleLayout m_scale;
    QSize m_scaleSize;   // Size m_scale was computed for
    double m_scaleDpr{0.0};
    int m_scaleDpi{0};
    double m_scaleFontScale{0.0}; // #64
    bool m_scaleValid{false};

    static constexpr int kMinimumWidth = 80; // minimumSizeHint() never goes below 80 x 90
    // The value pod (#159, #226): kPodBottomGap above the bottom edge, with a kPodPen border. kPodHeight high for the
    // largest readout of the application font; higher for a larger one (#64, podHeightFor())
    static constexpr double kPodHeight = 22.0;
    static constexpr double kPodBottomGap = 2.0;
    static constexpr double kPodPen = 1.0;
    // The readout font, times the font scale (#64), down to 7 pt where the pod is too narrow (#226)
    static constexpr int kReadoutPixelSize = 11;
    static constexpr int kPreferredWidth = 160;  // sizeHint(): 160 x 180, or minimumSizeHint() where larger (#226)
    static constexpr int kSearchLimit = 4096;    // #226: the search of the minimum goes no further
    // #226: 0.65 of the width, at least 50 px, at most \a cap (podCap()); #64: \a podHeight high (podHeightFor())
    static QRectF podRect(double width, double height, double cap, double podHeight)
    {
        const double podWidth = std::clamp(width * 0.65, 50.0, cap);
        return QRectF((width - podWidth) * 0.5, height - podHeight - kPodBottomGap, podWidth, podHeight);
    }
    // #64: the height of the pod for a readout at a pixel size. The pod keeps the proportions it has for the largest
    // readout of the application font (kReadoutPixelSize, or 7 pt where that is larger), kPodHeight high: its height
    // grows with the line height of the readout font, rounded up to a whole px, never below kPodHeight
    static double podHeightFor(const QFont &widgetFont, int pixelSize, int dpi);
    // #64: the largest readout pixel size: kReadoutPixelSize times the font scale, never below 7 pt
    static int largestReadoutPixelSize(double fontScale, int dpi);
    // #226: the readout font at a pixel size, as paintEvent() draws it
    static QFont readoutFont(const QFont &widgetFont, int pixelSize);
    // #226: the texts the widest readout is chosen from: the ends of the range with the unit, or "POS N"
    std::vector<QString> readoutCandidates() const;
    // #226: width and height of the widest readout ink at a pixel size (Qt metrics)
    QSizeF widestReadoutInk(const QFont &widgetFont, int pixelSize) const;
    // #226: the widest pod: 110 px, or the widest readout at 7 pt with the rasterization margin and the border
    static double podCap(const QSizeF &ink7pt);
    // #226: ink of that size, with the rasterization margin on each side, inside the border of a pod that wide and high
    static bool readoutFitsPod(const QSizeF &ink, double podWidth, double podHeight);
    // #226: the space around the pod that no label ink enters: its border and the rasterization margin beyond it
    static internal::LayoutRect podKeepOut(const QRectF &pod);
    // #226: the pod and the readout size at a widget size
    // #64: a pod higher than kPodHeight only where the labels keep out of it at some dial radius (option (a) of the plan
    // of #64); otherwise the readout goes down until they do, or until the pod is kPodHeight high
    void podAndReadoutAt(ScaleLayout &layout, const QSize &size, const QFont &widgetFont, double dpr, int dpi,
                         double fontScale) const;
    // #226: horizontal centre of the ink of the readout text from its origin, measured on a raster once per text,
    // font and DPR (never by a repaint of a text measured before)
    double readoutInkCentre(const QString &text, const QFont &font, double dpr) const;
    mutable std::map<QString, double> m_readoutInkCentres;
    mutable QFont m_readoutInkFont;
    mutable double m_readoutInkDpr{0.0};
    mutable quint64 m_readoutInkMeasures{0}; // For IndustrialKnobTestAccess
    static constexpr size_t kMaximumLabelInks = 1024; // A range that keeps changing must not grow m_labelInk for ever

    // Height at a width, in the proportions of the floor and of sizeHint()
    static constexpr int minimumHeightOf(int width) { return (width * 9 + 7) / 8; }

    double angleOf(double value) const;
    // #241, #204: a configuration change moved the value during a drag (setRange(), setMode(), setDiscreteSteps()):
    // the drag goes on from the value, as it is now. The angle of the drag becomes that of the value, and the next move
    // adds the pointer's turn from its last position
    void reanchorDrag()
    {
        if (m_isDragging) {
            m_dragAngle = angleOf(m_value) - m_startAngle;
        }
    }
    double valueAtScaleAngle(double angle) const;
    int tickCount() const;
    // Texts of the labels of the ticks 0 to tickCount(), with the decimals of the whole scale (#208); each label
    // counted in m_labelFormats
    std::vector<QString> labelTexts() const;
    // What the size search of minimumSizeHint() keeps for one computation (#184): the label texts, formatted once,
    // and the table of their measures, each taken once at each font size
    // #226: a size the search of the minimum fitted the dial at, and the radius it found (IndustrialKnobTestAccess)
    struct FittedSize {
        int width{0};
        int height{0};
        double radius{0.0};
    };
    struct MinimumMetrics {
        explicit MinimumMetrics(const QFont &labelFont) : table(labelFont) {}
        internal::TextMetricsTable table; // The widget font, bold, as labelsAt() draws the labels
        std::vector<QString> labelTexts;  // labelTexts(): the label of each tick
        // #226: what the radius search needs of every label, taken once per computation: the trigonometry of its
        // angle, and at each label font size its metric box and its ink around the centre of the box. The same
        // values labelsAt() computes, without the texts
        struct LabelSize {
            double w{0.0};
            double h{0.0};
            bool inkMeasured{false}; // The ink is measured when first read (minimumLabelInk())
            internal::TextInkBox ink;
        };
        struct LabelSizes {
            std::vector<LabelSize> labels;
            double minGap{0.0}; // scaleLabelMinGap() of the font height
            QFont font;         // The label font at this pixel size
            int pixelSize{0};
        };
        std::vector<internal::KnobLabelAngle> angles;
        std::map<int, LabelSizes> sizes; // By label pixel size
        std::vector<internal::LayoutRect> boxes; // Of the last minimumLabelsAt(), reused
        std::vector<internal::LayoutRect> ink;
        internal::RadialScaleLabels labels;
        std::vector<int> divisors;       // Of the tick count, for minimumLabelsInside()
        std::vector<char> divisorInside; // Whether the labels of each divisor lie inside
        std::vector<signed char> labelInside; // Of each label in minimumLabelsInside(): -1 not known yet
        std::vector<FittedSize> fitted;       // Every fittedGeometry() of the search, in order
    };
    MinimumMetrics minimumMetrics(const QFont &widgetFont) const;
    // Texts, boxes and selection of the labels at a geometry. With \a metrics (minimumSizeHint(), #184) the texts
    // come from it and are measured through it; without (paint), they are formatted and measured here
    ScaleLayout labelsAt(const internal::KnobScaleGeometry &geometry, const QFont &widgetFont, double dpr,
                         MinimumMetrics *metrics = nullptr) const;
    static std::vector<internal::LayoutRect> drawnInk(const ScaleLayout &layout);
    // #226: the font has letter spacing (QFont::letterSpacing(): 0 % and 100 % are none)
    static bool letterSpaced(const QFont &font);
    // #226: the letter spacing after the last character of a text, from the metrics: in its advance, not in its ink.
    // 0 without letter spacing
    static double trailingLetterSpacing(const QString &text, const QFont &font);
    // #226: the width of the box of a label: that of boundingRect() of its text, at most the advance without the
    // trailing letter spacing (CoreText, on macOS, counts that spacing in boundingRect(); FreeType does not)
    static double labelBoxWidth(const QRectF &boundingRect, const QString &text, const QFont &font);
    // #226: Qt::AlignCenter centres the advance of a text, with its trailing letter spacing. The label is drawn shifted
    // to the right by half of that spacing, rounded to a device pixel, so that its ink is centred on its box
    static double labelShift(const QString &text, const QFont &font, double dpr);
    // The ink of a label (measureCenteredTextInk()) drawn with labelShift(), around the centre of its box
    static LabelInk measureLabelInk(const QString &text, const QFont &font, double w, double h, double dpr);
    // #226: the boxes, ink and selection of the labels at a geometry into \a metrics (boxes, ink, labels), as
    // labelsAt() computes them with the same metrics; and whether the drawn ones lie inside the widget and out of
    // \a keepOut, the condition of the radius search (the first label, always drawn, is checked first)
    MinimumMetrics::LabelSizes &minimumLabelSizes(int pixelSize, const QFont &widgetFont, double dpr,
                                                  MinimumMetrics &metrics) const;
    const internal::TextInkBox &minimumLabelInk(MinimumMetrics::LabelSizes &sizes, size_t label, double dpr,
                                                const MinimumMetrics &metrics) const;
    void minimumLabelsAt(const internal::KnobScaleGeometry &geometry, const QFont &widgetFont, double dpr,
                         MinimumMetrics &metrics) const;
    bool minimumLabelsInside(const internal::KnobScaleGeometry &geometry, double width, double height,
                             const internal::LayoutRect *keepOut, const QFont &widgetFont, double dpr,
                             MinimumMetrics &metrics) const;
    // The geometry the labels of this configuration need at a size; with \a pod (the value display visible, #226)
    // they also keep out of the pod
    internal::KnobScaleGeometry fittedGeometry(const QSize &size, const QFont &widgetFont, double dpr,
                                               const QRectF *pod, double fontScale,
                                               MinimumMetrics *metrics = nullptr) const;
    const ScaleLayout &scaleFor(const QSize &size, const QFont &widgetFont, double dpr, int dpi, double fontScale);
    // #226: what the search of the minimum keeps for the readout: the widest ink at 7 pt and the widest pod. #64: the
    // font scale, and for each readout size above 7 pt, from the largest down, its widest ink and the pod height
    struct MinimumReadout {
        QSizeF ink7pt;
        double podCap{110.0};
        double podHeight7pt{kPodHeight};
        double fontScale{1.0};
        struct Size {
            int pixelSize{0};
            QSizeF ink;
            double podHeight{kPodHeight};
        };
        std::vector<Size> sizes;
    };
    // #64: the labels drawn keep out of \a pod, and inside the widget, at some dial radius (the condition of the radius
    // search, without recording the search in \a metrics)
    bool labelsClearOfPod(const QSize &size, const QFont &widgetFont, double dpr, const QRectF &pod, double fontScale,
                          MinimumMetrics *metrics) const;
    // #64: the pod at a widget size in the search of the minimum, as podAndReadoutAt() chooses it
    QRectF podAtSize(const QSize &size, const QFont &widgetFont, double dpr, const MinimumReadout &readout,
                     MinimumMetrics *metrics) const;
    bool widthKeepsScaleEnds(int width, bool lastLabelRequired, const QFont &widgetFont, double dpr,
                             const MinimumReadout &readout, MinimumMetrics *metrics) const;
    bool readoutFitsAtWidth(int width, const MinimumReadout &readout) const;
    int computeMinimumWidth(const QFont &widgetFont, double dpr, int dpi, double fontScale) const;

    // IndustrialKnobTestAccess (#184): the reference that measures every label each time, as before the table, and
    // the real measures of the table and the label texts formatted in the last computation of minimumSizeHint()
    bool m_minimumWithoutTable{false};
    mutable std::vector<internal::TextMetricsTable::Measure> m_lastMinimumMeasures;
    mutable std::vector<FittedSize> m_lastMinimumFitted; // The sizes and radii of the last search (#226)
    // #226: the readout decided the last minimum: it does not fit the pod one pixel narrower (for the test hook)
    mutable bool m_lastMinimumReadoutDecided{false};
    mutable quint64 m_labelFormats{0}; // Labels formatted by labelTexts() so far
    mutable quint64 m_lastMinimumLabelFormats{0};
    // Clockwise from the start of the scale, in [0, 360), around the dial as it is drawn
    double scaleAngleAt(const QPointF &pos, const QSize &size, const QFont &widgetFont, double dpr, int dpi,
                        double fontScale);

    // #241: a drag or a held key is running
    [[nodiscard]] bool operatorActive() const { return m_isDragging || m_keyAction; }
    // #241: the value set, clamped to the range (and to the nearest step in Discrete mode), with valueChanged() and
    // the accessibility event if it changes. Operator input and configuration changes come here directly; setValue()
    // from the application comes here when no action runs
    void applyValue(IndustrialKnob *knob, double value);
    // #182, #241: an action starts; the caller has set m_isDragging or m_keyAction
    void startAction(IndustrialKnob *knob)
    {
        m_actionStartValue = m_value;
        m_heldSet = false;
        Q_EMIT knob->operatorActiveChanged(true);
    }
    // #182, #241: ends the drag or the key action that is running, if any. valueCommitted() if the value is not the
    // one it started from, and then the held value is dropped; otherwise the held value, if any, is applied. Then
    // operatorActiveChanged(false). isOperatorActive() is already false in the slots of these signals
    void endAction(IndustrialKnob *knob)
    {
        if (!operatorActive()) return;
        m_isDragging = false;
        m_keyAction = false;
        m_actionKey = 0;
        const bool held = std::exchange(m_heldSet, false);
        if (!qFuzzyCompare(m_value, m_actionStartValue)) {
            Q_EMIT knob->valueCommitted(m_value);
        } else if (held) {
            applyValue(knob, m_held);
        }
        Q_EMIT knob->operatorActiveChanged(false);
    }

    // #243: the application ends the action (disabled, setReadOnly(true)): no commit. The value goes back to where the
    // action started, or to the value held during it (#241), with valueChanged() if it changes; then
    // operatorActiveChanged(false). isOperatorActive() is already false in the slots of these signals
    void cancelAction(IndustrialKnob *knob)
    {
        if (!operatorActive()) return;
        m_isDragging = false;
        m_keyAction = false;
        m_actionKey = 0;
        const bool held = std::exchange(m_heldSet, false);
        applyValue(knob, held ? m_held : m_actionStartValue);
        Q_EMIT knob->operatorActiveChanged(false);
    }

    // #243: the mark of the state (the ⊘ of disabled, the padlock of read-only) at the centre of the cap, the inner
    // face of the knob: 45 % of its diameter, never under kMinimumStateMark logical px, never over 80 % of the cap.
    // It stands on a disc of knobColor(), stateMarkDiscRadius(), which covers the inner end of the pointer
    static constexpr double kMinimumStateMark = 12.0;
    static double capRadius(const internal::KnobScaleGeometry &g)
    {
        return g.radius * 0.65 * 0.84 * 0.90; // knob, face, inner face (as paintEvent() draws them)
    }
    static double stateMarkSide(const internal::KnobScaleGeometry &g)
    {
        const double cap = 2.0 * capRadius(g);
        return std::min(std::max(0.45 * cap, kMinimumStateMark), 0.80 * cap);
    }
    static double stateMarkDiscRadius(const internal::KnobScaleGeometry &g) { return stateMarkSide(g) * 0.59; }
    // The pointer as paintEvent() draws it: from kPointerInner to kPointerOuter of the cap radius, of constant width but
    // for a tip kPointerTip px long
    static constexpr double kPointerInner = 0.32;
    static constexpr double kPointerOuter = 0.92;
    static constexpr double kPointerTip = 2.0;
    // #226, #243: at least a third of the pointer, by area, lies beyond the disc of the mark and one logical px of its
    // antialiased edge, so the pointer stays visible in read-only and disabled. The width of the pointer cancels out
    static bool pointerVisibleBeyondStateMark(const internal::KnobScaleGeometry &g)
    {
        const double cap = capRadius(g);
        const double edge = stateMarkDiscRadius(g) + 1.0;
        const double inner = cap * kPointerInner;
        const double outer = cap * kPointerOuter;
        const double tip = outer - kPointerTip;
        double beyond = std::max(0.0, tip - std::max(edge, inner));
        if (edge <= tip) {
            beyond += kPointerTip * 0.5;
        } else if (edge < outer) {
            beyond += (outer - edge) * (outer - edge) / (2.0 * kPointerTip);
        }
        return 3.0 * beyond >= (tip - inner) + kPointerTip * 0.5;
    }
    // The ⊘ of disabled: a square of stateMarkSide()
    static QRectF disabledMarkRect(const internal::KnobScaleGeometry &g)
    {
        const double s = stateMarkSide(g);
        return QRectF(g.centerX - s * 0.5, g.centerY - s * 0.5, s, s);
    }
    // The padlock of read-only: as high as stateMarkSide(), with the proportions of drawPadlock() in the other controls
    static QRectF stateMarkPadlockRect(const internal::KnobScaleGeometry &g)
    {
        const double h = stateMarkSide(g);
        const double w = h * 0.714;
        return QRectF(g.centerX - w * 0.5, g.centerY - h * 0.5, w, h);
    }

    // #182: the value limits as read: those set, within the range; a bound not set, the end of the range (#246)
    double limitLow() const { return m_limits.readLow(m_minimum, m_maximum); }
    double limitHigh() const { return m_limits.readHigh(m_minimum, m_maximum); }
    // #246: applies \a change to the limits; true if the limits as read change (then the caller emits the signal)
    template <typename Change>
    bool changeLimits(Change &&change)
    {
        const double lowBefore = limitLow();
        const double highBefore = limitHigh();
        change(m_limits);
        return limitLow() != lowBefore || limitHigh() != highBefore;
    }

    // #182: where the operator's input that asks for \a proposed takes the value. Inside the limits; from a value
    // outside them (set with setValue()), only towards them: the interval allowed is the limits widened to the value,
    // so input further out leaves it where it is. In Discrete mode, the nearest step inside that interval
    double operatorTarget(double proposed) const
    {
        const double from = m_value;
        const double low = std::min(limitLow(), from);
        const double high = std::max(limitHigh(), from);
        double target = std::clamp(proposed, low, high);
        if (m_mode == IndustrialKnob::KnobMode::Discrete && m_discreteSteps > 1) {
            const double stepSize = (m_maximum - m_minimum) / (m_discreteSteps - 1);
            constexpr double kEpsilon = 1e-9; // A limit on a step counts as inside
            const int first = static_cast<int>(std::ceil((low - m_minimum) / stepSize - kEpsilon));
            const int last = static_cast<int>(std::floor((high - m_minimum) / stepSize + kEpsilon));
            if (first > last) {
                return from;
            }
            const int nearest = static_cast<int>(std::round((target - m_minimum) / stepSize));
            target = m_minimum + std::clamp(nearest, first, last) * stepSize;
        }
        return target;
    }

    // #204: where assistive technology that asks for \a proposed takes the value: operatorTarget(), then, in Continuous
    // mode, the nearest point of the step grid or end of the interval allowed (internal::valueOnTheStep())
    double accessibleTarget(double proposed) const
    {
        const double target = operatorTarget(proposed);
        if (m_mode == IndustrialKnob::KnobMode::Discrete && m_discreteSteps > 1) {
            return target;
        }
        return internal::valueOnTheStep(target, m_minimum, m_step, std::min(limitLow(), m_value),
                                        std::max(limitHigh(), m_value));
    }
    // #244: where a drag that asks for \a proposed takes the value: operatorTarget(), then, in Continuous mode, the step
    // grid (internal::dragValueOnTheStep()) from the value at the start of the drag
    double dragTarget(double proposed) const
    {
        const double target = operatorTarget(proposed);
        if (m_mode == IndustrialKnob::KnobMode::Discrete && m_discreteSteps > 1) {
            return target;
        }
        return internal::dragValueOnTheStep(target, m_actionStartValue, m_minimum, m_step, std::min(limitLow(), m_value),
                                            std::max(limitHigh(), m_value));
    }

    // The text of the readout, as paintEvent() draws it; also the value text of the accessible interface (#183)
    QString readoutText() const
    {
        if (m_mode == IndustrialKnob::KnobMode::Discrete) {
            int stepIdx = static_cast<int>(std::round((m_value - m_minimum) / ((m_maximum - m_minimum) / (m_discreteSteps - 1))));
            return QStringLiteral("POS %1").arg(stepIdx + 1);
        }
        return QStringLiteral("%1 %2").arg(internal::formatFixed(m_value, m_precision), m_unit).trimmed();
    }

    // #183: every accessibility event of the knob goes through here. The observer is set by tests only
    // (IndustrialKnobTestAccess): without an accessibility backend (QT_QPA_PLATFORM=offscreen) Qt drops the events
    // before any update handler, so this is the only point where a test can see them
    std::function<void(QAccessibleEvent *)> m_accessibleObserver;
    void sendAccessible(QAccessibleEvent *event)
    {
        if (m_accessibleObserver) {
            m_accessibleObserver(event);
        }
        // Does nothing while no assistive technology is active. Not covered by the tests: under
        // QT_QPA_PLATFORM=offscreen (the CI) Qt drops every accessibility event here, before any update handler, so
        // removing this call would go unnoticed. The test on a real platform is #214
        QAccessible::updateAccessibility(event);
    }
    // #183: tells assistive technology that the value (or the range around it) changed
    void notifyValue(IndustrialKnob *knob)
    {
        QAccessibleValueChangeEvent event(knob, m_value);
        sendAccessible(&event);
    }
    // #183: tells assistive technology that the read-only state changed
    void notifyReadOnly(IndustrialKnob *knob)
    {
        QAccessible::State changed;
        changed.readOnly = true;
        QAccessibleStateChangeEvent event(knob, changed);
        sendAccessible(&event);
    }

    // After a setter minimumSizeHint() depends on (#170)
    void minimumSizeChanged(QWidget *widget)
    {
        m_minimumWidth = 0;
        widget->updateGeometry();
    }
};

} // namespace QtIndustrialWidgets
