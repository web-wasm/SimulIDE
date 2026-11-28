/***************************************************************************
 *   Copyright (C) 2010 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include "theme.h"
#include <QSplitter>
#include <QToolButton>
#include <QMessageBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QDesktopServices>
#include <QSettings>
#include <QDirIterator>
#include <QSet>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#include "circuitwidget.h"
#include "editorwindow.h"
#include "mcu.h"
#include "sdcard.h"
#include "qzipreader.h"
#include "qzipwriter.h"
#include "featuregate.h"
#include "mainwindow.h"
#include "simulator.h"
#include "circuit.h"
#include "spiceplot.h"
#include "appdialog.h"
#include "filebrowser.h"
#include "currentwidget.h"
#include "infowidget.h"
#include "about.h"
#include "utils.h"
#include "dialogchrome.h"

#ifdef __EMSCRIPTEN__
#include "jsbridge.h"
#endif

CircuitWidget* CircuitWidget::m_pSelf = 0l;

CircuitWidget::CircuitWidget( QWidget *parent  )
             : QWidget( parent )
             , m_verticalLayout( this )
             , m_circView( this )
             , m_outPane( this )
             , m_circToolBar( this )
             , m_fileMenu( this )
             , m_infoMenu( this )
{
    m_msgSpacerAction = nullptr;
    m_debuggerSeparator = nullptr;
    setObjectName( "CircuitWidget" );
    m_pSelf = this;

    m_hideGui = false;

    m_appPropW = nullptr;
    m_about = nullptr;

    m_verticalLayout.setObjectName( "verticalLayout" );
    m_verticalLayout.setContentsMargins(0, 0, 0, 0);
    m_verticalLayout.setSpacing(0);

    m_verticalLayout.addWidget( &m_circToolBar );

    // Commented out the main vertical splitter to give more vertical height to the canvas (m_circView).
    // The canvas (m_circView) and bottom panel (m_panelSplitter) will be added directly to the vertical layout.
    m_mainSplitter = nullptr;
    /*
    m_mainSplitter = new QSplitter( this );
    m_mainSplitter->setObjectName("CircuitSplitter");
    m_mainSplitter->setOrientation( Qt::Vertical );
    m_verticalLayout.addWidget( m_mainSplitter );
    */

    m_currentWidget = new CurrentWidget( this );

    m_infoWidget = new InfoWidget( m_circView.viewport() );
    m_infoWidget->setTargetSpeed( 100 );
    m_infoWidget->setVisible( false );


    QWidget* topWidget = new QWidget;
    QVBoxLayout* panelLayout = new QVBoxLayout( topWidget );
    panelLayout->setContentsMargins(0, 0, 0, 0);
    panelLayout->setSpacing(0);
    panelLayout->addWidget( m_currentWidget );

    m_panelSplitter = new QSplitter( this );
    m_panelSplitter->setObjectName("Panelplitter");
    m_panelSplitter->setOrientation( Qt::Horizontal );
    //m_panelSplitter->addWidget( m_currentWidget );
    //m_panelSplitter->addWidget( m_infoWidget );
    m_panelSplitter->addWidget( topWidget );
    m_panelSplitter->addWidget( &m_outPane );
    // Start with the out-pane collapsed; user can drag the splitter handle
    // to reveal it. Using width 0 (not hide()) keeps the handle visible.
    m_panelSplitter->setSizes( {750, 0} );

    // m_outPane is a QPlainTextEdit which has a built-in minimumSizeHint
    // of ~100px tall. setMinimumHeight(0) alone isn't enough — Qt's layout
    // uses max(minimumSize, minimumSizeHint), so we also need verticalPolicy
    // = Ignored so qSmartMinSize bypasses the size hint contribution.
    QSizePolicy outPanePolicy = m_outPane.sizePolicy();
    outPanePolicy.setVerticalPolicy( QSizePolicy::Ignored );
    m_outPane.setSizePolicy( outPanePolicy );
    m_outPane.setMinimumHeight( 0 );
    topWidget->setMinimumHeight( 0 );
    m_panelSplitter->setMinimumHeight( 0 );

    m_verticalLayout.addWidget( &m_circView, 1 ); // Add canvas directly to vertical layout with stretch factor 1
    m_panelSplitter->hide(); // Hide the panel splitter since the vertical splitter is removed, maximizing vertical height for the canvas.

    // Commented out since m_mainSplitter is removed to maximize vertical height of the canvas
    /*
    m_mainSplitter->addWidget( &m_circView );
    m_mainSplitter->addWidget( m_panelSplitter );
    m_mainSplitter->setCollapsible( 0, false ); // never collapse the circuit view
    m_mainSplitter->setCollapsible( 1, true );  // panel can shrink to nothing
    m_mainSplitter->setSizes( {500, 20} );
    */

    QFont font( MainWindow::self()->defaultFontName(), 10, QFont::Bold );
    double scale = MainWindow::self()->fontScale();
    font.setPixelSize( 14*scale );
    m_msgLabel = new QLabel( this );
    m_msgLabel->setObjectName("circMsgLabel");
    // m_msgLabel->setMaximumSize( 200*scale, 25*scale );
    m_msgLabel->setFont( font );
    m_msgLabel->setAlignment( Qt::AlignCenter );
    m_msgLabel->setMinimumWidth( 50*scale );
    m_msgLabel->setMaximumWidth( 200*scale );
    // Match toolbar icon button height (icon size 25*fontScale set in
    // createToolBars). Fixed vertical sizing keeps the cell flush with
    // neighbouring buttons regardless of text length.
    // m_msgLabel->setFixedHeight( 25*scale );
    m_msgLabel->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );

    createActions();
    updateRecentFileActions();
    createToolBars();

    m_lastCircDir = MainWindow::self()->settings()->value("lastCircDir").toByteArray();
    if( m_lastCircDir.isEmpty() )
    {
        QString appPath = QCoreApplication::applicationDirPath();
        m_lastCircDir = appPath + "./data/examples";
    }
    m_infoWidget->setRate();
}
CircuitWidget::~CircuitWidget() { }

void CircuitWidget::hideGui()
{
    m_circToolBar.hide();
    m_outPane.hide();
    m_panelSplitter->hide();
    m_hideGui = true;
}

