// SPDX-FileCopyrightText: 2026 Paolo Sereno <pablitos1024@gmail.com>
//
// SPDX-License-Identifier: MIT

#pragma once

#include <QtIndustrialWidgets/AnalysisChart.h>

#include <QMainWindow>
#include <QString>
#include <QVector>

class QAction;
class QLabel;
class QTableWidget;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    bool loadCsvFile(const QString &filePath);
    QtIndustrialWidgets::AnalysisChart *chart() const { return m_chart; }

private Q_SLOTS:
    void openCsvDialog();
    void updateCursorTable();

private:
    void setupUi();
    void applyDarkTheme();

    QtIndustrialWidgets::AnalysisChart *m_chart{nullptr};
    QTableWidget *m_cursorTable{nullptr};
    QLabel *m_deltaLabel{nullptr};
    QLabel *m_fileLabel{nullptr};
    QAction *m_cursorAAction{nullptr};
    QAction *m_cursorBAction{nullptr};
    QVector<int> m_channelIds;
};
