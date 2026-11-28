/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QApplication>
#include <QFileDialog>
#include <QSettings>
#include <QStandardPaths>
#include <QScreen>
#include <QGuiApplication>
#include <QMessageBox>
#include <QSplitter>
#include <QLineEdit>
#include <QPushButton>
#include <QToolBar>
#include <QTextStream>
#include <QDebug>
#include <QStyleFactory>
#include <QProcessEnvironment>
#include <QDirIterator>
#include <QPropertyAnimation>
#include <QToolButton>
#include <QActionGroup>
#include <QMenu>
#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QFrame>
#include <QTimer>
#include <QPainter>
#include <QSvgRenderer>
#include <functional>
#include <cmath>

#include "mainwindow.h"
#include "circuit.h"
#include "component.h"
#include "componentlist.h"
#include "componentpanel.h"
#include "featuregate.h"
#include "theme.h"
#include "codeeditor.h"
#include "editorwindow.h"
#include "circuitwidget.h"
#include "circuitview.h"
#include "spiceanalysispanel.h"
#include "filewidget.h"
#include "installer.h"
#include "utils.h"
#include "infowidget.h"

MainWindow* MainWindow::m_pSelf = nullptr;

// Width of the editor drawer's resize handle (the thin vertical strip on the
// drawer's right edge). Kept slim, grip-free, and accent-highlighted on hover.
static const int cDrawerHandleW = 8;

MainWindow::MainWindow()
          : QMainWindow()
{
    setWindowIcon( QIcon(":/fav.svg") );
    m_pSelf   = this;
    m_componentPanel = nullptr;
    m_circuitW = nullptr;
    m_autoBck = 15;
    m_state = "■";
    m_revision = QString( REVNO ).remove("R").toInt();
    m_version = "SimulIDE_"+QString( APP_VERSION )+"-"+QString( REVNO );

    this->setWindowTitle( m_version );

#ifdef __EMSCRIPTEN__
    // WASM has no host filesystem we can write to outside /tmp.
    m_configDir.setPath( QStandardPaths::writableLocation( QStandardPaths::AppDataLocation ) );
    m_tempDir.setPath( QStandardPaths::writableLocation( QStandardPaths::TempLocation ) );
#else
    m_configDir.setPath( QStandardPaths::writableLocation( QStandardPaths::AppDataLocation ) );
    m_tempDir.setPath( QStandardPaths::writableLocation( QStandardPaths::TempLocation ) );
#endif

    m_settings     = new QSettings( getConfigPath("simulide.ini"), QSettings::IniFormat, this );
    m_compSettings = new QSettings( getConfigPath("compList.ini"), QSettings::IniFormat, this );

    // Scope of step-into debug sources the build server bundles. Read by
    // Compiler::remoteCompile() and sent as the request's debug_sources field:
    //   "srconly"     - only the sketch .ino/src files (no library, no core)
    //   "withlibrary" - sketch + the libraries it includes (no core)
    //   "all"         - everything (sketch + libraries + Arduino core + variants)
    m_settings->setValue( "Debug/sourceScope", "withlibrary" );

    if( m_settings->contains( "120userPath" ) )
        m_userDir = m_settings->value("120userPath").toString();
    else m_userDir = m_settings->value("userPath").toString();

    if( m_userDir.isEmpty() || !QDir( m_userDir ).exists() )
        m_userDir = QDir::homePath();

    // Fonts --------------------------------------
    QFontDatabase::addApplicationFont(":/Ubuntu-R.ttf" );
    QFontDatabase::addApplicationFont(":/Ubuntu-B.ttf" );
    QFontDatabase::addApplicationFont(":/UbuntuMono-B.ttf" );
    QFontDatabase::addApplicationFont(":/UbuntuMono-BI.ttf" );
    // Capture the REAL family name the regular Ubuntu Mono registers under, so
    // the editor / hex viewer can name a guaranteed-loaded monospace face (a
    // missing name makes Qt-WASM fall back to the proportional app font).
    int monoId = QFontDatabase::addApplicationFont(":/UbuntuMono-R.ttf" );
    const QStringList monoFams = QFontDatabase::applicationFontFamilies( monoId );
    if( !monoFams.isEmpty() ) Theme::setMonoFamily( monoFams.first() );
    QFontDatabase::addApplicationFont(":/UbuntuMono-RI.ttf" );

    // Code / console typeface: Fira Code (bundled). Capture its REAL registered
    // family and make it the editor + output-panel monospace face. Falls back to
    // Ubuntu Mono (set just above) if the face somehow fails to register.
    QFontDatabase::addApplicationFont(":/FiraCode-Medium.ttf" );
    QFontDatabase::addApplicationFont(":/FiraCode-Bold.ttf" );
    int codeId = QFontDatabase::addApplicationFont(":/FiraCode-Regular.ttf" );
    const QStringList codeFams = QFontDatabase::applicationFontFamilies( codeId );
    if( !codeFams.isEmpty() ) Theme::setMonoFamily( codeFams.first() );

    QFontDatabase::addApplicationFont(":/Roboto-Regular.ttf" );
    QFontDatabase::addApplicationFont(":/Roboto-Bold.ttf" );
    QFontDatabase::addApplicationFont(":/Roboto-Italic.ttf" );
    QFontDatabase::addApplicationFont(":/Roboto-BoldItalic.ttf" );

    float scale = 1.0;
    if( m_settings->contains( "fontScale" ) )
    {
        scale = m_settings->value( "fontScale" ).toFloat();
    }else{
        QScreen* screen = QGuiApplication::primaryScreen();
        float dpiX = screen->logicalDotsPerInchX();
        scale = dpiX/96.0;
    }
    setFontScale( scale );

    QString fontName = "Roboto";
    if( m_settings->contains("fontName") ) fontName = m_settings->value("fontName").toString();
    setDefaultFontName( fontName );

    QFont df = qApp->font();
    df.setFamily( fontName );
    qApp->setFont( df );
    setFont( df );
    //----------------------------------------------

    QApplication::setStyle( QStyleFactory::create("Fusion") ); //applyStyle();

    // Load centralized UI theme stylesheet. Default is the light theme.
    // Switch by setting "theme" in simulide.ini (theme=light | theme=dark).
    // Both .qss files are generated from resources/themes/tokens.json — edit
    // tokens, then run scripts/gen-themes.py (the build does this automatically).
    QString themeName = m_settings->value( "theme", "light" ).toString();
    // The embedding page (via WASM) can override the theme by
    // writing sessionStorage["simulide_theme"] = "light" | "dark" before the
    // iframe loads. On desktop this is empty and the ini setting wins.
    const QString sessionTheme = Theme::sessionTheme();
    if( !sessionTheme.isEmpty() ) themeName = sessionTheme;
    applyTheme( themeName );   // loads QSS + sets canvas/icon mode (widgets not built yet)

    // qApp->setStyleSheet(
    //     "QMainWindow, EditorWidget, CircuitWidget, QSplitter { background: white; }"
    //     "QToolBar { background: white; border: 0; }"
    //     "QSplitter::handle { background: white; }"
    //     "QToolButton { background: transparent; }"
    // );

    createWidgets();
    m_circuitW->newCircuit();
    readSettings();

#ifndef HIDE_SOME_ACTIONS
    if( m_autoUpdt ){
        QTimer::singleShot( 5000, CircuitWidget::self()
                           , [=]()->void{ m_installer->checkForUpdates(); } );
    }
#endif

    QString backPath = getConfigPath( "backup.sim2" );
    if( QFile::exists( backPath ) )
    {
        QMessageBox msgBox;
        msgBox.setText( tr("Looks like SimulIDE crashed...")+"\n\n"
                       +tr("There is an auto-saved copy of the Circuit\n")
                       +tr("You must save it with any other name if you want to keep it")+"\n\n"
                       +tr("This file will be auto-deleted!!")+"\n");
        msgBox.setInformativeText(tr("Do you want to open the auto-saved copy of the Circuit?"));
        msgBox.setStandardButtons( QMessageBox::Open | QMessageBox::Discard );
        msgBox.setDefaultButton( QMessageBox::Open );

        if( msgBox.exec() == QMessageBox::Open ) CircuitWidget::self()->loadCirc( backPath );
        else                                     QFile::remove( backPath ); // Remove backup file
    }
}
MainWindow::~MainWindow(){ }

void MainWindow::applyTheme( const QString& name )
{
    const QString theme = ( name.compare("dark", Qt::CaseInsensitive) == 0 ) ? "dark" : "light";

    Theme::setMode( theme );       // canvas + icon colours follow this

    QFile themeFile( ":/themes/" + theme + ".qss" );
    if( themeFile.open( QFile::ReadOnly | QFile::Text ) ){
        qApp->setStyleSheet( QString::fromUtf8( themeFile.readAll() ) );
        themeFile.close();
    }

    // Icons re-tint on their next paint (ThemedIconEngine reads the current
    // colour live), and setStyleSheet re-polishes the chrome — so repainting
    // is all that's needed. Guards make this safe before widgets exist (the
    // startup call lands here before createWidgets()).
    if( CircuitView::self() ){
        CircuitView::self()->resetCachedContent();          // drop cached background
        CircuitView::self()->viewport()->update();
    }
    if( m_circuitW ) m_circuitW->update();
    if( m_componentPanel ) m_componentPanel->rebuild();
    CodeEditor::updateTheme();   // re-theme any open editor documents (palette + syntax)
    Component::updateTheme();    // recolour on-canvas component id labels (b/w)
    if( InfoWidget::self() ) InfoWidget::self()->updateTheme();
    update();
}

void MainWindow::hideGui()
{
    m_sidepanel->hide();
    m_editor->hide();
    m_circuitW->hideGui();
    if( m_topToolBar ) m_topToolBar->hide();
}

