/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <QMessageBox>
#include <QFileDialog>
#include <QClipboard>
#include <QMimeData>
#include <QDir>
#include <QSettings>
#include <QtMath>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
// WASM Qt's QClipboard is a process-local in-memory store, so a page
// reload throws it away. Mirror copies to localStorage so paste survives
// reloads within the same SimulIDE instance.
#endif

#include "circuit.h"
#include "theme.h"
#include "simulator.h"
#include "itemlibrary.h"
#include "analogclock.h"
#include "mainwindow.h"
#include "wasmui.h"
#include "circuitwidget.h"
#include "comproperty.h"
#include "connectorline.h"
#include "componentlist.h"
#include "node.h"
#include "utils.h"
#include "subcircuit.h"
#include "subpackage.h"
#include "mcu.h"
#include "e-node.h"
#include "shield.h"
#include "linker.h"
#include "tunnel.h"
#include "currentwidget.h"
#include "editorwindow.h"
#include "circuitview.h"
#include "spiceannotate.h"
#include "spiceplot.h"

// The circuit header is one line of name="value" pairs, and loadStrDoc() splits
// the document on '\n' before parseXmlProps() splits on '"'. A pasted SPICE
// model library contains both, so it cannot be stored raw — encode it.
static QString encodeModels( const QString& m )
{
    QString e = m;
    e.replace( "\\", "\\\\" );   // must be first, or it would escape our own escapes
    e.replace( "\"", "\\q" );
    e.replace( "\n", "\\n" );
    e.replace( "\r", "" );
    return e;
}

static QString decodeModels( const QString& e )
{
    QString m;
    for( int i=0; i<e.size(); ++i ){
        if( e[i] != '\\' || i+1 >= e.size() ){ m += e[i]; continue; }
        const QChar n = e[++i];
        if     ( n == 'n' ) m += '\n';
        else if( n == 'q' ) m += '"';
        else                m += n;      // covers the doubled backslash
    }
    return m;
}

Circuit* Circuit::m_pSelf = nullptr;

Circuit::Circuit( int width, int height, CircuitView* parent )
       : QGraphicsScene( parent )
{
    m_pSelf = this;
    m_simulator = new Simulator();
    Tunnel::clearTunnels();

    setObjectName( "Circuit" );
    setParent( parent );
    m_graphicView = parent;

    m_sceneWidth  = width;
    m_sceneHeight = height;
    setSize( width, height );

    m_busy       = false;
    m_undo       = false;
    m_redo       = false;
    m_changed    = false;
    m_animateLogic = true;
    m_animateCurr = true;
    m_ansiSymbols = false;
    m_pasting    = false;
    m_deleting   = false;
    m_loading    = false;
    m_conStarted = false;
    m_acceptKeys = true;
    m_cicuitBatch = 0;

    m_board = nullptr;
    m_newConnector = nullptr;
    m_subCircuit = nullptr;
    m_seqNumber = 0;
    m_conNumber = 0;
    m_undoIndex = -1;

    m_circRev    = MainWindow::self()->revision();
    m_backupPath = MainWindow::self()->getConfigPath("backup.sim2");
    m_hideGrid   = MainWindow::self()->settings()->value("Circuit/hideGrid" ).toBool();
    m_maxUndoSteps = MainWindow::self()->settings()->value("Circuit/undoSteps" ).toInt();
    if( m_maxUndoSteps == 0 ) m_maxUndoSteps = 100;
    m_filePath   = "";//qApp->applicationDirPath()+"/new.simu"; // AppImage tries to write in read olny filesystem

    connect( &m_bckpTimer, &QTimer::timeout,
                     this, &Circuit::saveBackup );

    qDebug() << Qt::endl << "-------------------------------------------------";
    qDebug() << "                   NEW CIRCUIT                   "<<Qt::endl;
}

Circuit::~Circuit()
{
    delete m_simulator;

    m_bckpTimer.stop();
    m_undoStack.clear();

    QFile file( m_backupPath );
    if( !file.exists() ) return;
    QFile::remove( m_backupPath ); // Remove backup file
}

Component* Circuit::getCompById( QString id )
{
    for( Component* comp : m_compList ) if( comp->getUid() == id ) return comp;
    return nullptr;
}

QString Circuit::getSeqNumber( QString name )
{
    QStringList words = name.split("-");
    if( words.size() > 1 ) return words.takeLast();

    /*QStringList words = name.split("-");
    for( int i=1; i<words.size(); ++i )    // Start at second word, first must be name
    {
        QString word = words.at( i );
        bool ok;
        word.toInt( &ok );  // If it converts to int, then this is old seqNumber
        if( ok ) return word;
    }*/
    return "";
}

QString Circuit::replaceId( QString pinName )
{
    QStringList words = pinName.split("-");

    for( int i=1; i<words.size(); ++i )    // Start at second word, first must be name
    {
        QString word = words.at( i );
        bool ok;
        word.toInt( &ok );  // If it converts to int, then this is old seqNumber
        if( ok ){
            words.replace( i, m_idMap.value( word ) );
            break;
        }
    }
    return words.join("-");
    return pinName;
}

Pin* Circuit::findPin( QString id )
{
    QStringList words = id.split("-");
    id = words.takeLast();
    QString compId = words.join("-");
    Component* comp = getCompById( compId );

    // Junctions are never in m_compList, so getCompById never sees them. They need
    // the lookup: a junction joining more than 3 wires is reloaded with its 3
    // default Pins and Node::getPin() creates the rest on demand, which is the only
    // way the extra Connectors find their end. m_compMap (not m_nodeList) because
    // loadStrDoc only appends to m_nodeList after the whole file is parsed, while
    // the Connectors that need these Pins are resolved during the parse.
    if( !comp ) comp = dynamic_cast<Node*>( m_compMap.value( compId ) );

    if( comp ) return comp->getPin( id );

    return nullptr;
}

Pin* Circuit::findPin( int x, int y, QString id )
{
    Pin* pin = findPin( id );
    if( pin ) return pin;
    // qDebug() << "Circuit::findPin" << id;
    QRectF itemRect = QRectF ( x-4, y-4, 8, 8 );

    QList<QGraphicsItem*> list = items( itemRect ); // List of items in (x, y)
    for( QGraphicsItem* it : list )
    {
        pin =  qgraphicsitem_cast<Pin*>( it );
        if( pin && pin->pinId().left(1) == id.left(1) && !pin->connector() ) return pin; // Check if names start by same letter
    }
    for( QGraphicsItem* it : list ) // Not found by first letter, take first Pin
    {
        Pin* pin =  qgraphicsitem_cast<Pin*>( it );
        if( pin ) return pin;
    }
    return nullptr;
}

