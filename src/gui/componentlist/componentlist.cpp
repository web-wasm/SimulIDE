/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <functional>

#include <QApplication>
#include <QDomDocument>
#include <QMessageBox>
#include <QXmlStreamReader>
#include <QMimeData>
#include <QSettings>
#include <QDebug>
#include <QDrag>
#include <QLineEdit>
#include <QMenu>
#include <QDir>
#include <QPainter>

#include "componentlist.h"
#include "treeitem.h"
#include "featuregate.h"
#include "mainwindow.h"
#include "circuit.h"
#include "circuitwidget.h"
#include "circuitview.h"
#include "installer.h"
#include "chip.h"
#include "proputils.h"
#include "utils.h"

#include "esp32.h"

ComponentList* ComponentList::m_pSelf = nullptr;

ComponentList::ComponentList( QWidget* parent )
             : QTreeWidget( parent )
             , m_mcDialog( this )
             , m_itemLibrary()
{
    m_pSelf = this;

    m_searchFilter = "";
    m_clickedItem = nullptr;

    m_mcDialog.setVisible( false );

    setDragEnabled( true );
    viewport()->setAcceptDrops( true );
    viewport()->setCursor( Qt::OpenHandCursor );

    // Keep keyboard focus on the search line edit — without this the tree
    // grabs focus on show() and swallows keystrokes via its built-in
    // keyboardSearch (default 400ms timeout), making chars never reach the
    // line edit. Esc is handled in the global eventFilter, so the tree
    // doesn't need focus for shortcut handling.
    setFocusPolicy( Qt::NoFocus );
    viewport()->setFocusPolicy( Qt::NoFocus );

    float scale = MainWindow::self()->fontScale();
    setIndentation( 12*scale );
    setRootIsDecorated( true );
    headerItem()->setHidden( true );
    setIconSize( QSize( 60*scale, 48*scale ));

    createList();

    qApp->installEventFilter( this );
}
ComponentList::~ComponentList(){}

void ComponentList::createList()
{
    this->clear();
    m_components.clear();
    m_categories.clear();
    m_categoryList.clear();
    m_dataFileList.clear();
    m_dirFileList.clear();

    LoadLibraryItems();

    QString userDir = MainWindow::self()->userPath();
    if( !userDir.isEmpty() && QDir( userDir ).exists() )
    {
        LoadCompSetAt( userDir );
        LoadCompSetAt( userDir+"/components" );
        loadTest( userDir );
    }
    QDir compSetDir = MainWindow::self()->getConfigPath("data");
    if( compSetDir.exists() ) LoadCompSetAt( compSetDir );

    compSetDir.setPath("./data");          // FIXME: provisional, used by QemuDevice
    LoadCompSetAt( compSetDir );

    MainWindow::self()->installer()->loadInstalled(); // Load Installed components

    m_listFile  = MainWindow::self()->getConfigPath("compList.xml");
    m_oldConfig = !QFile::exists( m_listFile ); // xml file doesn't exist: read old config
    if( !m_oldConfig ) readConfig(); // Read new xml config file

    hideEmptyCategories();
}

void ComponentList::hideEmptyCategories()
{
    // Walk the actual QTreeWidget depth-first (post-order) so children are
    // evaluated before their parents — once all a parent's children are
    // hidden, the parent gets hidden too. Walking the tree (not
    // m_categories/m_categoryList) reaches every category created by any
    // path: library, XML packs, installer, restored config.
    std::function<bool(QTreeWidgetItem*)> prune = [&]( QTreeWidgetItem* node ) -> bool {
        // Returns true if `node` should be visible after pruning.
        if( !node ) return false;
        bool isCategory = false;
        if( TreeItem* ti = dynamic_cast<TreeItem*>( node ) )
            isCategory = (ti->itemType() == categ_MAIN
                       || ti->itemType() == categ_CHILD);

        bool anyChildVisible = false;
        for( int i = 0; i < node->childCount(); ++i ){
            if( prune( node->child(i) ) ) anyChildVisible = true;
        }
        if( isCategory ){
            if( anyChildVisible ){
                node->setHidden( false );
                return true;
            }
            node->setHidden( true );
            return false;
        }
        // Leaf component: visibility is whatever it already is.
        return !node->isHidden();
    };
    for( int i = 0; i < topLevelItemCount(); ++i ) prune( topLevelItem( i ) );
}