void MainWindow::showLoadingOverlay( const QString& msg )
{
    if( !m_loadingOverlay )
    {
        m_loadingOverlay = new QWidget( this );
        m_loadingOverlay->setObjectName( "loadingOverlay" );
        m_loadingOverlay->setAttribute( Qt::WA_StyledBackground, true );
        m_loadingOverlay->setStyleSheet(
            "QWidget#loadingOverlay { background: rgba(15, 18, 20, 170); }"
            "QLabel { color: white; font-size: 18px; background: transparent; }" );

        QVBoxLayout* lay = new QVBoxLayout( m_loadingOverlay );
        m_loadingLabel = new QLabel( m_loadingOverlay );
        m_loadingLabel->setAlignment( Qt::AlignCenter );
        lay->addWidget( m_loadingLabel );
    }
    m_loadingLabel->setText( msg );      // callable repeatedly to update (e.g. progress)
    m_loadingOverlay->setGeometry( rect() );
    m_loadingOverlay->show();
    m_loadingOverlay->raise();           // above toolbar, drawer and panels
}

void MainWindow::hideLoadingOverlay()
{
    if( m_loadingOverlay ) m_loadingOverlay->hide();
}

void MainWindow::keyPressEvent( QKeyEvent* event)
{
    if( event->key() == Qt::Key_F5 )
        CircuitWidget::self()->powerCircOn();
    else
        QMainWindow::keyPressEvent( event);
}

void MainWindow::closeEvent( QCloseEvent *event )
{
    if( CircuitWidget::self()->isHiddenGui() ) return;

    if( !m_editor->close() )       { event->ignore(); return; }
    if( !m_circuitW->newCircuit()) { event->ignore(); return; }

    writeSettings();
    event->accept();
}

bool MainWindow::eventFilter( QObject* obj, QEvent* event )
{
    // Mirror the top-toolbar Debug button's enabled state onto the rail's Debug
    // action, so the rail icon greys out until an MCU + source make debugging
    // available (m_debugBtn is the existing source of truth).
    if( obj == m_debugBtn && event->type() == QEvent::EnabledChange ){
        setDebugAvailable( m_debugBtn->isEnabled() );
    }

    // Drawer handle: a press starts a potential drag; movement past a small
    // threshold turns it into a resize; a release with no drag is a click and
    // closes the drawer.
    if( obj == m_drawerHandle ){
        const QEvent::Type t = event->type();
        if( t == QEvent::MouseButtonPress ){
            QMouseEvent* me = static_cast<QMouseEvent*>( event );
            if( me->button() == Qt::LeftButton ){
                m_drawerDragging   = false;
                m_drawerDragStartX = me->globalPos().x();
                m_drawerDragStartW = m_drawerWidth;
                return true;
            }
        } else if( t == QEvent::MouseMove ){
            QMouseEvent* me = static_cast<QMouseEvent*>( event );
            if( me->buttons() & Qt::LeftButton ){
                int dx = me->globalPos().x() - m_drawerDragStartX;
                if( !m_drawerDragging && qAbs(dx) > 4 ) m_drawerDragging = true;
                if( m_drawerDragging ){
                    int maxW = qMax( 320, centralWidget()->width() - 80 );
                    m_drawerWidth = qBound( 320, m_drawerDragStartW + dx, maxW );
                    layoutDrawer();
                }
                return true;
            }
        } else if( t == QEvent::MouseButtonRelease ){
            QMouseEvent* me = static_cast<QMouseEvent*>( event );
            if( me->button() == Qt::LeftButton ){
                if( m_drawerDragging )
                    m_settings->setValue( "Editor/drawerWidth", m_drawerWidth );
                m_drawerDragging = false;
                return true;
            }
        }
    }
    return QMainWindow::eventFilter( obj, event );
}

void MainWindow::readSettings()
{
    restoreGeometry( m_settings->value("geometry" ).toByteArray());
    restoreState(    m_settings->value("windowState" ).toByteArray());
    m_mainSplitter->restoreState( m_settings->value("Centralsplitter/geometry").toByteArray());
    if( CircuitWidget::self()->splitter() )
        CircuitWidget::self()->splitter()->restoreState( m_settings->value("Circsplitter/geometry").toByteArray());

    m_autoBck = 15;
    if( m_settings->contains("autoBck") ) m_autoBck = m_settings->value("autoBck").toInt();
    Circuit::self()->setAutoBck( m_autoBck );

    m_autoUpdt = 1;
    if( m_settings->contains("autoUpdt") ) m_autoUpdt = m_settings->value("autoUpdt").toInt();
}

void MainWindow::writeSettings()
{
    m_settings->setValue("autoUpdt",  m_autoUpdt );
    m_settings->setValue("autoBck",   m_autoBck );
    m_settings->setValue("fontName",  m_fontName );
    m_settings->setValue("fontScale", m_fontScale );
    m_settings->setValue("geometry",  saveGeometry() );
    m_settings->setValue("windowState", saveState() );
    m_settings->setValue("Centralsplitter/geometry", m_mainSplitter->saveState() );
    if( CircuitWidget::self()->splitter() )
        m_settings->setValue("Circsplitter/geometry", CircuitWidget::self()->splitter()->saveState() );

    m_installer->writeSettings();
    ComponentList::self()->writeSettings();
    FileWidget::self()->writeSettings();
}

QString MainWindow::loc()
{
    if( m_lang == Chinese )    return "zh_CN";
    if( m_lang == Czech )      return "cz";
    //if( m_lang == Dutch )      return "nl";
    //if( m_lang == French )     return "fr";
    if( m_lang == German )     return "de";
    //if( m_lang == Italian )    return "it";
    //if( m_lang == Russian )    return "ru";
    if( m_lang == Spanish )    return "es";
    //if( m_lang == Portuguese ) return "pt_PT";
    if( m_lang == Pt_Brasil )  return "pt_BR";
    //if( m_lang == Slovak )     return "sk";
    //if( m_lang == Turkish )    return "tr";
    if( m_lang == Traditional_Chinese ) return "zh_TW";

    return "en";
}

void MainWindow::setLoc( QString loc )
{
    Langs lang = English;
    if     ( loc == "zh_CN" ) lang = Chinese;
    else if( loc == "zh_TW" ) lang = Traditional_Chinese;
    else if( loc == "cz" )    lang = Czech;
    //else if( loc == "nl" )    lang = Dutch;
    //else if( loc == "fr" )    lang = French;
    else if( loc == "de" )    lang = German;
    //else if( loc == "it" )    lang = Italian;
    //else if( loc == "ru" )    lang = Russian;
    else if( loc == "es" )    lang = Spanish;
    //else if( loc == "pt_PT" ) lang = Portuguese;
    else if( loc == "pt_BR" ) lang = Pt_Brasil;
    //else if( loc == "sk" )    lang = Slovak;
    //else if( loc == "tr" )    lang = Turkish;

    m_lang = lang;
}

void MainWindow::setLang( Langs lang ) // From appDialog
{
    m_lang = lang;

    QString langF = ":/simulide_"+loc()+".qm";
    if( !QFileInfo::exists( langF) ) m_lang = English;
    settings()->setValue( "language", loc() );
}

void MainWindow::setDefaultFontName( const QString& fontName )
{
    m_fontName = fontName;
}

void MainWindow::setFile( QString file )
{
    m_file = file;
    setWindowTitle( m_state+" "+m_version+" - "+file );
}

void MainWindow::setState( QString state )
{
    m_state = state;
    QString changed = windowTitle().endsWith("*") ? "*" : "";
    setWindowTitle( state+" "+m_version+" - "+m_file+changed );
}