void Circuit::loadCircuit( QString filePath )
{
    if( m_conStarted ) return;

    m_busy = true;
    m_loading = true;
    m_filePath = filePath;
    m_error = 0;

    QString doc = fileToString( filePath, "Circuit::loadCircuit" );
    loadStrDoc( doc );

    m_busy = false;
    m_loading = false;

    if( m_error != 0 ) clearCircuit();
    else{
        m_graphicView->zoomOne();
        qDebug() << "Circuit Loaded: ";
        qDebug() << filePath;

        for( Component* c : m_compList ){
            QString boardName;
            if( Mcu* mcu = mcuFromComp( c, &boardName ) )
                CircuitView::openEditorForMcu( mcu, boardName );
        }
        emit circuitLoaded();
}   }

void Circuit::loadStrDoc( QString &doc )
{
    QApplication::setOverrideCursor(Qt::WaitCursor);

    QList<Linker*>    linkList;   // Linked  Component list
    QList<Component*> compList;   // Pasting Component list
    QList<Connector*> connList;   // Pasting Connector list
    QList<Node*>      nodeList;   // Pasting node list

    QList<ShieldSubc*> shieldList;

    m_circRev = 0;
    bool wasBusy = m_busy;   // Preserve caller's busy state: this can run nested
    m_busy  = true;          // inside restoreState()/paste(), which need it kept set
    if( !m_undo && !m_redo ) m_LdPinMap.clear();

    QStringList docLines = doc.split("\n");
    for( QString line : docLines )
    {
        QVector<propStr_t> properties = parseXmlProps( line );

        if( line.startsWith("<item") )
        {
            propStr_t itemType = properties.takeFirst();
            if( itemType.name != "itemtype") continue;
            QString type = itemType.value;

            if( type == "Connector" )
            {
                Pin* startpin = nullptr;
                Pin* endpin   = nullptr;
                QString startpinid, endpinid;
                QStringList pointList;

                QString uid;
                QString color;
                for( propStr_t prop : properties )
                {
                    if     ( prop.name == "startpinid") startpinid = prop.value;
                    else if( prop.name == "endpinid"  ) endpinid   = prop.value;
                    else if( prop.name == "pointList" ) pointList  = prop.value.split(",");
                    else if( prop.name == "uid"       ) uid        = prop.value;
                    else if( prop.name == "color"     ) color      = prop.value;
                }
                if( m_pasting )
                {
                    uid = ""; // force new Uid
                    startpinid = replaceId( startpinid );
                    endpinid   = replaceId( endpinid );
                }
                if( m_undo || m_redo )
                {
                    startpin = m_pinMap.value( startpinid );
                    endpin   = m_pinMap.value( endpinid );
                }else{
                    startpin = m_LdPinMap.value( startpinid );
                    endpin   = m_LdPinMap.value( endpinid );
                }

                if( !startpin ) // Pin not found by name... find it by pos
                {
                    int itemX = pointList.first().toInt();
                    int itemY = pointList.at(1).toInt();
                    startpin = findPin( itemX, itemY, startpinid );
                }
                if( !endpin ) // Pin not found by name... find it by pos
                {
                    int itemX = pointList.at( pointList.size()-2 ).toInt();
                    int itemY = pointList.last().toInt();
                    endpin = findPin( itemX, itemY, endpinid );
                }
                if( startpin && startpin->connector() ) startpin = nullptr;
                if( endpin   && endpin->connector()   ) endpin   = nullptr;

                if( startpin && endpin )    // Create Connector
                {
                    if( uid.isEmpty() ) uid = "connector-"+newConnectorId();
                    else{
                        int number = uid.split("-").last().toInt();
                        if( number > m_conNumber ) m_conNumber = number; // Adjust Connector counter: m_conNumber
                    }
                    Connector* con = new Connector( type, uid, startpin, endpin );
                    con->setPointList( pointList );
                    // Restore the saved wire color (applied after creation so it
                    // overrides the auto-assigned color and any net inheritance from
                    // closeCon), so colors stay consistent across save/load and copy/paste.
                    if( !color.isEmpty() ) con->setColorStr( color );
                    connList.append( con );
                }
                else if( !m_pasting /*&& !m_undo && !m_redo*/ )// Start or End pin not found
                {
                    if( !startpin ) qDebug() << "\n   ERROR!!  Circuit::loadStrDoc:  null startpin in Connector" << uid << startpinid;
                    if( !endpin   ) qDebug() << "\n   ERROR!!  Circuit::loadStrDoc:  null endpin in Connector"   << uid << endpinid;
                }
            }
            else          // Component
            {
                propStr_t circId = properties.takeFirst();
                if( circId.name != "CircId") continue; /// ERROR
                QString uid = circId.value;
                QString newUid;

                if( m_pasting ) // Create new id
                {
                    QString newNum = newSceneId();
                    //if( type == "Subcircuit" || type == "MCU" )  /// Problem with old component types
                        newUid = uid.split("-").first()+"-"+newNum;
                    //else newUid = type+"-"+newNum;

                    m_idMap[getSeqNumber( uid )] = newNum; // Map simu id to new id
                }
                else newUid = uid;

                if( type == "Node")
                {
                    Node* joint = new Node( type, newUid );

                    for( propStr_t prop : properties )
                    {
                        if     ( prop.name == "Pos") joint->setPropStr( "Pos", prop.value );
                        else if( prop.name == "x"  ) joint->setX( prop.value.toInt() );
                        else if( prop.name == "y"  ) joint->setY( prop.value.toInt() );
                    }
                    addItem( joint );
                    nodeList.append( joint );
                    m_compMap[newUid] = joint;
                }
                else{
                    m_subCircuit = nullptr;                             // Subcircuits set this value
                    Component* comp = createItem( type, newUid );

                    if( !comp ){ qDebug() << " ERROR Creating Component: "<< type << uid;
                        continue; }

                    if( type == "Subcircuit")
                    {
                        QString subcType = m_subCircuit->subcTypeStr();
                        if( subcType == "Shield" || subcType == "Module" )
                        {
                            ShieldSubc* shield = static_cast<ShieldSubc*>(comp);
                            shieldList.append( shield );
                        }
                    }
                    /// Why?? // comp->setPropStr("label", label ); //setIdLabel( label );

                    comp->loadProperties( properties );
                    comp->setup();

                    if( m_pasting ) {
                        //Preserve the label name while pasting
                        if( comp->idLabel() == uid ) comp->setIdLabel( newUid );
                    }
                    else            addItem( comp );

                    if( type == "Package" ) compList.prepend( comp );
                    else                    compList.append( comp );

                    comp->updtLabelPos();
                    comp->updtValLabelPos();

                    if( comp->m_isLinker ){
                        Linker* l = dynamic_cast<Linker*>(comp);
                        if( l->hasLinks() ) linkList.append( l );
                    }
                }
                int number = newUid.split("-").last().toInt();
                if( number > m_seqNumber ) m_seqNumber = number; // Adjust item counter: m_seqNumber
            }
        }
        else if( line.contains("<mainCompProps") )
        {
            if( !m_subCircuit ) continue;
            Component* mComp = m_subCircuit->getMainComp();      // Old circuits with only 1 MainComp
            if( !mComp ) continue;

            for( propStr_t prop : properties )
            {
                if( prop.name == "MainCompId")  // If more than 1 mainComp then get Component
                {
                    QString compName = prop.value;
                    mComp = m_subCircuit->getMainComp( compName );
                    if( !mComp ) qDebug() << "ERROR: Could not get Main Component:"<< compName;
                }
                else mComp->setPropStr( prop.name, prop.value );
            }
        }
        else if( line.startsWith("<circuit") )
        {
            if( m_pasting ) continue;

            for( propStr_t prop : properties ) // Set properties
            {
                if     ( prop.name == "stepSize") m_simulator->setStepSize( prop.value.toULongLong() );
                else if( prop.name == "stepsPS" ) m_simulator->setStepsPerSec(prop.value.toULongLong() );
                else if( prop.name == "NLsteps" ) m_simulator->setMaxNlSteps( prop.value.toUInt() );
                else if( prop.name == "reaStep" ) AnalogClock::self()->setPeriod( prop.value.toULongLong() );
                else if( prop.name == "animate" ) m_animateLogic = prop.value.toInt();
                else if( prop.name == "anicurr" ) m_animateCurr = prop.value.toInt();
                else if( prop.name == "ansi"    ) m_ansiSymbols = prop.value.toInt();
                else if( prop.name == "width"   ) m_sceneWidth  = prop.value.toInt();
                else if( prop.name == "height"  ) m_sceneHeight = prop.value.toInt();
                else if( prop.name == "spiceModels" ) m_spiceModels = decodeModels( prop.value );
                else if( prop.name == "rev"     )
                {
                    m_circRev  = prop.value.toInt();
                    //if( m_circRev < 240000 )
                    //{
                    //    qDebug() << "Warning: this file was created with an older version";
                    //    qDebug() << "A copy of the original will be created if you save this Circuit"<<endl;
                    //}
                }
            }
        }
        else if( line.startsWith("</circuit") ) break;

        setSize( m_sceneWidth, m_sceneHeight );
    }
    if( m_pasting )
    {
        m_idMap.clear();

        for( Component* comp : compList ){
            comp->setSelected( true );
            comp->move( m_deltaMove );
            addComponent( comp );
        }
        for( Node* nod : nodeList ){
            nod->setSelected( true );
            nod->move( m_deltaMove );
        }
        for( Connector* con : connList ){
            con->setSelected( true );
            con->move( m_deltaMove );
        }
    }else{
        for( Component* comp : compList ) comp->moveSignal();
        m_compList += compList;
    }

    m_nodeList += nodeList;
    m_connList += connList;

    if( !m_undo && !m_redo ) // Take care about unconnected Joints
        for( Node* joint : nodeList ) joint->checkRemove(); // Only removed if some missing connector

    for( ShieldSubc* shield : shieldList ) shield->connectBoard();
    for( Linker*     linker : linkList   ) linker->createLinks( &compList );

    setAnimateLogic( m_animateLogic ); // Force Pin update

    m_subCircuit = nullptr;
    m_busy = wasBusy;   // Restore (see top): don't clear a busy set by our caller
    QApplication::restoreOverrideCursor();
    setAnimateCurr( m_animateCurr );
    update();
}


