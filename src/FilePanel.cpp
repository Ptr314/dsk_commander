// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Mikhail Revzin <p3.141592653589793238462643@gmail.com>
// Part of the DISK Commander project: https://github.com/Ptr314/dsk_commander
// Description: File panel UI

#include <QFileDialog>
#include <QFile>
#include <QFileInfo>
#include <QHeaderView>
#include <QUrl>
#include <QDropEvent>
#include <QMimeData>
#include <QJsonArray>
#include <QHash>
#include <QMessageBox>
#include <QIcon>
#include <QDebug>
#include <QLocale>
#include <QCollator>
#include <QFont>
#include <QFontDatabase>
#include <QDateTime>
#include <memory>
#include <algorithm>
#include <fstream>
#include <QScrollBar>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QDateTime>

#include "./ui_fileinfodialog.h"

#include "FilePanel.h"
#include "mainutils.h"
#include "viewdialog.h"
#include "fileparamdialog.h"
#include "convertdialog.h"
#include "FileOperations.h"
#include "fs_host.h"
#include "host_helpers.h"

#include "dsk_tools/dsk_tools.h"

// ----------------------------------------------------------------------------
// Drill-down type selector: data roles and item kinds
// ----------------------------------------------------------------------------
namespace {
    const QString kTypeGroupDelim = QStringLiteral("::");
    // Item data roles on typeCombo items
    const int kTypeIdRole    = Qt::UserRole;       // leaf: type_id; group/back: empty
    const int kTypeKindRole  = Qt::UserRole + 1;   // TypeItemKind
    const int kTypeGroupRole = Qt::UserRole + 2;   // platform (group, back, or shared leaf)
    enum TypeItemKind { KindLeaf = 0, KindGroup = 1, KindBack = 2 };
}

// ============================================================================
// HostModel implementation
// ============================================================================

HostModel::HostModel(QObject *parent)
    : QStandardItemModel(parent)
{
    // Set up 3 columns with translatable headers
    setColumnCount(3);
    setHorizontalHeaderItem(0, new QStandardItem(FilePanel::tr("Name")));
    setHorizontalHeaderItem(1, new QStandardItem(FilePanel::tr("Size")));
    setHorizontalHeaderItem(2, new QStandardItem(FilePanel::tr("Date")));
}

void HostModel::setRootPath(const QString& path) {
    QDir dir(path);
    if (!dir.exists()) return;

    m_currentPath = dir.absolutePath();

    // Check if we're at a root directory
    QDir parentDir = dir;
    m_isRoot = !parentDir.cdUp();

    populateModel();
}

void HostModel::setNameFilters(const QStringList& filters) {
    m_nameFilters = filters;
}

void HostModel::setSortOrder(SortOrder order, bool ascending) {
    m_sortOrder = order;
    m_sortAsc = ascending;
    refresh();
}

void HostModel::refresh() {
    populateModel();
}

void HostModel::goUp() {
    if (m_isRoot) return;

    QDir dir(m_currentPath);
    if (dir.cdUp()) {
        setRootPath(dir.absolutePath());
    }
}

QString HostModel::filePath(const QModelIndex& index) const {
    if (!index.isValid()) return QString();

    QStandardItem* item = itemFromIndex(this->index(index.row(), 0));
    if (!item) return QString();

    return item->data(Qt::UserRole).toString();
}

QFileInfo HostModel::fileInfo(const QModelIndex& index) const {
    QString path = filePath(index);
    return QFileInfo(path);
}

bool HostModel::isDir(const QModelIndex& index) const {
    if (!index.isValid()) return false;

    QStandardItem* item = itemFromIndex(this->index(index.row(), 0));
    if (!item) return false;

    return item->data(Qt::UserRole + 1).toBool();
}

void HostModel::populateModel() {
    // Clear existing rows
    removeRows(0, rowCount());

    QDir dir(m_currentPath);

    // Add [..] entry if not at root
    if (!m_isRoot) {
        QList<QStandardItem*> items;

        // Column 0: Name [..]
        QStandardItem* nameItem = new QStandardItem("[..]");
        nameItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        nameItem->setData(QString(), Qt::UserRole);  // Empty path for [..]
        nameItem->setData(true, Qt::UserRole + 1);   // Mark as directory
        nameItem->setData(QIcon(":/icons/folder_open"), Qt::DecorationRole);  // Folder icon
        items.append(nameItem);

        // Column 1: Size (empty for [..])
        QStandardItem* sizeItem = new QStandardItem("");
        sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        items.append(sizeItem);

        // Column 2: Date (empty for [..])
        QStandardItem* dateItem = new QStandardItem("");
        dateItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        items.append(dateItem);

        appendRow(items);
    }

    // Get directory contents
    QDir::Filters filters = QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot | QDir::AllDirs;
    QFileInfoList entries = dir.entryInfoList(m_nameFilters, filters, QDir::NoSort);

    // Separate directories and files
    QFileInfoList directories;
    QFileInfoList files;

    for (const QFileInfo& info : entries) {
        if (info.isDir()) {
            directories.append(info);
        } else {
            files.append(info);
        }
    }

    // Sort directories and files separately
    auto sortByName = [this](const QFileInfo& a, const QFileInfo& b) {
        return m_sortAsc ? QString::localeAwareCompare(a.fileName(), b.fileName()) < 0 : QString::localeAwareCompare(a.fileName(), b.fileName()) > 0;
    };
    auto sortBySize = [this](const QFileInfo& a, const QFileInfo& b) {
        return m_sortAsc ? a.size() < b.size() : a.size() > b.size();
    };

    if (m_sortOrder == ByName) {
        std::sort(directories.begin(), directories.end(), sortByName);
        std::sort(files.begin(), files.end(), sortByName);
    } else if (m_sortOrder == BySize) {
        std::sort(directories.begin(), directories.end(), sortByName);  // Dirs still by name
        std::sort(files.begin(), files.end(), sortBySize);
    }
    // For NoOrder, use filesystem order (don't sort)

    // Add directories first
    for (const QFileInfo& info : directories) {
        QList<QStandardItem*> items;

        // Column 0: Name
        QStandardItem* nameItem = new QStandardItem("[" + info.fileName() + "]");
        nameItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        nameItem->setData(info.absoluteFilePath(), Qt::UserRole);
        nameItem->setData(true, Qt::UserRole + 1);
        nameItem->setData(QIcon(":/icons/folder_open"), Qt::DecorationRole);  // Folder icon
        items.append(nameItem);

        // Column 1: Size
        QStandardItem* sizeItem = new QStandardItem("<DIR>");
        sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        items.append(sizeItem);

        // Column 2: Date
        QStandardItem* dateItem = new QStandardItem(formatDate(info.lastModified()));
        dateItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        items.append(dateItem);

        appendRow(items);
    }

    // Then add files
    for (const QFileInfo& info : files) {
        QList<QStandardItem*> items;

        // Column 0: Name
        QStandardItem* nameItem = new QStandardItem(info.fileName());
        nameItem->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        nameItem->setData(info.absoluteFilePath(), Qt::UserRole);
        nameItem->setData(false, Qt::UserRole + 1);
        nameItem->setData(QIcon(":/icons/file_image"), Qt::DecorationRole);  // File icon
        items.append(nameItem);

        // Column 1: Size
        QStandardItem* sizeItem = new QStandardItem(formatSize(info.size()));
        sizeItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        items.append(sizeItem);

        // Column 2: Date
        QStandardItem* dateItem = new QStandardItem(formatDate(info.lastModified()));
        dateItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        items.append(dateItem);

        appendRow(items);
    }
}

QString HostModel::formatSize(qint64 size) {
    QString numStr = QString::number(size);
    QString result;
    int count = 0;
    for (int i = numStr.length() - 1; i >= 0; --i) {
        if (count == 3) {
            result.prepend('.');
            count = 0;
        }
        result.prepend(numStr[i]);
        count++;
    }
    return result;
}

QString HostModel::formatDate(const QDateTime& dt){
    return QLocale().toString(dt, QLocale::ShortFormat);
}


FilePanel::FilePanel(QWidget *parent, QSettings *settings, QString ini_label, const QJsonObject & file_formats, const QJsonObject & file_types, const QJsonObject & file_systems, const dsk_tools::DiskDefs & diskdefs) :
      QWidget(parent)
    , m_settings(settings)
    , m_ini_label(ini_label)
    , m_file_formats(file_formats)
    , m_file_types(file_types)
    , m_file_systems(file_systems)
    , m_diskdefs(diskdefs)
{
    setupPanel();
}

