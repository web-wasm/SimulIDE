/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QTreeWidget>
#include <QHeaderView>
#include <QToolButton>
#include <QLabel>
#include <QLineEdit>
#include <QInputDialog>
#include <QStyle>
#include <QIcon>
#include <QTimer>

#include <algorithm>

#include "sdexplorer.h"
#include "sdcard.h"
#include "theme.h"

// Unlike the components, this is a QObject: its own tr() already carries the
// "SdExplorer" translation context, so no simulideTr macro here.

namespace {

QString sizeText( quint32 bytes )
{
    if( bytes < 1024 )              return QString::number( bytes )+" B";
    if( bytes < 1024*1024 )         return QString::number( bytes/1024.0, 'f', 1 )+" KB";
    return QString::number( bytes/(1024.0*1024.0), 'f', 1 )+" MB";
}

QToolButton* makeButton( QWidget* parent, const QIcon& icon, const QString& tip )
{
    QToolButton* b = new QToolButton( parent );
    b->setIcon( icon );
    b->setToolTip( tip );
    b->setAutoRaise( true );
    return b;
}

} // namespace

SdExplorer::SdExplorer( SdCard* card, QWidget* parent )
          : QWidget( parent )
{
    m_card = card;

    QVBoxLayout* root = new QVBoxLayout( this );
    root->setContentsMargins( 0, 0, 0, 0 );
    root->setSpacing( 3 );

    // --- path row: where we are, and the buttons that act on it -------------
    QHBoxLayout* bar = new QHBoxLayout();
    bar->setContentsMargins( 0, 0, 0, 0 );
    bar->setSpacing( 2 );

    // Icons carry meaning here, so each one is the app's own icon for that
    // action where it has one: ":/cdup.svg" is what the file browser uses to go
    // up, ":/open.svg" is "load from a file" everywhere else. Deliberately NOT
    // ":/new.svg" (a new *file*) or ":/upload.svg" (flashing firmware to an
    // MCU) — both were misread. "New folder" has no icon in the set, so it
    // takes the style's own folder-creation icon.
    m_upButton = makeButton( this, Theme::icon(":/cdup.svg"), tr("Up one folder") );
    bar->addWidget( m_upButton );

    m_pathLabel = new QLabel( "/", this );
    m_pathLabel->setTextInteractionFlags( Qt::TextSelectableByMouse );
    bar->addWidget( m_pathLabel, 1 );

#ifdef __EMSCRIPTEN__
    const QString saveTip = tr("Download selected file");
#else
    const QString saveTip = tr("Save selected file");
#endif
    m_newDirButton   = makeButton( this, style()->standardIcon( QStyle::SP_FileDialogNewFolder ),
                                                                  tr("New folder") );
    m_uploadButton   = makeButton( this, Theme::icon(":/open.svg"),   tr("Add files here") );
    m_renameButton   = makeButton( this, Theme::icon(":/rename.svg"), tr("Rename") );
    m_downloadButton = makeButton( this, Theme::icon(":/save.svg"),   saveTip );
    m_refreshButton  = makeButton( this, Theme::icon(":/reload.svg"), tr("Refresh") );
    bar->addWidget( m_newDirButton );
    bar->addWidget( m_uploadButton );
    bar->addWidget( m_renameButton );
    bar->addWidget( m_downloadButton );
    bar->addWidget( m_refreshButton );
    root->addLayout( bar );

    // --- listing ------------------------------------------------------------
    m_list = new QTreeWidget( this );
    m_list->setColumnCount( 2 );
    m_list->setHeaderLabels( { tr("Name"), tr("Size") } );
    m_list->setRootIsDecorated( false );
    m_list->setUniformRowHeights( true );
    m_list->setSelectionMode( QAbstractItemView::SingleSelection );
    m_list->setEditTriggers( QAbstractItemView::NoEditTriggers );
    m_list->header()->setStretchLastSection( false );
    m_list->header()->setSectionResizeMode( 0, QHeaderView::Stretch );
    m_list->header()->setSectionResizeMode( 1, QHeaderView::ResizeToContents );
    m_list->setMinimumHeight( 120 );
    m_list->setMaximumHeight( 220 );
    root->addWidget( m_list );

    connect( m_list, &QTreeWidget::itemActivated    , this, &SdExplorer::onItemActivated );
    connect( m_list, &QTreeWidget::itemDoubleClicked, this, &SdExplorer::onItemActivated );
    connect( m_list, &QTreeWidget::itemSelectionChanged, this, &SdExplorer::onSelectionChanged );

    connect( m_upButton      , &QToolButton::clicked, this, &SdExplorer::goUp );
    connect( m_newDirButton  , &QToolButton::clicked, this, &SdExplorer::newFolder );
    connect( m_uploadButton  , &QToolButton::clicked, this, &SdExplorer::uploadHere );
    connect( m_renameButton  , &QToolButton::clicked, this, &SdExplorer::renameSelected );
    connect( m_downloadButton, &QToolButton::clicked, this, &SdExplorer::downloadSelected );
    connect( m_refreshButton , &QToolButton::clicked, this, &SdExplorer::refresh );

    // A running sketch writes to the card at its own pace and nothing tells us
    // when: poll while this widget is on screen. refresh() redraws only when
    // the listing actually changed, so this is invisible when idle.
    m_shownHasCard = false;
    m_drawn        = false;
    m_poll = new QTimer( this );
    m_poll->setInterval( 1000 );
    connect( m_poll, &QTimer::timeout, this, &SdExplorer::refresh );

    if( m_card ) m_card->setExplorer( this );

    refresh();
}