QString Circuit::circuitHeader()
{
    QString header = "<circuit version=\""+QString( APP_VERSION )+"\" ";
    header += "rev=\""     + QString::number( MainWindow::self()->revision() )+"\" ";
    header += "stepSize=\""+ QString::number( m_simulator->stepSize() )+"\" ";
    header += "stepsPS=\"" + QString::number( m_simulator->stepsPerSec() )+"\" ";
    header += "NLsteps=\"" + QString::number( m_simulator->maxNlSteps() )+"\" ";
    header += "reaStep=\"" + QString::number( AnalogClock::self()->getPeriod() )+"\" ";
    header += "animate=\"" + QString::number( m_animateLogic ? 1 : 0 )+"\" ";
    header += "anicurr=\"" + QString::number( m_animateCurr ? 1 : 0 )+"\" ";
    header += "ansi=\""    + QString::number( m_ansiSymbols ? 1 : 0 )+"\" ";
    header += "width=\""   + QString::number( m_sceneWidth )+"\" ";
    header += "height=\""  + QString::number( m_sceneHeight )+"\" ";
    header += ">\n";
    return header;
}

QString Circuit::circuitToString()
{
    if( m_board && m_board->m_boardMode ) m_board->setBoardMode( false );

    QString circuit = circuitHeader();
    for( Component* comp : m_compList ) circuit += comp->toString();
    for( Node* node      : m_nodeList ) circuit += node->toString();
    for( Connector* conn : m_connList ) circuit += conn->toString();
    circuit += "\n</circuit>";

    if( m_board && m_board->m_boardMode ) m_board->setBoardMode( true );
    return circuit;
}

bool Circuit::saveString( QString fileName, QString doc )
{
    QFile file( fileName );
    if( !file.open( QFile::WriteOnly | QFile::Text ))
    {
        QApplication::restoreOverrideCursor();
        QMessageBox::warning( nullptr, "Circuit::saveString",
        tr("Cannot write file %1:\n%2.").arg(fileName).arg(file.errorString()));
        return false;
    }
    QTextStream out( &file );
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    out.setCodec("UTF-8");
#else
    out.setEncoding(QStringConverter::Utf8);
#endif
    out << doc;
    file.close();

    return true;
}

bool Circuit::saveCircuit( QString filePath )
{
    if( m_conStarted ) return false;

    QApplication::setOverrideCursor( Qt::WaitCursor );

    QString oldFilePath = m_filePath;
    m_filePath = filePath;

    bool saved = saveString( filePath, circuitToString() );

    if( saved ){
        qDebug() << "\nCircuit Saved: \n" << filePath;
        if( QFile::exists( m_backupPath ) ) QFile::remove( m_backupPath ); // Remove backup file
    }
    else m_filePath = oldFilePath;

    QApplication::restoreOverrideCursor();
    return saved;
}

void Circuit::importCircuit()
{
    if( m_conStarted ) return;

    m_deltaMove = QPointF( 0, 0 );

#ifdef __EMSCRIPTEN__
    QFileDialog::getOpenFileContent( tr("Circuits (*.sim*);;All files (*.*)"),
        [this]( const QString& fileName, const QByteArray& content )
        {
            if( fileName.isEmpty() ) return;
            if( !fileName.endsWith(".sim2") && !fileName.endsWith(".sim1") ) return;

            QApplication::clipboard()->setText( QString::fromUtf8( content ) );
            m_eventpoint = QPointF(0,0);
            paste( QPointF(0,0) );
        });
#else
    QString filePath = QFileDialog::getOpenFileName( 0l, tr("Import Circuit"), m_filePath,
                                          tr("Circuits (*.sim*);;All files (*.*)"));

    if( !filePath.endsWith(".sim2") || !filePath.endsWith(".sim1")) return;

    QString doc = fileToString( filePath, "Circuit::importCirc" );
    QApplication::clipboard()->setText( doc );

    m_eventpoint = QPointF(0,0);
    paste( QPointF(0,0) );
#endif
}