void FilePanel::setupPanel() {
    setAcceptDrops(true);
    QFont font = getMonospaceFont(10);

    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(2, 2, 2, 2);
    layout->setSpacing(3);

    // Model for the file system
    host_model = new HostModel(this);

    image_model = new QStandardItemModel(this);

    // Upper tooldar
    topToolBar = new QToolBar(this);

    upButton = new QToolButton(this);
    upButton->setText(FilePanel::tr("Up"));
    upButton->setIcon(QIcon(":/icons/up"));
    upButton->setToolTip(FilePanel::tr("Up"));
    upButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    upButton->setIconSize(QSize(24, 24));

    dirEdit = new QLineEdit(this);
    dirEdit->setPlaceholderText(FilePanel::tr("Enter path and press Enter..."));
    dirEdit->setMinimumWidth(30);

    dirButton = new QToolButton(this);
    dirButton->setObjectName("dirButton");
    dirButton->setText(FilePanel::tr("Choose..."));
    dirButton->setIcon(QIcon(":/icons/folder_open"));
    dirButton->setToolTip(FilePanel::tr("Choose..."));
    dirButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    dirButton->setIconSize(QSize(24, 24));

    historyMenu = new QMenu(this);
    dirButton->setMenu(historyMenu);
    dirButton->setPopupMode(QToolButton::MenuButtonPopup);

    // Image name label (shown in Image mode instead of dirEdit/dirButton)
    imageLabel = new QLabel(this);
    imageLabel->setObjectName("imageLabel");
    imageLabel->setAcceptDrops(true);
    imageLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    imageLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    imageLabel->hide();  // Initially hidden (starts in Host mode)

    // Save button (shown in Image mode)
    saveButton = new QToolButton(this);
    saveButton->setText(FilePanel::tr("Save"));
    saveButton->setIcon(QIcon(":/icons/icon"));
    saveButton->setToolTip(FilePanel::tr("Save disk image"));
    saveButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    saveButton->setIconSize(QSize(24, 24));
    saveButton->hide();  // Initially hidden (starts in Host mode)

    // Save As button (shown in Image mode)
    saveAsButton = new QToolButton(this);
    saveAsButton->setText(FilePanel::tr("Save as..."));
    saveAsButton->setIcon(QIcon(":/icons/convert"));
    saveAsButton->setToolTip(FilePanel::tr("Save disk image as..."));
    saveAsButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
    saveAsButton->setIconSize(QSize(24, 24));
    saveAsButton->hide();  // Initially hidden (starts in Host mode)

    auto *topContainer = new QWidget(topToolBar);
    auto *topLayout = new QHBoxLayout(topContainer);
    topLayout->setContentsMargins(0, 0, 0, 0);
    topLayout->setSpacing(5);
    topLayout->addWidget(upButton);
    topLayout->addWidget(dirEdit, 1);
    topLayout->addWidget(saveButton);
    topLayout->addWidget(saveAsButton);
    topLayout->addWidget(imageLabel, 1);  // Same stretch as dirEdit, both hidden/shown based on mode
    topLayout->addWidget(dirButton);

    topToolBar->addWidget(topContainer);

    connect(upButton,  &QToolButton::clicked, this, &FilePanel::onGoUp);
    connect(dirButton, &QToolButton::clicked, this, &FilePanel::chooseDirectory);
    connect(dirEdit,   &QLineEdit::returnPressed, this, &FilePanel::onPathEntered);
    connect(historyMenu, &QMenu::triggered, this, &FilePanel::onHistoryMenuTriggered);
    connect(saveButton, &QToolButton::clicked, this, &FilePanel::saveImage);
    connect(saveAsButton, &QToolButton::clicked, this, &FilePanel::saveImageAs);

    // Load and initialize directory history
    loadDirectoryHistory();
    updateHistoryMenu();

    // Main table with files using custom FileTable
    tableView = new FileTable(this);
    tableView->setFont(font);
    tableView->setAcceptDrops(true);
    tableView->viewport()->setAcceptDrops(true);

    dropHint = new QLabel(this);
    dropHint->setObjectName("dropHint");
    dropHint->setAttribute(Qt::WA_TransparentForMouseEvents);
    dropHint->setAlignment(Qt::AlignCenter);
    dropHint->setWordWrap(true);
    dropHint->setFrameStyle(QFrame::Box | QFrame::Plain);
    dropHint->setAutoFillBackground(true);
    dropHint->hide();

    // Connect FileTable signals to FilePanel slots
    connect(tableView, &FileTable::focusReceived, this, [this]() { emit activated(this); });
    connect(tableView, &FileTable::switchPanelRequested, this, &FilePanel::switchPanelRequested);
    connect(tableView, &FileTable::doubleClicked, this, &FilePanel::onItemDoubleClicked);
    connect(tableView, &FileTable::goUpRequested, this, &FilePanel::onGoUp);

    setMode(panelMode::Host);

    // Bottom toolbar
    filterToolBar = new QToolBar(this);
    typeToolBar = new QToolBar(this);
    setupFilters();

    // Install event filters for controls
    for (QObject* obj : {
                         static_cast<QObject*>(tableView),
                         static_cast<QObject*>(tableView->viewport()),
                         static_cast<QObject*>(filterCombo),
                         static_cast<QObject*>(dirButton),
                         static_cast<QObject*>(upButton),
                         static_cast<QObject*>(dirEdit),
                         static_cast<QObject*>(saveButton),
                         static_cast<QObject*>(saveAsButton),
                         static_cast<QObject*>(imageLabel)})
    {
        obj->installEventFilter(this);
    }

    // Adding elements
    layout->addWidget(topToolBar, 0);
    layout->addWidget(tableView, 1);
    layout->addWidget(filterToolBar, 0);
    layout->addWidget(typeToolBar, 0);

    layout->setStretch(1, 1); // Table consumes maximim
    setLayout(layout);

    // File watcher for external image changes (Image mode)
    m_imageWatcher = new QFileSystemWatcher(this);
    connect(m_imageWatcher, &QFileSystemWatcher::fileChanged,
            this, &FilePanel::onWatchedFileChanged);

    m_watchDebounce = new QTimer(this);
    m_watchDebounce->setSingleShot(true);
    m_watchDebounce->setInterval(300);
    connect(m_watchDebounce, &QTimer::timeout,
            this, &FilePanel::onWatchDebounceTimeout);

    // Starting path
    setDirectory(m_settings->value("directory/"+m_ini_label, QDir::currentPath()).toString());
}

void FilePanel::populateFilterCombo()
{
    filterCombo->clear();

    QVector<QPair<QString, QJsonObject>> entries;

    const QStringList keys = m_file_formats.keys();
    for (const QString& key : keys) {
        entries.append(qMakePair(key, m_file_formats[key].toObject()));
    }

    std::sort(entries.begin(), entries.end(), [](const QPair<QString, QJsonObject>& a, const QPair<QString, QJsonObject>& b) {
        int orderA = a.second["order"].toInt();
        int orderB = b.second["order"].toInt();
        if (orderA != orderB)
            return orderA < orderB;

        return a.second["name"].toString().toLower() < b.second["name"].toString().toLower();
    });


    for (const auto& pair : entries) {
        QString ff_id = pair.first;
        QJsonObject obj = m_file_formats[ff_id].toObject();
        if (obj["source"].toBool()) {
            QString name = QCoreApplication::translate("config", obj["name"].toString().toUtf8().constData());
            filterCombo->addItem(
                QString("%1 (%2)").arg(name, obj["extensions"].toString().replace(";", "; ")),
                ff_id
                );
        }
    }
}

void FilePanel::setupFilters()
{
    QString filter_def = m_settings->value("directory/"+m_ini_label+"_file_filter", "").toString();
    QString type_def = m_settings->value("directory/"+m_ini_label+"_type_filter", "").toString();
    QString filesystem_def = m_settings->value("directory/"+m_ini_label+"_filesystem", "").toString();
    const QString platform_def = m_settings->value("directory/"+m_ini_label+"_type_platform", "").toString();

    // Extensions filter ------------------------------------------------------
    filterCombo = new QComboBox(this);

    populateFilterCombo();
    filterCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    filterCombo->setMinimumWidth(30);

    filterToolBar->addWidget(filterCombo);

    connect(filterCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FilePanel::onFilterChanged);

    // Type & filesystem -----------------------------------------
    typeCombo = new DrillDownComboBox(this);
    // Group and "Back" rows reopen the popup on the next level instead of
    // closing it; the combo needs to know them (see DrillDownComboBox::hidePopup()).
    typeCombo->setNavigationPredicate([this](int row) {
        const int kind = typeCombo->itemData(row, kTypeKindRole).toInt();
        return kind == KindGroup || kind == KindBack;
    });
    typeCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    typeCombo->setMinimumWidth(30);

    fsCombo = new QComboBox(this);
    fsCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    fsCombo->setMinimumWidth(30);

    autoCheck = new QCheckBox(FilePanel::tr("Auto"), this);
    autoCheck->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);

    auto *container = new QWidget(typeToolBar);
    auto *layout = new QHBoxLayout(container);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(10);
    layout->addWidget(typeCombo, 1);
    layout->addWidget(fsCombo, 1);
    layout->addWidget(autoCheck, 0);

    typeToolBar->addWidget(container);

    connect(typeCombo, QOverload<int>::of(&QComboBox::activated),
            this, &FilePanel::onTypeActivated);
    connect(typeCombo, &DrillDownComboBox::popupAboutToBeShown,
            this, &FilePanel::onTypePopupAboutToShow);
    connect(fsCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, &FilePanel::onFsChanged);
#if QT_VERSION >= QT_VERSION_CHECK(5, 7, 0)
    connect(autoCheck, QOverload<Qt::CheckState>::of(&QCheckBox::checkStateChanged),
            this, &FilePanel::onAutoChanged);
#else
    connect(autoCheck, &QCheckBox::stateChanged,
            this, [this](int state) { onAutoChanged(static_cast<Qt::CheckState>(state)); });