void ComponentList::loadTest( QString userDir )
{
    QDir compSetDir( userDir );
    if( !compSetDir.cd("test") ) return;

    m_compSetDir.setPath( userDir );

    QStringList dirList = compSetDir.entryList( {"*"}, QDir::Dirs );
    if( dirList.isEmpty() ) return;

    qDebug() << "\n" << tr("    Loading Component sets at:")<< "\n" << compSetDir.absolutePath()<<"\n";

    TreeItem* catItem = getCategory("test");
    if( !catItem ) catItem = addCategory("test","test","","" );

    for( QString compName : dirList )
    {
        QString path = compName+"/"+compName;
        QString icon = getIcon( "test", compName );
        QString compFile;
        QString type;
        QString simPath = path+".sim2";
        if( !compSetDir.exists( simPath ) ) simPath = path+".sim1";

        if( compSetDir.exists( simPath ) )
        {
            if( icon.isEmpty() ) icon = ":/subc.svg";
            type = "Subcircuit";
            compFile = compSetDir.absoluteFilePath( simPath );
        }
        else if( compSetDir.exists( path+".mcu") )
        {
            if( icon.isEmpty() ) icon = ":/ic2.svg";
            type = "MCU";
        }
        if( !type.isEmpty() && !m_components.contains( compName ) )
        {
            addItem( compName, catItem, icon, type );
            m_dirFileList[ compName ] = compSetDir.absoluteFilePath( compName );
            if( !compFile.isEmpty() ) m_dataFileList[ compName ] = compFile;   // Save sim File used to create this item
        }
    }
}

void ComponentList::LoadLibraryItems()
{
    m_customComp = false;
    for( LibraryItem* item : m_itemLibrary.items() ) addLibraryItem( item );
    m_customComp = true;

    //addCategory("AVR"  , "AVR"  , "Micro", ":/ic2.svg");
    //addCategory("PIC"  , "PIC"  , "Micro", ":/ic2.svg");
    //addCategory("I51"  , "I51"  , "Micro", ":/ic2.svg");
    //addCategory("MCS65", "MCS65", "Micro", ":/ic2.svg");
    //addCategory("Z80"  , "Z80"  , "Micro", ":/ic2.svg");
    //addCategory("STM32", "STM32", "Micro", ":/ic2.svg");
    //addCategory("Espressif", "Espressif", "Micro", ":/ic2.svg");
    //addCategory("Arduino", "Arduino", "Micro", ":/ic2.svg");
    //addCategory("Shields", "Shields", "Micro", ":/ic2.svg");
}

void ComponentList::addLibraryItem( LibraryItem* item )
{
    QString category = item->category();

    QString icon = item->iconfile();
    QString iconFile = MainWindow::self()->getDataFilePath("images/"+icon );
    if( !QFile::exists( iconFile ) ) iconFile = ":/"+icon; // Image not in simulide data folder, use hardcoded image

    if( item->createItemFnPtr() )
    {
        // Concrete library items pass through the parent-supplied
        // FeatureGate blocklist. Category headers (no createItemFnPtr)
        // always show — they'll just have nothing under them if every
        // child is blocked, which is intentional and rare.
        if( !FeatureGate::self()->componentAllowed( item->type() ) ) return;

        TreeItem* catItem = getCategory( category );
        if( catItem ) addItem( item->name(), catItem, iconFile, item->type() );
    }
    else addCategory( item->name(), item->type(), category, iconFile );
}

void ComponentList::LoadCompSetAt( QDir compSetDir )
{
    m_compSetDir = compSetDir;

    compSetDir.setNameFilters( QStringList( "*.xml" ) );

    QStringList xmlList = compSetDir.entryList( QDir::Files );

    if( xmlList.isEmpty() ) return;                  // No component sets to load

    qDebug() << "\n" << tr("    Loading Component sets at:")<< "\n" << compSetDir.absolutePath()<<"\n";

    for( QString compSetName : xmlList )
    {
        QString compSetFilePath = compSetDir.absoluteFilePath( compSetName );
        if( !compSetFilePath.isEmpty() ) loadXml( compSetFilePath );
    }
    qDebug() << "\n";
}