void CircuitWidget::clear()
{
    if( m_appPropW )
    {
        m_appPropW->setParent( nullptr );
        m_appPropW->close();
        m_appPropW->deleteLater();
        m_appPropW = nullptr;
    }
    m_circView.clear();
    m_infoWidget->setCircTime( 0 );
}

void CircuitWidget::createActions()
{
#ifndef HIDE_SOME_ACTIONS
    for( int i=0; i<MaxRecentFiles; i++ )
    {
        recentFileActs[i] = new QAction( this );
        recentFileActs[i]->setVisible( false );
        connect( recentFileActs[i], &QAction::triggered,
                 this,              &CircuitWidget::openRecentFile, Qt::UniqueConnection );
    }

    newCircAct = new QAction( Theme::icon(":/new.svg"), tr("New C&ircuit\tCtrl+N"), this);
    newCircAct->setStatusTip( tr("Create a new Circuit"));
    connect( newCircAct, &QAction::triggered,
                   this, &CircuitWidget::newCircuit, Qt::UniqueConnection );

    openCircAct = new QAction( Theme::icon(":/open.svg"), tr("&Open Circuit\tCtrl+O"), this);
    openCircAct->setStatusTip( tr("Open an existing Circuit"));
    connect( openCircAct, &QAction::triggered,
                    this, &CircuitWidget::openCirc, Qt::UniqueConnection );

    saveCircAct = new QAction( Theme::icon(":/save.svg"), tr("&Save Circuit\tCtrl+S"), this);
    saveCircAct->setStatusTip( tr("Save the Circuit to disk"));
    connect( saveCircAct, &QAction::triggered,
                    this, QOverload<>::of(&CircuitWidget::saveCirc), Qt::UniqueConnection );

    saveCircAsAct = new QAction( Theme::icon(":/saveas.svg"),tr("Save Circuit &As...\tCtrl+Shift+S"), this);
    saveCircAsAct->setStatusTip( tr("Save the Circuit under a new name"));
    connect( saveCircAsAct, &QAction::triggered,
                      this, &CircuitWidget::saveCircAs, Qt::UniqueConnection );
#endif

    // Project = circuit (.sim2) + the per-MCU source/build folders, bundled
    // in one zip. Created OUTSIDE the HIDE_SOME_ACTIONS guard: this is the
    // save/restore mechanism for the WASM embed, where the plain circuit
    // open/save actions above are compiled out.
    openProjAct = new QAction( Theme::icon(":/open.svg"), tr("Open Project"), this);
    openProjAct->setStatusTip( tr("Open a Project zip (circuit + MCU sources)"));
    connect( openProjAct, &QAction::triggered,
                    this, &CircuitWidget::openProject, Qt::UniqueConnection );

    saveProjAct = new QAction( Theme::icon(":/save.svg"), tr("Save Project"), this);
    saveProjAct->setStatusTip( tr("Save circuit and MCU sources as a Project zip"));
    connect( saveProjAct, &QAction::triggered,
                    this, &CircuitWidget::saveProject, Qt::UniqueConnection );

    zoomFitAct = new QAction( Theme::icon(":/zoomfit.svg"),tr("Zoom to fit"), this);
    zoomFitAct->setStatusTip( tr("Zoom Circuit to fit all components"));
    connect( zoomFitAct, &QAction::triggered,
            CircuitView::self(), &CircuitView::zoomToFit, Qt::UniqueConnection );

    zoomSelAct = new QAction( Theme::icon(":/zoomsel.svg"),tr("Zoom to selected"), this);
    zoomSelAct->setStatusTip( tr("Zoom Circuit to fit all selected components"));
    connect( zoomSelAct, &QAction::triggered,
            CircuitView::self(), &CircuitView::zoomSelected, Qt::UniqueConnection );

    zoomOneAct = new QAction( Theme::icon(":/zoomone.svg"),tr("Zoom to Scale 1"), this);
    zoomOneAct->setStatusTip( tr("Zoom Circuit to Scale 1:1"));
    connect( zoomOneAct, &QAction::triggered,
             CircuitView::self(), &CircuitView::zoomOne, Qt::UniqueConnection );

    powerCircAct = new QAction( Theme::icon(":/startsim.svg", Theme::IconStart),tr("Start Simulation"), this);
    powerCircAct->setStatusTip(tr("Start Simulation"));
    powerCircAct->setIconText("Off");
    connect( powerCircAct, &QAction::triggered,
                     this, &CircuitWidget::powerCirc, Qt::UniqueConnection );

    pauseSimAct = new QAction( Theme::icon(":/pausesim.svg", Theme::IconWarn),tr("Pause Simulation"), this);
    pauseSimAct->setStatusTip(tr("Pause Simulation"));
    pauseSimAct->setEnabled( false );
    pauseSimAct->setVisible( false );
    connect( pauseSimAct, &QAction::triggered,
             this, &CircuitWidget::pauseCirc, Qt::UniqueConnection );

#ifndef HIDE_SOME_ACTIONS
    settAppAct = new QAction( Theme::icon(":/config.svg"),tr("Settings"), this);
    settAppAct->setStatusTip(tr("Settings"));
    connect( settAppAct, &QAction::triggered,
                   this, &CircuitWidget::settApp, Qt::UniqueConnection );

    infoAct = new QAction( Theme::icon(":/help.svg"),tr("SimulIDE Website"), this);
    infoAct->setStatusTip(tr("SimulIDE Website"));
    connect( infoAct, &QAction::triggered,
                this, &CircuitWidget::openInfo, Qt::UniqueConnection );
    
    aboutAct = new QAction( Theme::icon(":/about.svg"),tr("About SimulIDE"), this);
    aboutAct->setStatusTip(tr("About SimulIDE"));
    connect( aboutAct, &QAction::triggered,
                 this, &CircuitWidget::about, Qt::UniqueConnection );
    
    aboutQtAct = new QAction( Theme::icon(":/about.svg"),tr("About Qt"), this);
    aboutQtAct->setStatusTip(tr("About Qt"));
    connect( aboutQtAct, &QAction::triggered,
                   qApp, &QApplication::aboutQt, Qt::UniqueConnection );
#endif
}