#endif

    QSignalBlocker block(filterCombo);
    setComboBoxByItemData(filterCombo, filter_def);
    onFilterChanged(filterCombo->currentIndex());   // Doing it manually for the first time

    m_typeSelectedGroup = platform_def;
    if (m_typeSelectedGroup.isEmpty()) {
        if (type_def.startsWith("TYPE_BK:") || filesystem_def == "FILESYSTEM_MKDOS")
            m_typeSelectedGroup = QStringLiteral("BK");
        else if (type_def.startsWith("TYPE_RT11:MZ-"))
            m_typeSelectedGroup = QStringLiteral("UKNC");
    }
    selectType(type_def);
    setComboBoxByItemData(fsCombo, filesystem_def);

    autoCheck->setChecked(m_settings->value("directory/"+m_ini_label+"_auto", 1).toInt()==1);

    // Load show_deleted preference (default to true)
    m_show_deleted = m_settings->value("directory/" + m_ini_label + "_show_deleted", 1).toInt() == 1;

    // Load sort order and ascending preference (default to NoOrder, ascending)
    m_sort_order = static_cast<HostModel::SortOrder>(m_settings->value("directory/" + m_ini_label + "_sort_order", static_cast<int>(HostModel::SortOrder::NoOrder)).toInt());
    m_sort_ascending = m_settings->value("directory/" + m_ini_label + "_sort_ascending", true).toBool();
    if (host_model) {
        host_model->setSortOrder(m_sort_order, m_sort_ascending);
    }
}

void FilePanel::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange) {
        retranslateUi();
    }
    QWidget::changeEvent(event);
}

void FilePanel::retranslateUi()
{
    // Retranslate HostModel column headers
    if (host_model) {
        host_model->setHorizontalHeaderItem(0, new QStandardItem(tr("Name")));
        host_model->setHorizontalHeaderItem(1, new QStandardItem(tr("Size")));
        host_model->setHorizontalHeaderItem(2, new QStandardItem(tr("Date")));
    }

    // Retranslate toolbar elements
    upButton->setToolTip(tr("Up"));
    dirButton->setToolTip(tr("Choose..."));
    dirEdit->setPlaceholderText(tr("Enter path and press Enter..."));
    autoCheck->setText(tr("Auto"));

    // Retranslate toolbar button labels
    if (saveButton) {
        saveButton->setText(tr("Save"));
        saveButton->setToolTip(tr("Save disk image"));
    }
    if (saveAsButton) {
        saveAsButton->setText(tr("Save as..."));
        saveAsButton->setToolTip(tr("Save disk image as..."));
    }

    // Refresh history menu to update translated strings
    updateHistoryMenu();

    // Refresh filterCombo - this will cascade to typeCombo and fsCombo
    QString savedFilter = filterCombo->currentData().toString();
    QString savedFs = fsCombo->currentData().toString();

    QSignalBlocker block(filterCombo);
    populateFilterCombo();
    setComboBoxByItemData(filterCombo, savedFilter);

    // Rebuild type/fs combos in the new language. The type selection is
    // preserved via m_typeSelectedId inside onFilterChanged -> selectType;
    // restore the filesystem selection afterwards (raw indices are meaningless
    // once the type list is hierarchical).
    onFilterChanged(filterCombo->currentIndex());
    setComboBoxByItemData(fsCombo, savedFs);
}

void FilePanel::setDirectory(const QString& path, bool restoreCursor) {
    if (path.isEmpty()) return;
    QDir dir(path);
    if (!dir.exists()) return;

    const QString newPath = dir.absolutePath();
    const bool isSameDir = (currentPath == newPath);
    currentPath = newPath;
    dirEdit->setText(currentPath);
    host_model->setRootPath(currentPath);
    tableView->setRootIndex(QModelIndex());  // QStandardItemModel doesn't use root index

    // Update filesystem if it's an fsHost instance
    if (m_filesystem && m_filesystem->get_fs() == dsk_tools::FS::Host) {
        m_filesystem->cd(_toStdString(currentPath));
    }

    m_settings->setValue("directory/"+m_ini_label, currentPath);

    // Update directory history
    addToDirectoryHistory(currentPath);
    updateHistoryMenu();

    // When entering a new Host-mode directory, place the cursor on the first
    // row so keyboard navigation works immediately (e.g. Enter on [..] to go
    // back). Skip if the caller will restore the cursor itself, or if this is
    // just a refresh of the same directory.
    if (!restoreCursor && !isSameDir && mode == panelMode::Host
        && tableView && tableView->model() && tableView->model()->rowCount() > 0) {
        const QModelIndex first = tableView->model()->index(0, 0);
        tableView->selectionModel()->clearSelection();
        tableView->selectionModel()->setCurrentIndex(first, QItemSelectionModel::NoUpdate);
    }
}

void FilePanel::chooseDirectory()
{
    emit activated(this);
    QString dir = QFileDialog::getExistingDirectory(this, FilePanel::tr("Choose a path"), currentPath);
    if (!dir.isEmpty()) {
        clearTableState();
        setDirectory(dir);
    }
}

void FilePanel::showDirectoryHistory()
{
    emit activated(this);
    if (mode != panelMode::Host) return;
    dirButton->showMenu();
}

void FilePanel::onFilterChanged(int index)
{
    emit activated(this);

    QString ff_id = filterCombo->itemData(index).toString();
    QJsonObject filter = m_file_formats[ff_id].toObject();

    // Rebuild the (possibly hierarchical) type selector for this filter, then
    // re-apply the previous selection if it is still available, otherwise fall
    // back to the first type the filter offers.
    rebuildTypeTopLevel();
    const QStringList type_ids = currentFilterTypeIds();
    if (type_ids.contains(m_typeSelectedId))
        selectType(m_typeSelectedId);
    else if (!type_ids.isEmpty())
        selectType(type_ids.first());

    QStringList filters = filter["extensions"].toString().split(";");
    host_model->setNameFilters(filters);
    host_model->refresh();  // Refresh to apply new filters

    m_settings->setValue("directory/"+m_ini_label+"_file_filter", ff_id);
}

QStringList FilePanel::currentFilterTypeIds() const
{
    QStringList result;
    const QString ff_id = filterCombo->currentData().toString();
    const QJsonObject filter = m_file_formats[ff_id].toObject();
    const QJsonArray types = filter["types"].toArray();
    if (types.empty()) {
        const QStringList keys = m_file_types.keys();
        for (const QString & k : keys) result.append(k);
    } else {
        for (const QJsonValue & v : types) result.append(v.toString());
    }
    return result;
}

// Raw (untranslated) config display name of a type, e.g. "Agat::140K".
QString FilePanel::typeConfigName(const QString& type_id) const
{
    return m_file_types[type_id].toObject()["name"].toString();
}

QStringList FilePanel::typeGroupKeys(const QString& type_id) const
{
    QStringList groups;
    const QJsonArray platforms = m_file_types[type_id].toObject()["platforms"].toArray();
    for (const QJsonValue & platform : platforms) {
        const QString key = platform.toString();
        if (!key.isEmpty() && !groups.contains(key)) groups.append(key);
    }
    if (!groups.isEmpty()) return groups;
    const QString raw = typeConfigName(type_id);
    const int pos = raw.indexOf(kTypeGroupDelim);
    if (pos > 0) groups.append(raw.left(pos));
    return groups;
}

QString FilePanel::typeShortName(const QString& type_id) const
{
    const QString raw = typeConfigName(type_id);
    const int pos = raw.indexOf(kTypeGroupDelim);
    const QString label = pos > 0 ? raw.mid(pos + kTypeGroupDelim.size()) : raw;
    return QCoreApplication::translate("config", label.toUtf8().constData());
}

QString FilePanel::typeToolTip(const QString& type_id, const QString& group) const
{
    const QString description = m_file_types[type_id].toObject()["description"].toString();
    const QString detail = description.isEmpty() ? typeShortName(type_id)
        : QCoreApplication::translate("config", description.toUtf8().constData());
    if (group.isEmpty()) return detail;
    return QCoreApplication::translate("config", group.toUtf8().constData()) + ": " + detail;
}

// Sort the first level by translated platform names in the interface locale.
// Shared types reference the same geometry from every applicable platform.
void FilePanel::rebuildTypeTopLevel()
{
    QSignalBlocker block(typeCombo);
    typeCombo->clear();

    const QStringList type_ids = currentFilterTypeIds();

    // Collect unique platforms independently of the geometry definition order.
    QStringList added_groups;
    QStringList ungrouped;
    for (const QString & type_id : type_ids) {
        const QStringList groups = typeGroupKeys(type_id);
        if (!groups.isEmpty()) {
            for (const QString & key : groups) {
                if (!added_groups.contains(key)) {
                    added_groups.append(key);
                }
            }
        } else {
            ungrouped.append(type_id);  // no platform delimiter
        }
    }

    QCollator collator(QLocale(m_settings->value("interface/language", QLocale().name()).toString()));
    collator.setCaseSensitivity(Qt::CaseInsensitive);
    std::stable_sort(added_groups.begin(), added_groups.end(), [&collator](const QString & a, const QString & b) {
        return collator.compare(QCoreApplication::translate("config", a.toUtf8().constData()),
                                QCoreApplication::translate("config", b.toUtf8().constData())) < 0;
    });
    for (const QString & key : added_groups) {
        const QString label = QCoreApplication::translate("config", key.toUtf8().constData());
        const int row = typeCombo->count();
        typeCombo->addItem(label + QStringLiteral(" »"));
        typeCombo->setItemData(row, QString(), kTypeIdRole);
        typeCombo->setItemData(row, KindGroup, kTypeKindRole);
        typeCombo->setItemData(row, key, kTypeGroupRole);
    }

    // Second pass: types without a platform.
    for (const QString & type_id : ungrouped) {
        const int row = typeCombo->count();
        typeCombo->addItem(typeShortName(type_id), type_id);
        typeCombo->setItemData(row, type_id, kTypeIdRole);
        typeCombo->setItemData(row, KindLeaf, kTypeKindRole);
    }
}