void ComponentList::loadXml( QString xmlFile )
{
    m_xmlItems.clear();

    QFile file( xmlFile );
    if( !file.open( QFile::ReadOnly | QFile::Text ) ){
          qDebug() << "ComponentList::loadXml Cannot read file"<< Qt::endl << xmlFile << Qt::endl << file.errorString();
          return;
    }
    QXmlStreamReader reader( &file );
    if( !reader.readNextStartElement() ) return;

    if( reader.name() != QString("itemlib") ){
        qDebug() <<  "ComponentList::loadXml Error parsing file (itemlib):"<< Qt::endl << xmlFile;
        file.close();
        return;
    }
    while( reader.readNextStartElement() )
    {
        if( reader.name() != QString("itemset") ) { reader.skipCurrentElement(); continue;}

        QString icon = "";
        if( reader.attributes().hasAttribute("icon") )
        {
            icon = reader.attributes().value("icon").toString();
            if( !icon.startsWith(":/") )
                icon = MainWindow::self()->getDataFilePath("images/"+icon);
        }

        QString catFull = reader.attributes().value("category").toString();
        catFull.replace( "IC 74", "Logic/IC 74");
        QStringList catPath = catFull.split("/");

        TreeItem* catItem = nullptr;
        QString parent   = "";
        QString category = "";
        while( !catPath.isEmpty() )
        {
            parent = category;
            category = catPath.takeFirst();
            catItem = getCategory( category );
            if( !catItem /*&& !parent.isEmpty()*/ )
            {
                QString catTr = QObject::tr( category.toLocal8Bit() );
                catItem = addCategory( catTr, category, parent, icon );
            }
        }
        if( !catItem ) continue;

        QString type   = reader.attributes().value("type"  ).toString();
        QString folder = reader.attributes().value("folder").toString();


        while( reader.readNextStartElement() )
        {
            QString compFolder = QFileInfo( xmlFile ).absolutePath()+"/"+folder;

            if( reader.name() != QString("item") ) continue;

            QString name = reader.attributes().value("name").toString();

            // XML-loaded items aren't part of the C++ ItemLibrary, so the
            // parent's allowlist is applied here, by the `name` attribute.
            //
            // It hides the item from the palette and NOTHING MORE. Skipping the
            // element outright — which is what this used to do — also skipped
            // the m_dirFileList / m_dataFileList registration below, and those
            // are how everything in the app locates an XML-defined part's data
            // files. The part then could not be INSTANTIATED at all, including
            // by a circuit being loaded, which is a different and much worse
            // thing than not offering it in the palette.
            //
            // A board is what makes that fatal: an allowlist naming "Uno" but
            // not "mega328" let the board load as an empty shell — it draws
            // correctly, but its MCU fails with "Mcu::Mcu Files not found",
            // every internal connector reports a null startPin, and since there
            // is no Mcu the editor gets no source tab and the sketch has
            // nowhere to go. Registration is unconditional now; only the tree
            // insertion is gated, which is exactly how the C++ path behaves
            // (ItemLibrary::addItem registers everything, addLibraryItem
            // filters the tree).
            const bool showInPalette = FeatureGate::self()->componentAllowed( name );

            if( m_components.contains( name ) ) // Component exists, move to new position
            {
                if( showInPalette ){
                    TreeItem* item = m_components.value( name );
                    TreeItem* parentItem = item->parentItem();
                    parentItem->takeChild( parentItem->indexOfChild( item) );
                    catItem->addChild( item );
                    // parent() is null for a MAIN category — those are created
                    // with a null TreeItem parent and handed to
                    // addTopLevelItem(), and a single-segment `category="X"`
                    // puts components directly under one. Emptying such a
                    // category here used to walk straight into a null deref,
                    // which in wasm is a hard abort at startup, not a warning.
                    // A top-level category that has run out of children is
                    // removed through the tree widget instead.
                    if( parentItem->childCount() == 0 ){
                        if( QTreeWidgetItem* grandPa = parentItem->parent() )
                            grandPa->removeChild( parentItem );
                        else takeTopLevelItem( indexOfTopLevelItem( parentItem ) );
                    }
                }
            }
            else
            {
                QIcon ico;
                // Icon discovery is palette-only. Probing the filesystem, and
                // below reading a whole .sim2 to hex-decode its background
                // image, is pure waste for an item that will never be drawn —
                // and with an allowlist active that is most of the catalog.
                // The compFolder resolution below is NOT palette-only: it
                // feeds m_dirFileList, which is how the part gets located when
                // a circuit instantiates it.
                if( showInPalette )
                {
                    if( reader.attributes().hasAttribute("icon") )
                    {
                        icon = reader.attributes().value("icon").toString();
                        if( !icon.startsWith(":/") )
                            icon = MainWindow::self()->getDataFilePath("images/"+icon);
                    }
                    else icon = getIcon( folder, name );
                }
                else icon = "";

                if( type == "Subcircuit" )
                {
                    QString nameFolder = compFolder+"/"+name;

                    if( !QFile::exists( nameFolder+".sim2" )
                     && !QFile::exists( nameFolder+".sim1" ) ) compFolder = nameFolder;

                    if( showInPalette && icon.isEmpty() )  // Get icon from Image in Circuit
                    {
                        QString subC = compFolder+"/"+name+".sim2";
                        if( QFile::exists( subC ) )
                        {
                            QStringList lines = fileToStringList( subC, "ComponentList::loadXml");
                            for( QString line : lines )
                            {
                                if( !line.startsWith("<item itemtype=\"Image\"") ) continue;
                                QVector<propStr_t> properties = parseXmlProps( line );
                                for( propStr_t prop : properties )
                                {
                                    if( prop.name != "BckGndData") continue;

                                    QStringView dataRef{prop.value};
                                    QByteArray ba;
                                    bool ok;
                                    for( int i=0; i<dataRef.size(); i+=2 )
                                    {
                                        QStringView ch = dataRef.mid( i, 2 );
                                        ba.append( ch.toInt( &ok, 16 ) );
                                    }
                                    QPixmap ic;
                                    ic.loadFromData( ba );
                                    ico = QIcon( ic );
                                    break;
                                }
                            }
                        }
                    }
                }
                m_dirFileList[ name ] = compFolder;
                m_dataFileList[ name ] = xmlFile;   // Save xml File used to create this item

                if( reader.attributes().hasAttribute("info") )
                    name += "???"+reader.attributes().value("info").toString();

                if( !icon.isEmpty() )
                {
                    // .svg: use the SVG icon engine so it scales crisply.
                    ico = icon.endsWith(".svg", Qt::CaseInsensitive) ? QIcon( icon )
                                                                     : QIcon( QPixmap( icon ) );
                }

                if( showInPalette ) addItem( name, catItem, ico, type, icon );

                // Unconditional, like m_dirFileList above: m_xmlItems is the
                // manifest of what this compset declared, read straight back by
                // Installer::loadInstalled() to build its per-group item list.
                // Gating it would make an installed group's hidden items
                // invisible to uninstall and update.
                m_xmlItems.append( name );
            }
            reader.skipCurrentElement();
        }
    }
    QString compSetName = xmlFile.split( "/").last();

    qDebug() << tr("        Loaded Component set:           ") << compSetName;
}