void CircuitWidget::createToolBars()
{
    m_circToolBar.setObjectName( "m_circToolBar" );

    double fs = MainWindow::self()->fontScale()*22;
    m_circToolBar.setIconSize( QSize( fs, fs ) );

    // Each toolbar entry passes through the parent-supplied FeatureGate
    // allowlist. When the gate is inactive (no parent config), all keys
    // return true and the toolbar is unchanged.
    auto allow = []( const char* key ){
        return FeatureGate::self()->toolbarAllowed( QString::fromLatin1( key ) );
    };

    // Declared once here so it can be reused both inside and outside the
    // HIDE_SOME_ACTIONS guard (later spacers in this function reuse the
    // same variable name; with the guard active the inner declaration
    // would be skipped and outer reuses wouldn't compile).
    QWidget* spacer = nullptr;

#ifndef HIDE_SOME_ACTIONS
    if( allow("settings") ) m_circToolBar.addAction( settAppAct );
    spacer = new QWidget();
    spacer->setFixedWidth( 15 );
    m_circToolBar.addWidget( spacer );
    m_circToolBar.addSeparator();//..........................

    for( int i=0; i<MaxRecentFiles; i++ ) m_fileMenu.addAction( recentFileActs[i] );
    if( allow("lastFiles") ){
        QToolButton* fileButton = new QToolButton( this );
        fileButton->setToolTip( tr("Last Circuits") );
        fileButton->setMenu( &m_fileMenu );
        fileButton->setIcon( Theme::icon(":/lastfiles.svg") );
        fileButton->setPopupMode( QToolButton::InstantPopup );
        m_circToolBar.addWidget( fileButton );
    }

    if( allow("new") )    m_circToolBar.addAction( newCircAct );
    if( allow("open") )   m_circToolBar.addAction( openCircAct );
    if( allow("save") )   m_circToolBar.addAction( saveCircAct );
    if( allow("saveAs") ) m_circToolBar.addAction( saveCircAsAct );
    spacer = new QWidget();
    spacer->setFixedWidth( 15 );
    m_circToolBar.addWidget( spacer );
    m_circToolBar.addSeparator();//..........................
#endif

    // Project open/save: outside the HIDE_SOME_ACTIONS guard so they are
    // available in the WASM embed (gated by the FeatureGate allowlist).
    if( allow("openProject") ) m_circToolBar.addAction( openProjAct );
    if( allow("saveProject") ) m_circToolBar.addAction( saveProjAct );
    if( allow("openProject") || allow("saveProject") ){
        spacer = new QWidget();
        spacer->setFixedWidth( 15 );
        m_circToolBar.addWidget( spacer );
        m_circToolBar.addSeparator();//..........................
    }

    // Left spacer expands to push simulation controls to the center
    QWidget* leftSpacer = new QWidget( this );
    leftSpacer->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );
    m_circToolBar.addWidget( leftSpacer );

    if( allow("powerCirc") ) m_circToolBar.addAction( powerCircAct );
    if( allow("pauseSim") )  m_circToolBar.addAction( pauseSimAct );

    if( allow("msgLabel") ){
        spacer = new QWidget();
        spacer->setFixedWidth( 8 );
        m_msgSpacerAction = m_circToolBar.addWidget( spacer );
        m_circToolBar.addWidget( m_msgLabel );
    }else{
        m_msgLabel->hide();
    }

    // Right spacer expands to push zoom and info buttons to the far right
    QWidget* rightSpacer = new QWidget( this );
    rightSpacer->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Preferred );
    QAction* rightSpacerAction = m_circToolBar.addWidget( rightSpacer );
    if( !m_msgSpacerAction ) m_msgSpacerAction = rightSpacerAction;

    // Commented out because the vertical separator line to the left of the zoom controls is not needed.
    // m_circToolBar.addSeparator();//..........................

    if( allow("zoomFit") ) m_circToolBar.addAction( zoomFitAct );
    if( allow("zoomSel") ) m_circToolBar.addAction( zoomSelAct );
    if( allow("zoomOne") ) m_circToolBar.addAction( zoomOneAct );

#ifndef HIDE_SOME_ACTIONS
    m_infoMenu.addAction( infoAct );
    m_infoMenu.addAction( aboutAct );
    m_infoMenu.addAction( aboutQtAct );

    m_circToolBar.addSeparator();//..........................
    if( allow("info") ){
        QToolButton* infoButton = new QToolButton( this );
        infoButton->setToolTip( tr("Info") );
        infoButton->setMenu( &m_infoMenu );
        infoButton->setIcon( Theme::icon(":/help.svg") );
        infoButton->setPopupMode( QToolButton::InstantPopup );
        m_circToolBar.addWidget( infoButton );
    }
#endif
}

bool CircuitWidget::newCircuit()
{
    if( EditorWindow::self() && EditorWindow::self()->debugStarted() ) EditorWindow::self()->stop();
    else if( Simulator::self() ) powerCircOff();
    
    if( MainWindow::self()->windowTitle().endsWith('*') )
    {
        const QMessageBox::StandardButton ret
        = DialogChrome::messageBox(this, tr("Unsaved Changes"),
                               tr("The circuit has been modified.\n"
                                  "Do you want to save your changes?"),
          QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
          QMessageBox::Save );

        if     ( ret == QMessageBox::Save )   saveProject();
        else if( ret == QMessageBox::Cancel ) return false;
    }
    clear();

    // Nothing from the previous circuit/project may survive the switch: the
    // circuit clear above does NOT unregister MCUs (removeComp skips it while
    // m_deleting), so old source/hex tabs would stay open in the editor.
    // Close everything and hide the drawer; loading a circuit with MCUs
    // re-registers and re-opens them right after.
    if( EditorWindow::self() ){
        EditorWindow::self()->resetEditor();
        MainWindow::self()->hideEditor();
    }

    // Same reasoning as the MCU folder wipe in resetEditor(): component uids
    // restart per circuit, so a leftover sdcard0 would be adopted by the next
    // circuit's first SD card, handing it the previous project's contents.
    SdCard::clearProjectCards();

    Circuit::self()->setAutoBck( MainWindow::self()->autoBck() );

    m_curCirc = "";
    Simulator::self()->addToUpdateList( &m_outPane );

    MainWindow::self()->setFile( tr("New Circuit"));
    MainWindow::self()->settings()->setValue( "lastCircDir", m_lastCircDir );

    CircuitView::self()->setShowScroll(true);
    
    return true;
}