void MainWindow::createWidgets()
{
    QWidget *centralWidget = new QWidget( this );
    setCentralWidget(centralWidget);

    QGridLayout *baseWidgetLayout = new QGridLayout( centralWidget );
    baseWidgetLayout->setSpacing( 0 );
    baseWidgetLayout->setContentsMargins(0, 0, 0, 0);

    m_mainSplitter = new QSplitter( this );
    m_mainSplitter->setOrientation( Qt::Horizontal );

    // m_sidepanel = new QTabWidget( this );
    // m_sidepanel->setTabPosition( QTabWidget::North );
    // m_sidepanel->setIconSize( QSize( 20*m_fontScale, 20*m_fontScale ) );
    // //QString fontSize = QString::number( int(11*m_fontScale) );
    // //m_sidepanel->tabBar()->setStyleSheet("QTabBar { font-size:"+fontSize+"px; }");
    // m_mainSplitter->addWidget( m_sidepanel );

    // m_listWidget = new QWidget(centralWidget);
    // QVBoxLayout* listLayout = new QVBoxLayout();
    // listLayout->setSpacing( 6 );
    // listLayout->setContentsMargins(0, 2, 0, 0);

    QHBoxLayout* searchLayout = new QHBoxLayout();
    searchLayout->setSpacing(1);

    m_searchComponent = new QLineEdit( this );
    // Click-only focus so Qt doesn't auto-focus this widget on window show.
    // Initial auto-focus would fire FocusIn → searchChanged() → show the
    // list before layout is finalized, so it would appear at top-left.
    m_searchComponent->setFocusPolicy( Qt::ClickFocus );
    QFont font = m_searchComponent->font();
    font.setPixelSize( 14*m_fontScale );
    m_searchComponent->setFont( font );
    // Height matches the toolbar icon button footprint (icon 25*scale +
    // a few px for border/padding) so the search bar sits flush with the
    // neighbouring buttons rather than looking pinched.
    m_searchComponent->setFixedHeight( 30*m_fontScale );
    m_searchComponent->setPlaceholderText( " "+tr("Search Components"));
    m_searchComponent->setToolTip( tr("Search components by name") );
    m_searchComponent->setMinimumWidth(250);
    m_searchComponent->setMaximumWidth(350);
    m_searchComponent->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    m_searchComponent->setObjectName("componentSearch"); // styled in themes/*.qss

    connect(m_searchComponent, &QLineEdit::textChanged,
        this, &MainWindow::searchChanged);

    // connect( m_searchComponent, SIGNAL( editingFinished() ),
    //          this,              SLOT(   searchChanged() ) );

    // Show the list when the search bar is focused or clicked. QLineEdit has
    // no focus signal, and a click when the bar already has focus won't fire
    // FocusIn — so we cover both via an event filter. (We deliberately don't
    // hook editingFinished: it fires on focus loss, which would re-show the
    // list immediately after the outside-click hide and cause a flicker loop.)
    m_searchComponent->installEventFilter( this );

    // m_clearButton = new QPushButton( this );
    // m_clearButton->setFixedSize( 26*m_fontScale, 26*m_fontScale );
    // m_clearButton->setIcon( Theme::icon(":/reload.svg") );
    // m_clearButton->setToolTip( tr("Clear and reload component list"));

    // connect( m_clearButton, SIGNAL( clicked() ),
    //          this,          SLOT(   clearSearch()) );

    // QHBoxLayout *searchBarLayout = new QHBoxLayout();
    // Inner layout: search bar + clear button side by side. Wrapped in a
    // QWidget so it can be inserted into the CircuitWidget's QToolBar
    // (QToolBar accepts widgets, not bare layouts).
    m_searchBarContainer = new QWidget( this );
    QHBoxLayout *searchBarLayout = new QHBoxLayout( m_searchBarContainer );
    searchBarLayout->setSpacing(1);
    searchBarLayout->setContentsMargins(0, 0, 0, 0);
    searchBarLayout->addWidget(m_searchComponent);
    // searchBarLayout->addWidget(m_clearButton);

    // Old placement above the central area (kept for reference). The
    // search bar now lives at the start of the CircuitWidget toolbar; see
    // the m_circuitW->circToolBar()->insertWidget(...) call below.
    // searchLayout->addStretch( 1 );
    // searchLayout->addLayout( searchBarLayout );
    // searchLayout->addStretch( 3 );
    // listLayout->addLayout( searchLayout );
    Q_UNUSED( searchLayout );

#ifndef HIDE_SOME_ACTIONS
    m_installer = new Installer( this );
    m_fileTree  = new FileWidget( this );
#else
    // Construct without a parent so they don't appear as floating
    // top-level windows. The singletons (Installer::self() and
    // FileWidget::self()) stay valid for the few callers that reach in
    // (e.g. filebrowser.cpp uses FileWidget::self()->setPath()).
    m_installer = new Installer( nullptr );
    m_fileTree  = new FileWidget( nullptr );
#endif
    m_circuitW  = new CircuitWidget( this );

    // The toolbar search box + dropdown tree are replaced by the
    // ComponentPanel (a docked-style left overlay with its own search). The
    // old m_searchComponent stays constructed but hidden so searchBar() and
    // the remaining references stay valid; it's no longer placed on the
    // toolbar.
    m_searchBarContainer->hide();

    // Top-level popup approach (kept for reference). In WASM, repeated
    // show/hide cycles on a Qt::Tool top-level desync the canvas/surface
    // from Qt's isVisible state, so show() silently no-ops after a few
    // cycles. Switching to a child widget avoids that.
    // m_components = new ComponentList(nullptr);
    // m_components->setWindowFlags(Qt::Tool | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    // m_components->setAttribute(Qt::WA_ShowWithoutActivating);
    // listLayout->addWidget( m_components );

    m_components = new ComponentList( this );
    m_components->hide();

    // Component library panel: reads the (now hidden) ComponentList
    // tree as its data model and renders the card/list browser. Parented to
    // centralWidget so it floats over the circuit at the same z-level as the
    // editor drawer. Gated by the same "search" toolbar allowlist.
    m_componentPanel = new ComponentPanel( centralWidget );

    // SPICE Analysis panel: same overlay parent and band as the component panel.
    m_analysisPanel = new SpiceAnalysisPanel( centralWidget );
    connect( m_analysisPanel, &SpiceAnalysisPanel::slid, this, [this](){ updateCanvasInset(); } );
    if( !FeatureGate::self()->toolbarAllowed( "search" ) ) m_componentPanel->hide();
    // Track the panel's slide/collapse every frame so the canvas shifts in step.
    connect( m_componentPanel, &ComponentPanel::slid, this, [this](){ updateCanvasInset(); } );

    // m_listWidget->setLayout(listLayout);

    // m_sidepanel->addTab( m_listWidget, QIcon(":/ic2.svg")    , "" );
#ifndef HIDE_SOME_ACTIONS
    m_sidepanel->addTab( m_installer , Theme::icon(":/complib.svg"), "" );
    m_sidepanel->addTab( m_fileTree  , Theme::icon(":/files.svg")  , "" );
#endif

    // m_sidepanel->setTabToolTip( 0, tr("Components") );
#ifndef HIDE_SOME_ACTIONS
    m_sidepanel->setTabToolTip( 1, tr("Libraries") );
    m_sidepanel->setTabToolTip( 2, tr("Files") );
#endif

    // Editor lives as a floating drawer on top of the circuit, not as a
    // splitter sibling. Parent it to centralWidget so it overlays everything
    // below the top toolbar, and lay it out manually via layoutDrawer().
    // WA_StyledBackground lets the QSS rule below paint an opaque fill so
    // the circuit doesn't bleed through transparent gaps between children.
    m_editor = new EditorWindow( centralWidget );
    m_editor->setAttribute( Qt::WA_StyledBackground, true );
    m_editor->setAutoFillBackground( true );
    // EditorWindow background is themed centrally in themes/*.qss.
    m_editor->hide();

    m_mainSplitter->addWidget( m_circuitW );

    // Add listWidget to the base layout above the splitter
    // baseWidgetLayout->addWidget( m_listWidget, 0, 0, Qt::AlignTop );
    baseWidgetLayout->addWidget( m_mainSplitter, 1, 0 );

    m_topToolBar = new QWidget( this );
    QHBoxLayout* topLay = new QHBoxLayout( m_topToolBar );
    topLay->setContentsMargins( 0, 0, 0, 0 );
    topLay->setSpacing( 0 );

    // Debug and Code buttons: configured to sit on the left side of the Start Simulation button.
    m_debugBtn = new QToolButton( this );
    m_debugBtn->setObjectName("debugBtn");
    m_debugBtn->setIcon( Theme::icon(":/debug.svg", Theme::IconDebug) );
    m_debugBtn->setToolButtonStyle( Qt::ToolButtonIconOnly );
    m_debugBtn->setToolTip( tr("Start Debugger") );
    m_debugBtn->setAutoRaise( false );
    m_debugBtn->setIconSize( QSize( int(22*m_fontScale), int(22*m_fontScale) ) );
    m_debugBtn->setEnabled( false );
    connect( m_debugBtn, &QToolButton::clicked, this, [this](){
        // Debugging is meaningless with the code hidden, so reveal the editor
        // drawer first if it's closed (both the top-toolbar and sim-card debug
        // buttons route through here). showEditor() no-ops if already open.
        if( !m_drawerOpen ) showEditor();
        if( m_editor ) m_editor->debug();
    });

    m_openEditorBtn = new QToolButton( this );
    m_openEditorBtn->setObjectName("openEditorBtn");
    m_openEditorBtn->setIcon( Theme::icon(":/editor-panel.svg") );
    m_openEditorBtn->setText( tr("Code") );
    m_openEditorBtn->setToolButtonStyle( Qt::ToolButtonTextBesideIcon );
    m_openEditorBtn->setToolTip( tr("Open Editor") );
    m_openEditorBtn->setAutoRaise( false );
    m_openEditorBtn->setCheckable( true );
    m_openEditorBtn->setChecked( false );
    m_openEditorBtn->setIconSize( QSize( int(22*m_fontScale), int(22*m_fontScale) ) );
    connect( m_openEditorBtn, &QToolButton::clicked, this, [this](){
        if( m_drawerOpen ) hideEditor();
        else               showEditor();
    });

    if( FeatureGate::self()->toolbarAllowed( "openEditor" ) ){
        // Kept constructed + signal-wired (showEditor sync, rail click), but
        // hidden from the top toolbar: the left activity rail now owns Code +
        // Debug. Visibility in a QToolBar is driven by the widget's associated
        // QAction (widget->hide() gets overridden by the toolbar layout), so we
        // hide the returned actions.
        QAction* dbgAct = m_circuitW->circToolBar()->insertWidget( m_circuitW->powerAction(), m_debugBtn );
        QAction* edAct  = m_circuitW->circToolBar()->insertWidget( m_circuitW->powerAction(), m_openEditorBtn );
        QAction* sepAct = m_circuitW->circToolBar()->insertSeparator( m_circuitW->powerAction() );
        dbgAct->setVisible( false );
        edAct->setVisible( false );
        sepAct->setVisible( false );
    }else{
        m_openEditorBtn->hide();
        m_debugBtn->hide();
    }

    topLay->addWidget( m_circuitW->circToolBar() );

    // Strip the global QToolBar padding/border (light.qss) for this row only,
    // otherwise each reparented toolbar contributes 4px top+bottom padding.
    // Also paint m_topToolBar with the same white the QToolBar uses, so the
    // launcher button doesn't sit on the gray window bg while the circuit
    // toolbar next to it sits on white — the header reads as one band.
    m_topToolBar->setObjectName("topToolBarRow");
    m_topToolBar->setStyleSheet(
        "QToolBar { padding: 1px; border: 1; }" );
    {
        // Paint the toolbar row background via palette instead of QSS +
        // WA_StyledBackground: combining those two with raise() on m_editor
        // causes WASM Qt to shrink m_topToolBar's hit region to whatever the
        // QSS painted, leaving the rest unclickable.
        QPalette pal = m_topToolBar->palette();
        pal.setColor( QPalette::Window, Theme::surface() );
        m_topToolBar->setPalette( pal );
        m_topToolBar->setAutoFillBackground( true );
    }
    m_topToolBar->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );

    baseWidgetLayout->addWidget( m_topToolBar, 0, 0 );

    // Drawer handle: thin vertical strip on the drawer's right edge. Click to
    // close, drag horizontally to resize. Parented to centralWidget so it
    // floats over the splitter area at the same z-level as m_editor.
    m_drawerHandle = new QWidget( centralWidget );
    m_drawerHandle->setObjectName("editorDrawerHandle");
    m_drawerHandle->setCursor( Qt::SplitHCursor );
    m_drawerHandle->setAutoFillBackground( true );
    // background / grip / hover themed in themes/*.qss via QWidget#editorDrawerHandle
    m_drawerHandle->installEventFilter( this );
    m_drawerHandle->hide();

    // Restore drawer width. The default (720) is intentionally a fixed pixel
    // value because width() here reflects the pre-showMaximized window size
    // and would underestimate. resizeEvent later clamps to fit the screen.
    m_drawerWidth = m_settings->value( "Editor/drawerWidth", 720 ).toInt();
    if( m_drawerWidth < 320 ) m_drawerWidth = 320;
    m_drawerOpen      = false;
    m_drawerDragging  = false;
    m_drawerDragStartX = 0;
    m_drawerDragStartW = 0;

    m_editorAnim = new QPropertyAnimation( m_editor, "geometry", this );
    m_editorAnim->setDuration( 220 );   // spec: code/sidebar slide 220ms
    m_editorAnim->setEasingCurve( QEasingCurve::InOutQuad );   // spec: ease-in-out
    // valueChanged fires on every animation tick — slide the handle along
    // with the drawer so it doesn't sit stuck at its pre-animation position.
    connect( m_editorAnim, &QPropertyAnimation::valueChanged, this,
             [this]( const QVariant& v ){
        QRect g = v.toRect();
        if( m_drawerHandle ){
            m_drawerHandle->setGeometry( g.x() + g.width(), g.y(), cDrawerHandleW, g.height() );
            m_drawerHandle->raise();
        }
        // Slide the canvas edge with the drawer and re-raise the sim card above
        // the handle so Start stays visible/clickable.
        updateCanvasInset();
    });
    connect( m_editorAnim, &QPropertyAnimation::finished, this, [this](){
        if( !m_drawerOpen ){
            m_editor->hide();
            m_drawerHandle->hide();
        }
        updateCanvasInset();   // canvas reclaims the space once the drawer settles
    });

    m_editor->hide();   // hidden until MCU is placed

    // Footer is CircuitWidget's panelSplitter; resync drawer height when the
    // user drags the vertical split between circuit view and panel.
    if( m_circuitW && m_circuitW->splitter() ){
        connect( m_circuitW->splitter(), &QSplitter::splitterMoved,
                 this, [this]( int, int ){ layoutDrawer(); layoutComponentPanel(); });
    }

    // Only lay out and show the component panel (incl. its collapse notch)
    // when the "search" toolbar feature is allowed; otherwise it stays fully
    // hidden — no panel, no notch.
    if( FeatureGate::self()->toolbarAllowed( "search" ) ){
        layoutComponentPanel();
        m_componentPanel->show();
    }

    buildActivityBar();
    buildFloatingBars();

    this->showMaximized();
}