QString ComponentList::getIcon( QString folder, QString name )
{
    QString icon = folder+"/"+name+"/"+name+"_icon.png";
    if( m_compSetDir.exists( icon ) ) icon = m_compSetDir.absoluteFilePath( icon );
    else                              icon = "";
    return icon;
}

void ComponentList::addItem( QString caption, TreeItem* catItem, QString icon, QString type )
{
    // Load .svg through the SVG icon engine so it renders crisply at the
    // tree's icon size; rasterize other formats as before.
    QIcon ico = icon.endsWith(".svg", Qt::CaseInsensitive) ? QIcon( icon )
                                                           : QIcon( QPixmap( icon ) );
    addItem( caption, catItem, ico, type, icon );
}

void ComponentList::addItem( QString caption, TreeItem* catItem, QIcon &icon, QString type, const QString &iconPath )
{
    if( !catItem ) return;

    QStringList nameFull = caption.split( "???" );
    QString       nameTr = nameFull.first();
    QString info = "";
    if( nameFull.size() > 1 ) info = "   "+nameFull.last();

    QString name = ( type == "Subcircuit" || type == "MCU" || type == "QemuDevice" ) ? nameTr : type;

    TreeItem* item = new TreeItem( catItem, name, nameTr, type, component, icon, m_customComp );
    if( !iconPath.isEmpty() ) item->setData( 0, Qt::UserRole, iconPath );

    item->setText( 0, nameTr+info );

    m_components.insert( name, item );
    catItem->setHidden( false );
    catItem->addChild( item );

    if( m_oldConfig )
    {
        //bool hidden = MainWindow::self()->compSettings()->value( name+"/hidden" ).toBool();
        //item->setItemHidden( hidden );

        QString shortCut = MainWindow::self()->compSettings()->value( name+"/shortcut" ).toString();
        item->setShortCut( shortCut );
        if( !shortCut.isEmpty() ) m_shortCuts[name] = shortCut;
    }
}

