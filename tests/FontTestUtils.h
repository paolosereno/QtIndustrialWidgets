/*
 * SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

// Helpers for the font-handling tests (#51).

#include <QtGui/QFont>
#include <QtGui/QImage>
#include <QtGui/QFontInfo>
#include <QtGui/QFontMetricsF>
#include <QtCore/QStringList>
#include <QtWidgets/QApplication>
#include <QtWidgets/QWidget>

#include <algorithm>
#include <cmath>
#include <vector>

namespace FontTest {

// A font that differs from \a base in family, style and letter spacing, at the same size. The
// letter spacing moves the glyphs even where the platform has no fonts and draws boxes (Windows
// offscreen CI), so the text pixels change on every platform.
inline QFont otherFont(const QFont &base)
{
    QFont f = base;
    f.setFamily(QStringLiteral("DejaVu Serif"));
    f.setItalic(true);
    f.setLetterSpacing(QFont::PercentageSpacing, 150.0);
    return f;
}

inline QImage render(QWidget &w)
{
    return w.grab().toImage().convertToFormat(QImage::Format_ARGB32);
}

inline int differingPixelCount(const QImage &a, const QImage &b)
{
    if (a.size() != b.size()) {
        return a.width() * a.height();
    }
    int n = 0;
    for (int y = 0; y < a.height(); ++y) {
        const auto *la = reinterpret_cast<const QRgb *>(a.constScanLine(y));
        const auto *lb = reinterpret_cast<const QRgb *>(b.constScanLine(y));
        for (int x = 0; x < a.width(); ++x) {
            n += la[x] != lb[x] ? 1 : 0;
        }
    }
    return n;
}

// The application font at \a factor times its effective pixel size (#51, size rule; #64: the 1.5x and 2x fonts of the
// rule-(b) tests): the resolved pixel size, or where no font is installed (Windows offscreen CI, tools/nofont-env.sh) the
// requested one
inline QFont scaledFont(double factor)
{
    QFont f = QApplication::font();
    const int resolved = QFontInfo(f).pixelSize();
    if (resolved > 0) {
        f.setPixelSize(static_cast<int>(std::lround(factor * resolved)));
    } else if (f.pixelSize() > 0) {
        f.setPixelSize(static_cast<int>(std::lround(factor * f.pixelSize())));
    } else {
        f.setPointSizeF(factor * f.pointSizeF());
    }
    return f;
}

// The application font at twice its effective pixel size (#51, size rule): a widget with this font
// must draw its geometry-sized texts twice as large
inline QFont doubledFont()
{
    return scaledFont(2.0);
}

// #64: the ratio of the pixel size of \a font to that of the application font, on the screen of the test (one screen),
// as the widgets of rule (b) compute it (internal::fontScale()), worked out here apart: the resolved pixel sizes, or
// the requested ones where no font is installed
inline double scaleOfFont(const QFont &font)
{
    const QFont application = QApplication::font();
    const auto pixels = [](const QFont &f) {
        const int resolved = QFontInfo(f).pixelSize();
        if (resolved > 0) return static_cast<double>(resolved);
        if (f.pixelSize() > 0) return static_cast<double>(f.pixelSize());
        return f.pointSizeF(); // both in points here: the ratio is the same
    };
    const double a = pixels(application);
    const double f = pixels(font);
    return a > 0.0 && f > 0.0 ? f / a : 1.0;
}

// #64: whether \a font has the glyphs of \a texts. Where no font is installed (or the font lacks them) Qt draws each
// missing glyph as a box, whose size does not follow the shape of the text: there the rule-(b) tests require growth only
// of the layout, not of the glyphs (option (i) of the plan of #64)
inline bool glyphsInFont(const QFont &font, const QStringList &texts)
{
    const QFontMetricsF fm(font);
    for (const QString &text : texts) {
        for (const QChar ch : text) {
            if (!ch.isSpace() && !fm.inFont(ch)) return false;
        }
    }
    return true;
}

// Height (device px) of the tallest 8-connected ink component of a set of pixels: the tallest glyph,
// whatever the number and placement of the texts (the median would be dominated by small parts such
// as decimal points and the pieces of "%"); components taller than a quarter of the image are ignored
inline int tallestGlyphHeight(const QImage &a, const QImage &b)
{
    const int w = a.width();
    const int h = a.height();
    std::vector<char> on(static_cast<size_t>(w) * static_cast<size_t>(h), 0);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            on[static_cast<size_t>(y) * static_cast<size_t>(w) + static_cast<size_t>(x)] = a.pixel(x, y) != b.pixel(x, y) ? 1 : 0;
        }
    }
    std::vector<int> heights;
    std::vector<int> stack;
    for (int start = 0; start < w * h; ++start) {
        if (!on[static_cast<size_t>(start)]) continue;
        int top = h, bottom = -1;
        stack.push_back(start);
        on[static_cast<size_t>(start)] = 0;
        while (!stack.empty()) {
            const int i = stack.back();
            stack.pop_back();
            const int x = i % w, y = i / w;
            top = std::min(top, y);
            bottom = std::max(bottom, y);
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h) continue;
                    const size_t j = static_cast<size_t>(ny) * static_cast<size_t>(w) + static_cast<size_t>(nx);
                    if (on[j]) {
                        on[j] = 0;
                        stack.push_back(static_cast<int>(j));
                    }
                }
            }
        }
        // Components taller than a quarter of the image are not glyphs (Compass draws its dial track
        // in textColor)
        if (bottom - top + 1 < h / 4) {
            heights.push_back(bottom - top + 1);
        }
    }
    return heights.empty() ? 0 : *std::max_element(heights.begin(), heights.end());
}

// Tallest glyph of the text a widget paints in textColor (two renders, white and red)
template <class Widget>
int textGlyphHeight(Widget &w)
{
    w.setTextColor(Qt::white);
    const QImage a = render(w);
    w.setTextColor(Qt::red);
    return tallestGlyphHeight(a, render(w));
}

} // namespace FontTest
