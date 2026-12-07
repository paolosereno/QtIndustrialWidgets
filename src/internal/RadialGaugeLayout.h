/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <functional>
#include <vector>

namespace QtIndustrialWidgets {
namespace internal {

/// Axis-aligned rectangle in widget coordinates (y grows downwards).
struct LayoutRect {
    double x{0.0};
    double y{0.0};
    double w{0.0};
    double h{0.0};

    [[nodiscard]] double right() const { return x + w; }
    [[nodiscard]] double bottom() const { return y + h; }
    /// True when the interiors overlap (touching edges do not count).
    [[nodiscard]] bool intersects(const LayoutRect &o) const
    {
        return x < o.right() && o.x < right() && y < o.bottom() && o.y < bottom();
    }
};

/// Geometry of the RadialGauge scale, shared by the widget and its tests.
struct RadialScaleGeometry {
    double radius{0.0};      ///< Outer dial radius: side / 2 - 4
    double arcRadius{0.0};   ///< Radius of the threshold arc
    double arcWidth{0.0};    ///< Width of the threshold arc
    double tickOuter{0.0};   ///< Outer end of every tick
    double majorTickInner{0.0};
    double minorTickInner{0.0};
    double majorTickWidth{0.0}; ///< Pen width of the major ticks: their round caps reach half of it inside majorTickInner
    double labelRadius{0.0}; ///< Largest distance of a scale label centre from the dial centre (radialLabelRadius())
    double pivotRadius{0.0}; ///< Radius of the pivot cap drawn over the dial centre, without its pen (kPivotPenWidth)
    int labelFontPx{7};      ///< Pixel size of the (bold) scale label font
};

/// Scale geometry of a dial of the given side (the smaller widget dimension), with the label font of the application
/// font (radialLabelPixelSize() at a font scale of 1).
RadialScaleGeometry radialScaleGeometry(double side);

/// #64: pixel size of the RadialGauge scale labels at a dial radius: 0.082 of the radius times \a fontScale
/// (internal::fontScale(): rule (b) of #51), never below 7 px. A non-finite or non-positive scale counts as 1.
int radialLabelPixelSize(double radius, double fontScale);

/// #64: free space between the box of a scale label and the inner end of the major ticks, with their round cap: the
/// margin the display keeps from the labels and from the scale, podLabelMargin()
double radialLabelTickGap(const RadialScaleGeometry &geometry);

/**
 * \brief Distance of the centre of a w x h scale label from the dial centre, at \a angle degrees (0 = 12 o'clock,
 * clockwise) (#64).
 *
 * labelRadius, or less where the box would come closer to the ticks than radialLabelTickGap(): the farthest corner of
 * the box stays within radialLabelClearRadius(), so the box keeps the gap from every tick, not only from the one at its
 * angle. Never below 0: a box too large for that circle even at the centre is left there, on the pivot
 * (radialLabelClearOfPivot() then fails, and minimumSizeHint() keeps the gauge above that size).
 */
double radialLabelRadius(const RadialScaleGeometry &geometry, double angle, double w, double h);

/// The circle the scale labels stay in (#64): the inner end of the major ticks with their round cap, minus
/// radialLabelTickGap()
double radialLabelClearRadius(const RadialScaleGeometry &geometry);

/// Pen width of the outline of the pivot cap: half of it lies outside RadialScaleGeometry::pivotRadius
constexpr double kPivotPenWidth = 1.2;

/// True if \a box keeps radialLabelTickGap() from the pivot cap (pivotRadius and half of its pen) of a dial centred
/// at (\a centerX, \a centerY) (#290): the labels pulled inward to keep off the ticks must not reach the pivot either.
/// A box placed by radialLabelBox() that passes this check also keeps the gap from the ticks (radialLabelRadius())
bool radialLabelClearOfPivot(const RadialScaleGeometry &geometry, double centerX, double centerY, const LayoutRect &box);

/// Box of a w x h scale label of a dial centred at (\a centerX, \a centerY), centred at radialLabelRadius().
LayoutRect radialLabelBox(const RadialScaleGeometry &geometry, double centerX, double centerY, double angle, double w,
                          double h);

/// Geometry of the IndustrialKnob scale, shared by the widget and its tests.
struct KnobScaleGeometry {
    double centerX{0.0};     ///< Dial centre
    double centerY{0.0};
    double radius{0.0};      ///< Dial radius: side / 2 - 4, with side = min(w, 0.82 h)
    double scaleRadius{0.0}; ///< Outer end of every tick
    int labelFontPx{7};      ///< Pixel size of the (bold) scale label font
};

/// #64: pixel size of the knob scale labels at a dial radius: 0.12 of the radius, at most 11 px, both times
/// \a fontScale (internal::fontScale(): rule (b) of #51; the cap rounded as scalePixelSize()), never below 7 px.
int knobLabelPixelSize(double radius, double fontScale);

/// Scale geometry of a knob dial of that centre and radius (#226: the radius search and its tests), with the label
/// font of knobLabelPixelSize().
KnobScaleGeometry knobGeometryOfRadius(double centerX, double centerY, double radius, double fontScale = 1.0);

/// Scale geometry of a knob of the given widget size, at the full radius.
KnobScaleGeometry knobScaleGeometry(double width, double height, double fontScale = 1.0);

/// Ink of the labels a knob draws at a geometry, after the selection of layoutRadialScaleLabels().
using KnobDrawnLabels = std::function<std::vector<LayoutRect>(const KnobScaleGeometry &)>;

inline constexpr double kKnobEdgeMargin = 1.0;         ///< Free space between the ink of a label and the widget edge
inline constexpr double kKnobMinimumRadiusRatio = 0.5; ///< Smallest dial, as a fraction of the full radius
/// The side of the knob dial is min(width, kKnobSideOfHeight · height)
inline constexpr double kKnobSideOfHeight = 0.82;
/// Free space between the end of the ticks and the box of a label (#226), as kTickGap of the Compass
inline constexpr double kKnobTickGap = 4.0;

/// knobLabelsInside() of one box.
bool knobLabelInside(const LayoutRect &box, double width, double height, const LayoutRect *keepOut = nullptr);

/// True if every box keeps kKnobEdgeMargin from the edge of a widget of that size and, with \a keepOut, does not
/// overlap it (touching it is allowed).
bool knobLabelsInside(const std::vector<LayoutRect> &boxes, double width, double height,
                      const LayoutRect *keepOut = nullptr);

/**
 * \brief Scale geometry of a knob whose drawn labels stay inside the widget (#170) and out of the pod (#226).
 *
 * The largest radius, from the full one down to half of it, at which every box of \a drawnLabels keeps
 * kKnobEdgeMargin from the widget edge and, with \a keepOut (the value pod with its border and margin), does not
 * overlap it. The centre does not move. At the smallest radius labels can still reach the edge or the pod:
 * minimumSizeHint() keeps the widget above that.
 */
KnobScaleGeometry knobScaleGeometry(double width, double height, const KnobDrawnLabels &drawnLabels,
                                    const LayoutRect *keepOut = nullptr, double fontScale = 1.0);

/// The same search with the condition given directly (#226): the largest radius, from the full one down to half of it
/// in steps of 0.5 px, at which \a fits holds; half of the full radius if it holds nowhere.
KnobScaleGeometry knobScaleGeometryWhere(double width, double height,
                                         const std::function<bool(const KnobScaleGeometry &)> &fits, double fontScale = 1.0);

/// The trigonometry of a label angle (#226), computed once per label by the search of the minimum: the same values as
/// knobLabelRadius() and knobLabelBox() compute from the angle.
struct KnobLabelAngle {
    double absSin{0.0}; ///< |sin(angle)|
    double absCos{0.0}; ///< |cos(angle)|
    double cosRad{0.0}; ///< cos(angle - 90 degrees)
    double sinRad{0.0}; ///< sin(angle - 90 degrees)
};
KnobLabelAngle knobLabelAngle(double angle);

/// Distance of the centre of a w x h label box from the dial centre (#226): kKnobTickGap beyond the end of the ticks,
/// plus the extent of the box along the radius at \a angle degrees, |sin|·w/2 + |cos|·h/2.
double knobLabelRadius(const KnobScaleGeometry &geometry, double angle, double w, double h);

/// Box of a w x h scale label of a knob, centred at knobLabelRadius(), at \a angle degrees (0 = 12 o'clock, clockwise).
LayoutRect knobLabelBox(const KnobScaleGeometry &geometry, double angle, double w, double h);

/// knobLabelBox() with its centre on a device pixel, where measureCenteredTextInk() measures the ink of a label. Each
/// coordinate of the centre is rounded away from the dial centre, so the box never comes closer to the ticks (#226).
LayoutRect knobLabelBoxOnDevicePixel(const KnobScaleGeometry &geometry, double angle, double w, double h, double dpr);
/// The same from the trigonometry of the angle (knobLabelAngle()).
LayoutRect knobLabelBoxOnDevicePixel(const KnobScaleGeometry &geometry, const KnobLabelAngle &angle, double w, double h,
                                     double dpr);

/// The same box with its centre on a device pixel, where measureCenteredTextInk() measures the ink of a label.
LayoutRect labelBoxOnDevicePixel(const LayoutRect &box, double dpr);

/**
 * \brief Free space between two rectangles along the axis that separates them.
 *
 * The larger of the horizontal and the vertical distance between the edges; negative when the
 * rectangles overlap. Non-finite inputs give -infinity (treated as overlapping).
 */
double layoutRectGap(const LayoutRect &a, const LayoutRect &b);

/// Result of layoutRadialScaleLabels().
struct RadialScaleLabels {
    int step{0};            ///< Every step-th major label is drawn (0 when there are none)
    std::vector<int> drawn; ///< Major-tick indices of the drawn labels, in increasing order
};

/**
 * \brief Chooses which major labels a RadialGauge scale draws (#50).
 *
 * \a boxes holds the rectangle of every major label (majorTicks + 1 of them, centred on their
 * label positions). The step is the smallest divisor k of majorTicks for which every pair of drawn
 * labels (indices 0, k, 2k, ..., majorTicks), not only neighbouring ones, keeps at least \a minGap
 * between them (layoutRectGap()). If no smaller divisor fits, the step is majorTicks: the first
 * and last labels are drawn anyway. When the first and last labels themselves are closer than
 * \a minGap (a span of 360 degrees or more), the last one is never drawn and the others are
 * chosen in the same way. With majorTicks = 0 the single label is drawn with step 1; with no
 * boxes nothing is drawn. A non-finite \a minGap is treated as 0.
 */
RadialScaleLabels layoutRadialScaleLabels(const std::vector<LayoutRect> &boxes, double minGap);

/// The steps of layoutRadialScaleLabels() (#226, for a search that needs only part of the selection): the gap it
/// keeps for \a minGap, whether the last label clashes with the first, and whether every \a d-th label keeps the gap
/// (\a drawn receives those labels).
double radialScaleLabelGap(double minGap);
bool radialScaleEndsClash(const std::vector<LayoutRect> &boxes, double gap);
bool radialScaleStepFits(const std::vector<LayoutRect> &boxes, double gap, bool endsClash, int d, std::vector<int> &drawn);

/// Input of layoutDigitalPod().
struct PodLayoutInput {
    double centerX{0.0};
    double centerY{0.0};
    double radius{0.0};
    std::vector<LayoutRect> labelRects; ///< Bounding rectangles of the drawn scale labels
    double unitWidth{0.0};              ///< Width of the unit text (0 when there is no unit)
    double padding{0.0};                ///< Horizontal space kept between the value and each pod side
    int preferredFontPx{8};             ///< Largest value font
    int minimumFontPx{8};               ///< Smallest value font
    std::function<double(int)> valueWidth;  ///< Width of the widest value text at a pixel size
    std::function<double(int)> valueHeight; ///< Height of the value text at a pixel size
    double indicatorWidth{0.0};         ///< Width of the state indicator ("---", triangle) at the minimum font
    double scaleInnerRadius{0.0};       ///< Inner radius of the scale ticks and band (0: no scale to avoid)
    double scaleStartAngle{0.0};        ///< Start of the scale arc, degrees, 0 = 12 o'clock, clockwise
    double scaleSpanAngle{360.0};       ///< Span of the scale arc, degrees
};

/// Result of layoutDigitalPod().
struct PodLayout {
    LayoutRect pod;            ///< Digital display pod
    LayoutRect unit;           ///< Band above the pod where the unit text is centred
    int valueFontPx{0};        ///< Pixel size of the value font
    bool lowered{false};       ///< The pod is below the labels instead of at its preferred place
    bool clearOfLabels{false}; ///< The pod and the unit band keep the margin from every label
    bool showUnit{true};       ///< The unit fits; otherwise it is left out
    bool showValue{true};      ///< The number fits; otherwise only the state indicator is drawn
    bool clearOfScale{true};   ///< The pod stays off the scale; false only when not even the indicator has room
    std::vector<int> hiddenLabels; ///< Indices in labelRects of the labels the pod would cut: not drawn (#60)
};

/// Smallest pixel size of a readout: 7 pt at the given logical DPI, rounded up (#60, the rule of #167).
int minimumReadoutPixelSize(double logicalDpi);

/// Free space kept between the pod (or the unit) and a scale label: max(2 px, 0.02 r).
double podLabelMargin(double radius);

/// True when the box of half width \a half between \a y0 and \a y1, centred on the dial, reaches the scale: the
/// ticks and the threshold band, or the ticks at the ends of the arc.
bool podReachesScale(const PodLayoutInput &in, double half, double y0, double y1);

/**
 * \brief Places the RadialGauge digital display pod clear of the scale labels and picks the value font.
 *
 * The pod is centred horizontally on the dial and is max(0.28 r, value height at the minimum
 * font) high. Two places are considered:
 * - the preferred place, the one used before #43: top at 0.28 r below the centre;
 * - the lowered place: top just below the lowest label that lies under the centre within the
 *   preferred width (0.68 r), when there is such a label.
 *
 * At each place the pod is at most 0.68 r wide and is narrowed so that it keeps podLabelMargin()
 * from every label rectangle that overlaps its band vertically and stays inside the inner dial
 * (0.95 r); the unit band, 0.14 r high and directly above the pod, must leave room for
 * \a unitWidth in the same way. The value font at a place is the largest size in
 * [minimumFontPx, preferredFontPx] at which the widest value fits with \a padding on each side
 * (fitFontPixelSize()). The place giving the larger font is used; on a tie, the preferred place.
 *
 * Neither the pod nor the unit band may reach the ticks and the threshold band: where the arc of
 * the scale (\a scaleStartAngle, \a scaleSpanAngle) lies, they stay inside \a scaleInnerRadius. Below
 * and beside the arc the limit is the inner dial, so the gap of a 270-degree scale stays usable (#60).
 *
 * When the value does not fit at the minimum font, the following are tried in this order (#60):
 * - a compact pod, as high as the value line, clear of the labels, at the largest font that fits;
 * - the same at the minimum font, with the labels it would cut in \a hiddenLabels: the value has
 *   precedence over the labels (#43; clearOfLabels = false);
 * - without the unit (showUnit = false);
 * - only the state indicator, clear of the labels if it can (showValue = false, showUnit = false);
 * - the same over the labels; with no room there either, over the scale (clearOfScale = false): the
 *   state indicator is never left out.
 *
 * The value is never clipped or abbreviated, and the font is never below \a minimumFontPx.
 * Non-finite inputs or missing text metrics give an empty pod.
 */
PodLayout layoutDigitalPod(const PodLayoutInput &in);

/// Result of fitFontPixelSize().
struct FontFit {
    int pixelSize{0};
    bool fits{false};
};

/**
 * \brief Largest pixel size in [\a minimum, \a preferred] whose text fits in \a maxWidth x \a maxHeight.
 *
 * \a textWidth returns the width of the widest text at a pixel size, \a textHeight its height.
 * If no size fits, the result is \a minimum with fits = false.
 */
FontFit fitFontPixelSize(int preferred, int minimum, double maxWidth, double maxHeight,
                         const std::function<double(int)> &textWidth,
                         const std::function<double(int)> &textHeight);

} // namespace internal
} // namespace QtIndustrialWidgets