void CircuitWidget::openRecentFile()
{
    QAction* action = qobject_cast<QAction*>( sender() );
    if( !action ) return;

    QString file = action->data().toString();
    QFile pfile( file );
    if( pfile.exists() ) loadCirc( file );
    else{
        const QMessageBox::StandardButton ret
        = DialogChrome::messageBox( this, tr("File Not Found"),
                               tr("Can't find file:\n")+
                               file+"\n\n"+
                               tr("Do you want to remove it from Recent Circuits?"),
          QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes );

        if( ret != QMessageBox::Yes ) return;

        QSettings* settings = MainWindow::self()->settings();
        QStringList files = settings->value("recentCircList").toStringList();
        files.removeAll( file );
        settings->setValue("recentCircList", files );
        updateRecentFileActions();
    }
}

void CircuitWidget::openCirc()
{
#ifdef __EMSCRIPTEN__
    // WASM: async picker. Cancel is a no-op (callback does not fire).
    QFileDialog::getOpenFileContent( tr("Circuits (*.sim*);;All files (*.*)"),
        [this]( const QString& fileName, const QByteArray& content )
        {
            if( fileName.isEmpty() ) return;
            // QString tmp = "/tmp/" + QFileInfo( fileName ).fileName();
            QString tmp = MainWindow::self()->getTempPath( QFileInfo( fileName ).fileName() );
            QFile f( tmp );
            if( !f.open( QIODevice::WriteOnly ) ){
                qDebug() << "CircuitWidget::openCirc: cannot stage" << tmp;
                return;
            }
            f.write( content );
            f.close();
            loadCirc( tmp );
        });
#else
    QString dir = m_lastCircDir;
    QString fileName = QFileDialog::getOpenFileName( MainWindow::self(), tr("Load Circuit"), dir,
                                        tr("Circuits (*.sim*);;All files (*.*)"));
    loadCirc( fileName );
#endif
}

void CircuitWidget::loadCirc( QString path )
{
    if( path.isEmpty() || !(path.endsWith(".sim2") || path.endsWith(".sim1")) )
        return;

    if( !newCircuit() ) return;
    Circuit::self()->loadCircuit( path );

    m_curCirc = path;
    m_lastCircDir = path;
    MainWindow::self()->setFile(path.split("/").last());

    if( m_hideGui ) return;

    QSettings* settings = MainWindow::self()->settings();
    settings->setValue( "lastCircDir", m_lastCircDir );

    updateRecentFiles();

    m_infoWidget->setCircTime( 0 );
}

void CircuitWidget::saveCirc()
{
    if( m_curCirc.isEmpty() ) saveCircAs();
    else                      saveCirc( m_curCirc );
}

void CircuitWidget::saveCircAs()
{
#ifdef __EMSCRIPTEN__
    // WASM has no Save dialog. Use the current filename (or a default) and
    // hand the serialized circuit to the browser as a download.
    QString defName = m_curCirc.isEmpty() ? QString("circuit.sim2")
                                          : QFileInfo( m_curCirc ).fileName();
    if( !defName.endsWith(".sim2") ){
        if( defName.endsWith(".sim1") ) defName.replace(".sim1",".sim2");
        else                            defName.append(".sim2");
    }
    saveCirc( defName );
#else
    const QString dir = m_lastCircDir;
    QString fileName = QFileDialog::getSaveFileName( MainWindow::self(), tr("Save Circuit"), dir,
                                                     tr("Circuits (*.sim*);;All files (*.*)") );
    if( fileName.isEmpty() ) return;

    saveCirc( fileName );
#endif
}

// ------------------- Project save / open -----------------------------------
// A "project" is one zip holding the circuit file at the root plus one folder
// per MCU (named by the MCU uid — the same layout used under AppDataLocation,
// e.g. /home/web_user/.local/share/<app>/<uid>/), containing the MCU sources
// and its downloaded/extracted build files.

QByteArray CircuitWidget::buildProjectZip()
{
    // Capture what the user sees: write any modified open editor docs to the
    // filesystem first, so the zipped MCU sources match the editor content.
    if( EditorWindow::self() ) EditorWindow::self()->flushToDisk();

    QString circName = m_curCirc.isEmpty() ? QString("circuit.sim2")
                                           : QFileInfo( m_curCirc ).fileName();
    if( !circName.endsWith(".sim2") ){
        if( circName.endsWith(".sim1") ) circName.replace(".sim1",".sim2");
        else                             circName.append(".sim2");
    }

    qZipWriter zip;
    zip.addFile( circName, Circuit::self()->circuitToString().toUtf8() );

    // One folder per MCU in the CURRENT circuit (stale folders of removed
    // MCUs are deliberately not included). project.json records each MCU's
    // firmware mode (CODE/HEX) and which bundled .hex is its firmware, so
    // opening the project can preload MCUs and reopen hex tabs.
    QJsonArray mcuArr;
    QSet<QString> doneUids;
    for( Component* comp : *Circuit::self()->compList() )
    {
        Mcu* mcu = Circuit::mcuFromComp( comp );
        if( !mcu ) continue;
        const QString uid = mcu->getUid();
        if( doneUids.contains( uid ) ) continue;
        doneUids.insert( uid );

        const QString dirPath = Circuit::mcuSourceDir( mcu );
        QDir dir( dirPath );

        QString   newestHex;
        QDateTime newestHexTime;
        if( dir.exists() )
        {
            QDirIterator it( dirPath, QDir::Files, QDirIterator::Subdirectories );
            while( it.hasNext() )
            {
                it.next();
                QFile f( it.filePath() );
                if( !f.open( QIODevice::ReadOnly ) ) continue;
                const QString relPath = dir.relativeFilePath( it.filePath() );
                zip.addFile( uid+"/"+relPath, f.readAll() );
                f.close();

                if( relPath.endsWith( ".hex", Qt::CaseInsensitive )
                 && ( newestHex.isEmpty() || it.fileInfo().lastModified() > newestHexTime ) )
                {
                    newestHex     = relPath;
                    newestHexTime = it.fileInfo().lastModified();
                }
            }
        }
        QJsonObject m;
        m["uid"]     = uid;
        m["hexMode"] = mcu->hexMode();
        if( !newestHex.isEmpty() ) m["hex"] = uid+"/"+newestHex;
        mcuArr.append( m );
    }
    // One folder per SD Card, holding its image. Without this the card is
    // session-only: everything a sketch wrote would be lost on reload, and in
    // the browser there is no other place the user could have kept it. Mostly
    // empty cards deflate to a few tens of KB, so this is cheap until the card
    // actually holds data.
    QJsonArray cardArr;
    for( Component* comp : *Circuit::self()->compList() )
    {
        if( comp->itemType() != "SdCard" ) continue;
        SdCard* card = static_cast<SdCard*>( comp );

        card->flushImage();
        const QString relPath = card->imageRelPath();
        if( relPath.isEmpty() ) continue;   // no card, or a user's own external .img

        QFile f( MainWindow::self()->getConfigPath( relPath ) );
        if( !f.open( QIODevice::ReadOnly ) ) continue;
        zip.addFile( relPath, f.readAll() );
        f.close();

        QJsonObject c;
        c["uid"]  = card->getUid();
        c["dir"]  = card->cardDir();
        c["size"] = card->sizeMB();
        cardArr.append( c );
    }

    QJsonObject proj;
    proj["version"] = 1;
    proj["mcus"]    = mcuArr;
    proj["sdcards"] = cardArr;
    zip.addFile( "project.json", QJsonDocument( proj ).toJson( QJsonDocument::Indented ) );

    return zip.zipData();
}