void Circuit::addNode( Node* node )
{
    addItem( node );
    m_nodeList.append( node );
    m_compMap.insert( node->getUid(), node );
}

void Circuit::addComponent( Component* comp )
{
    addItem( comp );
    if( comp->itemType() == "Package" ) m_compList.prepend( comp );
    else                                m_compList.append( comp );
}

Component* Circuit::createComponent( QString type, QString name, QPoint pos, bool map )
{
    Component* comp = createItem( type, name+"-"+newSceneId(), map );
    if( !comp ) return nullptr;

    comp->setPos( toGrid( pos ) );
    addComponent( comp );
    saveCompChange( comp->getUid(), COMP_STATE_NEW, "" );

    return comp;
}

Component* Circuit::createItem( QString type, QString id, bool map )
{
    Component* comp = ItemLibrary::self()->createItem( type, id );
    if( comp && map ) m_compMap[id] = comp;

    return comp;
}

void Circuit::removeItems()                     // Remove Selected items
{
    if( m_conStarted ) return;
    m_busy = true;
    if( m_simulator->isRunning() ) CircuitWidget::self()->powerCircOff();

    beginUndoStep(); // Save current state

    QList<Connector*> conns;
    QList<Component*> comps;

    for( QGraphicsItem* item : selectedItems() )    // Find all items to be removed
    {
        if( item->type() == QGraphicsItem::UserType+2 )      // ConnectorLine: add Connector to list
        {
            ConnectorLine* line = qgraphicsitem_cast<ConnectorLine*>( item );
            Connector* con = line->connector();
            if( !conns.contains( con ) && m_oldConns.contains( con ) ) conns.append( con );
        }
        else if( item->type() == QGraphicsItem::UserType+1 ) // Component: add Component to list
        {
            Component* comp = qgraphicsitem_cast<Component*>( item );
            if( m_oldComps.contains( comp ) ) comps.append( comp );
        }
    }
    for( Connector* conn : conns ) removeConnector( conn );         // Remove Connectors (does not delete)
    for( Component* comp: comps ){
        if( comp->itemType() == "Node" ) removeNode( (Node*)comp ); // Remove Nodes (does not delete)
        else                             removeComp( comp );        // Remove Components (does not delete)
    }
    endUndoStep();                                           // Calculates items actually created/removed

    for( QGraphicsItem* item : selectedItems() ) item->setSelected( false );
    m_busy = false;
#ifdef __EMSCRIPTEN__
    wasmFlushUi();
#endif
}

Mcu* Circuit::mcuFromComp( Component* comp, QString* boardNameOut )
{
    if( boardNameOut ) boardNameOut->clear();
    if( !comp ) return nullptr;

    if( Mcu* mcu = dynamic_cast<Mcu*>( comp ) ) return mcu;

    if( SubCircuit* sub = dynamic_cast<SubCircuit*>( comp ) ){
        Mcu* mcu = dynamic_cast<Mcu*>( sub->getMainComp() );
        if( mcu && boardNameOut ) *boardNameOut = sub->getUid().split("-").first();
        return mcu;
    }
    return nullptr;
}

Mcu* Circuit::mcuByUid( const QString& uid )
{
    // Resolve an MCU by its uid, covering both raw MCUs (top-level
    // components) and MCUs embedded inside a board SubCircuit. Used to route
    // a firmware upload to the MCU selected in the editor, rather than the
    // global "current" Mcu::self() (which is just the latest one placed).
    if( uid.isEmpty() ) return nullptr;
    for( Component* c : m_compList )
        if( Mcu* mcu = mcuFromComp( c ) )
            if( mcu->getUid() == uid ) return mcu;
    return nullptr;
}

QString Circuit::mcuSourceDir( Mcu* mcu )
{
    if( !mcu ) return QString();
    // Each MCU keeps its source files in its own folder (named by uid) so the
    // editor can group/show them per-MCU and tell them apart when more than
    // one MCU is present in the circuit.
    return MainWindow::self()->getConfigPath("") + "/" + mcu->getUid();
}

QString Circuit::mcuSourcePath( Mcu* mcu, const QString& boardName )
{
    if( !mcu ) return QString();
    const QString ext = boardName.isEmpty() ? mcu->defaultExtension()
                                            : QStringLiteral(".ino");
    const QString dir = mcuSourceDir( mcu );
    QDir().mkpath( dir );
    return dir + "/" + mcu->getUid() + ext;
}

void Circuit::removeComp( Component* comp )
{
    QString mcuUid;
    if( !m_loading && !m_pasting && !m_deleting ){
        if( Mcu* mcu = mcuFromComp( comp ) )
            mcuUid = mcu->getUid();
    }

    m_compRemoved = false;
    comp->remove();
    if( !m_compRemoved ) return;

    if( m_compList.contains( comp ) ) m_compList.removeOne( comp );
    removeItem( comp );
    m_compMap.remove( comp->getUid() );
    if( !m_removedComps.contains( comp ) ) m_removedComps.append( comp );

    if( !m_loading && !m_pasting && !m_deleting )
    {
        if( !mcuUid.isEmpty() && EditorWindow::self() )
        {
            // Deleting an MCU while its firmware is being debugged must stop the
            // debugger FIRST — unregisterMcu tears down the MCU's editor tabs, so
            // stopping afterwards would touch a freed debug document (OOB crash).
            if( EditorWindow::self()->debugStarted() )
                EditorWindow::self()->stop();
            EditorWindow::self()->unregisterMcu( mcuUid );
        }

        bool hasMcu = false;
        for( Component* c : m_compList )
            if( mcuFromComp( c ) ){ hasMcu = true; break; }

        if( !hasMcu ) MainWindow::self()->hideEditor();
    }
}

void Circuit::removeNode( Node* node )
{
    if( m_deleting ) return;
    if( !m_nodeList.contains(node) ) return;

    m_nodeList.removeOne( node );
    m_compMap.remove( node->getUid() );
    removeItem( node );
    if( !m_removedComps.contains( node ) ) m_removedComps.append( node );
}

void Circuit::removeConnector( Connector* conn )
{
    if( !m_connList.contains(conn) ) return;
    conn->remove();
    m_connList.removeOne( conn );
    m_compMap.remove( conn->getUid() );
    if( !m_removedComps.contains( conn ) ) m_removedComps.append( conn );
}