// Left activity rail: a vertical QToolBar in the LeftToolBarArea with the four
// mockup modes (Files · Circuit · Code · Debug). QMainWindow insets the central
// widget to its right, so the floating panel/editor overlays (children of
// centralWidget at x=0) sit past the rail with no offset math. Active mode is
// re-tinted brand teal (IconActive); the rest use the soft-grey default role.
// NOTE: wiring below is a first cut — Files reveals the file browser and the
// rail drives the drawer, but it doesn't yet re-sync when the drawer is toggled
// from elsewhere (top-toolbar Code button / MCU placement). Styling is inline
// here for now; migrate to theme.qss.template (objectName "activityBar") later.
void MainWindow::buildActivityBar()
{
    m_activityBar = new QToolBar( tr("Activity"), this );
    m_activityBar->setObjectName( "activityBar" );
    m_activityBar->setMovable( false );
    m_activityBar->setFloatable( false );
    m_activityBar->setOrientation( Qt::Vertical );
    // 41 = 1px QSS border-right + QToolBarLayout's own 4px inset on each side +
    // the 32px button between them. That inset is not ours to set: QToolBarLayout
    // margins itself by PM_ToolBarItemMargin + PM_ToolBarFrameWidth, so the
    // buttons can only ever occupy the middle 32px. Sizing a button to the full
    // 40px drawable width does NOT centre it — it overflows the 32px the layout
    // offers and gets pushed right (measured: icons 4px off-centre). See the
    // setFixedSize() loop below, which is the other half of this sum.
    m_activityBar->setFixedWidth( 41 );                  // narrow rail: buys width for the component panel
    m_activityBar->setIconSize( QSize( 24, 24 ) );       // 24x24 icons (kept legible)
    m_activityBar->setToolButtonStyle( Qt::ToolButtonIconOnly );
    addToolBar( Qt::LeftToolBarArea, m_activityBar );

    // Icon-only buttons, NO background fill — active state is conveyed purely by
    // the brand-teal icon tint. Buttons are forced to a 32x32 square below.
    // Chrome (background/border/hover) is themed in themes/*.qss via #activityBar.

    // Open Project + Save Project sit directly on the rail (no Files popup),
    // followed by a divider. They are their own rail actions that forward to the
    // shared circuit actions via trigger() — adding the shared QAction itself to
    // this second toolbar crashes under HIDE_SOME_ACTIONS.
    //
    // Gated by the parent-supplied FeatureGate allowlist, using the same keys
    // as the docked toolbar (CircuitWidget::createToolBars) so a parent that
    // hides "openProject"/"saveProject" also hides them here — otherwise the
    // rail would re-expose actions the docked toolbar already gated away.
    FeatureGate* fg = FeatureGate::self();
    bool anyProjAction = false;
    if( fg->toolbarAllowed("openProject") ){
        if( QAction* openAct = m_circuitW->openProjectAction() ){
            QAction* a = m_activityBar->addAction( Theme::icon(":/open.svg", Theme::IconDefault), tr("Open Project") );
            a->setToolTip( tr("Open Project") );
            connect( a, &QAction::triggered, openAct, &QAction::trigger );
            anyProjAction = true;
        }
    }
    if( fg->toolbarAllowed("saveProject") ){
        if( QAction* saveAct = m_circuitW->saveProjectAction() ){
            QAction* a = m_activityBar->addAction( Theme::icon(":/save.svg", Theme::IconDefault), tr("Save Project") );
            a->setToolTip( tr("Save Project") );
            connect( a, &QAction::triggered, saveAct, &QAction::trigger );
            anyProjAction = true;
        }
    }
    if( anyProjAction ) m_activityBar->addSeparator();   // divider under the project actions

    QActionGroup* modes = new QActionGroup( this );
    modes->setExclusive( true );

    // Active mode paints brand teal (IconActive); ThemedIconEngine resolves the
    // colour at paint time, so the tint still follows a light/dark switch.
    auto addMode = [&]( const QString& iconPath, const QString& text )->QAction*
    {
        QAction* a = m_activityBar->addAction( Theme::icon( iconPath, Theme::IconDefault ), text );
        a->setCheckable( true );
        a->setToolTip( text );
        modes->addAction( a );
        connect( a, &QAction::toggled, this, [a, iconPath]( bool on ){
            a->setIcon( Theme::icon( iconPath, on ? Theme::IconActive : Theme::IconDefault ) );
        });
        return a;
    };

    // Each rail mode shares the gate of the panel it drives: Components with the
    // component panel ("search"), Code with the editor drawer ("openEditor"). A
    // parent that hides either panel gets no rail button re-exposing it. Both
    // members stay nullptr when gated off; every consumer already null-guards them.
    if( fg->toolbarAllowed("search") )
        m_actCircuit = addMode( ":/complib.svg",      tr("Components") );
    if( fg->toolbarAllowed("openEditor") )
        m_actCode    = addMode( ":/editor-panel.svg", tr("Code") );
    // Analysis shares the component panel's gate: it is the same kind of
    // left-edge catalogue panel, and a parent that hides one wants both gone.
    if( fg->toolbarAllowed("analysis") )
        m_actAnalysis = addMode( ":/analysis.svg", tr("Analysis") );
    // Debug is NOT a rail action anymore — it lives on the floating sim card,
    // left of Start (see buildFloatingBars). Availability wiring is set up there.

    if( m_actCircuit ) m_actCircuit->setChecked( true );   // default view: circuit + component panel

    // Mutual exclusion (spec: never Components + Code together). showEditor()
    // hides the component panel and hideEditor() restores it, and both re-sync
    // the rail highlight — so these entry points cover the top-toolbar Code
    // button and MCU-placement auto-open too.
    // Components button is the panel's show/hide toggle (the notch is gone).
    if( m_actCircuit ) connect( m_actCircuit, &QAction::triggered, this, [this](){
        if( !m_componentPanel ) return;
        if( m_componentPanel->isHidden() ){          // bring it back
            hideEditor();
            closeAnalysisPanel();                    // both anchor at x=0
            openComponentPanel();                    // animated slide-in
        }else{                                       // already open -> slide out
            closeComponentPanel();
        }
        // Per-frame inset tracking is driven by ComponentPanel::slid().
    });
    // Code toggles the drawer: open it when closed, close it when already open
    // (mirrors the Components button and the hidden top-toolbar Code button).
    if( m_actCode ) connect( m_actCode,    &QAction::triggered, this, [this](){
        if( m_drawerOpen ) hideEditor();
        else               showEditor();
    });

    // Analysis toggles its own panel. Both panels anchor at x=0, so opening one
    // must close the other or they stack invisibly on top of each other.
    if( m_actAnalysis ) connect( m_actAnalysis, &QAction::triggered, this, [this](){
        if( !m_analysisPanel ) return;
        if( m_analysisPanel->isHidden() ){
            hideEditor();
            closeComponentPanel();
            openAnalysisPanel();
        }else closeAnalysisPanel();
    });

    // Size every rail button to the 32x32 hover pill itself (icon 24 + 4px
    // breathing room); the vertical toolbar otherwise makes them taller than
    // wide. Centring is QToolBarLayout's, not ours: it insets items by 4px on
    // both sides, so the 32px button lands exactly in the middle of the rail's
    // 40px drawable width with nothing left over. Do NOT widen the button to
    // span the rail and try to centre the pill with QSS side margins — the
    // button then exceeds the 32px the layout offers and is pushed right
    // (that bug shipped: icons sat 4px off-centre).
    for( QAction* a : m_activityBar->actions() )
        if( QToolButton* b = qobject_cast<QToolButton*>( m_activityBar->widgetForAction( a ) ) )
            b->setFixedSize( 32, 32 );

    // If every rail action was gated away, don't leave an empty 41px strip down
    // the left edge — remove the toolbar so QMainWindow stops insetting the
    // central widget and the canvas spans the full width. removeToolBar() drops
    // it from the layout and hides it (the object itself stays valid, unused).
    if( !anyProjAction && !m_actCircuit && !m_actCode ){
        removeToolBar( m_activityBar );
    }
}