void CircuitWidget::saveProject()
{
    QString circName = m_curCirc.isEmpty() ? QString("circuit.sim2")
                                           : QFileInfo( m_curCirc ).fileName();
    if( !circName.endsWith(".sim2") ){
        if( circName.endsWith(".sim1") ) circName.replace(".sim1",".sim2");
        else                             circName.append(".sim2");
    }

    QString zipName = circName;
    zipName.replace( ".sim2", "-project.zip" );
    const QByteArray data = buildProjectZip();

#ifdef __EMSCRIPTEN__
    QFileDialog::saveFileContent( data, zipName ); // browser download
#else
    QString fileName = QFileDialog::getSaveFileName( MainWindow::self(), tr("Save Project"),
                                m_lastCircDir+"/"+zipName, tr("Project (*.zip)") );
    if( fileName.isEmpty() ) return;
    QFile f( fileName );
    if( f.open( QIODevice::WriteOnly ) ){ f.write( data ); f.close(); }
#endif
}

void CircuitWidget::openProject()
{
#ifdef __EMSCRIPTEN__
    // WASM: async picker. Cancel is a no-op (callback does not fire).
    QFileDialog::getOpenFileContent( tr("Project (*.zip)"),
        [this]( const QString& fileName, const QByteArray& content )
        {
            if( fileName.isEmpty() ) return;
            QString tmp = MainWindow::self()->getTempPath( QFileInfo( fileName ).fileName() );
            QFile f( tmp );
            if( !f.open( QIODevice::WriteOnly ) ){
                qDebug() << "CircuitWidget::openProject: cannot stage" << tmp;
                return;
            }
            f.write( content );
            f.close();
            loadProject( tmp );
        });
#else
    QString fileName = QFileDialog::getOpenFileName( MainWindow::self(), tr("Open Project"),
                                m_lastCircDir, tr("Project (*.zip)") );
    if( !fileName.isEmpty() ) loadProject( fileName );
#endif
}

void CircuitWidget::loadProject( QString zipPath )
{
    qZipReader zip( zipPath );
    if( !zip.isReadable() )
    {
        DialogChrome::messageBox( this, tr("Open Project"),
                                  tr("Cannot read project file:\n")+zipPath,
                                  QMessageBox::Ok, QMessageBox::Ok );
        return;
    }

    // Pass 1: read the circuit + gather metadata WITHOUT extracting yet. The
    // MCU folders are only listed here and extracted further down, AFTER the
    // reset: newCircuit() -> resetEditor() deletes the departing project's MCU
    // folders, so extracting before it would let that wipe delete THIS
    // project's sources whenever a uid is reused across projects.
    QString simName;
    QByteArray simData;
    QByteArray projJson;
    QStringList folderPaths;   // MCU folder entries, extracted after the reset
    const QString destRoot = MainWindow::self()->getConfigPath("");

    for( const qZipReader::FileInfo& fi : zip.fileInfoList() )
    {
        if( fi.isDir ) continue;
        const QString path = fi.filePath;
        if( path.endsWith("/") || path.contains("..") ) continue; // dirs / no path traversal

        if( path == "project.json" ) projJson = zip.fileData( path );
        else if( !path.contains("/")
         && ( path.endsWith(".sim2") || path.endsWith(".sim1") ) )
        {
            simName = QFileInfo( path ).fileName();
            simData = zip.fileData( path );
        }
        else if( path.contains("/") ) folderPaths << path; // MCU folder content
    }
    if( simName.isEmpty() )
    {
        DialogChrome::messageBox( this, tr("Open Project"),
                                  tr("No circuit (.sim2) found in project file"),
                                  QMessageBox::Ok, QMessageBox::Ok );
        return;   // nothing touched — current circuit stays intact
    }

    // Stage the circuit file (harmless if we abort at the prompt below).
    QString tmpSim = MainWindow::self()->getTempPath( simName );
    QFile f( tmpSim );
    if( !f.open( QIODevice::WriteOnly ) ){
        qDebug() << "CircuitWidget::loadProject: cannot stage" << tmpSim;
        return;
    }
    f.write( simData );
    f.close();

    // Commit point: prompt for unsaved changes, clear the old circuit and
    // reset the editor (which wipes the old project's MCU folders). Cancel =>
    // abort with nothing extracted, old circuit intact.
    if( !newCircuit() ) return;

#ifdef __EMSCRIPTEN__
    // Fit the view to the incoming circuit for EVERY project load, not just
    // bridge-initiated ones: the toolbar Open Project (file picker) lands here
    // without going through jsbridge, and on the embed a freshly opened
    // project should always be fully visible. Armed after the commit point so
    // a cancelled load never fits; consumed by circuitLoaded (see
    // CircuitView::armFitOnLoad).
    if( CircuitView::self() ) CircuitView::self()->armFitOnLoad();
#endif

    // Extract this project's MCU folders now — after the wipe above — so
    // openEditorForMcu (run from loadCircuit below) finds this project's
    // sources in place and doesn't fall back to a blank template.
    for( const QString& path : folderPaths )
    {
        const QString outPath = destRoot+"/"+path;
        QDir().mkpath( QFileInfo( outPath ).absolutePath() );
        QFile out( outPath );
        if( out.open( QIODevice::WriteOnly ) ){
            out.write( zip.fileData( path ) );
            out.close();
        }
        else qDebug() << "CircuitWidget::loadProject: cannot write" << outPath;
    }

    Circuit::self()->loadCircuit( tmpSim );

    m_curCirc     = tmpSim;
    m_lastCircDir = tmpSim;
    MainWindow::self()->setFile( simName );
    if( !m_hideGui )
    {
        MainWindow::self()->settings()->setValue( "lastCircDir", m_lastCircDir );
        updateRecentFiles();
        m_infoWidget->setCircTime( 0 );
    }

    // Circuit is loaded (MCUs created, editors opened with the extracted
    // sources) — now preload each MCU with its bundled firmware.
    restoreProjectFirmware( projJson );
}