// Second-level rows show only the short disk name; the platform is already known.
void FilePanel::drillIntoTypeGroup(const QString& group)
{
    QSignalBlocker block(typeCombo);
    typeCombo->clear();

    int back = typeCombo->count();
    typeCombo->addItem(QStringLiteral("← ") + tr("Back"));  // "← Back"
    typeCombo->setItemData(back, QString(), kTypeIdRole);
    typeCombo->setItemData(back, KindBack, kTypeKindRole);
    typeCombo->setItemData(back, group, kTypeGroupRole);

    const QStringList type_ids = currentFilterTypeIds();
    for (const QString & type_id : type_ids) {
        if (typeGroupKeys(type_id).contains(group)) {
            const int row = typeCombo->count();
            typeCombo->addItem(typeShortName(type_id), type_id);
            typeCombo->setItemData(row, type_id, kTypeIdRole);
            typeCombo->setItemData(row, KindLeaf, kTypeKindRole);
            typeCombo->setItemData(row, group, kTypeGroupRole);
            typeCombo->setItemData(row, typeToolTip(type_id, group), Qt::ToolTipRole);
        }
    }
}

void FilePanel::onTypePopupAboutToShow()
{
    // Each fresh open starts at the first level, unless we are mid-drill
    // (programmatically reopening the popup to reveal a group's members).
    if (m_typeDrilling) return;
    rebuildTypeTopLevel();
    setTypeRestingDisplay(/*relabel=*/false);  // highlight, but keep "Group »" labels
}

void FilePanel::onTypeActivated(int index)
{
    emit activated(this);
    if (index < 0) return;

    const int kind = typeCombo->itemData(index, kTypeKindRole).toInt();
    if (kind == KindGroup) {
        const QString group = typeCombo->itemData(index, kTypeGroupRole).toString();
        m_typeDrilling = true;
        drillIntoTypeGroup(group);
        typeCombo->showPopup();
        m_typeDrilling = false;
    } else if (kind == KindBack) {
        m_typeDrilling = true;
        rebuildTypeTopLevel();
        setTypeRestingDisplay(/*relabel=*/false);
        typeCombo->showPopup();
        m_typeDrilling = false;
    } else {
        const QString type_id = typeCombo->itemData(index, kTypeIdRole).toString();
        m_typeSelectedGroup = typeCombo->itemData(index, kTypeGroupRole).toString();
        commitTypeSelection(type_id, /*user_initiated=*/true);
    }
}

// Commit a leaf type: remember it, cascade the filesystem combo, persist, and
// (only for genuine user changes) warn that an open image must be reopened.
void FilePanel::commitTypeSelection(const QString& type_id, bool user_initiated)
{
    if (type_id.isEmpty()) return;

    const bool changed = (type_id != m_typeSelectedId);
    m_typeSelectedId = type_id;
    const QStringList groups = typeGroupKeys(type_id);
    if (!groups.contains(m_typeSelectedGroup))
        m_typeSelectedGroup = groups.isEmpty() ? QString() : groups.first();
    m_settings->setValue("directory/"+m_ini_label+"_type_filter", type_id);
    m_settings->setValue("directory/"+m_ini_label+"_type_platform", m_typeSelectedGroup);

    const QString previous_fs = fsCombo->currentData().toString();
    fsCombo->clear();
    QJsonObject type = m_file_types[type_id].toObject();
    foreach (const QJsonValue & fs_val, type["filesystems"].toArray()) {
        QString fs_id = fs_val.toString();
        QJsonObject fs = m_file_systems[fs_id].toObject();
        QString name = QCoreApplication::translate("config", fs["name"].toString().toUtf8().constData());
        fsCombo->addItem(name, fs_id);
    }
    // Switching between shared geometries should keep the selected filesystem
    // whenever the new geometry also supports it.
    setComboBoxByItemData(fsCombo, previous_fs);

    // The combo may currently hold a drilled-in member list; rebuild the top
    // level so the resting display can find the row to highlight/relabel.
    rebuildTypeTopLevel();
    setTypeRestingDisplay();

    if (user_initiated && changed && mode==panelMode::Image)
        QMessageBox::warning(this, tr("Warning"), tr("To apply changes, you must close and reopen the image!"));
}

// Programmatically select a leaf type (used for restore / auto-detect / filter change).
void FilePanel::selectType(const QString& type_id)
{
    if (type_id.isEmpty()) return;
    const QString canonical = QString::fromStdString(dsk_tools::canonical_disk_type_id(type_id.toStdString()));
    commitTypeSelection(canonical, /*user_initiated=*/false);
}

// Highlight the committed selection in the top level. When relabel is true the
// group row shows platform + short name when closed; the popup uses platform only.
// Assumes the top level is currently built.
void FilePanel::setTypeRestingDisplay(bool relabel)
{
    if (m_typeSelectedId.isEmpty()) return;

    QSignalBlocker block(typeCombo);
    if (relabel) typeCombo->setToolTip(typeToolTip(m_typeSelectedId, m_typeSelectedGroup));

    // Leaf row present for a type without a platform group.
    for (int i = 0; i < typeCombo->count(); ++i) {
        if (typeCombo->itemData(i, kTypeKindRole).toInt() == KindLeaf
            && typeCombo->itemData(i, kTypeIdRole).toString() == m_typeSelectedId) {
            typeCombo->setCurrentIndex(i);
            return;
        }
    }

    // Retain the chosen platform even when several rows reference the same type ID.
    const QString group = m_typeSelectedGroup;
    if (group.isEmpty()) return;
    const QString full = QCoreApplication::translate("config", group.toUtf8().constData())
        + ": " + typeShortName(m_typeSelectedId);
    for (int i = 0; i < typeCombo->count(); ++i) {
        if (typeCombo->itemData(i, kTypeKindRole).toInt() == KindGroup
            && typeCombo->itemData(i, kTypeGroupRole).toString() == group) {
            if (relabel) typeCombo->setItemText(i, full);
            typeCombo->setCurrentIndex(i);
            return;
        }
    }
}

void FilePanel::onFsChanged(int index)
{
    emit activated(this);
    QString fs_id = fsCombo->itemData(index).toString();
    m_settings->setValue("directory/"+m_ini_label+"_filesystem", fs_id);

}

void FilePanel::setComboBoxByItemData(QComboBox* comboBox, const QVariant& value) {
    if (!comboBox || value.toString().isEmpty()) return;  // Защита от nullptr

    for (int i = 0; i < comboBox->count(); ++i) {
        if (comboBox->itemData(i) == value) {
            comboBox->setCurrentIndex(i);
            return;
        }
    }
}

void FilePanel::onAutoChanged(Qt::CheckState checked)
{
    emit activated(this);
    m_settings->setValue("directory/"+m_ini_label+"_auto", checked?1:0);
}

void FilePanel::onGoUp() {
    emit activated(this);
    if (mode==panelMode::Host) {
        QDir dir(currentPath);
        const QString prevDirName = QDir(currentPath).dirName();
        if (dir.cdUp()) {
            const bool hadState = !m_tableStateStack.empty();
            setDirectory(dir.absolutePath(), true);
            restoreTableState();
            if (!hadState && !prevDirName.isEmpty()) {
                highlight(prevDirName);
            }
        }
    } else {
        if (m_filesystem->is_root()) {
            // Check for unsaved changes before switching to Host mode
            if (!checkUnsavedChanges()) {
                return;  // User cancelled
            }
            setMode(panelMode::Host);
            setDirectory(currentPath);
        } else {
            m_filesystem->cd_up();
            dir();
        }
        restoreTableState();
    }
}

void FilePanel::reloadImage()
{
    emit activated(this);
    if (mode != panelMode::Image) return;
    if (!m_image) return;

    // If there are unsaved changes, ask the user (Yes / No).
    if (m_filesystem && m_filesystem->get_changed()) {
        const QMessageBox::StandardButton result = QMessageBox::question(
            this,
            FilePanel::tr("Unsaved Changes"),
            FilePanel::tr("The disk image has unsaved changes. Discard them and reload from disk?"),
            QMessageBox::Yes | QMessageBox::No,
            QMessageBox::No
        );
        if (result != QMessageBox::Yes) return;
    }

    const QString path = QString::fromStdString(m_image->file_name());
    if (path.isEmpty()) return;

    const QFileInfo fi(path);
    if (!fi.exists()) {
        QMessageBox::warning(
            this,
            FilePanel::tr("Reload"),
            FilePanel::tr("The image file no longer exists:\n%1").arg(path)
        );
        return;
    }

    // Save cursor row and scroll position so we can try to preserve them.
    const QModelIndex currentIdx = tableView ? tableView->currentIndex() : QModelIndex();
    const int savedRow = currentIdx.isValid() ? currentIdx.row() : 0;
    const int savedScroll = (tableView && tableView->verticalScrollBar())
                                ? tableView->verticalScrollBar()->value() : 0;

    // Reload using the stored format/type/filesystem ids so we don't disturb
    // the combo selections or run auto-detection again.
    const std::string format_id = m_current_format_id;
    const std::string type_id = m_current_type_id;
    const std::string filesystem_id = m_current_filesystem_id;

    image_model->removeRows(0, image_model->rowCount());

    m_image = dsk_tools::prepare_image(_toStdString(path), format_id, type_id, m_diskdefs);
    if (!m_image) {
        QMessageBox::critical(this, FilePanel::tr("Error"),
                              FilePanel::tr("Failed to reload image."));
        setMode(panelMode::Host);
        setDirectory(currentPath);
        return;
    }

    const auto check_result = m_image->check();
    if (!check_result) {
        QMessageBox::critical(this, FilePanel::tr("Error"), FileOperations::decodeError(check_result));
        setMode(panelMode::Host);
        setDirectory(currentPath);
        return;
    }

    const auto load_result = m_image->load();
    if (!load_result) {
        QMessageBox::critical(this, FilePanel::tr("Error"), FileOperations::decodeError(load_result));
        setMode(panelMode::Host);
        setDirectory(currentPath);
        return;
    }

    processImage(filesystem_id);

    // Restore cursor position (clamped to the new row count) and scroll.
    if (tableView && tableView->model()) {
        const int maxRow = tableView->model()->rowCount() - 1;
        if (maxRow >= 0 && tableView->selectionModel()) {
            const int rowToRestore = std::min(savedRow, maxRow);
            const QModelIndex index = tableView->model()->index(rowToRestore, 0);
            if (index.isValid()) {
                tableView->selectionModel()->clearSelection();
                tableView->selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
            }
        }
        if (tableView->verticalScrollBar()) {
            tableView->verticalScrollBar()->setValue(savedScroll);
        }
    }

    updateImageStatusIndicator();
}

