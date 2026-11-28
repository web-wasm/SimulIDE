/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QWidget>
#include <QVector>

#include "sdfat.h"

class SdCard;
class QTreeWidget;
class QTreeWidgetItem;
class QToolButton;
class QLabel;
class QTimer;

// A small file manager for the SD card, shown in the card's properties window.
// Browsing a folder, adding files, creating folders, renaming and downloading
// are all things a student needs before or after running a sketch, and the
// properties window is where they land when they double-click the component.
//
// It holds no state of its own beyond the folder being viewed: everything is
// read from the card image on each refresh, so a sketch that just wrote files
// shows up as soon as the view is refreshed.
class SdExplorer : public QWidget
{
    Q_OBJECT

    public:
        SdExplorer( SdCard* card, QWidget* parent=nullptr );
        ~SdExplorer();

    public slots:
        // Re-read the current folder. Called by the properties dialog on every
        // update, and by the card after asynchronous work (browser uploads).
        void refresh();

    public:
        // The card is being destroyed. ~CompBase() closes its properties dialog
        // with deleteLater(), so this widget outlives the component it belongs
        // to: without this the destructor below would call into freed memory.
        void cardGone();

    private slots:
        void onItemActivated( QTreeWidgetItem* item, int column );
        void onSelectionChanged();
        void goUp();
        void newFolder();
        void uploadHere();
        void renameSelected();
        void downloadSelected();

    protected:
        // The properties dialog is created once and only hidden when closed
        // (Component::slotProperties), so reopening it never rebuilds this
        // widget: refresh on show, or the user sees a stale listing.
        void showEvent( QShowEvent* event ) override;
        void hideEvent( QHideEvent* event ) override;

    private:
        QString selectedName( bool* isDir=nullptr );
        QString childPath( const QString& name );

        SdCard* m_card;
        QString m_path;          // folder being shown, "" = card root

        QLabel*      m_pathLabel;
        QTreeWidget* m_list;
        QToolButton* m_upButton;
        QToolButton* m_newDirButton;
        QToolButton* m_uploadButton;
        QToolButton* m_renameButton;
        QToolButton* m_downloadButton;
        QToolButton* m_refreshButton;

        // Files appear while a sketch runs, so the view polls the card. What is
        // currently drawn is kept here: an unchanged listing must not rebuild
        // the tree, or polling would fight the user for the selection.
        QTimer* m_poll;
        QVector<SdFat::DirEntry> m_shown;
        QString m_shownPath;
        bool    m_shownHasCard;
        bool    m_drawn;
};
