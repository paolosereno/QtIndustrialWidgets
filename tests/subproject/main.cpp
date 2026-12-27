// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

// A widget of the library built by a project that adds it with add_subdirectory() (#248). Only built, not run.
#include <QtIndustrialWidgets/RadialGauge.h>

#include <QApplication>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QtIndustrialWidgets::RadialGauge gauge;
    gauge.setValue(42.0);
    gauge.show();
    return app.exec();
}