void FilePanel::reloadDirectory()
{
    emit activated(this);
    if (mode != panelMode::Host) return;
    if (currentPath.isEmpty()) return;

    const QDir dir(currentPath);
    if (!dir.exists()) return;

    // Remember the highlighted file by name (not by row) so the cursor sticks
    // to the same entry across additions/removals on disk.
    QString savedName;
    if (tableView && tableView->currentIndex().isValid()) {
        const auto model = qobject_cast<QStandardItemModel*>(tableView->model());
        if (model) {
            const auto item = model->item(tableView->currentIndex().row(), 0);
            if (item) savedName = item->text();
        }
    }
    const int savedScroll = (tableView && tableView->verticalScrollBar())
                                ? tableView->verticalScrollBar()->value() : 0;

    setDirectory(currentPath, true);

    if (!savedName.isEmpty()) {
        const auto model = qobject_cast<QStandardItemModel*>(tableView->model());
        if (model) {
            for (int row = 0; row < model->rowCount(); ++row) {
                const auto item = model->item(row, 0);
                if (item && item->text() == savedName) {
                    const QModelIndex idx = model->index(row, 0);
                    tableView->selectionModel()->clearSelection();
                    tableView->selectionModel()->setCurrentIndex(idx, QItemSelectionModel::NoUpdate);
                    break;
                }
            }
        }
    }

    if (tableView && tableView->verticalScrollBar()) {
        tableView->verticalScrollBar()->setValue(savedScroll);
    }
}

void FilePanel::closeImage() {
    emit activated(this);
    if (mode != panelMode::Image) return;
    if (!checkUnsavedChanges()) return;

    // Each cd into an image subdir pushed a table-state entry. Discard those so
    // the final restoreTableState() pops the entry from when the image was opened,
    // putting the host cursor back on the image file.
    while (m_filesystem && !m_filesystem->is_root()) {
        m_filesystem->cd_up();
        if (!m_tableStateStack.empty()) {
            m_tableStateStack.pop_back();
        }
    }

    setMode(panelMode::Host);
    setDirectory(currentPath);
    restoreTableState();
}

bool FilePanel::checkUnsavedChanges()
{
    // Check if we're in Image mode and have unsaved changes
    if (mode != panelMode::Image || !m_filesystem || !m_filesystem->get_changed()) {
        return true;  // No unsaved changes, operation can proceed
    }

    // Show three-button dialog with Save as default
    const QMessageBox::StandardButton result = QMessageBox::question(
        this,
        FilePanel::tr("Unsaved Changes"),
        FilePanel::tr("The disk image has unsaved changes. Save before closing?"),
        QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
        QMessageBox::Yes  // Default button
    );

    if (result == QMessageBox::Save || result == QMessageBox::Yes) {
        // Save changes using ConvertDialog
        saveImageAs();

        // Check if save was successful
        if (m_filesystem && m_filesystem->get_changed()) {
            // Save was cancelled or failed, abort the mode switch
            return false;
        }
        return true;

    } else if (result == QMessageBox::Discard || result == QMessageBox::No) {
        return true;  // Discard changes and proceed

    } else {  // Cancel
        return false;  // Abort the operation
    }
}

void FilePanel::updateImageStatusIndicator() const
{
    if (mode == panelMode::Image && m_filesystem && m_filesystem->get_changed()) {
        // Add asterisk to indicate unsaved changes
        QString text = imageLabel->text();
        if (!text.startsWith("* ")) {
            imageLabel->setText("* " + text);
        }
        // Apply bold font to indicate modification
        QFont font = imageLabel->font();
        font.setBold(true);
        imageLabel->setFont(font);
    } else {
        // Remove asterisk if present
        if (mode == panelMode::Host) {
            QString path = dirEdit->text();
            if (path.startsWith("* ")) {
                dirEdit->setText(path.mid(2));
            }
        } else {
            QString text = imageLabel->text();
            if (text.startsWith("* ")) {
                imageLabel->setText(text.mid(2));
            }
            // Restore normal font
            QFont font = imageLabel->font();
            font.setBold(false);
            imageLabel->setFont(font);
        }
    }

    // Update Save button enabled state based on changes
    if (saveButton) {
        saveButton->setEnabled(
               mode == panelMode::Image
            && m_filesystem
            && m_filesystem->get_changed()
            && m_current_format_id=="FILE_RAW_MSB"
        );
    }
    // Save As is always enabled in Image mode
    if (saveAsButton) {
        const bool canExport = mode == panelMode::Image && m_filesystem != nullptr && dsk_tools::hasFlag(m_filesystem->get_caps(), dsk_tools::FSCaps::Export);
        saveAsButton->setEnabled(canExport);
    }
}

void FilePanel::onPathEntered() {
    emit activated(this);
    QString entered = dirEdit->text().trimmed();
    QDir dir(entered);
    if (dir.exists()) setDirectory(dir.absolutePath());
}

void FilePanel::onItemDoubleClicked(const QModelIndex& index) {
    emit activated(this);  // broadcast the activation
    if (!index.isValid()) return;
    FileOperations::openItem(this, this, index);
}

dsk_tools::Result FilePanel::set_auto_combos(const std::string & file_name, std::string & format_id, std::string & type_id, std::string & filesystem_id)
{
    const QString selected_format = filterCombo->itemData(filterCombo->currentIndex()).toString();

    const auto res = dsk_tools::detect_fdd_type(file_name, format_id, type_id, filesystem_id);
    if (!res) return res;

    setComboBoxByItemData(filterCombo, (selected_format != "FILE_ANY")?QString::fromStdString(format_id):"");
    if (filesystem_id == "FILESYSTEM_MKDOS") m_typeSelectedGroup = QStringLiteral("BK");
    selectType(QString::fromStdString(type_id));
    setComboBoxByItemData(fsCombo, QString::fromStdString(filesystem_id));

    return dsk_tools::Result::ok();
}

dsk_tools::Result FilePanel::openImage(QString path)
{
    // Detecting formats if necessary
    std::string format_id;
    std::string type_id;
    std::string filesystem_id;

    const QFileInfo fileInfo(path);
    const std::string file_name = _toStdString(fileInfo.absoluteFilePath());
    const QString selected_format = filterCombo->itemData(filterCombo->currentIndex()).toString();
    if (autoCheck->isChecked()) {
        // const auto res = dsk_tools::detect_fdd_type(file_name, format_id, type_id, filesystem_id);
        // if (!res) return res;
        //
        // setComboBoxByItemData(filterCombo, (selected_format != "FILE_ANY")?QString::fromStdString(format_id):"");
        // setComboBoxByItemData(typeCombo, QString::fromStdString(type_id));
        // setComboBoxByItemData(fsCombo, QString::fromStdString(filesystem_id));
        const auto res = set_auto_combos(file_name, format_id, type_id, filesystem_id);
        if (!res) return res;
    } else {
        type_id = "";
        filesystem_id = "";
        if (selected_format != "FILE_ANY") {
            format_id = filterCombo->itemData(filterCombo->currentIndex()).toString().toStdString();
        } else {
            dsk_tools::Result res = dsk_tools::detect_fdd_type(file_name, format_id, type_id, filesystem_id, true);
            type_id = "";
            filesystem_id = "";
        };
        if (type_id.empty()) type_id = getSelectedType().toStdString();
        if (filesystem_id.empty()) filesystem_id = fsCombo->itemData(fsCombo->currentIndex()).toString().toStdString();
    }

    // Load file

    image_model->removeRows(0, image_model->rowCount());

    m_image = dsk_tools::prepare_image(file_name, format_id, type_id, m_diskdefs);

    if (m_image != nullptr) {
        const auto check_result = m_image->check();
        if (!check_result) {
            // QMessageBox::critical(this, FilePanel::tr("Error"), FileOperations::decodeError(check_result));
            return check_result;
        }

        const auto load_result = m_image->load();
        if (!load_result) {
            // QMessageBox::critical(this, FilePanel::tr("Error"), FileOperations::decodeError(load_result));
            return load_result;
        }

        processImage(filesystem_id);
    } else {
        return dsk_tools::Result::error(dsk_tools::ErrorCode::LoadError, tr("Failed to prepare image - try another type or switch Auto mode on.").toStdString());
    }

    // Store loaded image metadata for later use (e.g., Save to original format)
    m_current_format_id = format_id;
    m_current_type_id = type_id;
    m_current_filesystem_id = filesystem_id;

    updateImageStatusIndicator();

    startWatchingImage(QString::fromStdString(file_name));

    return dsk_tools::Result::ok();
}