void MainWindow::setDebugAvailable( bool avail )
{
    if( !m_debugCardBtn ) return;
    m_debugCardBtn->setToolTip( avail ? tr("Start Debugger")
                                      : tr("Add an MCU and code to enable debugging.") );

    // Dim the sim-card debug button when unavailable instead of disabling it, so
    // Qt still delivers hover/ToolTip events (disabled widgets get none). The
    // clicked handler no-ops via m_debugBtn->isEnabled(), so a click does nothing.
    QGraphicsOpacityEffect* eff =
        qobject_cast<QGraphicsOpacityEffect*>( m_debugCardBtn->graphicsEffect() );
    if( !avail ){
        if( !eff ){ eff = new QGraphicsOpacityEffect( m_debugCardBtn );
                    m_debugCardBtn->setGraphicsEffect( eff ); }
        eff->setOpacity( 0.4 );
    }else if( eff ){
        eff->setOpacity( 1.0 );
    }
}

// Relocate the sim + zoom controls out of the docked circuit toolbar into two
// floating cards over the canvas: sim (top-centre) + zoom (top-right). The
// shared QActions are moved (removeAction here, addAction on the card) so their
// live icon/text updates (Start↔Stop, etc.) still propagate; the status badge
// is reparented into the sim card. Flat surface: near-opaque white, 16px
// radius, soft 1px border, NO drop shadow — a clean flat look with the width
// change animated.
void MainWindow::buildFloatingBars()
{
    if( !m_circuitW || !centralWidget() ) return;
    QToolBar*    ct = m_circuitW->circToolBar();
    FeatureGate* fg = FeatureGate::self();

    // objectName "floatCard" pulls the flat-card chrome from themes/*.qss (both
    // themes); no inline stylesheet. Flat design: no drop shadow.
    auto styleCard = []( QToolBar* c ){
        c->setObjectName( "floatCard" );
        c->setMovable( false );
        c->setFloatable( false );
        c->setIconSize( QSize( 20, 20 ) );
    };

    // Sim card: a plain widget with manually-placed children (no layout) so the
    // power button stays pinned at the left and Pause + badge are revealed by an
    // animated width change to the right — Start/Stop never shifts.
    //
    // The whole card is gated on the "powerCirc" allowlist key: the card exists
    // solely to host the Start/Stop control, so a parent that hides "powerCirc"
    // gets no floating run controls at all (matching the docked toolbar, which
    // also drops powerCircAct when the key isn't allowed). When the card is
    // absent every consumer (updateSimCard, layoutFloatingBars,
    // setDebugCardVisible) already null-guards m_simCard, so nothing else needs
    // to change. Pause and the debug button are gated in turn on "pauseSim" and
    // "openEditor".
    if( fg->toolbarAllowed("powerCirc") ){
    ct->removeAction( m_circuitW->powerAction() );   // owned by the pinned button now
    ct->removeAction( m_circuitW->pauseAction() );
    m_simCard = new QWidget( centralWidget() );
    m_simCard->setObjectName( "floatCard" );        // chrome from themes/*.qss
    m_simCard->setAttribute( Qt::WA_StyledBackground, true );
    // Flat design: no drop shadow.
    // Debug button: pinned to the LEFT of Start. Forwards clicks to m_debugBtn
    // (the existing source of truth), and its availability mirrors m_debugBtn.
    // Shares the "openEditor" gate with the Code/Debug rail — debugging is
    // meaningless without the editor, so hide it wherever the editor is hidden.
    if( fg->toolbarAllowed("openEditor") ){
        m_debugCardBtn = new QToolButton( m_simCard );
        m_debugCardBtn->setIcon( Theme::icon(":/debug.svg", Theme::IconDebug) );
        m_debugCardBtn->setToolButtonStyle( Qt::ToolButtonIconOnly );
        m_debugCardBtn->setAutoRaise( true );
        m_debugCardBtn->setIconSize( QSize( 20, 20 ) );
        connect( m_debugCardBtn, &QToolButton::clicked, this, [this](){
            if( m_debugBtn && m_debugBtn->isEnabled() ) m_debugBtn->click();
        });
        // Availability tracks m_debugBtn via an EnabledChange filter. setDebugAvailable
        // dims + no-ops the card button rather than disabling it, so the "enable
        // debugging" hint still shows on hover.
        if( m_debugBtn ) m_debugBtn->installEventFilter( this );
        setDebugAvailable( m_debugBtn && m_debugBtn->isEnabled() );
    }

    m_powerBtn = new QToolButton( m_simCard );
    m_powerBtn->setDefaultAction( m_circuitW->powerAction() );
    m_powerBtn->setToolButtonStyle( Qt::ToolButtonIconOnly );
    m_powerBtn->setAutoRaise( true );
    m_powerBtn->setIconSize( QSize( 20, 20 ) );
    if( fg->toolbarAllowed("pauseSim") ){
        m_pauseBtn = new QToolButton( m_simCard );
        m_pauseBtn->setDefaultAction( m_circuitW->pauseAction() );
        m_pauseBtn->setToolButtonStyle( Qt::ToolButtonIconOnly );
        m_pauseBtn->setAutoRaise( true );
        m_pauseBtn->setIconSize( QSize( 20, 20 ) );
        m_pauseBtn->hide();
    }
    // Status chip: compact animated run-state indicator (replaces the old wide
    // text pill). The hidden m_msgLabel stays as the data-holder for the text.
    if( m_circuitW->msgLabel() ){
        m_circuitW->msgLabel()->setParent( m_circuitW );
        m_circuitW->msgLabel()->hide();
    }
    m_statusChip = new StatusChip( m_simCard );
    m_statusChip->hide();
    // When the chip's width changes (state / auto-collapse / error expand),
    // re-animate the sim card to fit it.
    m_statusChip->setOnResize( [this](){ updateSimCard( true ); } );

    m_simCardAnim = new QPropertyAnimation( m_simCard, "geometry", this );
    m_simCardAnim->setDuration( 200 );
    m_simCardAnim->setEasingCurve( QEasingCurve::InOutCubic );
    connect( m_simCardAnim, &QPropertyAnimation::finished, this, [this](){
        const bool active = m_statusChip && m_statusChip->state() != StatusChip::Idle;
        if( !active ){ if(m_pauseBtn) m_pauseBtn->hide(); if(m_statusChip) m_statusChip->hide(); }
    });
    } // fg->toolbarAllowed("powerCirc")

    // Zoom controls -> top-right card.
    m_zoomCard = new QToolBar( centralWidget() );
    styleCard( m_zoomCard );
    if( fg->toolbarAllowed("zoomFit") ){
        ct->removeAction( m_circuitW->zoomFitAction() );
        m_zoomCard->addAction( m_circuitW->zoomFitAction() );
    }
    if( fg->toolbarAllowed("zoomSel") ){
        ct->removeAction( m_circuitW->zoomSelAction() );
        m_zoomCard->addAction( m_circuitW->zoomSelAction() );
    }
    if( fg->toolbarAllowed("zoomOne") ){
        ct->removeAction( m_circuitW->zoomOneAction() );
        m_zoomCard->addAction( m_circuitW->zoomOneAction() );
    }

    if( m_simCard ) m_simCard->show();   // absent when "powerCirc" is gated off
    m_zoomCard->show();

    // Top white bar removed to reclaim vertical space. File ops (Open/Save
    // Project) now live in the left-rail Files menu.
    if( m_topToolBar ) m_topToolBar->hide();

    // Any run-state transition (power/pause icon swap, or badge text change)
    // updates the status chip and animates the sim card to its new width; the
    // power button stays pinned. Map the circuit's msg type -> chip state:
    // empty text = Idle; type 2 = Error; type 1/3 = Paused; else Running.
    auto onState = [this](){
        if( m_statusChip && m_circuitW ){
            const QString txt = m_circuitW->msgLabel() ? m_circuitW->msgLabel()->text()
                                                       : QString();
            StatusChip::State st;
            if( txt.trimmed().isEmpty() )        st = StatusChip::Idle;
            else{
                const int t = m_circuitW->lastMsgType();
                st = (t == 2) ? StatusChip::Error
                   : (t == 3) ? StatusChip::Compiling
                   : (t == 1) ? StatusChip::Paused
                   : StatusChip::Running;
            }
            // Only re-trigger the chip when the state or text actually changes,
            // so an unrelated ::changed signal doesn't restart the animations.
            if( st != m_statusChip->state() || (st == StatusChip::Error) )
                m_statusChip->setState( st, txt.trimmed() );
        }
        updateSimCard( true );
    };
    connect( m_circuitW->powerAction(), &QAction::changed, this, onState );
    connect( m_circuitW->pauseAction(), &QAction::changed, this, onState );
    connect( m_circuitW, &CircuitWidget::msgChanged, this, onState );

    updateSimCard( false );   // initial state (stopped): just the button
    layoutFloatingBars();
}