// Preload each MCU's flash with the project-bundled .hex, so MCUs run without
// compiling — essential for HEX-mode MCUs (no compilable source), and a fast
// start for CODE-mode MCUs (Start still compiles and replaces the firmware).
// The hex to use comes from project.json; fallback for json-less zips is the
// newest .hex in the MCU's folder. project.json's hexMode (when present)
// overrides the mode restored from the .sim2.
void CircuitWidget::restoreProjectFirmware( const QByteArray& projJson )
{
    if( !Circuit::self() ) return;
    const QString root = MainWindow::self()->getConfigPath("");

    QHash<QString, QString> hexByUid;
    QHash<QString, bool>    modeByUid;
    if( !projJson.isEmpty() )
    {
        QJsonObject proj = QJsonDocument::fromJson( projJson ).object();
        for( const QJsonValue& v : proj.value("mcus").toArray() )
        {
            QJsonObject m = v.toObject();
            const QString uid = m.value("uid").toString();
            if( uid.isEmpty() ) continue;
            const QString hex = m.value("hex").toString();
            if( !hex.isEmpty() && !hex.contains("..") ) hexByUid[uid] = hex;
            if( m.contains("hexMode") ) modeByUid[uid] = m.value("hexMode").toBool();
        }
    }

    QSet<QString> doneUids;
    for( Component* comp : *Circuit::self()->compList() )
    {
        Mcu* mcu = Circuit::mcuFromComp( comp );
        if( !mcu ) continue;
        const QString uid = mcu->getUid();
        if( doneUids.contains( uid ) ) continue;
        doneUids.insert( uid );

        if( modeByUid.contains( uid ) )
        {
            mcu->setHexMode( modeByUid.value( uid ) );
            // Resync the editor's cached toggle/read-only state in case the
            // json mode differs from what the .sim2 restored.
            if( EditorWindow::self() ) EditorWindow::self()->refreshMcuModeToggle( uid );
        }

        QString hexPath;
        if( hexByUid.contains( uid ) )
        {
            const QString p = root+"/"+hexByUid.value( uid );
            if( QFileInfo::exists( p ) ) hexPath = p;
        }
        if( hexPath.isEmpty() ) // no json entry: newest .hex in the MCU folder
        {
            QDateTime newest;
            QDirIterator it( Circuit::mcuSourceDir( mcu ), {"*.hex"},
                             QDir::Files, QDirIterator::Subdirectories );
            while( it.hasNext() )
            {
                it.next();
                if( hexPath.isEmpty() || it.fileInfo().lastModified() > newest )
                {
                    hexPath = it.filePath();
                    newest  = it.fileInfo().lastModified();
                }
            }
        }
        if( hexPath.isEmpty() ) continue;

        if( EditorWindow::self() )
            EditorWindow::self()->restoreMcuHex( uid, hexPath );
    }
}

void CircuitWidget::saveCirc( QString file )
{
    if     (  file.endsWith(".sim1") ) file.replace(".sim1",".sim2");
    else if( !file.endsWith(".sim2") ) file.append(".sim2");

#ifdef __EMSCRIPTEN__
    // Trigger a browser download of the serialized circuit. We cannot
    // verify the user accepted the download, so always treat it as success
    // for bookkeeping purposes.
    QString oldFilePath = Circuit::self()->getFilePath();
    Circuit::self()->setFilePath( file );
    QString doc = Circuit::self()->circuitToString();
    Circuit::self()->setFilePath( oldFilePath );

    QFileDialog::saveFileContent( doc.toUtf8(), QFileInfo( file ).fileName() );

    m_curCirc = file;
    m_lastCircDir = file;
    MainWindow::self()->setFile( QFileInfo( file ).fileName() );
    MainWindow::self()->settings()->setValue( "lastCircDir", m_lastCircDir );
    updateRecentFiles();
#else
    if( Circuit::self()->saveCircuit( file ) )
    {
        m_curCirc = file;
        m_lastCircDir = file;
        MainWindow::self()->setFile( file.split("/").last() );
        MainWindow::self()->settings()->setValue( "lastCircDir", m_lastCircDir );
        updateRecentFiles();
    }
    else qDebug() << "\nError Saving Circuit:\n" << file;
#endif
}

void CircuitWidget::powerCirc()
{
    if( powerCircAct->iconText() == "Debug" ) return;
    if( Simulator::self()->isPaused() )          powerCircOff();
    else if( powerCircAct->iconText() == "Off" )
    {
        // Compile+upload every CODE-mode MCU, reload HEX-mode MCUs, then start
        // the sim only if all builds succeed (the orchestrator calls
        // powerCircOn). With no MCU / all HEX it starts directly, as before.
        if( EditorWindow::self() ) EditorWindow::self()->compileUploadRun();
        else                       powerCircOn();
    }
    else if( powerCircAct->iconText() == "On" )  powerCircOff();
}

