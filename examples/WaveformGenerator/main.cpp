// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include "MainWindow.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QPixmap>
#include <QTimer>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("WaveformGenerator"));
    QCoreApplication::setApplicationVersion(QStringLiteral("1.0"));

    QCommandLineParser parser;
    parser.addHelpOption();
    parser.addOption({QStringLiteral("wave"), QStringLiteral("Waveform: sine, tri, sqr"), QStringLiteral("type")});
    parser.addOption({QStringLiteral("freq"), QStringLiteral("Frequency in Hz"), QStringLiteral("hz")});
    parser.addOption({QStringLiteral("active"), QStringLiteral("Start with generation active")});
    parser.addOption({QStringLiteral("screenshot"), QStringLiteral("Save screenshot and exit"), QStringLiteral("png")});
    parser.process(app);

    MainWindow window;

    if (parser.isSet(QStringLiteral("wave"))) {
        const QString w = parser.value(QStringLiteral("wave")).toLower();
        if (w == QStringLiteral("tri")) {
            window.setWaveformType(MainWindow::WaveformType::Triangle);
        } else if (w == QStringLiteral("sqr")) {
            window.setWaveformType(MainWindow::WaveformType::Square);
        } else {
            window.setWaveformType(MainWindow::WaveformType::Sine);
        }
    }
    if (parser.isSet(QStringLiteral("freq"))) {
        window.setFrequencyHz(parser.value(QStringLiteral("freq")).toDouble());
    }
    if (parser.isSet(QStringLiteral("active"))) {
        window.setGenerationActive(true);
    }

    window.show();

    if (parser.isSet(QStringLiteral("screenshot"))) {
        window.generateBurst(120);
        const QString outPng = parser.value(QStringLiteral("screenshot"));
        QTimer::singleShot(150, &window, [&window, outPng]() {
            window.grab().save(outPng);
            QApplication::quit();
        });
    }

    return app.exec();
}