void Circuit::clearCircuit() // Remove everything ( Clear Circuit )
{
    if( m_conStarted ) return;
    m_deleting = true;

    // This Circuit may live on for a while after being cleared (CircuitView::
    // clear() destroys it with deleteLater). Disarm the auto-backup NOW and
    // drop the stale pointers below: a backup timer firing in that window
    // called circuitToString() over deleted components -> WASM "table index
    // is out of bounds" crash.
    m_bckpTimer.stop();
    m_changed = false;

    // SPICE .op labels are top-level scene items, not children of any component,
    // so they would survive the loops below and then be deleted by the scene
    // destructor. Drop them while the scene is still valid.
    SpiceAnnotator::clear();

    if( m_simulator->isRunning() ) CircuitWidget::self()->powerCircOff();

    for( Component* comp : m_compList )
    {
        comp->remove();
        if( comp->scene() ) removeItem( comp );
        delete comp;
    }
    for( Node* node : m_nodeList )
    {
        if( node->scene() ) removeItem( node );
        delete node;
    }
    m_compList.clear();
    m_nodeList.clear();
    m_connList.clear();

    SubCircuit::clearLocalData(); // Clear Data for Subcircuits in Circuit folder
    m_deleting = false;
}

void Circuit::saveBackup()
{
    if( this != m_pSelf ) return; // superseded instance awaiting deferred delete
    if( m_simulator->isRunning() ) return;
    if( !m_changed || m_conStarted || m_busy || m_deleting ) return;
    m_changed = false;

    m_busy = true;
    saveString( m_backupPath, circuitToString() ); // Backup file
    m_busy = false;
}

void Circuit::setChanged()
{
    m_changed = true;
    QString title = MainWindow::self()->windowTitle();
    if( !title.endsWith('*') ) MainWindow::self()->setWindowTitle(title+'*');
}

void Circuit::saveChanges()
{
    // Never push/trim the undo stack while an undo/redo is replaying. restoreState()
    // recreates items and sets properties, which re-enters this path; mutating
    // m_undoStack here would reallocate its storage and dangle the reference/pointer
    // restoreState() holds into it -> freed QString copied on the next COW detach ->
    // "unaligned access" atomic-refcount trap on MT-WASM. See restoreState().
    if( m_undo || m_redo ) return;
    if( m_conStarted || m_circChange.size() == 0 ) return;
    setChanged();

    // Property edits (stopping a clock, changing a resistor) never call
    // powerCircOff() — you are allowed to tweak a value while the sim runs — so
    // the hook there does NOT catch them, and a published analysis would keep
    // looking valid after the circuit it describes had changed underneath it.
    SpicePlotWindow::markStale( tr("circuit changed since this run") );

    while( m_undoStack.size() > (m_undoIndex+1) ) m_undoStack.removeLast();

    m_undoStack.append( m_circChange );
    while( m_undoStack.size() > m_maxUndoSteps )
    {
        m_undoStack.takeFirst();
        m_undoIndex--;
    }
    m_undoIndex++;

    clearCircChanges();
    m_cicuitBatch = 0;  // Ends all CicuitChanges
    deleteRemoved();    // Delete Removed Components;  /// qDebug() << "Circuit::saveChanges ---------------------------"<<m_undoIndex<<m_undoStack.size()<<endl;
}

void Circuit::deleteRemoved()
{
    // The current-flow worker holds raw Pin*/Node* into the circuit for the whole
    // frame; join it before freeing anything it may still be walking.
    // See planning/CURRENT_ANIMATION_PLAN.md, F7.
    m_simulator->waitForWorkers();

    for( CompBase* comp : m_removedComps ) delete comp;
    m_removedComps.clear();
}

void Circuit::removeLastUndo()
{
    if( m_undoStack.isEmpty() ) return;
    m_undoStack.takeLast();
    m_undoIndex--;
}

void Circuit::beginCircuitBatch() // Don't create/remove
{
    if( !m_cicuitBatch ) clearCircChanges(); /// qDebug() << "Circuit::beginCircuitBatch";
    m_cicuitBatch++;
}

void Circuit::endCircuitBatch() // Don't create/remove
{
    if( m_cicuitBatch > 0 ){                    /// qDebug() << "Circuit::endCircuitBatch";
        m_cicuitBatch--;
        if( m_cicuitBatch == 0 ) saveChanges();
    }
}

void Circuit::cancelUndoStep()
{
    calcCircuitChanges();
    if( m_circChange.size() )
    {
        endCircuitBatch();
        undo();
        m_undoStack.takeLast();
    }
    else m_cicuitBatch = 0;           /// qDebug() << "Circuit::cancelUndoStep--------------------------------"<<endl;
}

void Circuit::beginUndoStep() // Save current state
{
    beginCircuitBatch();

    m_oldConns = m_connList;
    m_oldComps = m_compList;
    m_oldNodes = m_nodeList;
    m_compStrMap.clear();      /// FIXME: optimize this, we are saving the whole circuit every time

    //save all comps
    for( Connector* conn : m_oldConns ) m_compStrMap.insert( conn, conn->toString() );
    for( Node*      node : m_oldNodes ) m_compStrMap.insert( node, node->toString() );
    for( Component* comp : m_oldComps ) m_compStrMap.insert( comp, comp->toString() );
}

void Circuit::endUndoStep()   //
{
    calcCircuitChanges();
    endCircuitBatch();
}

void Circuit::calcCircuitChanges()   // Calculates created/removed
{
    // Items Removed /// qDebug() << "Circuit::calcCicuitChanges Removed:";
    QList<Connector*> removedConns = substract( m_oldConns, m_connList );
    QList<Node*>      removedNodes = substract( m_oldNodes, m_nodeList );
    QList<Component*> removedComps = substract( m_oldComps, m_compList );

    for( Connector* conn : removedConns ) addCompChange( conn->getUid(), COMP_STATE_NEW, m_compStrMap.value(conn) );
    for( Node*      node : removedNodes ) addCompChange( node->getUid(), COMP_STATE_NEW, m_compStrMap.value(node) );
    for( Component* comp : removedComps ) addCompChange( comp->getUid(), COMP_STATE_NEW, m_compStrMap.value(comp) );

    // Items Created /// qDebug() << "Circuit::calcCicuitChanges Created:";
    QList<Connector*> createdConns = substract( m_connList, m_oldConns );
    QList<Node*>      createdNodes = substract( m_nodeList, m_oldNodes );
    QList<Component*> createdComps = substract( m_compList, m_oldComps );

    for( Component* comp : createdComps ) addCompChange( comp->getUid(), COMP_STATE_NEW, "" );
    for( Node*      node : createdNodes ) addCompChange( node->getUid(), COMP_STATE_NEW, "" );
    for( Connector* conn : createdConns ) addCompChange( conn->getUid(), COMP_STATE_NEW, "" );
}

void Circuit::saveCompChange( QString component, QString property, QString undoVal )
{
    clearCircChanges();
    addCompChange( component, property, undoVal );
    saveChanges();
}

