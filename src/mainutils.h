// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Mikhail Revzin <p3.141592653589793238462643@gmail.com>
// Part of the DISK Commander project: https://github.com/Ptr314/dsk_commander
// Description: Qt compatibility utilities and helper functions

#pragma once

#include <QString>
#include <string>
#include <QComboBox>
#include <QFont>
#include <QFontDatabase>
#include <QSettings>
#include "dsk_tools/dsk_tools.h"

// Qt 5.6 compatibility: QOverload was introduced in Qt 5.7
#if QT_VERSION < QT_VERSION_CHECK(5, 7, 0)
    template<typename... Args>
    struct QOverload
    {
        template<typename R, typename T>
        static constexpr auto of(R (T::*ptr)(Args...)) -> decltype(ptr) {
            return ptr;
        }
    };
#endif

inline std::string _toStdString(const QString& text) {
    // #ifdef _WIN32
    //     return std::string(text.toLocal8Bit().constData());
    // #else
    //     return std::string(text.toUtf8().constData());
    // #endif
    return std::string(text.toUtf8().constData());
}

inline QFont getMonospaceFont(int pointSize = 10) {
    QFont font;
#ifdef Q_OS_WIN
    font.setFamily("Consolas");
#else
    font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
#endif
    font.setPointSize(pointSize);
    return font;
}

// Returns the user-chosen viewer font if set in settings, otherwise the default monospace font.
inline QFont getViewerFont(const QSettings *settings) {
    if (settings) {
        const QString stored = settings->value("viewer/font", QString()).toString();
        if (!stored.isEmpty()) {
            QFont font;
            if (font.fromString(stored)) {
                return font;
            }
        }
    }
    return getMonospaceFont(10);
}

void adjustComboBoxWidth(QComboBox* comboBox);

dsk_tools::Files hostFilesFromPaths(const QStringList& paths);

std::vector<std::string> get_types_from_map(const std::map<std::string, std::vector<std::string>>& m_subtypes);