TreeItem* ComponentList::getCategory( QString category )
{
    TreeItem* catItem = nullptr;
    if( m_categories.contains( category ) ) catItem = m_categories.value( category );
    return catItem;
}

TreeItem* ComponentList::addCategory( QString nameTr, QString name, QString parent, QString icon )
{
    TreeItem* catItem   = nullptr;
    TreeItem* catParent = nullptr;

    bool expanded = false;
    //bool hidden   = false;

    if( parent.isEmpty() )                              // Is Main Category
    {
        catItem = new TreeItem( nullptr, name, nameTr, "", categ_MAIN, QIcon( QPixmap( icon ) )/*QIcon(":/null-0.png")*/, m_customComp );
        expanded = true;
    }else{
        if( m_categories.contains( parent ) ) catParent = m_categories.value( parent );
        catItem = new TreeItem( catParent, name, nameTr, "", categ_CHILD, QIcon( QPixmap( icon ) ), m_customComp );
    }

    if( parent.isEmpty() ) addTopLevelItem( catItem ); // Is root category or root category doesn't exist
    else if( catParent )
    {
        catParent->addChild( catItem );
        //catParent->setHidden( false );
    }
    if( !icon.isEmpty() ) catItem->setData( 0, Qt::UserRole, icon );
    m_categories.insert( name, catItem );

    if( m_oldConfig )
    {
        if( MainWindow::self()->compSettings()->contains(name+"/collapsed") )
            expanded = !MainWindow::self()->compSettings()->value( name+"/collapsed" ).toBool();

        //if( MainWindow::self()->compSettings()->contains(name+"/hidden") )
        //    hidden = MainWindow::self()->compSettings()->value( name+"/hidden" ).toBool();
    }
    catItem->setText( 0, nameTr );
    //catItem->setItemHidden( hidden );
    catItem->setItemExpanded( expanded );

    return catItem;
}

void ComponentList::drawRow( QPainter* painter,
                             const QStyleOptionViewItem& options,
                             const QModelIndex& index ) const
{
    // Paint a soft rounded tint under category rows so they read as section
    // headers, then let the base class draw the row (icon, text, branch).
    // Done here rather than via setBackground() because item-data brushes
    // paint a square fill and break the stylesheet's border-radius.
    TreeItem* item = static_cast<TreeItem*>( itemFromIndex( index ) );
    if( item && item->itemType() > component
        && !(options.state & QStyle::State_Selected)
        && !(options.state & QStyle::State_MouseOver) )
    {
        QColor tint = (item->itemType() == categ_MAIN) ? QColor(232, 236, 242)
                                                       : QColor(242, 244, 248);
        QRectF rowRect = options.rect.adjusted( 4, 2, -4, -2 );
        painter->save();
        painter->setRenderHint( QPainter::Antialiasing, true );
        painter->setPen( Qt::NoPen );
        painter->setBrush( tint );
        painter->drawRoundedRect( rowRect, 1, 1 );
        painter->restore();
    }
    QTreeWidget::drawRow( painter, options, index );
}

void ComponentList::mousePressEvent( QMouseEvent* event )
{
    if( event->button() == Qt::LeftButton )
    {
        if( event->modifiers() & Qt::ControlModifier ) setDragDropMode( QAbstractItemView::InternalMove );
        else                                           setDragDropMode( QAbstractItemView::DragOnly );

        m_dragStarted = false; // Set by startDrag() once the drag threshold is crossed

        for( QTreeWidgetItem* item : selectedItems() ) item->setSelected( false );

        QTreeWidget::mousePressEvent( event );
    }
    else if( event->button() == Qt::RightButton )
    {
        slotContextMenu( event->pos() );
    }
    else
    {
        QTreeWidget::mousePressEvent(event);
    }
}