void FilePanel::processImage(const std::string &filesystem_type)
{
    m_filesystem = dsk_tools::prepare_filesystem(m_image.get(), filesystem_type, m_diskdefs);
    if (m_filesystem != nullptr) {
        auto open_res = m_filesystem->open();

        if (!open_res) {
            QMessageBox::critical(this, FilePanel::tr("Error"), FileOperations::decodeError(open_res));
            return;
        }

        setMode(panelMode::Image);

        // Clear selection immediately after model switch to prevent selection indices
        // from carrying over from the previous model (host mode) to the new model (image mode)
        tableView->clearSelection();

        dir();
    } else {
        QMessageBox::critical(this, FilePanel::tr("Error"), FilePanel::tr("File system initialization error!"));
    }
}

void FilePanel::setMode(panelMode new_mode)
{
    mode = new_mode;

    // Update toolbar widget visibility based on mode
    updateToolbarVisibility();

    if (mode==panelMode::Host) {
        // Clear loaded image metadata when closing image
        m_current_format_id.clear();
        m_current_type_id.clear();
        m_current_filesystem_id.clear();

        stopWatchingImage();

        tableView->setModel(host_model);
        tableView->setupForHostMode();
        m_filesystem = dsk_tools::make_unique<dsk_tools::fsHost>(nullptr);
    } else {
        tableView->setModel(image_model);
        tableView->setupForImageMode(*m_filesystem);
    }
    emit panelModeChanged(mode);
}

void FilePanel::updateToolbarVisibility() const
{
    if (mode == panelMode::Host) {
        // Host mode: show path input controls, hide image label
        dirEdit->show();
        dirButton->show();
        imageLabel->hide();
        saveButton->hide();
        saveAsButton->hide();
    } else {
        // Image mode: hide path input controls, show image label
        dirEdit->hide();
        dirButton->hide();
        imageLabel->show();
        saveButton->show();
        saveAsButton->show();

        // Update image label text
        if (m_image != nullptr) {
            QString fullPath = QString::fromStdString(m_image->file_name());
            QFileInfo fi(fullPath);
            imageLabel->setText(fi.fileName());  // Show basename only
            imageLabel->setToolTip(fullPath);    // Full path in tooltip
        } else {
            // Defensive: should not happen in normal flow
            imageLabel->setText(FilePanel::tr("(No image)"));
            imageLabel->setToolTip("");
        }
    }
}

void FilePanel::updateTable()
{
    const dsk_tools::FSCaps funcs = m_filesystem->get_caps();

    image_model->removeRows(0, image_model->rowCount());

    foreach (const dsk_tools::UniversalFile & f, m_files) {
        QList<QStandardItem*> items;

        if (dsk_tools::hasFlag(funcs, dsk_tools::FSCaps::Protect)) {
            auto * protect_item = new QStandardItem();
            protect_item->setText((f.is_protected)?"*":"");
            protect_item->setTextAlignment(Qt::AlignCenter);
            items.append(protect_item);
        }

        if (dsk_tools::hasFlag(funcs, dsk_tools::FSCaps::Types)) {
            auto * type_item = new QStandardItem();
            type_item->setText(QString::fromStdString(f.type_label));
            type_item->setTextAlignment(Qt::AlignCenter);
            items.append(type_item);
        }

        if (dsk_tools::hasFlag(funcs, dsk_tools::FSCaps::ExAttr)) {
            auto * type_item = new QStandardItem();
            type_item->setText(QString::fromStdString(m_filesystem->exattr(f)));
            type_item->setTextAlignment(Qt::AlignCenter);
            items.append(type_item);
        }

        QString file_name = QString::fromStdString(f.name);

        auto * size_item = new QStandardItem();
        size_item->setText((file_name != "..")?HostModel::formatSize(f.size):"");
        size_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        items.append(size_item);

        if (dsk_tools::hasFlag(funcs, dsk_tools::FSCaps::Date)) {
            QString date_text;
            if (f.date.valid()) {
                const QDate date(f.date.year, f.date.month, f.date.day);
                if (f.date.hour >= 0)
                    date_text = HostModel::formatDate(QDateTime(date, QTime(f.date.hour, qMax(0, static_cast<int>(f.date.minute)))));
                else
                    date_text = QLocale().toString(date, QLocale::ShortFormat);
            }
            auto * date_item = new QStandardItem(date_text);
            date_item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            items.append(date_item);
        }

        QStandardItem *nameItem;
        if (f.is_dir) {
            nameItem = new QStandardItem("[" + file_name + "]");
            QFont dirFont;
            dirFont.setBold(true);
            if (f.is_deleted) dirFont.setStrikeOut(true);
            nameItem->setFont(dirFont);
        } else {
            nameItem = new QStandardItem(file_name);
            if (f.is_deleted) {
                QFont fileFont;
                fileFont.setStrikeOut(true);
                nameItem->setFont(fileFont);
            }
        }
        items.append(nameItem);
        image_model->appendRow( items );
    }

    // The date format follows the locale, so the column is fitted to what it got
    if (dsk_tools::hasFlag(funcs, dsk_tools::FSCaps::Date)) {
        const int column = (dsk_tools::hasFlag(funcs, dsk_tools::FSCaps::Protect) ? 1 : 0)
                         + (dsk_tools::hasFlag(funcs, dsk_tools::FSCaps::Types) ? 1 : 0)
                         + (dsk_tools::hasFlag(funcs, dsk_tools::FSCaps::ExAttr) ? 1 : 0)
                         + 1;                                           // Size
        tableView->widenColumnToContents(column);
    }


#if QT_VERSION < QT_VERSION_CHECK(5, 15, 0)
    for (int row = 0; row < tableView->model()->rowCount(); ++row) {
        tableView->setRowHeight(row, 24);
    }
#endif


    // Set current index (focus) to first row, but don't select it
    // Selection should only happen through explicit user actions (Insert, +/-, right-click)
    int rowCount = image_model->rowCount();
    if (rowCount > 0) {
        QModelIndex firstIndex = image_model->index(0, 0);
        if (firstIndex.isValid()) {
            tableView->setCurrentIndex(firstIndex);
            tableView->setFocus(Qt::OtherFocusReason);
        }
    }

    // Ensure no accidental selection after populating model
    tableView->clearSelection();
}

void FilePanel::dir()
{
    dsk_tools::Files files;

    const dsk_tools::Result res = m_filesystem->dir(files, m_show_deleted);
    if (!res) {
        QMessageBox::critical(this, FilePanel::tr("Error"), FilePanel::tr("Error reading files list!"));
    }

    m_files.clear();
    if (getSortOrder() != HostModel::SortOrder::NoOrder) {
        // Separate directories and files
        dsk_tools::Files dirs_only;
        dsk_tools::Files files_only;

        for (const dsk_tools::UniversalFile& f : files) {
            if (f.is_dir) {
                dirs_only.push_back(f);
            } else {
                files_only.push_back(f);
            }
        }

        // Sort directories and files separately
        auto sortByName = [this](const dsk_tools::UniversalFile& a, const dsk_tools::UniversalFile& b) {
            return m_sort_ascending? a.name<b.name : a.name>b.name;
        };
        auto sortBySize = [this](const dsk_tools::UniversalFile& a, const dsk_tools::UniversalFile& b) {
            return m_sort_ascending? a.size<b.size : a.size>b.size;
        };

        if (getSortOrder() == HostModel::SortOrder::ByName) {
            std::sort(dirs_only.begin(), dirs_only.end(), sortByName);
            std::sort(files_only.begin(), files_only.end(), sortByName);
        } else {
            std::sort(dirs_only.begin(), dirs_only.end(), sortByName);  // Dirs still by name
            std::sort(files_only.begin(), files_only.end(), sortBySize);
        }
        m_files.insert(m_files.end(), dirs_only.begin(), dirs_only.end());
        m_files.insert(m_files.end(), files_only.begin(), files_only.end());
    }  else {
        m_files = files;
    }
    updateTable();
}

QStringList FilePanel::selectedPaths() const {
    QStringList paths;
    if (mode != panelMode::Host) return paths;  // Only works in Host mode
    if (!tableView->selectionModel()) return paths;
    const auto rows = tableView->selectionModel()->selectedRows(0);
    for (const auto& idx : rows) {
        QString path = host_model->filePath(idx);
        if (!path.isEmpty()) {  // Skip [..] entry which has empty path
            paths << path;
        }
    }
    if (paths.empty()) {
        QModelIndex current = tableView->currentIndex();
        if (current.isValid())
            paths << host_model->filePath(current);
    }
    return paths;
}

bool FilePanel::getExplicitSelectionStats(int & count, qint64 & totalSize) const {
    count = 0;
    totalSize = 0;

    QItemSelectionModel * selection = tableView ? tableView->selectionModel() : nullptr;
    if (!selection || !selection->hasSelection()) return false;

    const QModelIndexList rows = selection->selectedRows(0);
    if (rows.isEmpty()) return false;

    if (mode == panelMode::Host) {
        for (const auto & idx : rows) {
            const QString path = host_model->filePath(idx);
            if (path.isEmpty()) continue;  // skip [..] entry
            QFileInfo fi(path);
            if (!fi.isDir()) totalSize += fi.size();
            count++;
        }
    } else {
        for (const auto & idx : rows) {
            const int row = idx.row();
            if (row < 0 || row >= static_cast<int>(m_files.size())) continue;
            const auto & f = m_files[row];
            if (f.name == "..") continue;
            if (!f.is_dir) totalSize += f.size;
            count++;
        }
    }

    return count > 0;
}

int FilePanel::selectedCount() const {
    if (mode == panelMode::Host) {
        const int selected_count = selectedPaths().size();
        if (selected_count > 0)
            return selected_count;
    } else {
        QItemSelectionModel * selection = tableView->selectionModel();
        if (selection->hasSelection()) {
            QModelIndexList rows = selection->selectedRows();
            return rows.size();
        }
    }
    return tableView->currentIndex().isValid()?1:0;
}

