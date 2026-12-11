// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2025 Mikhail Revzin <p3.141592653589793238462643@gmail.com>
// Part of the DISK Commander project: https://github.com/Ptr314/dsk_commander
// Description: File panel UI

#pragma once
#include <QWidget>
#include <QToolBar>
#include <QLineEdit>
#include <QLabel>
#include <QComboBox>
#include <QCheckBox>
#include <QToolButton>
#include <QMenu>
#include <QDir>
#include <QSettings>
#include <QStandardItemModel>
#include <QAbstractItemView>
#include <QItemSelectionModel>
#include <functional>

#include "FileTable.h"
#include "dsk_tools/dsk_tools.h"

QT_BEGIN_NAMESPACE
class QFileSystemWatcher;
class QTimer;
QT_END_NAMESPACE

enum class panelMode {Host, Image};

// A QComboBox that emits a signal just before its popup is shown, so the owner
// can rebuild the item list on demand. Used by the two-level (drill-down) type
// selector to reset to the first level on every fresh open. showPopup() is
// virtual on both Qt 5 and Qt 6, so this is fully compatible.
class DrillDownComboBox : public QComboBox {
    Q_OBJECT
public:
    using QComboBox::QComboBox;

    // Marks the rows that only move between levels (the group rows and "Back"),
    // whose activation reopens the popup instead of closing it for good.
    void setNavigationPredicate(std::function<bool(int row)> fn) { m_isNavigationRow = std::move(fn); }

    void showPopup() override { emit popupAboutToBeShown(); QComboBox::showPopup(); }

    // Styles that flash the triggered item before closing the popup (macOS does)
    // make QComboBox::hidePopup() merely *schedule* the hide: it flashes the
    // selected row across two queued timers and hides the popup ~60 ms later,
    // long after activated() has been emitted. A popup reopened from that
    // handler - which is exactly what a navigation row does - was therefore
    // killed by the still pending hide, so the second level never stayed up on
    // macOS. Dropping the selection first leaves nothing to flash, which keeps
    // the hide synchronous; leaf rows keep their selection and with it the
    // native effect. clearSelection() does not touch the view's current index,
    // so the row being activated is still reported correctly.
    void hidePopup() override {
        if (m_isNavigationRow) {
            QAbstractItemView* v = view();
            QItemSelectionModel* sm = v ? v->selectionModel() : nullptr;
            const int row = v ? v->currentIndex().row() : -1;
            if (sm && row >= 0 && row < count() && m_isNavigationRow(row))
                sm->clearSelection();
        }
        QComboBox::hidePopup();
    }

signals:
    void popupAboutToBeShown();

private:
    std::function<bool(int row)> m_isNavigationRow;
};

class HostModel : public QStandardItemModel {
    Q_OBJECT
public:
    enum SortOrder {
        ByName,
        BySize,
        NoOrder
    };

    explicit HostModel(QObject *parent = nullptr);

    void setRootPath(const QString& path);
    void setNameFilters(const QStringList& filters);
    void setSortOrder(SortOrder order, bool ascending);
    void refresh();
    void goUp();
    QString currentPath() const { return m_currentPath; }
    QString filePath(const QModelIndex& index) const;
    QFileInfo fileInfo(const QModelIndex& index) const;
    bool isDir(const QModelIndex& index) const;
    SortOrder sortOrder() const { return m_sortOrder; }
    static QString formatSize(qint64 size) ;
    static QString formatDate(const QDateTime& dt);

private:
    QString m_currentPath;
    QStringList m_nameFilters;
    SortOrder m_sortOrder {ByName};
    bool m_sortAsc {true};
    bool m_isRoot {false};

    void populateModel();
};

class FilePanel : public QWidget {
    Q_OBJECT
public:
    explicit FilePanel(
        QWidget *parent,
        QSettings *settings,
        const QString ini_label,
        const QJsonObject & file_formats,
        const QJsonObject & file_types,
        const QJsonObject & file_systems,
        const dsk_tools::DiskDefs & diskdefs
        );

    QString currentDir() const { return currentPath; }
    QStringList selectedPaths() const;
    QString currentFilePath() const;
    void refresh();
    void setActive(bool active);
    void focusList();
    void retranslateUi();

    // Sorting methods
    void setSortOrder(HostModel::SortOrder order);
    int getSortOrder() const;