void Circuit::addCompChange( QString component, QString property, QString undoVal )
{
    if( m_loading || m_deleting || m_undo || m_redo ) return;  // Don't record new changes while replaying undo/redo (see saveChanges) /// qDebug() << "Circuit::addCompChange      " << component << property;// << value;
    compChange cChange{ component, property, undoVal, "" };
    m_circChange.compChanges.append( cChange );
}

void Circuit::restoreState()
{
    if( m_simulator->isRunning() ) CircuitWidget::self()->powerCircOff();
    m_busy = true;

    // Work on a local COPY of the step, never a reference into m_undoStack.
    // The loop below recreates items (loadStrDoc) and sets properties; if any of
    // that re-entered the save path it could reallocate m_undoStack and dangle a
    // reference here. A copy is immune. redoValues captured lazily below are
    // written back into the stored step at the end so a later redo can replay.
    circChange step = m_undoStack[ m_undoIndex ];

    int iStep, i;
    if( m_undo ) { iStep = -1; i = step.compChanges.size()-1; }
    else         { iStep =  1; i = 0; }

    while( i>=0 && i < step.compChanges.size() )
    {
        compChange* cChange = &step.compChanges[i];
        i += iStep;
        QString propName = cChange->property;
        QString propVal  = m_undo ? cChange->undoValue : cChange->redoValue;
        CompBase* comp   = m_compMap.value( cChange->component );             /// qDebug() << "Circuit::restoreState"<< cChange->component << propName << comp;

        if( propName == COMP_STATE_NEW )  // Create/Remove Item
        {
            if( propVal.isEmpty() )       // Remove item
            {
                if( !comp ) continue;
                if( m_undo && cChange->redoValue.isEmpty() ) cChange->redoValue = comp->toString();

                if     ( comp->itemType() == "Connector" ) removeConnector( (Connector*)comp );
                else if( comp->itemType() == "Node"      ) removeNode( (Node*)comp );
                else                                       removeComp( (Component*)comp );
            }
            else loadStrDoc( propVal );   // Create Item
        }
        else if( comp )                   // Modify Property
        {
            if( m_undo && cChange->redoValue.isEmpty() ) cChange->redoValue = comp->getPropStr( propName );
            comp->setPropStr( propName, propVal );
        }
    }
    m_busy = false;

    // Persist redoValues captured lazily above back into the stored step so a
    // later redo can replay. Bounds-checked in case the stack changed meanwhile.
    if( m_undoIndex >= 0 && m_undoIndex < m_undoStack.size() )
        m_undoStack[ m_undoIndex ] = step;

    deleteRemoved();                      // Delete Removed Components;
    for( Connector* con : m_connList ) {
        if( m_board && m_board->m_boardMode ) con->setVisib( false );
        else{
            con->startPin()->isMoved();
            con->endPin()->isMoved();
        }
    }
    update();
}

void Circuit::undo()
{
    if( m_busy || m_deleting || m_conStarted || m_undoIndex < 0 ) return; /// qDebug() << "\nCircuit::undo"<<m_undoIndex<<m_undoStack.size();
    m_undo = true;
    restoreState();
    m_undoIndex--;
    m_undo = false;
}

void Circuit::redo()
{
    if( m_busy || m_deleting || m_conStarted || m_undoIndex >= (m_undoStack.size()-1) ) return;
    m_redo = true;
    m_undoIndex++;                                 /// qDebug() << "\nCircuit::redo"<<m_undoIndex<<m_undoStack.size();
    restoreState();
    m_redo = false;
}

void Circuit::copy( QPointF eventpoint )
{
    if( m_conStarted ) return;

    m_eventpoint = toGrid( eventpoint );

    QList<CompBase*> complist;
    QList<CompBase*> conlist;
    QList<QGraphicsItem*> itemlist = selectedItems();

    for( QGraphicsItem* item : itemlist )
    {
        if( item->type() == QGraphicsItem::UserType+1 ) // Component
        {
            Component* comp =  qgraphicsitem_cast<Component*>( item );
            if( comp && !comp->isHidden() && !comp->parentItem() )
                complist.append( comp );
        }
        else if( item->type() == QGraphicsItem::UserType+2 ) // ConnectorLine
        {
            ConnectorLine* line =  qgraphicsitem_cast<ConnectorLine*>( item );
            Connector* con = line->connector();
            if( !conlist.contains( con ) ) conlist.append( con );
    }   }
    QString circuit;
    for( CompBase* comp : complist ) circuit += comp->toString();
    for( CompBase* con  :  conlist ) circuit += con->toString();

    QApplication::clipboard()->setText( circuit );

#ifdef __EMSCRIPTEN__
    // Persist the copied circuit so it survives a page reload (see header
    // comment near the emscripten.h include).
    const QByteArray utf8 = circuit.toUtf8();
    // NOTE: `window.localStorage`, never bare `localStorage`. Closure's browser
    // externs (externs/browser/webstorage.js) declare it only as
    // Window.prototype.localStorage -- there is no global `var localStorage` --
    // so a bare reference is JSC_UNDEFINED_VARIABLE under --closure 1.
    EM_ASM({
        try { window.localStorage.setItem("simulide_clip", UTF8ToString($0)); }
        catch(e) {}
    }, utf8.constData());
#endif
}

void Circuit::paste( QPointF eventpoint )
{
    if( m_conStarted ) return;
    if( m_simulator->isRunning() ) CircuitWidget::self()->powerCircOff();

    m_busy    = true;
    m_pasting = true;

    for( QGraphicsItem*item : selectedItems() ) item->setSelected( false );

    m_deltaMove = toGrid( eventpoint ) - m_eventpoint;

    QString circuit = QApplication::clipboard()->text();
    bool fromLocalStorage = false;

#ifdef __EMSCRIPTEN__
    // Page reload wipes Qt's in-memory clipboard; fall back to the copy
    // mirrored to localStorage by Circuit::copy().
    if( circuit.isEmpty() ){
        char* fromLs = (char*)EM_ASM_PTR({
            try {
                var s = window.localStorage.getItem("simulide_clip") || "";
                var len = lengthBytesUTF8(s) + 1;
                var p = _malloc(len);
                stringToUTF8(s, p, len);
                return p;
            } catch(e){ return 0; }
        });
        if( fromLs ){
            circuit = QString::fromUtf8( fromLs );
            free( fromLs );
            if( !circuit.isEmpty() ) fromLocalStorage = true;
        }
    }
#endif

    beginUndoStep();
    loadStrDoc( circuit );
    endUndoStep();

    // After a cross-reload paste, the user's current zoom is unrelated to
    // the original copy's scene coords — pasted items can land outside the
    // visible area. Reset to 1:1 so they're guaranteed to be on-screen.
    if( fromLocalStorage && CircuitView::self() ) CircuitView::self()->zoomToFit();

    m_pasting = false;
    m_busy = false;

    for( Component* c : m_compList ){
        QString boardName;
        if( Mcu* mcu = mcuFromComp( c, &boardName ) )
            CircuitView::openEditorForMcu( mcu, boardName );
    }
}

