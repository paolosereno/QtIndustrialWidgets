// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include "MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QPixmap>
#include <QTimer>

#include <chrono>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("CsvChartViewer"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({QStringLiteral("csv"), QStringLiteral("CSV file to load"), QStringLiteral("path")});
    parser.addOption({QStringLiteral("cursor-a-ms"), QStringLiteral("Cursor A position in ms"), QStringLiteral("ms")});
    parser.addOption({QStringLiteral("cursor-b-ms"), QStringLiteral("Cursor B position in ms"), QStringLiteral("ms")});
    parser.addOption({QStringLiteral("zoom-start-ms"), QStringLiteral("Zoom start in ms"), QStringLiteral("ms")});
    parser.addOption({QStringLiteral("zoom-end-ms"), QStringLiteral("Zoom end in ms"), QStringLiteral("ms")});
    parser.addOption({QStringLiteral("screenshot"), QStringLiteral("Save window screenshot and exit"), QStringLiteral("png")});
    parser.process(app);

    MainWindow window;

    // Without --csv, the sample CSV built into the executable (csvchartviewer.qrc)
    QString csvPath = parser.value(QStringLiteral("csv"));
    if (csvPath.isEmpty()) {
        csvPath = QStringLiteral(":/csvchartviewer/sample_telemetry.csv");
    }
    window.loadCsvFile(csvPath);

    auto *chart = window.chart();
    if (parser.isSet(QStringLiteral("zoom-start-ms")) && parser.isSet(QStringLiteral("zoom-end-ms"))) {
        const auto s = std::chrono::milliseconds(parser.value(QStringLiteral("zoom-start-ms")).toLongLong());
        const auto e = std::chrono::milliseconds(parser.value(QStringLiteral("zoom-end-ms")).toLongLong());
        chart->setXRange(s, e);
    }
    if (parser.isSet(QStringLiteral("cursor-a-ms"))) {
        const auto a = std::chrono::milliseconds(parser.value(QStringLiteral("cursor-a-ms")).toLongLong());
        chart->setCursorPosition(QtIndustrialWidgets::AnalysisChart::Cursor::A, a);
    }
    if (parser.isSet(QStringLiteral("cursor-b-ms"))) {
        const auto b = std::chrono::milliseconds(parser.value(QStringLiteral("cursor-b-ms")).toLongLong());
        chart->setCursorPosition(QtIndustrialWidgets::AnalysisChart::Cursor::B, b);
    }

    window.show();

    if (parser.isSet(QStringLiteral("screenshot"))) {
        const QString outPng = parser.value(QStringLiteral("screenshot"));
        QTimer::singleShot(150, &window, [&window, outPng]() {
            window.grab().save(outPng);
            QApplication::quit();
        });
    }

    return app.exec();
}