bool FilePanel::isIndexValid() const {
        return tableView->currentIndex().isValid();
}

QString FilePanel::currentFilePath() const {
    if (mode != panelMode::Host) return QString();  // Only works in Host mode
    if (!tableView->selectionModel()) return QString();

    QModelIndex current = tableView->currentIndex();
    if (!current.isValid()) return QString();

    return host_model->filePath(current);
}

void FilePanel::refresh() {
    if (mode == panelMode::Host) {
        setDirectory(currentPath);
    } else {
        dir();
    }
    updateImageStatusIndicator();
}

void FilePanel::setActive(bool active) {
    if (tableView) {
        tableView->setActive(active);
    }
}

void FilePanel::focusList() {
    if (!tableView) return;

    // Ensure a valid current index before focusing. Without it, key handlers
    // gated on currentIndex().isValid() (Insert, Home, End, PageUp/Down) silently
    // do nothing on the very first keypress after startup, and MainWindow's
    // selectionChanged/currentChanged connections never fire to enable the
    // bottom-row file action buttons.
    if (!tableView->currentIndex().isValid() && tableView->selectionModel()) {
        const auto m = tableView->model();
        if (m && m->rowCount() > 0) {
            tableView->selectionModel()->setCurrentIndex(
                m->index(0, 0),
                QItemSelectionModel::NoUpdate
            );
        }
    }
    tableView->setFocus();
}

bool FilePanel::canAddHostPaths(const QStringList& paths) const
{
    if (mode != panelMode::Image || !m_filesystem || !allowPutFiles()) return false;
    const auto caps = m_filesystem->get_caps();
    for (const QString& path : paths) {
        if (QFileInfo(path).isDir() && !dsk_tools::hasFlag(caps, dsk_tools::FSCaps::MkDir)) return false;
    }
    return !paths.isEmpty();
}

void FilePanel::showDropHint(QWidget* area, const QString& text)
{
    QPalette colors = area->palette();
    QColor background = colors.color(QPalette::Highlight);
    background.setAlpha(220);
    colors.setColor(QPalette::Window, background);
    colors.setColor(QPalette::WindowText, colors.color(QPalette::HighlightedText));
    dropHint->setPalette(colors);
    dropHint->setText(text);
    dropHint->setGeometry(QRect(area->mapTo(this, QPoint()), area->size()).adjusted(1, 1, -1, -1));
    dropHint->show();
    dropHint->raise();
}

void FilePanel::clearDropState()
{
    m_dropRightButton = false;
    if (dropHint) dropHint->hide();
}

void FilePanel::performDrop(DropAction action, const QStringList& paths, const QPoint& globalPos)
{
    emit activated(this);
    focusList();
    if (action == DropAction::Choose) {
        QMenu menu(this);
        menu.setObjectName("dropMenu");
        QAction* open = menu.addAction(tr("Open as disk image"));
        QAction* add = menu.addAction(tr("Add to disk image"));
        open->setEnabled(paths.size() == 1 && QFileInfo(paths.first()).isFile());
        add->setEnabled(canAddHostPaths(paths));
        const QAction* selected = menu.exec(globalPos);
        if (!selected) return;
        action = selected == open ? DropAction::Open : DropAction::Add;
    }
    if (action == DropAction::Add) {
        FileOperations::addHostFiles(this, this, paths);
    } else if (action == DropAction::Open) {
        if (mode == panelMode::Image) {
            closeImage();
            if (mode == panelMode::Image) return;  // Closing was cancelled.
        }
        FileOperations::openHostPath(this, this, paths.first());
    }
    focusList();
}

bool FilePanel::handleDropEvent(QWidget* receiver, QEvent* event)
{
    if (event->type() == QEvent::DragLeave) {
        clearDropState();
        event->accept();
        return true;
    }
    if (event->type() != QEvent::DragEnter && event->type() != QEvent::DragMove
        && event->type() != QEvent::Drop) return false;

    auto* drop = static_cast<QDropEvent*>(event);
    if (event->type() == QEvent::DragEnter) clearDropState();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const Qt::MouseButtons buttons = drop->buttons();
    const Qt::KeyboardModifiers modifiers = drop->modifiers();
    const QPoint pos = drop->position().toPoint();
#else
    const Qt::MouseButtons buttons = drop->mouseButtons();
    const Qt::KeyboardModifiers modifiers = drop->keyboardModifiers();
    const QPoint pos = drop->pos();
#endif
    m_dropRightButton = m_dropRightButton || (buttons & Qt::RightButton);
    const QPoint panelPos = receiver->mapTo(this, pos);
    const QPoint globalPos = receiver->mapToGlobal(pos);
    const QList<QUrl> urls = drop->mimeData()->urls();
    QStringList paths;
    bool valid = !urls.isEmpty() && (drop->possibleActions() & Qt::CopyAction) && !m_dropPending;
    for (const QUrl& url : urls) {
        const QFileInfo info(url.toLocalFile());
        if (!url.isLocalFile() || !info.exists() || (!info.isFile() && !info.isDir())) valid = false;
        paths.append(info.absoluteFilePath());
    }

    DropAction action = DropAction::None;
    QWidget* hintArea = nullptr;
    QString hint;
    if (valid && mode == panelMode::Host) {
        if (paths.size() == 1) action = DropAction::Open;
    } else if (valid) {
        // Qt maps ControlModifier to Command on macOS with its default key mapping.
        if (m_dropRightButton || (modifiers & Qt::ControlModifier)) {
            action = DropAction::Choose;
            hintArea = tableView->viewport();
            hint = tr("Choose action");
        } else if (imageLabel->geometry().isValid()
                   && QRect(imageLabel->mapTo(this, QPoint()), imageLabel->size()).contains(panelPos)) {
            if (paths.size() == 1 && QFileInfo(paths.first()).isFile()) {
                action = DropAction::Open;
                hintArea = imageLabel;
                hint = tr("Open another disk image");
            }
        } else if (tableView->geometry().contains(panelPos) && canAddHostPaths(paths)) {
            action = DropAction::Add;
            hintArea = tableView->viewport();
            hint = tr("Add to the current disk image directory");
        }
    }
    if (action == DropAction::None) {
        if (dropHint) dropHint->hide();
        if (event->type() == QEvent::Drop) clearDropState();
        drop->ignore();
        return true;
    }

    drop->setDropAction(Qt::CopyAction);
    drop->accept();
    if (event->type() == QEvent::Drop) {
        clearDropState();
        m_dropPending = true;
        const auto targetFs = m_filesystem.get();
        // Finish the native drag before opening an image or showing modal dialogs.
        QTimer::singleShot(0, this, [this, action, paths, globalPos, targetFs]() {
            if (m_filesystem.get() == targetFs) performDrop(action, paths, globalPos);
            m_dropPending = false;
        });
    } else if (hintArea) {
        showDropHint(hintArea, hint);
    }
    return true;
}

bool FilePanel::event(QEvent* event)
{
    if (handleDropEvent(this, event)) return true;
    return QWidget::event(event);
}

bool FilePanel::eventFilter(QObject* obj, QEvent* ev) {
    // Handle table/viewport drops before Qt's model drop handling, and prevent
    // the path edit from inserting URL text instead of opening the dropped path.
    if (handleDropEvent(qobject_cast<QWidget*>(obj), ev)) return true;

    // Handle activation events for non-table controls
    // FileView handles its own events internally
    if ((ev->type() == QEvent::FocusIn || ev->type() == QEvent::MouseButtonPress)) {
        // Only emit activated for controls other than tableView
        // (tableView emits its own activated signal)
        if (obj != tableView && obj != tableView->viewport()) {
            emit activated(this);
        }
    }

    return QWidget::eventFilter(obj, ev);
}

void FilePanel::setSortOrder(HostModel::SortOrder order)
{
    if (m_sort_order == order)
        m_sort_ascending = !m_sort_ascending;
    else
        m_sort_ascending = true;

    m_sort_order = order;
    m_settings->setValue("directory/" + m_ini_label + "_sort_order", static_cast<int>(order));
    m_settings->setValue("directory/" + m_ini_label + "_sort_ascending", m_sort_ascending);
    if (mode == panelMode::Host && host_model) {
        host_model->setSortOrder(order, m_sort_ascending);
    } else {
        dir();
    }
    emit sortOrderChanged(order);
 }

int FilePanel::getSortOrder() const
{
    return m_sort_order;
}

void FilePanel::setShowDeleted(bool show) {
    if (m_show_deleted == show) return;  // No change

    m_show_deleted = show;
    m_settings->setValue("directory/" + m_ini_label + "_show_deleted", show ? 1 : 0);

    // Only refresh if in Image mode and filesystem is loaded
    if (mode == panelMode::Image && m_filesystem) {
        dir();
    }
}

bool FilePanel::allowPutFiles() const {
    return getMode() == panelMode::Host || dsk_tools::hasFlag(m_filesystem->get_caps(), dsk_tools::FSCaps::Add);
}

dsk_tools::Files FilePanel::getSelectedFiles() const {
    dsk_tools::Files files;

    if (mode == panelMode::Host) {
        return hostFilesFromPaths(selectedPaths());
    } else {
        QItemSelectionModel * selection = tableView->selectionModel();
        if (selection->hasSelection()) {
            QModelIndexList rows = selection->selectedRows();
            if (!rows.empty()) {
                for (auto index : rows) {
                    files.push_back(m_files[index.row()]);
                }
            }
        } else {
            QModelIndex index = tableView->currentIndex();
            if (index.isValid()) {
                files.push_back(m_files[index.row()]);
            }
        }
    }

    return files;
}