void Circuit::newconnector( Pin* startpin, bool save )
{
    if( save ) beginUndoStep();

    m_conStarted = true;

    QString type = QString("Connector");
    QString id = type+"-"+newConnectorId() ;

    m_newConnector = new Connector( type, id, startpin );
    m_connList.append( m_newConnector );

    QPoint p1 = startpin->scenePos().toPoint();
    QPoint p2 = startpin->scenePos().toPoint();
    m_newConnector->addConLine( p1.x(), p1.y(), p2.x(), p2.y(), 0 );
}

void Circuit::closeconnector( Pin* endpin, bool save )
{
    m_conStarted = false;
    m_newConnector->closeCon( endpin );
    if( save ) endUndoStep();
}

void Circuit::deleteNewConnector()
{
    if( !m_conStarted ) return;
    removeConnector( m_newConnector );
    m_conStarted = false;

    cancelUndoStep();
}

/*void Circuit::bom()
{
    if( m_conStarted ) return;

    QString fileName = QFileDialog::getSaveFileName( MainWindow::self()
                            , tr( "Bill Of Materials" )
                            , changeExt( m_filePath, "-bom.txt" )
                            , "(*.*)"  );
    if( fileName.isEmpty() ) return;

    QStringList bom;
    for( Component* comp : m_compList ) bom.append( comp->print() );

    QFile file( fileName );
    if( !file.open(QFile::WriteOnly | QFile::Text) )
    {
          QMessageBox::warning(0l, "Circuit::bom",
          tr("Cannot write file %1:\n%2.").arg(fileName).arg(file.errorString()));
    }
    bom.sort();

    QTextStream out(&file);
    out.setCodec("UTF-8");
    out <<  "\nCircuit: ";
    out <<  QFileInfo( m_filePath ).fileName();
    out <<  "\n\n";
    out <<  "Bill of Materials:\n\n";
    for( QString line : bom ) out << line;

    file.close();
}*/

void Circuit::mousePressEvent( QGraphicsSceneMouseEvent* event )
{
    if( event->button() == Qt::LeftButton )
    {
        //if( event->modifiers() != Qt::NoModifier ) return;  // CircuitView adds a modifier to implement Circuit panning

        if( m_conStarted ) event->accept();
        QGraphicsScene::mousePressEvent( event );

        if( !event->isAccepted() ) Linker::stopLinking(); // Click in empty place
    }
    else if( event->button() == Qt::RightButton )
    {
        if( m_conStarted ) event->accept();
        else               QGraphicsScene::mousePressEvent( event );
    }
    else QGraphicsScene::mousePressEvent( event );
#ifdef __EMSCRIPTEN__
    wasmFlushUi();  // reflect selection/link changes without waiting for the idle tick
#endif
}

void Circuit::mouseReleaseEvent( QGraphicsSceneMouseEvent* event )
{
    if( event->button() == Qt::LeftButton )
    {
        if( m_conStarted ) m_newConnector->incActLine() ;
        QGraphicsScene::mouseReleaseEvent( event );
    }
    else if( event->button() == Qt::RightButton )
    {
        if( !m_conStarted ) QGraphicsScene::mouseReleaseEvent( event );
    }
#ifdef __EMSCRIPTEN__
    wasmFlushUi();  // commit drag/select/wire result to the view immediately
#endif
}

void Circuit::mouseMoveEvent( QGraphicsSceneMouseEvent* event )
{
    if( m_conStarted )
    {
        event->accept();
        // Diagonal/free-line drawing removed: wires are always orthogonal, so Shift
        // no longer enables diagonal segments while drawing.
        m_newConnector->updateConRoute( 0l, event->scenePos() );
    }
    QGraphicsScene::mouseMoveEvent( event );
#ifdef __EMSCRIPTEN__
    // Only while actively drawing a wire or dragging (button held): keep the
    // moving item/route live. Plain hover moves are left to the idle tick so
    // we don't force a repaint on every pointer motion.
    if( m_conStarted || ( event->buttons() & Qt::LeftButton ) ) wasmFlushUi();
#endif
}

void Circuit::keyPressEvent( QKeyEvent* event )
{
    if( CircuitWidget::self()->isHiddenGui() ) return;

    if( !m_acceptKeys )  // Text Component
    {
        QGraphicsScene::keyPressEvent( event );
        return;
    }
    int key = event->key();

    if( m_conStarted )
    {
        if( key == Qt::Key_Escape ) deleteNewConnector();
        else QGraphicsScene::keyPressEvent( event );
        return;
    }
    if( key == Qt::Key_Escape )
    {
        Linker::stopLinking();
        return;
    }
    if( event->modifiers() & Qt::AltModifier ) // Create Component from shortcut
    {
        QString str = event->text();
        if( str.isEmpty() )
        {
            QGraphicsScene::keyPressEvent( event );
            return;
        }
        QString compNam = ComponentList::self()->getComponent( str );
        if( !compNam.isEmpty() )
        {
            QPoint cPos = CircuitView::self()->mapFromGlobal( QCursor::pos() );
            QPointF sPos = CircuitView::self()->mapToScene( cPos );
            createComponent( compNam, compNam, sPos.toPoint() );
        }
    }
    if( event->modifiers() & Qt::ControlModifier )
    {
        if( key == Qt::Key_C )
        {
            QRectF itemsRect = m_graphicView->selectedRect();
            copy( itemsRect.center() );
            clearSelection();
        }
        if( key == Qt::Key_X )
        {
            QRectF itemsRect = m_graphicView->selectedRect();
            copy( itemsRect.center() );
            removeItems();
        }
        else if( key == Qt::Key_V )
        {
            QPoint p = m_graphicView->rect().center();
            paste( m_graphicView->mapToScene( p ) );
        }
        else if( key == Qt::Key_Z )
        {
            if( event->modifiers() & Qt::ShiftModifier) redo();
            else undo();
        }
        else if( key == Qt::Key_Y ) redo();
        else if( key == Qt::Key_N ) CircuitWidget::self()->newCircuit();
        else if( key == Qt::Key_S )
        {
            if( event->modifiers() & Qt::ShiftModifier)
                 CircuitWidget::self()->saveCircAs();
            else CircuitWidget::self()->saveCirc();
        }
        else if( key == Qt::Key_O ) CircuitWidget::self()->openCirc();
        else if( key == Qt::Key_A )
        {
            for( Component* com : m_compList ) com->setSelected( true );
            for( Node*      nod : m_nodeList ) nod->setSelected( true );
            for( Connector* con : m_connList ) con->setSelected( true );
        }
        else if( key == Qt::Key_R )
        {
            if ( event->modifiers() & Qt::ShiftModifier ) {
                for( Component* com : m_compList ) if( com->isSelected() ) com->rotateCCW();
            } else {
                for( Component* com : m_compList ) if( com->isSelected() ) com->rotateCW();
            }
        }
        else if( key == Qt::Key_L )
        {
            if ( event->modifiers() & Qt::ShiftModifier ) {
                for( Component* com : m_compList ) if( com->isSelected() ) com->slotV_flip();
            } else {
                for( Component* com : m_compList ) if( com->isSelected() ) com->slotH_flip();
            }
        }
        else QGraphicsScene::keyPressEvent( event );
    }
    else if( key == Qt::Key_Delete || key == Qt::Key_Backspace )
    {
        removeItems();
        QGraphicsScene::keyPressEvent( event );
    } else {
        if( !event->isAutoRepeat() ) // Deliver Key events ( switches )
        {
            QString keys = event->text();
            while( keys.size() > 0 )
            {
                QString key = keys.left( 1 );
                keys.remove( 0, 1 );
                emit keyEvent( key, true );
        }  }
        QGraphicsScene::keyPressEvent( event );
    }
#ifdef __EMSCRIPTEN__
    wasmFlushUi();
#endif
}