// Size the sim card to the current run state and pin the power button. Stopped =
// button only (no badge). Running/Paused = button + Pause + status badge, the
// card growing rightward. Children sit at fixed x; the card's left edge is fixed
// so Start/Stop never moves — only the right edge animates.
void MainWindow::updateSimCard( bool animate )
{
    if( !m_simCard || !centralWidget() || !m_circuitW ) return;
    // Match the zoom card exactly: 8px horizontal / 5px vertical container
    // padding, and a 34px button (20px icon + 7px padding each side) so both
    // floating cards share the same footprint. G = inter-button spacing (3px,
    // same as the zoom toolbar).
    const int Ph = 8, Pv = 5, B = 34, G = 3, topM = 12;
    const int cardH = 2*Pv + B;
    // "active" = simulation running/paused/errored -> show Pause + the status
    // chip. The chip's own width (dot-only vs dot+label) drives a secondary card
    // resize when it auto-collapses or an error is expanded.
    const StatusChip::State cs = m_statusChip ? m_statusChip->state()
                                              : StatusChip::Idle;
    const bool active    = cs != StatusChip::Idle;
    // Pause only makes sense while running/paused — hide it on a compilation
    // error (there it would just sit disabled), and the error chip then sits
    // directly after Start.
    const bool showPause = active && cs != StatusChip::Error && cs != StatusChip::Compiling;

    // Layout (left→right): [debug] | Start | (Pause) | chip. Each control is
    // only placed — and only reserves width — when it actually exists, so a
    // gated-off debug button leaves no empty slot and the card shrinks to fit.
    // `x` walks past each placed button; `nBtns` counts them for the width.
    int x = Ph;
    int nBtns = 0;
    if( m_debugCardBtn ){ m_debugCardBtn->setGeometry( x, Pv, B, B ); x += B + G; ++nBtns; }
    if( m_powerBtn )    { m_powerBtn->setGeometry(     x, Pv, B, B ); x += B + G; ++nBtns; }
    if( showPause && m_pauseBtn ){ m_pauseBtn->setGeometry( x, Pv, B, B ); x += B + G; ++nBtns; }

    const int chipX = x;               // chip starts right after the last button
    int chipW = 0;
    if( m_statusChip && active ){
        chipW = m_statusChip->sizeHint().width();
        m_statusChip->setGeometry( chipX, Pv, chipW, B );
    }

    // Active: card runs up to the chip's right edge (+ right padding). Idle: just
    // the placed buttons — nBtns buttons and (nBtns-1) inter-button gaps between
    // the two Ph paddings.
    const int btnsW   = nBtns > 0 ? nBtns*B + (nBtns-1)*G : 0;
    const int targetW = active ? (chipX + chipW + Ph) : (2*Ph + btnsW);
    // Left-align the card to the VISIBLE canvas (right of the panel/drawer), not
    // the whole central widget — so it sits just past the drawer/resize handle
    // with a fixed left margin. The card grows rightward as the status chip
    // appears; the left edge (and Start/Debug) stays put. topM is reused as the
    // left margin so both floating cards share the same 12px inset.
    const int inset    = canvasLeftInset();
    const int cardLeft = inset + topM;
    const QRect target( cardLeft, topM, targetW, cardH );

    if( m_pauseBtn ){
        if( showPause )    m_pauseBtn->show();
        else if( active )  m_pauseBtn->hide();  // error: hide now; idle: deferred below
    }
    if( active && m_statusChip ) m_statusChip->show();  // reveal, then grow

    if( animate && m_simCardAnim ){
        m_simCardAnim->stop();
        m_simCardAnim->setStartValue( m_simCard->geometry() );
        m_simCardAnim->setEndValue( target );
        m_simCardAnim->start();           // collapse hides children on finished
    }else{
        m_simCard->setGeometry( target );
        if( !active ){
            if( m_pauseBtn ) m_pauseBtn->hide();
            if( m_statusChip ) m_statusChip->hide();
        }
    }
    m_simCard->raise();
}

// ---------------------------------------------------------------------------
// StatusChip: compact animated run-state indicator (see mainwindow.h).
// ---------------------------------------------------------------------------
namespace {
    const int CHIP_D = 20; const int CHIP_GAP = 6; const int CHIP_ERR_MAXW = 240;
}

StatusChip::StatusChip( QWidget* parent ) : QWidget( parent )
{
    setAttribute( Qt::WA_TransparentForMouseEvents, false );
    m_anim = new QTimer( this );
    connect( m_anim, &QTimer::timeout, this, [this](){ m_phase += 0.03; update(); } );
    m_collapse = new QTimer( this );
    m_collapse->setSingleShot( true );
    connect( m_collapse, &QTimer::timeout, this, [this](){
        m_showText = false; update(); notifyResize();
    });
}

// Label font: bold, 40% smaller than the inherited widget font (spec).
static QFont chipLabelFont( const QFont& base )
{
    QFont f = base;
    f.setBold( true );
    if(      f.pointSizeF() > 0 ) f.setPointSizeF( f.pointSizeF() * 0.6 );
    else if( f.pixelSize()  > 0 ) f.setPixelSize( qMax( 1, int(f.pixelSize()*0.6) ) );
    return f;
}

int StatusChip::textWidth() const
{
    if( m_text.isEmpty() ) return 0;
    return QFontMetrics( chipLabelFont( font() ) ).horizontalAdvance( m_text );
}

QSize StatusChip::sizeHint() const
{
    if( m_state == Idle ) return QSize( 0, CHIP_D );
    int w = CHIP_D;
    if( m_showText && !m_text.isEmpty() ){
        int tw = textWidth();
        if( m_state == Error ) tw = qMin( tw, CHIP_ERR_MAXW );
        w += CHIP_GAP + tw;
    }
    return QSize( w, CHIP_D );
}

void StatusChip::notifyResize()
{
    updateGeometry();
    if( m_onResize ) m_onResize();
}

void StatusChip::setState( State s, const QString& text )
{
    m_state = s;
    m_text  = text;
    if( m_collapse ) m_collapse->stop();

    if( EditorWindow::self() ) EditorWindow::self()->updateStatusBar();

    if( s == Idle ){
        m_showText = false;
        if( m_anim ) m_anim->stop();
        update();
        notifyResize();
        return;
    }
    if( m_anim && !m_anim->isActive() ) m_anim->start( 30 );

    if( s == Error ){
        m_showText = true;
        m_shakeStart = m_phase;           // kick off the one-shot shake
        setToolTip( text );
        setCursor( Qt::PointingHandCursor );
    }else if( s == Compiling ){
        m_showText = true;
        setToolTip( QString() );
        unsetCursor();
    }else{
        m_showText = true;                // running/paused: label for 2s...
        if( m_collapse ) m_collapse->start( 2000 );        // ...then collapse to just the dot
        setToolTip( QString() );
        unsetCursor();
    }
    update();
    notifyResize();
}

void StatusChip::mousePressEvent( QMouseEvent* )
{
    if( m_state != Error ) return;        // click-to-expand only for errors
    m_showText = !m_showText;
    update();
    notifyResize();
}

void StatusChip::paintEvent( QPaintEvent* )
{
    if( m_state == Idle ) return;

    QPainter p( this );
    p.setRenderHint( QPainter::Antialiasing, true );

    const qreal cy = height()/2.0;
    qreal cx = CHIP_D/2.0;

    // Semantic run-state colours, routed through Theme so they match the
    // matching controls (Start green / Pause amber / Stop red) in both themes.
    QColor col;
    if( m_state == Running )     col = Theme::iconColor( Theme::IconStart );
    else if( m_state == Paused ) col = Theme::iconColor( Theme::IconWarn );
    else if( m_state == Compiling) col = Theme::iconColor( Theme::IconActive );
    else                         col = Theme::iconColor( Theme::IconStop );

    if( m_state == Running ){
        // Radar: two rings expanding outward + a solid core dot.
        for( int i = 0; i < 2; ++i ){
            qreal fr = std::fmod( m_phase/1.2 + i*0.5, 1.0 );
            qreal r  = 3.0 + fr*( CHIP_D/2.0 - 2.0 );
            QColor c = col; c.setAlpha( int( 170*(1.0 - fr) ) );
            p.setPen( QPen( c, 1.5 ) );
            p.setBrush( Qt::NoBrush );
            p.drawEllipse( QPointF( cx, cy ), r, r );
        }
        p.setPen( Qt::NoPen ); p.setBrush( col );
        p.drawEllipse( QPointF( cx, cy ), 3.0, 3.0 );
    }
    else if( m_state == Paused ){
        // Two rounded bars with a slow synchronous fade (held, not dead).
        qreal a = 0.4 + 0.6*( 0.5 + 0.5*std::sin( m_phase * 2*M_PI / 1.6 ) );
        QColor c = col; c.setAlphaF( a );
        p.setPen( Qt::NoPen ); p.setBrush( c );
        const qreal bw = 2.6, bh = 11, g = 3;
        p.drawRoundedRect( QRectF( cx - g/2 - bw, cy - bh/2, bw, bh ), 1.2, 1.2 );
        p.drawRoundedRect( QRectF( cx + g/2,      cy - bh/2, bw, bh ), 1.2, 1.2 );
    }
    else if( m_state == Compiling ){
        static QPixmap* cachedPixmap = nullptr;
        static QColor lastColor;
        if( !cachedPixmap || lastColor != col ){
            if( !cachedPixmap ) cachedPixmap = new QPixmap( 24, 24 );
            if( cachedPixmap ) {
                cachedPixmap->fill( Qt::transparent );
                
                QFile file(":/loader.svg");
                if (file.open(QIODevice::ReadOnly)) {
                    QString tintedSvg = file.readAll();
                    file.close();
                    
                    tintedSvg.replace( "currentColor", col.name() );
                    QSvgRenderer r( tintedSvg.toUtf8() );
                    QPainter pixPainter( cachedPixmap );
                    pixPainter.setRenderHint( QPainter::Antialiasing, true );
                    r.render( &pixPainter );
                }
                lastColor = col;
            }
        }

        if( cachedPixmap ) {
            p.save();
            p.translate( cx, cy );
            p.rotate( m_phase * 200.0 );
            const int s = 14;
            p.drawPixmap( QRect( -s/2, -s/2, s, s ), *cachedPixmap );
            p.restore();
        }
    }
    else { // Error: red disc + white "!", one-shot decaying shake on entry.
        qreal dx = 0.0;
        if( m_shakeStart >= 0.0 ){
            qreal st = m_phase - m_shakeStart;
            if( st < 0.5 ) dx = 4.0 * std::exp( -6.0*st ) * std::sin( 2*M_PI*11.0*st );
            else m_shakeStart = -1.0;
        }
        const qreal ex = cx + dx;
        p.setPen( Qt::NoPen ); p.setBrush( col );
        p.drawEllipse( QPointF( ex, cy ), CHIP_D/2.0 - 1.0, CHIP_D/2.0 - 1.0 );
        p.setBrush( Qt::white );
        p.drawRoundedRect( QRectF( ex - 1.1, cy - 5.0, 2.2, 6.0 ), 1.0, 1.0 ); // stem
        p.drawEllipse( QPointF( ex, cy + 4.0 ), 1.3, 1.3 );                     // dot
    }

    // Trailing label (running/paused for 2s, or an expanded error).
    if( m_showText && !m_text.isEmpty() ){
        p.setFont( chipLabelFont( font() ) );
        p.setPen( col );
        QRect tr( CHIP_D + CHIP_GAP, 0, width() - (CHIP_D + CHIP_GAP), height() );
        QString t = m_text;
        if( m_state == Error )
            t = p.fontMetrics().elidedText( t, Qt::ElideRight, tr.width() );
        p.drawText( tr, Qt::AlignVCenter | Qt::AlignLeft, t );
    }
}

