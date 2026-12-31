// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#pragma once

// #183, part of #231: what a control sends to assistive technology, through the test hook of its *TestAccess
// (offscreen Qt drops the events before any handler). Each event as one line: "value 40" for a value change of the
// control (the shortest text that reads back as the same double), "checked" or "readOnly" for a change of its checked
// or read-only state ("checked readOnly" for both), "name" for a change of its name, "other" for anything else, an
// event of another object included. Used by the tests of IndustrialKnob, IndustrialSlider, IndustrialSwitch and
// ThumbwheelSwitch (#204).

#include <QtCore/QLocale>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtGui/QAccessible>

#include <utility>

template <typename Access, typename Widget>
class AccessibleEventLog
{
public:
    explicit AccessibleEventLog(Widget &widget)
        : m_widget(widget)
    {
        Access::setAccessibleObserver(widget, [this](QAccessibleEvent *e) { m_lines << describe(e); });
    }
    ~AccessibleEventLog() { Access::setAccessibleObserver(m_widget, {}); }
    AccessibleEventLog(const AccessibleEventLog &) = delete;
    AccessibleEventLog &operator=(const AccessibleEventLog &) = delete;

    // The lines since the last call, joined by "; "
    QString flush() { return std::exchange(m_lines, {}).join(QStringLiteral("; ")); }

private:
    QString describe(QAccessibleEvent *e) const
    {
        if (e->object() != &m_widget) {
            return QStringLiteral("other");
        }
        if (e->type() == QAccessible::ValueChanged) {
            const double value = static_cast<QAccessibleValueChangeEvent *>(e)->value().toDouble();
            return QStringLiteral("value ") + QString::number(value, 'g', QLocale::FloatingPointShortest);
        }
        if (e->type() == QAccessible::StateChanged) {
            const QAccessible::State changed = static_cast<QAccessibleStateChangeEvent *>(e)->changedStates();
            QStringList states;
            if (changed.checked) {
                states << QStringLiteral("checked");
            }
            if (changed.readOnly) {
                states << QStringLiteral("readOnly");
            }
            return states.isEmpty() ? QStringLiteral("other") : states.join(QLatin1Char(' '));
        }
        if (e->type() == QAccessible::NameChanged) {
            return QStringLiteral("name");
        }
        return QStringLiteral("other");
    }

    Widget &m_widget;
    QStringList m_lines;
};
