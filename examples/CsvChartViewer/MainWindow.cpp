// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#include "MainWindow.h"

#include <QAction>
#include <QApplication>
#include <QColor>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QStatusBar>
#include <QTableWidget>
#include <QTextStream>
#include <QToolBar>
#include <QVBoxLayout>
#include <QWidget>

#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <optional>
#include <vector>

using QtIndustrialWidgets::AnalysisChart;

namespace {

constexpr std::array<QRgb, 6> kChannelPalette = {
    0x38bdf8, // Sky Cyan
    0xfbbf24, // Amber
    0x4ade80, // Emerald
    0xf472b6, // Pink
    0xa78bfa, // Violet
    0xf87171  // Coral Red
};

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("CsvChartViewer — QtIndustrialWidgets AnalysisChart"));
    resize(1280, 800);
    applyDarkTheme();
    setupUi();
}

void MainWindow::applyDarkTheme()
{
    setStyleSheet(QStringLiteral(
        "QMainWindow, QWidget { background-color: #0f172a; color: #e2e8f0; font-family: 'Segoe UI'; }"
        "QToolBar { background-color: #1e293b; border-bottom: 1px solid #334155; spacing: 8px; padding: 6px; }"
        "QToolButton { background-color: #334155; color: #f8fafc; border-radius: 6px; padding: 6px 12px; font-weight: 600; }"
        "QToolButton:hover { background-color: #475569; }"
        "QToolButton:checked { background-color: #0284c7; color: #ffffff; }"
        "QTableWidget { background-color: #1e293b; border: 1px solid #334155; border-radius: 6px; gridline-color: #334155; }"
        "QHeaderView::section { background-color: #0f172a; color: #94a3b8; padding: 6px; border: none; border-bottom: 1px solid #334155; font-weight: 600; }"
        "QStatusBar { background-color: #1e293b; border-top: 1px solid #334155; color: #94a3b8; }"
    ));
}

void MainWindow::setupUi()
{
    auto *toolbar = addToolBar(QStringLiteral("Controls"));
    toolbar->setMovable(false);

    auto *openAction = toolbar->addAction(QStringLiteral("Open CSV..."));
    connect(openAction, &QAction::triggered, this, &MainWindow::openCsvDialog);

    auto *resetAction = toolbar->addAction(QStringLiteral("Reset View"));

    toolbar->addSeparator();

    m_cursorAAction = toolbar->addAction(QStringLiteral("Cursor A"));
    m_cursorAAction->setCheckable(true);
    m_cursorAAction->setChecked(true);

    m_cursorBAction = toolbar->addAction(QStringLiteral("Cursor B"));
    m_cursorBAction->setCheckable(true);
    m_cursorBAction->setChecked(true);

    auto *spacer = new QWidget(toolbar);
    spacer->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    toolbar->addWidget(spacer);

    m_deltaLabel = new QLabel(QStringLiteral("Δt: --"), toolbar);
    m_deltaLabel->setStyleSheet(QStringLiteral("color: #38bdf8; font-weight: 600; padding-right: 12px;"));
    toolbar->addWidget(m_deltaLabel);

    auto *central = new QWidget(this);
    auto *layout = new QVBoxLayout(central);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    m_chart = new AnalysisChart(central);
    m_chart->setGridVisible(true);
    m_chart->setLegendVisible(true);
    m_chart->setReadoutVisible(true);
    m_chart->setCursorVisible(AnalysisChart::Cursor::A, true);
    m_chart->setCursorVisible(AnalysisChart::Cursor::B, true);
    layout->addWidget(m_chart, 4);

    m_cursorTable = new QTableWidget(0, 4, central);
    m_cursorTable->setHorizontalHeaderLabels({
        QStringLiteral("Channel"),
        QStringLiteral("Cursor A (t, value)"),
        QStringLiteral("Cursor B (t, value)"),
        QStringLiteral("Δy (B - A)")
    });
    m_cursorTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    m_cursorTable->verticalHeader()->setVisible(false);
    m_cursorTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_cursorTable->setSelectionMode(QAbstractItemView::NoSelection);
    m_cursorTable->setMaximumHeight(165);
    layout->addWidget(m_cursorTable, 1);

    setCentralWidget(central);

    m_fileLabel = new QLabel(QStringLiteral("No file loaded"), this);
    statusBar()->addWidget(m_fileLabel);

    connect(resetAction, &QAction::triggered, m_chart, &AnalysisChart::resetView);
    connect(m_cursorAAction, &QAction::toggled, this, [this](bool on) {
        m_chart->setCursorVisible(AnalysisChart::Cursor::A, on);
    });
    connect(m_cursorBAction, &QAction::toggled, this, [this](bool on) {
        m_chart->setCursorVisible(AnalysisChart::Cursor::B, on);
    });
    connect(m_chart, &AnalysisChart::cursorsChanged, this, &MainWindow::updateCursorTable);
    connect(m_chart, &AnalysisChart::channelsChanged, this, &MainWindow::updateCursorTable);
}