void CircuitWidget::powerCircOn()
{
    powerCircAct->setIcon( Theme::icon(":/stopsim.svg", Theme::IconStop) );
    powerCircAct->setText(tr("Stop Simulation"));
    powerCircAct->setEnabled( true );
    powerCircAct->setIconText("On");
    
    pauseSimAct->setIcon( Theme::icon(":/pausesim.svg", Theme::IconWarn) );
    pauseSimAct->setText(tr("Pause Simulation"));
    pauseSimAct->setEnabled( true );
    pauseSimAct->setVisible( true );

    MainWindow::self()->setState("▶");
    setMsg( " "+tr("Running")+" ", 0 );

    m_infoWidget->setVisible( true );
    Simulator::self()->startSim();
    Circuit::self()->update();   // Repaint so idle wires switch to gray on start
#ifdef __EMSCRIPTEN__
    SimulIDEBridge::instance()->emitStateChange( "running" );
#endif
}

void CircuitWidget::powerCircOff()
{
    // Every circuit-modifying path funnels through here — removeItems(), paste(),
    // restoreState() (undo) and clearCircuit() all stop the sim before touching
    // the schematic. So this is the one place that catches "the results on screen
    // no longer describe this circuit", without hooking each edit separately.
    SpicePlotWindow::markStale( tr("circuit changed since this run") );

    if( Simulator::self()->isRunning() ) Simulator::self()->stopSim();

    powerCircAct->setIcon( Theme::icon(":/startsim.svg", Theme::IconStart) );
    powerCircAct->setText(tr("Start Simulation"));
    powerCircAct->setIconText("Off");
    powerCircAct->setEnabled( true );
    
    pauseSimAct->setIcon( Theme::icon(":/pausesim.svg", Theme::IconWarn) );
    pauseSimAct->setText(tr("Pause Simulation"));
    pauseSimAct->setEnabled( false );
    pauseSimAct->setVisible( false );
    
    MainWindow::self()->setState("■");
    setMsg( "", 1 );   // idle: no badge (spec shows only Start), just hide it

    m_infoWidget->setRate( 0, 0 );
    m_infoWidget->setVisible( false );
    Circuit::self()->update();
#ifdef __EMSCRIPTEN__
    SimulIDEBridge::instance()->emitStateChange( "stopped" );
#endif
}

void CircuitWidget::powerCircDebug()
{
    if( Simulator::self()->isRunning() ) Simulator::self()->stopSim();

    // powerCircAct->setIcon( QIcon(":/powerdeb.png") );
    powerCircAct->setIconText("Debug");
    powerCircAct->setEnabled( false );
    pauseSimAct->setEnabled( false );
    pauseSimAct->setVisible( false );
    MainWindow::self()->setState("❚❚");
    setMsg( " "+tr("Debug")+" ▯▯", 3 );

    m_infoWidget->setRate(-1 );  //m_rateLabel->setText( tr("Speed: Debugger") );
    m_infoWidget->setVisible( true );

    Simulator::self()->startSim( true );

    // Components use DeviceCoordinateCache, so a scene update alone redraws them
    // from a stale pixmap. Invalidate each item's cache so cached MCUs re-run
    // paint() and show the debug-only monitor icon.
    for( Component* comp : *Circuit::self()->compList() ) comp->update();
}

void CircuitWidget::pauseDebug()
{
    m_paused = false;
    Simulator::self()->pauseSim();
}

void CircuitWidget::debugPaused()
{
    if( m_paused ) return;
    m_paused = true;

    setMsg( " "+tr("Debug")+" ▯▯", 3 );
    MainWindow::self()->setState("❚❚");
}

void CircuitWidget::resumeDebug()
{
    setMsg( " "+tr("Debug")+" ▷", 4 );
    MainWindow::self()->setState("▶");
    Simulator::self()->resumeSim();
}

void CircuitWidget::pauseCirc()
{
    if( Simulator::self()->simState() > SIM_PAUSED )
    {
        Simulator::self()->pauseSim();
        setMsg( " "+tr("Paused")+" ", 1 );
        MainWindow::self()->setState("❚❚");
        
        pauseSimAct->setText(tr("Resume Simulation"));
        pauseSimAct->setIcon( Theme::icon(":/resumesim.svg", Theme::IconStart) );
        powerCircAct->setIcon( Theme::icon(":/stopsim.svg", Theme::IconStop) );
        powerCircAct->setIconText("Off");
        
#ifdef __EMSCRIPTEN__
        SimulIDEBridge::instance()->emitStateChange( "paused" );
#endif
    }
    else if( Simulator::self()->isPaused() )
    {
        Simulator::self()->resumeSim();
        setMsg( " "+tr("Running")+" ", 0 );
        MainWindow::self()->setState("▶");
        
        pauseSimAct->setText(tr("Pause Simulation"));
        pauseSimAct->setIcon( Theme::icon(":/pausesim.svg", Theme::IconWarn) );
        powerCircAct->setIcon( Theme::icon(":/stopsim.svg", Theme::IconStop) );
        powerCircAct->setIconText("On");
        
#ifdef __EMSCRIPTEN__
        SimulIDEBridge::instance()->emitStateChange( "running" );
#endif
    }
}

void CircuitWidget::updtAppDialog()
{
    if( m_appPropW ) m_appPropW->updtValues();
}

void CircuitWidget::settApp()
{
    if( !m_appPropW )
    {
        m_appPropW = new AppDialog( this );
        QPoint p = mapToGlobal( QPoint(50, 50) );
        m_appPropW->move( p.x(), p.y() );
    }
    m_appPropW->show();
}

void CircuitWidget::openInfo()
{ QDesktopServices::openUrl(QUrl("http://simulide.com")); }

void CircuitWidget::about()
{
    if( !m_about ) m_about = new AboutDialog( this );
    m_about->show();
}

void CircuitWidget::setError( QString error )
{
    setMsg( error, 2 );
    m_infoWidget->setRate( -1 );
}