void ComponentList::startDrag( Qt::DropActions supportedActions )
{
    if( dragDropMode() == QAbstractItemView::InternalMove ) // Reordering items in the list
    {
        QTreeWidget::startDrag( supportedActions );
        return;
    }

    TreeItem* treeItem = (TreeItem*)currentItem();
    if( !treeItem || treeItem->itemType() != component ) return;

    m_dragStarted = true; // Crossed the drag threshold → this is a drag, not a click

    QMimeData* mimeData = new QMimeData;
    mimeData->setText( treeItem->name()+","+treeItem->compType() );

    QDrag* drag = new QDrag( this );
    drag->setMimeData( mimeData );
    QPixmap pm( 1, 1 );
    pm.fill( Qt::transparent );
    drag->setPixmap( pm );
    drag->exec( Qt::MoveAction, Qt::MoveAction );
}

void ComponentList::mouseReleaseEvent( QMouseEvent* event )
{
    QTreeWidget::mouseReleaseEvent( event );

    // A left release that never triggered startDrag() is a plain click:
    // hand the component to the circuit view's click-tag placement so it
    // sticks to the cursor until the user clicks again to drop it.
    if( event->button() == Qt::LeftButton && !m_dragStarted
     && dragDropMode() != QAbstractItemView::InternalMove )
    {
        TreeItem* item = (TreeItem*)itemAt( event->pos() );
        if( item && item->itemType() == component ) startClickPlacement( item );
    }
}

void ComponentList::startClickPlacement( TreeItem* item )
{
    // Keep the list open: the component sticks to the cursor while the user
    // can still pick a different one. The list closes only when the user
    // presses on the canvas — eventFilter() hides it on any press outside
    // the list (without consuming the event, so the same press still reaches
    // CircuitView and commits the placement).
    CircuitView::self()->startComponentPlacement( item->compType(), item->name() );
}

void ComponentList::dropEvent( QDropEvent* event )
{
    QTreeWidget::dropEvent( event );

    for( TreeItem* catItem : m_categories )
    {
        if( catItem->parent() ) catItem->setItemType( categ_CHILD );
        else                    catItem->setItemType( categ_MAIN );
    }
}

void ComponentList::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        this->hide();
        event->accept();
        return;
    }
    QTreeWidget::keyPressEvent(event);
}

bool ComponentList::eventFilter( QObject* obj, QEvent* event )
{
    if( isVisible() )
    {
        if( event->type() == QEvent::MouseButtonPress )
        {
            QMouseEvent* me = static_cast<QMouseEvent*>(event);
        #if QT_VERSION >= QT_VERSION_CHECK(6,0,0)
            QPoint gp = me->globalPosition().toPoint();
        #else
            QPoint gp = me->globalPos();
        #endif
            // Use local-rect tests so this works for both a top-level
            // popup and a child widget (geometry() differs in coord space).
            bool inList = rect().contains( mapFromGlobal( gp ) );
            QLineEdit* sb = MainWindow::self()->searchBar();
            bool inSearch = sb && sb->isVisible()
                         && sb->rect().contains( sb->mapFromGlobal( gp ) );
            if( !inList && !inSearch ) hide();
        }
        else if( event->type() == QEvent::KeyPress )
        {
            QKeyEvent* ke = static_cast<QKeyEvent*>(event);
            if( ke->key() == Qt::Key_Escape ){ hide(); return true; }
        }
    }
    return QTreeWidget::eventFilter( obj, event );
}

void ComponentList::slotContextMenu( const QPoint& point )
{
    QMenu menu;

    m_clickedItem = (TreeItem*)this->itemAt( point );

    QAction* manageComponents = menu.addAction( QIcon(":/fileopen.png"),tr("Manage Shortcuts") );
    connect( manageComponents, &QAction::triggered,
             this, &ComponentList::slotManageComponents, Qt::UniqueConnection );

    menu.exec( mapToGlobal(point) );
}

void ComponentList::slotManageComponents()
{
    m_mcDialog.initialize( m_clickedItem );
    m_mcDialog.setVisible( true );
    m_clickedItem = nullptr;
}