// Build the top-middle debug card: a flat float-card holding the full debugger
// toolbar (step/over/out/run/pause/reset | stop) as buttons that mirror the
// shared EditorWidget actions (setDefaultAction -> live icon/enabled state, and
// triggers the action on click). A QHBoxLayout lets the card auto-size to fit
// every control. Built lazily — debugging always has an editor by then.
void MainWindow::buildDebugCard()
{
    EditorWidget* ew = EditorWindow::self();
    if( !ew || !centralWidget() ) return;

    m_debugCard = new QWidget( centralWidget() );
    m_debugCard->setObjectName( "floatCard" );      // chrome from themes/*.qss
    m_debugCard->setAttribute( Qt::WA_StyledBackground, true );

    QHBoxLayout* lay = new QHBoxLayout( m_debugCard );
    lay->setContentsMargins( 8, 5, 8, 5 );
    lay->setSpacing( 3 );
    auto addBtn = [&]( QAction* a ){
        QToolButton* b = new QToolButton( m_debugCard );
        b->setDefaultAction( a );
        b->setToolButtonStyle( Qt::ToolButtonIconOnly );
        b->setAutoRaise( true );
        b->setIconSize( QSize( 20, 20 ) );
        lay->addWidget( b );
    };
    addBtn( ew->stepOverAction() );
    addBtn( ew->stepAction() );
    addBtn( ew->stepOutAction() );
    addBtn( ew->runAction() );
    addBtn( ew->pauseAction() );
    addBtn( ew->resetAction() );
    QFrame* sep = new QFrame( m_debugCard );      // divider before Stop
    sep->setFrameShape( QFrame::VLine );          // colour themed via #floatCard QFrame
    lay->addWidget( sep );
    addBtn( ew->stopAction() );

    // Stop is always red. Tinting the shared action's icon (not just the button)
    // keeps it red even when the button re-reads the action on an enabled-state
    // change, and makes Stop consistently red wherever it appears.
    ew->stopAction()->setIcon( Theme::icon(":/stop.svg", Theme::IconStop) );

    m_debugCard->hide();
}

// Swap the top-middle card between simulation controls and the debugger toolbar
// with a smooth cross-fade (both cards are centred, so the narrow sim card
// appears to morph/expand into the wider debug toolbar). Called from
// CircuitWidget::setDebugMode() as debugging starts/stops.
void MainWindow::setDebugCardVisible( bool on )
{
    if( on && !m_debugCard ) buildDebugCard();
    if( !m_debugCard ) return;

    QWidget* incoming = on ? m_debugCard : static_cast<QWidget*>( m_simCard );
    QWidget* outgoing = on ? static_cast<QWidget*>( m_simCard ) : m_debugCard;
    if( !incoming ) return;

    // Both cards overlap, centred, during the fade; incoming on top.
    incoming->show();
    layoutFloatingBars();
    incoming->raise();

    // Fade a widget's opacity from→to over 200ms; on finish, drop the effect
    // (restores normal painting) and run an optional callback (e.g. hide).
    auto fade = [this]( QWidget* w, qreal from, qreal to, std::function<void()> done ){
        if( !w ) return;
        QGraphicsOpacityEffect* fx = new QGraphicsOpacityEffect( w );
        w->setGraphicsEffect( fx );
        fx->setOpacity( from );
        QPropertyAnimation* a = new QPropertyAnimation( fx, "opacity", this );
        a->setDuration( 200 );
        a->setStartValue( from );
        a->setEndValue( to );
        a->setEasingCurve( QEasingCurve::InOutCubic );
        connect( a, &QPropertyAnimation::finished, this, [w, done](){
            w->setGraphicsEffect( nullptr );   // remove effect → full-opacity paint
            if( done ) done();
        });
        a->start( QAbstractAnimation::DeleteWhenStopped );
    };

    fade( incoming, 0.0, 1.0, nullptr );
    if( outgoing ) fade( outgoing, 1.0, 0.0, [outgoing](){ outgoing->hide(); } );
}

void MainWindow::layoutFloatingBars()
{
    if( !centralWidget() ) return;
    const int m = 12;
    const int W = centralWidget()->width();
    updateSimCard( false );   // sim card: pinned power btn, width to state (instant)
    // Debug card (when visible): left-align it to the visible canvas (right of
    // the panel/drawer) with the same 12px margin as the sim card, so the two
    // cards share a left edge and the sim→debug cross-fade doesn't drift sideways.
    if( m_debugCard && m_debugCard->isVisible() ){
        m_debugCard->adjustSize();
        const QSize s = m_debugCard->sizeHint();
        const int inset = canvasLeftInset();
        m_debugCard->setGeometry( inset + m, m, s.width(), s.height() );
        m_debugCard->raise();
    }
    if( m_zoomCard ){
        m_zoomCard->layout()->activate();
        const QSize s = m_zoomCard->sizeHint();
        m_zoomCard->setGeometry( W - s.width() - m, m, s.width(), s.height() );
        m_zoomCard->raise();
    }
    // Sim-info overlay (time + performance) anchors just below the zoom card.
    if( InfoWidget::self() ) InfoWidget::self()->reposition();
}

QRect MainWindow::zoomCardGeometry() const
{
    return m_zoomCard ? m_zoomCard->geometry() : QRect();
}

int MainWindow::footerTopY() const
{
    if( !centralWidget() ) return 0;
    if( !m_circuitW ) return centralWidget()->height();
    QSplitter* ps = m_circuitW->panelSplitter();
    if( !ps || !ps->isVisible() ) return centralWidget()->height();
    return ps->mapTo( centralWidget(), QPoint( 0, 0 ) ).y();
}

void MainWindow::showEditor()
{
    if( !m_editor ) return;

    m_openEditorBtn->setChecked( true );
    m_openEditorBtn->setIcon( Theme::icon(":/editor-panel.svg", Theme::IconActive) );

    // Spec: never Components + Code together. Opening the editor (from the rail,
    // the top-toolbar button, or MCU auto-open) hides the component panel and
    // marks Code active on the rail.
    if( m_componentPanel && !m_componentPanel->isHidden() ) closeComponentPanel();
    if( m_actCode ) m_actCode->setChecked( true );

    int topH   = ( m_topToolBar && m_topToolBar->isVisible() ) ? m_topToolBar->height() : 0;
    int availH = footerTopY() - topH;

    QRect endRect( 0, topH, m_drawerWidth, availH );

    // Re-entrant call (e.g. MCU placement re-triggers showEditor while the
    // drawer is already open): just resync positions and raise. Skip the
    // animation — restarting it would reset the handle to x=0 because the
    // start/end values would collapse to the same rect and valueChanged
    // wouldn't fire to slide the handle back to the drawer's right edge.
    if( m_drawerOpen && m_editor->isVisible() ){
        m_editor->setGeometry( endRect );
        m_editor->raise();
        m_drawerHandle->setGeometry( endRect.x() + endRect.width(),
                                     endRect.y(), cDrawerHandleW, endRect.height() );
        m_drawerHandle->show();
        m_drawerHandle->raise();
        updateCanvasInset();
        return;
    }

    m_drawerOpen = true;
    QRect startRect( -m_drawerWidth, topH, m_drawerWidth, availH );

    if( !m_editor->isVisible() ){
        m_editor->setGeometry( startRect );
        m_editor->show();
    }
    m_editor->raise();

    // Anchor the handle to the drawer's right edge before showing so it
    // matches the first animation frame; valueChanged keeps it in sync from
    // there.
    m_drawerHandle->setGeometry( startRect.x() + startRect.width(),
                                 startRect.y(), cDrawerHandleW, startRect.height() );
    m_drawerHandle->show();
    m_drawerHandle->raise();

    m_editorAnim->stop();
    m_editorAnim->setStartValue( m_editor->geometry() );
    m_editorAnim->setEndValue( endRect );
    m_editorAnim->start();

    layoutFloatingBars();   // keep the floating cards above the editor drawer
}

void MainWindow::hideEditor()
{
    if( !m_editor || !m_editor->isVisible() ) return;

    m_openEditorBtn->setChecked( false );
    m_openEditorBtn->setIcon( Theme::icon(":/editor-panel.svg", Theme::IconDefault) );

    // If the drawer is closed while Code is the active mode (e.g. the
    // top-toolbar Code toggle), fall back to Circuit: restore the component
    // panel and re-sync the rail. Rail-driven Circuit/Files paths manage their
    // own panel visibility, so only act when Code is still checked.
    if( m_actCode && m_actCode->isChecked() ){
        openComponentPanel();                    // animated slide-in
        if( m_actCircuit ) m_actCircuit->setChecked( true );
    }

    m_drawerOpen = false;

    int topH   = ( m_topToolBar && m_topToolBar->isVisible() ) ? m_topToolBar->height() : 0;
    int availH = footerTopY() - topH;
    QRect endRect( -m_drawerWidth, topH, m_drawerWidth, availH );

    m_editorAnim->stop();
    m_editorAnim->setStartValue( m_editor->geometry() );
    m_editorAnim->setEndValue( endRect );
    m_editorAnim->start();

    layoutFloatingBars();   // keep the floating cards above the editor drawer
}