void FilePanel::saveImage()
{
    emit activated(this);
    FileOperations::saveImage(this, this);
}

void FilePanel::saveImageAs()
{
    emit activated(this);
    FileOperations::saveImageAs(this, this);
}

// ============================================================================
// Directory history implementation
// ============================================================================

void FilePanel::loadDirectoryHistory() {
    QString historyKey = "directory/" + m_ini_label + "_history";
    m_directoryHistory = m_settings->value(historyKey, QStringList()).toStringList();

    // Ensure max 10 items
    if (m_directoryHistory.size() > 10) {
        m_directoryHistory = m_directoryHistory.mid(0, 10);
    }
}

void FilePanel::saveDirectoryHistory() {
    QString historyKey = "directory/" + m_ini_label + "_history";
    m_settings->setValue(historyKey, m_directoryHistory);
}

void FilePanel::addToDirectoryHistory(const QString& path) {
    if (path.isEmpty()) return;

    // Remove if already exists (to move it to front)
    m_directoryHistory.removeAll(path);

    // Add to front
    m_directoryHistory.prepend(path);

    // Keep max 10 items
    if (m_directoryHistory.size() > 10) {
        m_directoryHistory.removeLast();
    }

    saveDirectoryHistory();
}

void FilePanel::updateHistoryMenu() {
    historyMenu->clear();

    // Remove non-existent directories from history
    QStringList validHistory;
    bool historyChanged = false;
    for (const QString& path : m_directoryHistory) {
        if (QDir(path).exists()) {
            validHistory.append(path);
        } else {
            historyChanged = true;
        }
    }

    if (historyChanged) {
        m_directoryHistory = validHistory;
        saveDirectoryHistory();
    }

    if (m_directoryHistory.isEmpty()) {
        QAction* emptyAction = historyMenu->addAction(FilePanel::tr("(No history)"));
        emptyAction->setEnabled(false);
        return;
    }

    // Add each directory to menu with shortened display
    for (const QString& path : m_directoryHistory) {
        // Shorten path with ellipsis in middle if too long
        QString displayPath = path;
        const int maxLength = 60;
        if (displayPath.length() > maxLength) {
            // Find a good split point (after drive letter on Windows, after / on Unix)
            int splitPos = displayPath.indexOf('/', 3);
            if (splitPos == -1) splitPos = displayPath.indexOf('\\', 3);
            if (splitPos == -1) splitPos = 10;

            QString start = displayPath.left(splitPos + 1);
            QString end = displayPath.right(maxLength - splitPos - 4);
            displayPath = start + "..." + end;
        }

        QAction* action = historyMenu->addAction(displayPath);
        action->setData(path);  // Store full path in data
        action->setToolTip(path);  // Show full path in tooltip
    }

    // Add separator and clear history option
    historyMenu->addSeparator();
    QAction* clearAction = historyMenu->addAction(FilePanel::tr("Clear history"));
    clearAction->setData("__clear__");
}

void FilePanel::onHistoryMenuTriggered(QAction* action) {
    if (!action) return;

    QString data = action->data().toString();

    if (data == "__clear__") {
        m_directoryHistory.clear();
        saveDirectoryHistory();
        updateHistoryMenu();
    } else if (!data.isEmpty()) {
        // Navigate to selected directory
        clearTableState();
        setDirectory(data);
    }
}

QString FilePanel::getSelectedFormat() const {
    return filterCombo->itemData(filterCombo->currentIndex()).toString();
}

QString FilePanel::getSelectedType() const {
    return m_typeSelectedId;
}

QString FilePanel::getSelectedFilesystem() const {
    return fsCombo->itemData(fsCombo->currentIndex()).toString();
}

void FilePanel::storeTableState()
{
    // qDebug() << "storeTableState";
    if (!tableView) return;

    // Store current row index
    const QModelIndex currentIdx = tableView->currentIndex();
    const int row = currentIdx.isValid() ? currentIdx.row() : 0;

    // Store vertical scroll bar position
    const int scroll = tableView->verticalScrollBar() ? tableView->verticalScrollBar()->value() : 0;

    // Push state onto the stack
    m_tableStateStack.push_back({row, scroll});
}

void FilePanel::restoreTableState()
{
    // if (m_tableStateStack.empty())
    //     qDebug() << "restoreTableState: empty";
    if (!tableView || !tableView->model() || m_tableStateStack.empty()) return;

    // Pop state from the stack
    const auto savedState = m_tableStateStack.back();
    const int savedRow = savedState.first;
    const int savedScroll = savedState.second;
    m_tableStateStack.pop_back();

    // Restore current row if valid
    const int maxRow = tableView->model()->rowCount() - 1;
    if (maxRow >= 0) {
        const int rowToRestore = std::min(savedRow, maxRow);
        const QModelIndex index = tableView->model()->index(rowToRestore, 0);
        if (index.isValid()) {
            tableView->selectionModel()->clearSelection();
            tableView->selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
        }
    }

    // Restore vertical scroll bar position
    if (tableView->verticalScrollBar()) {
        tableView->verticalScrollBar()->setValue(savedScroll);
    }
    // qDebug() << "restoreTableState: done";
}

void FilePanel::clearTableState()
{
    // qDebug() << "clearTableState";
    m_tableStateStack.clear();
}

void FilePanel::highlight(const QString& title)
{
    if (!tableView || !tableView->model()) return;

    const auto model = qobject_cast<QStandardItemModel*>(tableView->model());
    if (!model) return;

    // The first one for host and the last one for image
    const int column = getMode()==panelMode::Host ? 0 : model->columnCount() - 1;

    // Search through all rows to find a matching title
    for (int row = 0; row < model->rowCount(); ++row) {
        // Get the last item in the row (which is always the name item)
        const auto nameItem = model->item(row, column);
        if (!nameItem) continue;

        QString itemText = nameItem->text();

        // For image mode, directories have brackets like "[dirname]"
        // For comparing, we need to handle both plain names and bracketed names
        const QString bracketedTitle = "[" + title + "]";

        if (itemText == title || itemText == bracketedTitle) {
            // Found a match, set it as current
            const QModelIndex index = model->index(row, model->columnCount() - 1);
            if (index.isValid()) {
                tableView->selectionModel()->setCurrentIndex(index, QItemSelectionModel::NoUpdate);
                return;
            }
        }
    }
}

void FilePanel::clearSelection() const {
    tableView->clearSelection();
}

// ============================================================================
// External-change watching for the loaded image
// ============================================================================

void FilePanel::startWatchingImage(const QString& path)
{
    if (!m_imageWatcher || path.isEmpty()) return;

    // Replace any previously watched path with the new one.
    if (!m_watchedImagePath.isEmpty() && m_watchedImagePath != path) {
        m_imageWatcher->removePath(m_watchedImagePath);
    }
    m_watchedImagePath = path;

    const bool enabled = m_settings->value("files/watch_image_changes", true).toBool();
    if (!enabled) return;

    if (!m_imageWatcher->files().contains(path)) {
        m_imageWatcher->addPath(path);
    }
}

void FilePanel::stopWatchingImage()
{
    if (m_watchDebounce) m_watchDebounce->stop();
    if (m_imageWatcher && !m_watchedImagePath.isEmpty()) {
        m_imageWatcher->removePath(m_watchedImagePath);
    }
    m_watchedImagePath.clear();
    m_suppressWatchUntilMs = 0;
}

void FilePanel::setImageWatchEnabled(bool enabled)
{
    if (!m_imageWatcher) return;

    if (enabled) {
        // Begin watching the currently loaded image if any.
        if (mode == panelMode::Image && !m_watchedImagePath.isEmpty()
            && !m_imageWatcher->files().contains(m_watchedImagePath))
        {
            m_imageWatcher->addPath(m_watchedImagePath);
        }
    } else {
        if (m_watchDebounce) m_watchDebounce->stop();
        if (!m_watchedImagePath.isEmpty()) {
            m_imageWatcher->removePath(m_watchedImagePath);
        }
    }
}

void FilePanel::suppressNextImageWatch()
{
    // Ignore any watcher signals fired within the next ~2 seconds — used to
    // suppress the self-triggered reload when *we* write the image on Save.
    m_suppressWatchUntilMs = QDateTime::currentMSecsSinceEpoch() + 2000;
}

void FilePanel::onWatchedFileChanged(const QString& path)
{
    if (path != m_watchedImagePath) return;

    if (QDateTime::currentMSecsSinceEpoch() < m_suppressWatchUntilMs) {
        // Our own write — re-add the watcher path if a save-by-rename dropped it.
        if (m_imageWatcher && QFile::exists(path)
            && !m_imageWatcher->files().contains(path))
        {
            m_imageWatcher->addPath(path);
        }
        return;
    }

    // Debounce: chunked writes / save-by-rename can fire fileChanged multiple
    // times. Collapse them into one reload.
    if (m_watchDebounce) m_watchDebounce->start();
}

void FilePanel::onWatchDebounceTimeout()
{
    if (m_watchedImagePath.isEmpty()) return;

    // Save-by-rename drops the watch. Re-add the path if the file is back.
    if (m_imageWatcher && QFile::exists(m_watchedImagePath)
        && !m_imageWatcher->files().contains(m_watchedImagePath))
    {
        m_imageWatcher->addPath(m_watchedImagePath);
    }

    // Only reload if we're still showing the same image.
    if (mode != panelMode::Image || !m_image) return;
    if (QString::fromStdString(m_image->file_name()) != m_watchedImagePath) return;

    reloadImage();
}