    // Show deleted files methods
    void setShowDeleted(bool show);
    bool getShowDeleted() const { return m_show_deleted; }

    // Mode getter
    panelMode getMode() const { return mode; }

    // Filesystem getter
    dsk_tools::fileSystem* getFileSystem() { return m_filesystem.get(); }
    const dsk_tools::fileSystem* getFileSystem() const { return m_filesystem.get(); }

    // DiskDefs getter (needed by ExplorerDialog to prepare a disk image on demand)
    const dsk_tools::DiskDefs& getDiskDefs() const { return m_diskdefs; }

    // Selection model getter (for MainWindow signal connections)
    QItemSelectionModel* tableSelectionModel() const {
        return tableView ? tableView->selectionModel() : nullptr;
    }

    // File operations
    int selectedCount() const;
    // Sizes of files the user has *explicitly* selected (Insert/Space/Shift-click).
    // Returns false if there is no explicit selection — the current row alone does
    // not count. `..` navigation entries are excluded.
    bool getExplicitSelectionStats(int & count, qint64 & totalSize) const;
    bool isIndexValid() const;
    bool allowPutFiles() const;
    dsk_tools::Files getSelectedFiles() const;
    // void putFiles(dsk_tools::fileSystem* sourceFs, const dsk_tools::Files & files, const QString & format, const bool copy);

    // Panel operations
    void onGoUp();
    void closeImage();
    void reloadImage();
    void reloadDirectory();
    void chooseDirectory();
    void showDirectoryHistory();

    // File watching (Image mode)
    void setImageWatchEnabled(bool enabled);
    void suppressNextImageWatch();

    // Image menu operations
    void saveImage();          // Save (stub for now)
    void saveImageAs();        // Save as...

    QString getSelectedFormat() const;
    QString getSelectedType() const;
    QString getSelectedFilesystem() const;
    dsk_tools::Files& getFiles() {return m_files;};
    dsk_tools::fileSystem* getFileSytem() {return m_filesystem.get();};
    QSettings* getSettings() {return (m_settings);};
    QModelIndex getCurrentIndex() const {return tableView->currentIndex();};
    dsk_tools::diskImage* getImage() {return m_image.get();};
    HostModel* getHostModel() {return host_model;};
    const QJsonObject* getFileFormats() {return &m_file_formats;};
    const QJsonObject* getFileTypes() {return &m_file_types;};
    const QJsonObject* getFileSystems() {return &m_file_systems;};
    std::string getLoadedFormat() {return m_current_format_id;};


    void dir();
    void setDirectory(const QString& path, bool restoreCursor = false);
    dsk_tools::Result openImage(QString path);
    void updateImageStatusIndicator() const;
    void storeTableState();
    void restoreTableState();
    void clearTableState();
    void highlight(const QString& title);
    void clearSelection() const;
    bool getAutoChecked() const {return autoCheck->isChecked();};
    dsk_tools::Result set_auto_combos(const std::string & file_name, std::string & format_id, std::string & type_id, std::string & filesystem_id);


protected:
    bool event(QEvent* event) override;
    void changeEvent(QEvent* event) override;

signals:
    void activated(FilePanel* self);
    void switchPanelRequested();
    void sortOrderChanged(int order);
    void panelModeChanged(panelMode newMode);

private slots:
    void onFilterChanged(int index);
    void onTypeActivated(int index);
    void onTypePopupAboutToShow();
    void onFsChanged(int index);
    void onAutoChanged(Qt::CheckState checked);
    void onPathEntered();
    void onItemDoubleClicked(const QModelIndex& index);
    void onHistoryMenuTriggered(QAction* action);
    void onWatchedFileChanged(const QString& path);
    void onWatchDebounceTimeout();

private:
    QToolBar* topToolBar {nullptr};
    QToolBar* filterToolBar {nullptr};
    QToolBar* typeToolBar {nullptr};
    FileTable* tableView {nullptr};
    QComboBox* filterCombo {nullptr};
    DrillDownComboBox* typeCombo {nullptr};
    QComboBox* fsCombo {nullptr};
    QCheckBox* autoCheck {nullptr};
    QToolButton* dirButton {nullptr};
    QToolButton* upButton {nullptr};
    QLineEdit* dirEdit {nullptr};
    QLabel* imageLabel {nullptr};  // Display image filename in Image mode
    QToolButton* saveButton {nullptr};  // Save button (Image mode only)
    QToolButton* saveAsButton {nullptr};  // Save As button (Image mode only)
    QMenu* historyMenu {nullptr};
    QLabel* dropHint {nullptr};
    bool m_dropRightButton {false};
    bool m_dropPending {false};
    enum class DropAction { None, Open, Add, Choose };
    HostModel * host_model {nullptr};
    QStandardItemModel * image_model {nullptr};
    QStringList m_directoryHistory;