SdExplorer::~SdExplorer()
{
    // The poll timer is a child object, so Qt deletes it with this widget — but
    // stop it first: a timeout already queued must not reach refresh() while
    // the widget is being torn down, and refresh() touches the card.
    if( m_poll ) m_poll->stop();

    if( m_card ) m_card->unsetExplorer( this );
}

void SdExplorer::cardGone()
{
    m_card = nullptr;
    if( m_poll ) m_poll->stop();   // no card left to poll
    refresh();
}

void SdExplorer::showEvent( QShowEvent* event )
{
    QWidget::showEvent( event );

    refresh();          // the dialog was only hidden, so this may be stale
    m_poll->start();
}

void SdExplorer::hideEvent( QHideEvent* event )
{
    QWidget::hideEvent( event );
    m_poll->stop();     // nothing to see: don't read the card in the background
}

void SdExplorer::refresh()
{
    const bool hasCard = m_card && m_card->hasCard();

    QVector<SdFat::DirEntry> entries;
    if( hasCard )
    {
        bool ok = false;
        entries = m_card->listCardDir( m_path, &ok );

        // The folder can vanish under us: a sketch deleted it, or the card was
        // reformatted while this window stayed open. Fall back to the root.
        if( !ok && !m_path.isEmpty() ){
            m_path.clear();
            entries = m_card->listCardDir( m_path, &ok );
        }
        std::sort( entries.begin(), entries.end(),      // sort before caching,
            []( const SdFat::DirEntry& a, const SdFat::DirEntry& b )
            {                                           // so the cache and the
                if( a.isDir != b.isDir ) return a.isDir;   // folders first
                return a.name.compare( b.name, Qt::CaseInsensitive ) < 0;
            });                                         // view always agree
    }

    // Polling must not disturb the user: when nothing changed, leave the tree
    // exactly as it is — rebuilding it would drop the selection and scroll
    // position once a second.
    if( m_drawn && hasCard == m_shownHasCard && m_path == m_shownPath && entries == m_shown ) return;

    m_shownHasCard = hasCard;
    m_shownPath    = m_path;
    m_shown        = entries;
    m_drawn        = true;

    const QString wasSelected = selectedName();   // keep it across the rebuild
    m_list->clear();

    m_newDirButton->setEnabled( hasCard );
    m_uploadButton->setEnabled( hasCard );
    m_refreshButton->setEnabled( hasCard );

    if( !hasCard ){
        m_pathLabel->setText( tr("No card — format one or insert an .img file") );
        m_upButton->setEnabled( false );
        onSelectionChanged();
        return;
    }

    m_pathLabel->setText( "/"+m_path );
    m_upButton->setEnabled( !m_path.isEmpty() );

    const QIcon dirIcon  = style()->standardIcon( QStyle::SP_DirIcon );
    const QIcon fileIcon = style()->standardIcon( QStyle::SP_FileIcon );

    for( const SdFat::DirEntry& entry : entries )
    {
        QTreeWidgetItem* item = new QTreeWidgetItem( m_list );
        item->setText( 0, entry.name );
        item->setIcon( 0, entry.isDir ? dirIcon : fileIcon );
        item->setText( 1, entry.isDir ? QString() : sizeText( entry.size ) );
        item->setTextAlignment( 1, Qt::AlignRight | Qt::AlignVCenter );
        item->setData( 0, Qt::UserRole, entry.isDir );

        if( entry.name == wasSelected ) m_list->setCurrentItem( item );
    }
    if( entries.isEmpty() )
    {
        QTreeWidgetItem* item = new QTreeWidgetItem( m_list );
        item->setText( 0, tr("(empty)") );
        item->setDisabled( true );
    }
    onSelectionChanged();
}