void CircuitWidget::setMsg( QString msg, int type )
{
    m_msgType = type;   // remembered so the sim-card status chip can style itself
    // State pill: a soft tinted background with readable coloured
    // text — gentle "forgiving" feedback rather than harsh saturated fills,
    // and theme-aware. Targeting the
    // objectName keeps the rule from leaking into nested QLabels.
    static const QString base =
        "QLabel#circMsgLabel {"
        "  border-radius: 4px;"
        "  padding: 5px 10px;"
        "  font-weight: 700;"
        "  %1"
        "}";

    const bool dark = Theme::isDark();
    QString bg, fg;
    switch( type ){
        case 0: bg = dark?"#264d32":"#e3ffd9"; fg = dark?"#4ade80":"#15803d"; break; // success / running
        case 1: bg = dark?"#4d3a1a":"#fff5dc"; fg = dark?"#fbbf24":"#b45309"; break; // warning / stopped
        case 2: bg = dark?"#4d1f1f":"#fdecec"; fg = dark?"#f87171":"#b91c1c"; break; // error
        case 3: bg = dark?"#1c3a3f":"#e2feff"; fg = dark?"#20bbd2":"#0a626f"; break; // info (brand teal)
        case 4: bg = dark?"#1e3a4d":"#e0f2fe"; fg = dark?"#38bdf8":"#0369a1"; break; // info (alt)
        default: bg = dark?"#3b3b3b":"#f5f5f5"; fg = dark?"#f5f5f5":"#333333"; break;
    }
    const QString colors = "background-color: "+bg+"; color: "+fg+";";

    m_msgLabel->setStyleSheet( base.arg( colors ) );

    // Trim the message and strip out any raw unicode symbols to make it short and minimalistic
    QString cleanMsg = msg.trimmed();
    //cleanMsg.remove("❚❚");
    //cleanMsg.remove("▶");
    cleanMsg.remove("■");
    cleanMsg = cleanMsg.trimmed();

    // m_msgLabel is now a hidden data-holder; the visible badge lives in the
    // floating sim card and mirrors this text/style on msgChanged.
    m_msgLabel->setText( cleanMsg );
    emit msgChanged();
}

void CircuitWidget::updateRecentFiles()
{
    QSettings* settings = MainWindow::self()->settings();
    QStringList files = settings->value("recentCircList").toStringList();
    files.removeAll( m_curCirc );
    files.prepend( m_curCirc );
    while( files.size() > MaxRecentFiles ) files.removeLast();

    settings->setValue("recentCircList", files );
    updateRecentFileActions();
}

void CircuitWidget::updateRecentFileActions()
{
    QSettings* settings = MainWindow::self()->settings();
    QStringList files = settings->value("recentCircList").toStringList();

    int numRecentFiles = qMin( files.size(), (int)MaxRecentFiles );

#ifndef HIDE_SOME_ACTIONS    
    for( int i=0; i<numRecentFiles; i++ )
    {
        QString text = QString::number(i + 1)+"- "+ getFileName( files[i] );
        recentFileActs[i]->setText(text);
        recentFileActs[i]->setData( files[i] );
        recentFileActs[i]->setVisible( true );
    }
    for( int i=numRecentFiles; i<MaxRecentFiles; i++ ) recentFileActs[i]->setVisible(false);
#endif
}

void CircuitWidget::setDebugMode( bool debug )
{
    EditorWindow* ew = EditorWindow::self();
    if( !ew ) return;

    // Surface the debugger controls in the top-middle floating card (the circuit
    // toolbar below is hidden in the embed, so the swap there stays invisible).
    if( MainWindow::self() ) MainWindow::self()->setDebugCardVisible( debug );

    if( debug )
    {
        if( MainWindow::self() && MainWindow::self()->debugButton() )
        {
            MainWindow::self()->debugButton()->setVisible( false );
            for( QAction* act : m_circToolBar.actions() )
            {
                if( m_circToolBar.widgetForAction( act ) == MainWindow::self()->debugButton() )
                {
                    act->setVisible( false );
                    break;
                }
            }
        }

        // Add debug actions if they are not already on the toolbar
        if( !m_circToolBar.actions().contains( ew->runAction() ) )
        {
            m_circToolBar.insertAction( powerCircAct, ew->stepOverAction() );
            m_circToolBar.insertAction( powerCircAct, ew->stepAction() );
            m_circToolBar.insertAction( powerCircAct, ew->stepOutAction() );
            m_circToolBar.insertAction( powerCircAct, ew->runAction() );
            m_circToolBar.insertAction( powerCircAct, ew->pauseAction() );
            m_circToolBar.insertAction( powerCircAct, ew->resetAction() );
            m_debuggerSeparator = m_circToolBar.insertSeparator( powerCircAct );
            m_circToolBar.insertAction( powerCircAct, ew->stopAction() );

            m_circToolBar.removeAction( powerCircAct );
            m_circToolBar.removeAction( pauseSimAct );
        }
    }
    else
    {
        if( MainWindow::self() && MainWindow::self()->debugButton() )
        {
            MainWindow::self()->debugButton()->setVisible( true );
            for( QAction* act : m_circToolBar.actions() )
            {
                if( m_circToolBar.widgetForAction( act ) == MainWindow::self()->debugButton() )
                {
                    act->setVisible( true );
                    break;
                }
            }
        }

        // Restore simulation actions if they are not on the toolbar
        if( !m_circToolBar.actions().contains( powerCircAct ) )
        {
            m_circToolBar.insertAction( m_msgSpacerAction, powerCircAct );
            m_circToolBar.insertAction( m_msgSpacerAction, pauseSimAct );

            m_circToolBar.removeAction( ew->runAction() );
            m_circToolBar.removeAction( ew->stepAction() );
            m_circToolBar.removeAction( ew->stepOutAction() );
            m_circToolBar.removeAction( ew->stepOverAction() );
            m_circToolBar.removeAction( ew->pauseAction() );
            m_circToolBar.removeAction( ew->resetAction() );
            if( m_debuggerSeparator )
            {
                m_circToolBar.removeAction( m_debuggerSeparator );
                delete m_debuggerSeparator;
                m_debuggerSeparator = nullptr;
            }
            m_circToolBar.removeAction( ew->stopAction() );
        }
    }
}

#include "moc_circuitwidget.cpp"