void Circuit::keyReleaseEvent( QKeyEvent* event )
{
    if( CircuitWidget::self()->isHiddenGui() ) return;

    if( !event->isAutoRepeat()
     && !( event->modifiers() & Qt::ControlModifier ) )  // Deliver Key events ( switches )
    {
        QString keys = event->text();
        while( keys.size() > 0 )
        {
            QString key = keys.left( 1 );
            keys.remove( 0, 1 );
            emit keyEvent( key, false );
    }   }
    QGraphicsScene::keyReleaseEvent( event );
}

void Circuit::dropEvent( QGraphicsSceneDragDropEvent* event )
{
    QString file = event->mimeData()->text();
    QString f = "file://";

    if( file.startsWith( f ) ) file.replace( f, "" ).replace("\r\n", "" ).replace("%20", " ");

#ifdef _WIN32
    if( file.startsWith( "/" )) file.remove( 0, 1 );
#endif

    QPoint cPos = event->scenePos().toPoint(); // QCursor::pos()-CircuitView::self()->mapToGlobal( QPoint(0,0) );
    QString loId = file.toLower();
    if( loId.endsWith(".jpg") || loId.endsWith(".png") || loId.endsWith(".gif"))
    {
        Component* image = createComponent("Image", "", cPos );
        if( image ) image->setBackground( file );
    }
    else if( file.endsWith(".sim2") || file.endsWith(".sim1") )
    {
        CircuitWidget::self()->loadCirc( file );
    }
    else if( file.endsWith(".package") )
    {
        Component* pkg = createComponent("Package", "Package", cPos );
        if( pkg ) static_cast<SubPackage*>( pkg )->setPackageFile( file );
    }
#ifdef __EMSCRIPTEN__
    wasmFlushUi();  // show the dropped item without waiting for the idle tick
#endif
}

void Circuit::drawBackground( QPainter* painter, const QRectF &rect )
{
    if( m_hideGrid ) return;

    // ── Infinite dotted grid ─────────────────────────────────────────────
    // The dots are painted in device (viewport-pixel) space rather than
    // scene space, so the distance between adjacent dots stays identical at
    // every zoom level. The pattern fills the whole exposed viewport, so it
    // never ends as the user pans. The lattice is anchored to the scene
    // origin (0,0) so it tracks the content 1:1 while panning.
    // Colour follows the brand-teal hero-grid token (#0a626f),
    // kept faint so the circuit stays the hero.
    painter->save();

    const QTransform world = painter->worldTransform();   // scene -> device px
    const QRectF devRect = world.mapRect( rect );          // exposed area in px

    painter->resetTransform();                             // paint in device px
    painter->setRenderHint( QPainter::Antialiasing, true );

    const qreal step   = 24.0;                             // constant px spacing
    const qreal radius = 1.1;
    const QPointF origin = world.map( QPointF( 0, 0 ) );   // anchor to scene 0,0

    // First dot >= the exposed top-left, locked onto the origin lattice.
    const qreal startX = origin.x() + qFloor( (devRect.left() - origin.x())/step )*step;
    const qreal startY = origin.y() + qFloor( (devRect.top()  - origin.y())/step )*step;

    painter->setPen( Qt::NoPen );
    painter->setBrush( Theme::gridDot() );                 // theme-aware faint teal lattice

    for( qreal x = startX; x <= devRect.right(); x += step ){
        for( qreal y = startY; y <= devRect.bottom(); y += step ){
            painter->drawEllipse( QPointF( x, y ), radius, radius );
    }   }

    painter->restore();
}

void Circuit::updatePin( ePin* epin, QString oldId, QString newId )
{
    remPin( oldId );
    Pin* pin = static_cast<Pin*>( epin );
    addPin( pin, newId );
}

void Circuit::setSceneWidth( int w )
{
    m_sceneWidth = w;
    setSize( m_sceneWidth, m_sceneHeight );
}

void Circuit::setSceneHeight( int h )
{
    m_sceneHeight = h;
    setSize( m_sceneWidth, m_sceneHeight );
}

void Circuit::setSize( int width, int height )
{
    m_scenerect.setRect( -width/2, -height/2, width, height );
    setSceneRect( m_scenerect );
    update();
}

void Circuit::setDrawGrid( bool draw )
{
    m_hideGrid = !draw;
    if( m_hideGrid ) MainWindow::self()->settings()->setValue( "Circuit/hideGrid", "true" );
    else             MainWindow::self()->settings()->setValue( "Circuit/hideGrid", "false" );
    update();
}

void Circuit::setAnimateLogic( bool an )
{
    m_animateLogic = an;
    for( Pin* pin : m_pinMap.values() ) pin->animate( an );
    update();
}

void Circuit::setAnimateCurr( bool an )
{
    m_animateCurr = an;
    for( Connector* con : m_connList ) con->animate( an );
    update();
    // CurrentWidget is kept parent-less and hidden by design — used only as
    // a singleton for ::speed() lookups. Pasting a circuit with anicurr=1
    // used to call setVisible(true) here, which popped it open as a stray
    // top-level window. Removed.
    // CurrentWidget::self()->setVisible( an );
}

void Circuit::setAnsiSymbols( bool an )
{
    m_ansiSymbols = an;
    for( Component* comp : m_compList ) comp->setAnsiSymbol( an );
    update();
}
int Circuit::autoBck() { return MainWindow::self()->autoBck(); }
void Circuit::setAutoBck( int secs )
{
    m_bckpTimer.stop();
    if( secs < 1 ) secs = 0;
    else           m_bckpTimer.start( secs*1000 );

    MainWindow::self()->setAutoBck( secs );
}

void Circuit::setUndoSteps( int steps )
{
    if     ( steps < 5    ) steps = 5;
    else if( steps > 1000 ) steps = 5000;
    m_maxUndoSteps = steps;
    MainWindow::self()->settings()->setValue( "Circuit/undoSteps", QString::number(steps) );
}

#include "moc_circuit.cpp"