void ComponentList::search( QString filter )
{
    QList<QTreeWidgetItem*>    cList = findItems( filter, Qt::MatchContains|Qt::MatchRecursive, 0 );
    QList<QTreeWidgetItem*> allItems = findItems( "", Qt::MatchContains|Qt::MatchRecursive, 0 );

    // Pass 1: hide everything; save or restore each category's expanded state
    for( QTreeWidgetItem* item : allItems )
    {
        TreeItem* treeItem = (TreeItem*)item;
        treeItem->setHidden( true );

        if( treeItem->childCount() > 0 )
        {
            if( m_searchFilter.isEmpty() )                            // First search, update actual expanded state
                treeItem->setItemExpanded( treeItem->isExpanded() );
            else treeItem->setExpanded( treeItem->isItemExpanded() ); // Don't setItemExpanded (keeps the original state)
        }
    }

    // Pass 2: unhide matched items, their ancestors, and (for category
    // matches) their entire subtree so the category's components show too.
    for( QTreeWidgetItem* item : cList )
    {
        if( !filter.isEmpty() && item->childCount() > 0 )
        {
            QList<QTreeWidgetItem*> stack; stack << item;
            while( !stack.isEmpty() )
            {
                QTreeWidgetItem* it = stack.takeLast();
                it->setHidden( false );
                if( it->childCount() > 0 ) it->setExpanded( true );
                for( int i = 0; i < it->childCount(); ++i ) stack << it->child(i);
            }
        }

        TreeItem* cur = (TreeItem*)item;
        while( cur )
        {
            cur->setHidden( false );
            if( cur->childCount() > 0 && !filter.isEmpty() )
                cur->setExpanded( true );
            cur = cur->parentItem();
        }
    }
    m_searchFilter = filter;

    // search() un-hides every ancestor of every matched item, which with
    // an empty filter walks the *entire* tree and undoes the gate prune
    // done in createList(). Re-run the prune so gate-blocked empty
    // headers stay hidden after the search box is focused/cleared.
    hideEmptyCategories();
}

void ComponentList::readConfig()
{
    QDomDocument domDoc = fileToDomDoc( m_listFile, "ComponentList::readConfig" );
    if( domDoc.isNull() ) return;

    QDomElement root = domDoc.documentElement();
    QDomNode    tree = root.firstChild();
    readNodCfg( &domDoc, nullptr );               // Read items as stored in file

    /*for( TreeItem* item : m_categories.values() ) // Insert new categories
    {
        TreeItem* parent = item->parentItem();
        if( parent ) parent->addChild( item );
        else         addTopLevelItem( item );
        item->setExpanded( item->isItemExpanded() );
        m_categoryList.append( item );
    }

    for( TreeItem* item : m_components.values() ) // Insert new components
    {
        TreeItem* catItem = item->parentItem();
        if( catItem ) catItem->addChild( item );
    }*/
}

void ComponentList::readNodCfg( QDomNode* node, TreeItem* parent )
{
    TreeItem* item = nullptr;
    bool expanded = false;

    QDomElement element = node->toElement();
    QString name = element.attribute("name");

    if( element.tagName() == "category" )
    {
        item = m_categories.value( name );

        if( item ){
            //m_categories.remove( name );
            m_categoryList.append( item );
            expanded = element.attribute("expanded") == "1";

            treItemType_t itemType = parent ? categ_CHILD : categ_MAIN;
            item->setItemType( itemType );
        }
    }
    else if( element.tagName() == "component" )
    {
        item = m_components.value( name );

        if( item ){
            //m_components.remove( name );
            QString shortcut = element.attribute("shortcut");
            item->setShortCut( shortcut );
            m_shortCuts.insert( shortcut, name );
        }
    }

    //if( item ){
        /*if( !m_oldConfig )
        {
            if( parent ) parent->addChild( item );
            else         addTopLevelItem( item );
        }*/
        //bool hidden = element.attribute("hidden") == "1";
        //item->setItemHidden( hidden );
    //}

    QDomNode child = node->firstChild(); // Recursively read child items
    while( !child.isNull() ){
        readNodCfg( &child, item );
        child = child.nextSibling();
    }
    if( item ) item->setItemExpanded( expanded );
}

void ComponentList::writeSettings()
{
    search(""); // Exit from a posible search and update item states

    QString treeStr = "<comptree>\n";

    QList<QTreeWidgetItem*> topLevelList = ComponentList::self()->findItems("",Qt::MatchStartsWith);

    for( QTreeWidgetItem* catItem : topLevelList )
    {
        TreeItem* childItem = (TreeItem*)catItem;
        treeStr += childItem->toString("  ");
    }
    treeStr += "</comptree>\n";

    Circuit::self()->saveString( m_listFile, treeStr );
}
