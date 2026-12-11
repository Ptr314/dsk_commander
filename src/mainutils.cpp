// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Mikhail Revzin <p3.141592653589793238462643@gmail.com>
// Part of the DISK Commander project: https://github.com/Ptr314/dsk_commander
// Description: Qt compatibility utilities and helper functions

#include <QComboBox>
#include <QFileInfo>
#include "mainutils.h"

dsk_tools::Files hostFilesFromPaths(const QStringList& paths)
{
    dsk_tools::Files files;
    for (const QString& path : paths) {
        const QFileInfo info(path);
        dsk_tools::UniversalFile file{};
        file.fs = dsk_tools::FS::Host;
        file.name = _toStdString(info.fileName());
        file.original_name = dsk_tools::strToBytes(file.name);
        file.is_dir = info.isDir();
        file.size = file.is_dir ? 0 : info.size();
        file.type_preferred = dsk_tools::PreferredType::Binary;
        file.metadata = dsk_tools::strToBytes(_toStdString(info.absoluteFilePath()));
        files.push_back(file);
    }
    return files;
}

void adjustComboBoxWidth(QComboBox* comboBox) {
    QFontMetrics fm(comboBox->font());
    int maxWidth = 0;
    for (int i = 0; i < comboBox->count(); ++i) {
        #if QT_VERSION < QT_VERSION_CHECK(5, 11, 0)
            int width = fm.width(comboBox->itemText(i));
        #else
            int width = fm.horizontalAdvance(comboBox->itemText(i));
        #endif
        if (width > maxWidth)
            maxWidth = width;
    }
    maxWidth += 30;
    comboBox->setMinimumWidth(maxWidth);
}

std::vector<std::string> get_types_from_map(const std::map<std::string, std::vector<std::string>>& m_subtypes) {
    std::vector<std::string> types;
    for (const auto& pair : m_subtypes) {
        types.push_back(pair.first);
    }
    return types;
}