    QString currentPath;

    // Drill-down type selector state. m_typeSelectedId is the authoritative
    // committed leaf type_id (the visible combo contents change while drilling).
    QString m_typeSelectedId;
    QString m_typeSelectedGroup;
    bool m_typeDrilling {false};

    panelMode mode {panelMode::Host};
    bool m_show_deleted {true};  // Default to showing deleted files

    QSettings * m_settings;
    QString m_ini_label;

    const QJsonObject & m_file_formats;
    const QJsonObject & m_file_types;
    const QJsonObject & m_file_systems;
    const dsk_tools::DiskDefs & m_diskdefs;

    std::unique_ptr<dsk_tools::diskImage> m_image {nullptr};
    std::unique_ptr<dsk_tools::fileSystem> m_filesystem {nullptr};

    // Loaded image metadata (Image mode only)
    std::string m_current_format_id;      // Physical format: "FILE_RAW_MSB", "FILE_AIM", "FILE_HXC_HFE", etc.
    std::string m_current_type_id;        // Disk type: "TYPE_AGAT_140", "TYPE_AGAT_840", etc.
    std::string m_current_filesystem_id;  // Filesystem: "FS_DOS33", "FS_SPRITEOS", "FS_CPM", etc.

    std::vector<dsk_tools::UniversalFile> m_files;
    HostModel::SortOrder m_sort_order {HostModel::SortOrder::NoOrder};
    bool m_sort_ascending {true};

    // Table state storage stack (for preserving position during nested updates)
    std::vector<std::pair<int, int>> m_tableStateStack;  // Stack of (row, scroll) pairs

    // External-change watching for the loaded image (Image mode)
    QFileSystemWatcher* m_imageWatcher {nullptr};
    QTimer* m_watchDebounce {nullptr};
    QString m_watchedImagePath;
    qint64 m_suppressWatchUntilMs {0};

    void setupPanel();
    void setupFilters();
    void populateFilterCombo();
    bool eventFilter(QObject* obj, QEvent* ev) override;
    bool handleDropEvent(QWidget* receiver, QEvent* event);
    bool canAddHostPaths(const QStringList& paths) const;
    void showDropHint(QWidget* area, const QString& text);
    void clearDropState();
    void performDrop(DropAction action, const QStringList& paths, const QPoint& globalPos);

    static void setComboBoxByItemData(QComboBox* comboBox, const QVariant& value);

    // A type can belong to several platforms while retaining one geometry ID.
    // Legacy names containing "::" supply a single platform as a fallback.
    void rebuildTypeTopLevel();                         // fill combo with groups + ungrouped leaves
    void drillIntoTypeGroup(const QString& group);      // fill combo with "Back" + members of a group
    void commitTypeSelection(const QString& type_id, bool user_initiated = false);   // commit a leaf: cascade fsCombo, save, warn
    void setTypeRestingDisplay(bool relabel = true);    // highlight the selected platform; show platform + short name when closed
    void selectType(const QString& type_id);            // programmatically select a leaf type
    QStringList currentFilterTypeIds() const;           // type_id list for the active extensions filter
    QString typeConfigName(const QString& type_id) const;  // raw (untranslated) config name
    QStringList typeGroupKeys(const QString& type_id) const;
    QString typeShortName(const QString& type_id) const;
    QString typeToolTip(const QString& type_id, const QString& group) const;

    void processImage(const std::string &filesystem_type);
    void updateTable();
    void setMode(panelMode new_mode);
    void updateToolbarVisibility() const;

    // Unsaved changes handling
    bool checkUnsavedChanges();

    // Image watching helpers
    void startWatchingImage(const QString& path);
    void stopWatchingImage();

    // Directory history methods
    void loadDirectoryHistory();
    void saveDirectoryHistory();
    void addToDirectoryHistory(const QString& path);
    void updateHistoryMenu();
};