void MainWindow::layoutDrawer()
{
    if( !m_editor || !centralWidget() ) return;

    int topH   = ( m_topToolBar && m_topToolBar->isVisible() ) ? m_topToolBar->height() : 0;
    int availH = footerTopY() - topH;
    int x      = m_drawerOpen ? 0 : -m_drawerWidth;

    // Don't fight the animation: while it's running, only sync height/width.
    if( m_editorAnim && m_editorAnim->state() == QAbstractAnimation::Running ){
        QRect g = m_editor->geometry();
        m_editor->setGeometry( g.x(), topH, m_drawerWidth, availH );
    } else {
        m_editor->setGeometry( x, topH, m_drawerWidth, availH );
    }

    if( m_drawerHandle ){
        QRect g = m_editor->geometry();
        m_drawerHandle->setGeometry( g.x() + g.width(), topH, cDrawerHandleW, availH );
        if( m_drawerOpen ){ m_drawerHandle->show(); m_drawerHandle->raise(); }
        else m_drawerHandle->hide();
    }
    updateCanvasInset();   // canvas tracks the drawer's width as it's dragged
}

void MainWindow::componentPanelBand( int& top, int& availH ) const
{
    top = ( m_topToolBar && m_topToolBar->isVisible() ) ? m_topToolBar->height() : 0;
    availH = footerTopY() - top;
    if( availH < 0 ) availH = 0;
}

void MainWindow::layoutComponentPanel()
{
    if( !m_componentPanel || !centralWidget() ) return;
    // When the panel is disabled (search feature gated off) it's hidden;
    // don't reposition/raise it on resize or splitter moves.
    if( m_componentPanel->isHidden() ) return;

    int topH, availH; componentPanelBand( topH, availH );
    m_componentPanel->setAvailableGeometry( topH, availH );
    m_componentPanel->raise();
    if( m_analysisPanel && !m_analysisPanel->isHidden() ){
        m_analysisPanel->setAvailableGeometry( topH, availH );
        m_analysisPanel->raise();
    }
    updateCanvasInset();
}

void MainWindow::openComponentPanel()
{
    if( !m_componentPanel || !centralWidget() ) return;
    if( !FeatureGate::self()->toolbarAllowed( "search" ) ) return;
    // Set the band while still hidden (layoutComponentPanel would skip a hidden
    // panel), then slide in — setPanelShown starts from off-screen-left.
    int topH, availH; componentPanelBand( topH, availH );
    m_componentPanel->setAvailableGeometry( topH, availH );
    m_componentPanel->setPanelShown( true );
    m_componentPanel->raise();
}

void MainWindow::closeComponentPanel()
{
    if( m_componentPanel ) m_componentPanel->setPanelShown( false );
}

void MainWindow::openAnalysisPanel()
{
    if( !m_analysisPanel || !centralWidget() ) return;
    int topH, availH; componentPanelBand( topH, availH );
    m_analysisPanel->setAvailableGeometry( topH, availH );
    m_analysisPanel->setPanelShown( true );
    m_analysisPanel->raise();
}

void MainWindow::closeAnalysisPanel()
{
    if( m_analysisPanel ) m_analysisPanel->setPanelShown( false );
}

int MainWindow::canvasLeftInset() const
{
    int inset = 0;
    // Code drawer: while sliding in/out its right edge animates, so read the
    // live geometry (not just m_drawerOpen) to track it smoothly.
    if( m_editor && m_editor->isVisible() )
        inset = qMax( inset, m_editor->x() + m_editor->width() );
    // Component panel: full width when shown, ~0 when collapsed off-screen.
    if( m_componentPanel && !m_componentPanel->isHidden() )
        inset = qMax( inset, m_componentPanel->x() + m_componentPanel->width() );
    if( m_analysisPanel && !m_analysisPanel->isHidden() )
        inset = qMax( inset, m_analysisPanel->x() + m_analysisPanel->width() );
    return inset < 0 ? 0 : inset;
}

void MainWindow::updateCanvasInset()
{
    if( CircuitView::self() ) CircuitView::self()->setLeftInset( canvasLeftInset() );
    // Re-centre the sim card in the now-smaller visible canvas (keeps Start
    // clear of the drawer and its resize handle).
    layoutFloatingBars();
}

void MainWindow::resizeEvent( QResizeEvent* event )
{
    QMainWindow::resizeEvent( event );
    // Clamp the drawer so it never exceeds the central widget on small screens.
    int maxW = qMax( 320, centralWidget() ? centralWidget()->width() - 80 : m_drawerWidth );
    if( m_drawerWidth > maxW ) m_drawerWidth = maxW;
    layoutDrawer();
    layoutComponentPanel();
    layoutFloatingBars();
    updateCanvasInset();
    if( m_loadingOverlay && m_loadingOverlay->isVisible() )
        m_loadingOverlay->setGeometry( rect() );
}

void MainWindow::clearSearch()
{
    m_searchComponent->clear();
    searchChanged();
}

void MainWindow::searchChanged()
{
    // The component browser is now the ComponentPanel, which owns its own
    // search box. This legacy slot (and the hidden m_searchComponent it read)
    // is kept only so existing connections/references stay valid; it no longer
    // shows the old dropdown list.
}

QString MainWindow::getHelp( QString name, bool save )
{
    if( save && m_help.contains( name ) ) return m_help.value( name );

    QString help = tr("No help available");
    QString locale = loc();
    QString localeFolder = "";

    if( loc() != "en" ) {
        locale.prepend("_");
        localeFolder = locale + "/";
    }
    else locale = "";

    name = name.toLower().replace( " ", "" );

    QString                dfPath = getFilePath( name+locale, m_userDir+"help" );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name+locale, m_configDir.absoluteFilePath("help") );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name+locale, ":/help" );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name, m_userDir+"help" );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name, m_configDir.absoluteFilePath("help") );
    if( dfPath.isEmpty() ) dfPath = getFilePath( name, ":/help" );
    if( dfPath.isEmpty() ) return help;

    if( QFileInfo::exists( dfPath ) )
    {
        help.clear();
        QStringList lines = fileToStringList( dfPath, "MainWindow::getHelp" );
        for( QString line : lines )
        {
            if( line.startsWith("#include") )
            {
                QString file = line.remove("#include ");
                line = getHelp( file );
                help.append( line );
            }
            else help.append( line+"\n" );
        }
    }
    if( save ) m_help[name] = help;
    return help;
}

QString MainWindow::getFilePath( QString filename, QString directory )
{
    QDirIterator it( directory, QDirIterator::Subdirectories );
    while( it.hasNext() ) {
        it.next();
        QFileInfo fileInfo( it.filePath() );
        if( fileInfo.isFile() && fileInfo.baseName() == filename )
            return it.filePath();
    }
    return "";
}

void MainWindow::getUserPath()
{
    QString path = getDirDialog( tr("Select User data directory"), m_userDir );

    setUserPath( path );
}

void MainWindow::setUserPath( QString path )
{
    if( !QFileInfo::exists( path ) ) return;
    m_settings->setValue("120userPath", path);
    m_userDir = path;
}

QString MainWindow::getTempPath( QString file )
{
    return m_tempDir.absoluteFilePath( file );
}

QString MainWindow::getConfigPath( QString file )
{
    return m_configDir.absoluteFilePath( file );
}

QString MainWindow::getUserFilePath( QString file )
{
    if( m_userDir.isEmpty() ) return "";
    return QDir( m_userDir ).absoluteFilePath( file );
}

QString MainWindow::getDataFilePath( QString file )
{
    QString path = getUserFilePath( file );           // File in user data folder

    if( path.isEmpty() || !QFileInfo::exists( path ) )
        path = getConfigPath("data/"+file );          // File in Config data folder

    // Data shipped WITH the application. On WASM this is the --preload-file
    // package, mounted at /data (applicationDirPath() is "/"); on desktop it is
    // the usual <appdir>/data layout.
    //
    // This candidate was missing, and its absence made every shipped data file
    // unreachable in the WASM build: the package really is at /data, but none of
    // the paths above resolve there, so getModels() and friends silently fell
    // back to their hardcoded defaults. The diode part library (1N5711, 1N34)
    // never appeared in the Model dropdown for that reason alone.
    if( path.isEmpty() || !QFileInfo::exists( path ) )
        // QDir::absoluteFilePath, not string concatenation: applicationDirPath()
        // is "/" on WASM, so "+/data/" would build "//data/<file>" and leave the
        // fix depending on how MEMFS resolves a doubled separator.
        path = QDir( QCoreApplication::applicationDirPath() ).absoluteFilePath( "data/"+file );

    if( path.isEmpty() || !QFileInfo::exists( path ) )
        path = ":/"+file;                             // File in SimulIDE resources

    if( path.isEmpty() || !QFileInfo::exists( path ) ) return "";

    return path;
}

QString MainWindow::getCircFilePath( QString file )
{
    if( !Circuit::self() ) return "";

    QString circPath = Circuit::self()->getFilePath();
    if( circPath.isEmpty() ) return "";

    QDir circuitDir = QFileInfo( circPath ).absoluteDir();
    QString path = circuitDir.absoluteFilePath( file );    // Search in Circuit folder
    if( !QFileInfo::exists( path ) )
        path = circuitDir.absoluteFilePath("data/"+file ); // Search in Circuit/data folder

    if( !QFileInfo::exists( path ) ) return "";

    return path;
}

QSettings* MainWindow::settings() { return m_settings; }

QSettings* MainWindow::compSettings() { return m_compSettings; }

#include "moc_mainwindow.cpp"