void MainWindow::openCsvDialog()
{
    const QString path = QFileDialog::getOpenFileName(
        this,
        QStringLiteral("Open Telemetry CSV"),
        QString(),
        QStringLiteral("CSV / Text Files (*.csv *.txt);;All Files (*)")
    );
    if (!path.isEmpty()) {
        loadCsvFile(path);
    }
}

bool MainWindow::loadCsvFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("Open Failed"),
                             QStringLiteral("Could not open %1").arg(filePath));
        return false;
    }

    QTextStream in(&file);
    QString headerLine;
    while (!in.atEnd()) {
        headerLine = in.readLine().trimmed();
        if (!headerLine.isEmpty() && !headerLine.startsWith(QLatin1Char('#'))) {
            break;
        }
    }

    const QStringList headers = headerLine.split(QLatin1Char(','), Qt::SkipEmptyParts);
    if (headers.size() < 2) {
        QMessageBox::warning(this, QStringLiteral("Invalid CSV"),
                             QStringLiteral("Expected time_ms column + at least 1 data column."));
        return false;
    }

    const int numChannels = headers.size() - 1;
    std::vector<std::chrono::nanoseconds> timestamps;
    std::vector<std::vector<double>> series(numChannels);

    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        const QStringList cols = line.split(QLatin1Char(','));
        if (cols.size() < headers.size()) {
            continue;
        }
        bool okTime = false;
        const double timeMs = cols[0].trimmed().toDouble(&okTime);
        if (!okTime || !std::isfinite(timeMs)) {
            continue;
        }
        timestamps.push_back(std::chrono::nanoseconds(static_cast<long long>(timeMs * 1'000'000.0)));
        for (int c = 0; c < numChannels; ++c) {
            bool okVal = false;
            const double v = cols[c + 1].trimmed().toDouble(&okVal);
            series[c].push_back(okVal ? v : std::numeric_limits<double>::quiet_NaN());
        }
    }

    if (timestamps.empty()) {
        QMessageBox::warning(this, QStringLiteral("Empty CSV"),
                             QStringLiteral("No valid samples found in %1").arg(filePath));
        return false;
    }

    m_chart->removeAllChannels();
    m_channelIds.clear();

    for (int c = 0; c < numChannels; ++c) {
        const QColor color = QColor::fromRgb(kChannelPalette[c % kChannelPalette.size()]);
        const int id = m_chart->addChannel(headers[c + 1].trimmed(), color, 2.0);
        m_chart->setChannelData(id, timestamps.data(), series[c].data(),
                                static_cast<qsizetype>(timestamps.size()));
        m_channelIds.push_back(id);
    }

    m_chart->resetView();
    m_fileLabel->setText(QStringLiteral("%1  (%2 samples, %3 channels)")
                             .arg(QFileInfo(filePath).fileName())
                             .arg(timestamps.size())
                             .arg(numChannels));
    updateCursorTable();
    return true;
}

void MainWindow::updateCursorTable()
{
    const auto formatSample = [](const std::optional<AnalysisChart::Sample> &s) -> QString {
        if (!s.has_value() || !std::isfinite(s->value)) {
            return QStringLiteral("---");
        }
        const double sec = static_cast<double>(s->t.count()) / 1e9;
        return QStringLiteral("%1 s  |  %2").arg(sec, 0, 'f', 3).arg(s->value, 0, 'f', 2);
    };

    if (m_chart->isCursorVisible(AnalysisChart::Cursor::A) &&
        m_chart->isCursorVisible(AnalysisChart::Cursor::B)) {
        const double dtSec = static_cast<double>(m_chart->cursorDeltaTime().count()) / 1e9;
        m_deltaLabel->setText(QStringLiteral("Δt (B - A): %1 s").arg(dtSec, 0, 'f', 3));
    } else {
        m_deltaLabel->setText(QStringLiteral("Δt: --"));
    }

    m_cursorTable->setRowCount(m_channelIds.size());
    for (int row = 0; row < m_channelIds.size(); ++row) {
        const int id = m_channelIds[row];
        auto *nameItem = new QTableWidgetItem(m_chart->channelName(id));
        nameItem->setForeground(m_chart->channelColor(id));

        const auto sa = m_chart->cursorReadout(id, AnalysisChart::Cursor::A);
        const auto sb = m_chart->cursorReadout(id, AnalysisChart::Cursor::B);
        const auto dy = m_chart->cursorDeltaValue(id);

        m_cursorTable->setItem(row, 0, nameItem);
        m_cursorTable->setItem(row, 1, new QTableWidgetItem(formatSample(sa)));
        m_cursorTable->setItem(row, 2, new QTableWidgetItem(formatSample(sb)));
        m_cursorTable->setItem(
            row, 3,
            new QTableWidgetItem(dy.has_value() ? QString::number(*dy, 'f', 2)
                                                : QStringLiteral("---")));
    }
}