QString SdExplorer::selectedName( bool* isDir )
{
    QTreeWidgetItem* item = m_list->currentItem();
    if( !item || item->isDisabled() ) return QString();
    if( isDir ) *isDir = item->data( 0, Qt::UserRole ).toBool();
    return item->text( 0 );
}

QString SdExplorer::childPath( const QString& name )
{
    return m_path.isEmpty() ? name : m_path+"/"+name;
}

void SdExplorer::onSelectionChanged()
{
    bool isDir = false;
    const QString name = selectedName( &isDir );
    const bool hasCard = m_card && m_card->hasCard();

    m_renameButton->setEnabled( hasCard && !name.isEmpty() );
    m_downloadButton->setEnabled( hasCard && !name.isEmpty() && !isDir );
}

void SdExplorer::onItemActivated( QTreeWidgetItem* item, int )
{
    if( !item || item->isDisabled() ) return;

    if( item->data( 0, Qt::UserRole ).toBool() ){   // folder: go in
        m_path = childPath( item->text( 0 ) );
        refresh();
    }
    else downloadSelected();                        // file: hand it over
}

void SdExplorer::goUp()
{
    const int slash = m_path.lastIndexOf('/');
    m_path = (slash > 0) ? m_path.left( slash ) : QString();
    refresh();
}

void SdExplorer::newFolder()
{
    if( !m_card ) return;

    bool accepted = false;
    const QString name = QInputDialog::getText( this, tr("New Folder"), tr("Folder name:"),
                                                QLineEdit::Normal, "", &accepted );
    if( !accepted || name.isEmpty() ) return;

    if( m_card->makeFolder( m_path, name ) ) refresh();
}

void SdExplorer::uploadHere()
{
    if( !m_card ) return;

    // In the browser this returns before the file arrives; the card refreshes
    // us from its callback.
    m_card->uploadFilesTo( m_path );
    refresh();
}

void SdExplorer::renameSelected()
{
    if( !m_card ) return;

    const QString oldName = selectedName();
    if( oldName.isEmpty() ) return;

    bool accepted = false;
    const QString newName = QInputDialog::getText( this, tr("Rename"), tr("New name:"),
                                                   QLineEdit::Normal, oldName, &accepted );
    if( !accepted || newName.isEmpty() || newName == oldName ) return;

    if( m_card->renameCardEntry( m_path, oldName, newName ) ) refresh();
}

void SdExplorer::downloadSelected()
{
    if( !m_card ) return;

    bool isDir = false;
    const QString name = selectedName( &isDir );
    if( name.isEmpty() || isDir ) return;

    m_card->downloadCardFile( childPath( name ) );
}
