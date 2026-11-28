/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <QDomDocument>
#include <QSettings>
#include <QTimer>
#include <QComboBox>

#include "editorwindow.h"
#include "circuitwidget.h"
#include "circuit.h"
#include "mainwindow.h"
#include "mcu.h"
#include "simulator.h"
#include "codeeditor.h"
#include "compiler.h"
#include "utils.h"

#include "gcbdebugger.h"
#include "inodebugger.h"
#include "avrgccdebugger.h"
#include "genericavrdebugger.h"
#include "xc8debugger.h"
#include "sdccdebugger.h"
#include "asdebugger.h"


EditorWindow* EditorWindow::m_pSelf = nullptr;

EditorWindow::EditorWindow( QWidget* parent )
            : EditorWidget( parent )
{
    m_pSelf = this;

    m_debugDoc = nullptr;
    m_debugger = nullptr;

    m_state    = DBG_STOPPED;
    m_stepOver = false;

    readSettings();
    loadCompilers();
}
EditorWindow::~EditorWindow(){}

void EditorWindow::updateStep()
{
    if( !m_updateScreen ) return;
    m_updateScreen = false;

    QString debugFile = m_debugLine.file;
    int     debugLine = m_debugLine.lineNumber;

    uint64_t cycle = eMcu::self()->cycle();
    double time    = Simulator::self()->circTime()/1e6;

    QString lineStr = QString::number( debugLine );
    while( lineStr.length() < 6 ) lineStr.append(" ");

    QString cycleStr = QString::number( cycle-m_lastCycle );
    while( cycleStr.length() < 15 ) cycleStr.append(" ");

    m_outPane.appendLine( tr("Line ")+lineStr
                        + tr("Clock Cycles: ")+cycleStr
                        + tr("Time us: ")+QString::number( time-m_lastTime ));
    m_lastCycle = cycle;
    m_lastTime = time;

    CodeEditor* ce = getCodeEditor();
    if( m_debugFile != debugFile  )    // Debugger jumping to another file
    {
        m_debugFile = debugFile;
        loadFile( debugFile );
        ce->setDebugLine( 0 );
        ce = getCodeEditor();
        // Debug sources (libraries in build/src/libraries/, or libraries+core
        // in build/debugsrc/) are shipped only for debugging and aren't part of
        // the user's editable project — open them read-only when we step in.
        if( ce && ( debugFile.contains( "/build/src/libraries/" )
                 || debugFile.contains( "/build/debugsrc/" ) ) )
            ce->setReadOnly( true );
    }

    ce->setDebugLine( debugLine );
    ce->updateScreen();
}

bool EditorWindow::upload()
{
    return uploadFirmware( false );
}

bool EditorWindow::uploadFirmware( bool debug )
{
    CodeEditor* ce = getCodeEditor();
    if( !ce ) return false;

#ifdef __EMSCRIPTEN__
    // remoteCompile() is async on WASM (no QEventLoop — that crashes
    // ASYNCIFY). Calling upload() here would read /tmp/<name>.hex BEFORE
    // the new hex is written. Set the upload-chain flag instead; the
    // build-finished lambda calls upload() once the fresh hex lands.
    if( BaseDebugger* dbg = ce->getCompiler() ) dbg->setUploadAfterBuild( true );
    ce->compile( debug );
    return true; // dispatched; result reported via output pane + MCU load
#else
    bool ok = ce->compile( debug );
    if( ok ) ok = ce->getCompiler()->upload();
    return ok;
#endif
}

// ---- Start-Simulation orchestration ---------------------------------------
// The Start button compiles+uploads every CODE-mode MCU before running. HEX-mode
// MCUs keep their user-loaded hex. Per-MCU mode + build progress are tracked on
// the existing editor registry (m_mcuMap / McuInfo) — no parallel lists.

void EditorWindow::compileUploadRun()
{
    // Reset build flags and (re)load HEX MCUs' firmware so a user's hex is in
    // flash regardless of the MCU's Auto_Load setting. Mark CODE MCUs pending.
    bool anyPending = false;
    for( const QString& uid : m_mcuMap.keys() )
    {
        m_mcuMap[uid].buildPending = false;
        Mcu* mcu = Circuit::self() ? Circuit::self()->mcuByUid( uid ) : nullptr;
        if( !mcu ) continue;

        if( mcu->hexMode() ) mcu->reloadFirmware();   // user hex: no compile
        else { m_mcuMap[uid].buildPending = true; anyPending = true; } // code
    }

    if( !anyPending )   // No MCU, or every MCU is HEX: start as usual.
    {
        if( !Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOn();
        return;
    }
    buildNextInQueue();
}

void EditorWindow::buildNextInQueue()
{
    // Find the next CODE MCU still pending a build.
    QString uid;
    for( const QString& key : m_mcuMap.keys() )
        if( m_mcuMap[key].buildPending ){ uid = key; break; }

    if( uid.isEmpty() )   // All CODE MCUs built: start the simulation.
    {
        if( !Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOn();
        return;
    }

    selectMcu( uid );   // switch editor + make this the main MCU (Mcu::self())

    CodeEditor* ce = getCodeEditor();
    if( !ce ){ onMcuBuilt( false ); return; }

#ifdef __EMSCRIPTEN__
    // Async: the build-finished lambda calls onMcuBuilt() once done.
    if( ce->getCompiler() ) ce->getCompiler()->setNotifyEditorOnBuild( true );
    uploadFirmware( false );
#else
    uploadFirmware( false );   // synchronous compile+upload
    onMcuBuilt( ce->getCompiler() && ce->getCompiler()->firmwareLoaded() );
#endif
}

void EditorWindow::onMcuBuilt( bool firmwareLoaded )
{
    if( !firmwareLoaded )   // Abort the whole Start: leave the sim Off.
    {
        for( const QString& key : m_mcuMap.keys() ) m_mcuMap[key].buildPending = false;
        m_outPane.appendLine( "\n"+tr("Build failed: Simulation not started")+"\n" );
        if( CircuitWidget::self() ) CircuitWidget::self()->setMsg( " "+tr("Compilation Error")+" ", 2 );
        return;
    }
    if( m_mcuMap.contains( m_currentMcu ) ) m_mcuMap[m_currentMcu].buildPending = false;
    buildNextInQueue();
}

void EditorWindow::debug()
{
    // Debug needs compilable source, so never target a HEX-mode MCU — its
    // "file" is an uploaded firmware dump with no compiler (after opening a
    // project the hex viewer tab can be the active one, and initDebbuger()
    // compiles whatever editor is current). Target the currently selected
    // MCU if it's in CODE mode; otherwise fall back to the first CODE-mode
    // MCU in the dropdown; with no CODE-mode MCU there is nothing to debug.
    auto codeMode = []( const QString& uid )->bool {
        Mcu* mcu = Circuit::self() ? Circuit::self()->mcuByUid( uid ) : nullptr;
        return mcu && !mcu->hexMode();
    };
    QString target;
    if( !m_currentMcu.isEmpty() && codeMode( m_currentMcu ) ) target = m_currentMcu;
    else for( int i=0; i<m_mcuCombo->count(); ++i )
    {
        const QString uid = m_mcuCombo->itemData( i ).toString();
        if( codeMode( uid ) ){ target = uid; break; }
    }

    m_outPane.appendLine( "-------------------------------------------------------\n" );
    if( target.isEmpty() )
    {
        m_outPane.appendLine( tr("Cannot start Debugger: no CODE-mode MCU in the circuit.")+"\n"
                             +tr("HEX firmware has no source to debug.")+"\n" );
        return;
    }
    if( target != m_currentMcu ) selectMcu( target ); // focus its files + make it the main MCU
    showCodeTab(); // active tab must be the source file, not a hex viewer

    m_outPane.appendLine( tr("Starting Debbuger...")+"\n" );
    initDebbuger();
}

void EditorWindow::run()
{
    if( m_state == DBG_STOPPED ) return;
    setStepActs( false );
    m_state = DBG_RUNNING;
    m_debugger->run();
    CircuitWidget::self()->resumeDebug();
}

void EditorWindow::step()
{
    stepDebug( false );
}

void EditorWindow::stepOver()
{
    stepDebug( true );
}

void EditorWindow::stepOut()
{
    if( m_state == DBG_RUNNING ) return;

    m_debugger->stepOut();          // run until the current function returns
    setStepActs( false );
    m_state = DBG_STEPING;
    CircuitWidget::self()->resumeDebug();
}

void EditorWindow:: pause()
{
    if( m_state < DBG_STEPING ) return;
    CircuitWidget::self()->pauseDebug();

    m_resume = m_state;
    m_state  = DBG_PAUSED;

    m_debugger->pause();

    setStepActs( true );
}

void EditorWindow::reset()
{
    m_lastCycle = 0;
    m_lastTime = 0;
    m_state = DBG_PAUSED;
    CircuitWidget::self()->powerCircDebug();

    m_debugDoc->setDebugLine( 1 );
    m_debugDoc->updateScreen();
}

void EditorWindow::stop()
{
    stopDebbuger();
    m_outPane.appendLine( "\n"+tr("Debugger Stopped ")+"\n" );
    m_debuggerToolBar->setVisible( false );
    m_compileToolBar->setVisible( true );
// #ifndef HIDE_SOME_ACTIONS
    m_editorToolBar->setVisible( true);
// #endif

    // Close the read-only debug-source tabs that step-into opened, and
    // re-activate the sketch. Done here (after the debugger toolbar is hidden)
    // so closeTab's "stop() if debugging" guard doesn't re-enter. Without this,
    // a leftover library/core tab stays the current document and a debug restart
    // would treat it as the main file (stepping from the top of that .cpp).
    for( const QString& file : m_fileList.keys() )
        if( file.contains( "/build/src/libraries/" )
         || file.contains( "/build/debugsrc/" ) ) closeFileTab( file );

    if( m_debugDoc && m_fileList.values().contains( m_debugDoc ) )
        m_docWidget->setCurrentWidget( m_debugDoc );
}

void EditorWindow::initDebbuger()
{
    m_debugDoc = nullptr;
    m_debugger = nullptr;
    m_state = DBG_STOPPED;

    bool ok = uploadFirmware( true );

    if( ok )  // OK: Start Debugging
    {
        m_debugDoc  = getCodeEditor();
        m_debugFile = m_debugDoc->getFile();
        m_debugger  = m_debugDoc->getCompiler();
        m_debugDoc->startDebug();

        stepOverAct->setVisible( true /*m_stepOver*/ );
        stepOutAct->setVisible( true );
        eMcu::self()->setDebugging( true );
        reset();

        // Surface the MCU monitor automatically so registers/RAM are visible
        // as soon as debugging starts; dock it to the bottom-right corner.
        //if( Mcu::self() ) Mcu::self()->openMcuMonitor( true );

        m_outPane.appendLine("\n"+tr("Debugger Started")+"\n");
// #ifndef HIDE_SOME_ACTIONS
        m_editorToolBar->setVisible( false );
// #endif
        m_compileToolBar->setVisible( false );
        m_debuggerToolBar->setVisible( false );
        if( CircuitWidget::self() )
            CircuitWidget::self()->setDebugMode( true );

        runAct->setEnabled( true );
        stepOverAct->setEnabled( true );
        stepAct->setEnabled( true );
        stepOutAct->setEnabled( true );
        resetAct->setEnabled( true );
        pauseAct->setEnabled( false );

        Simulator::self()->addToUpdateList( this );
    }else{
        m_outPane.appendLine( "\n"+tr("Error Starting Debugger")+"\n" );
        stopDebbuger();
    }
}

void EditorWindow::stepDebug( bool over )
{
    if( m_state == DBG_RUNNING ) return;

    if( m_debugger->stepFromLine( over ) )
    {
        setStepActs( false );
        m_state = DBG_STEPING;
        CircuitWidget::self()->resumeDebug();
    }
}

void EditorWindow::lineReached( codeLine_t line ) // Processor reached PC related to source line
{
    if( m_state == DBG_RUNNING ) // Check if there is a breakpoint
    {
        if( m_fileList.contains( line.file ) )
        {
            CodeEditor* ce = (CodeEditor*)m_fileList.value( line.file );
            if( ce && !ce->getBreakPoints()->contains( line.lineNumber ) ) return;
        }
        else return;
    }
    pause();
}

void EditorWindow::pauseAt( codeLine_t line )
{
    m_debugLine = line;
    m_updateScreen = true;
}

void EditorWindow::stopDebbuger()
{
    if( m_state > DBG_STOPPED )
    {
        CircuitWidget::self()->powerCircOff();
        if( CircuitWidget::self() )
            CircuitWidget::self()->setDebugMode( false );
        if( eMcu::self() ) eMcu::self()->setDebugging( false );

        m_state = DBG_STOPPED;
        // Only touch the debug document if it's still a live, registered editor.
        // If its tab was closed during the session the widget is gone, and
        // calling stopDebug() on the dangling pointer crashes (OOB in setReadOnly).
        if( m_debugDoc && m_fileList.values().contains( m_debugDoc ) )
            m_debugDoc->stopDebug();

        Simulator::self()->remFromUpdateList( this );

        // powerCircOff() above repaints while m_state is still a debug state, so
        // refresh again now that debugging is fully stopped — this hides the MCU
        // corner monitor icon (gated on debugStarted()). Components are cached
        // (DeviceCoordinateCache), so invalidate each item's cache with update()
        // — a scene update alone would redraw them from a stale pixmap.
        if( Circuit::self() )
            for( Component* comp : *Circuit::self()->compList() ) comp->update();
    }
    m_debugger = nullptr;
}

BaseDebugger* EditorWindow::createDebugger( QString name, CodeEditor* ce, QString code )
{
    BaseDebugger* debugger = nullptr;
    QString type = m_compilers.value( name ).type;
    QString file = m_compilers.value( name ).file;
    if( type.isEmpty() )
    {
        type = m_assemblers.value( name ).type;
        file = m_assemblers.value( name ).file;
    }
    if     ( type == "arduino")    debugger = new InoDebugger        ( ce, &m_outPane );
    else if( type == "avrgcc" )    debugger = new AvrGccDebugger     ( ce, &m_outPane );
    else if( type == "genericavr" )debugger = new GenericAvrDebugger ( ce, &m_outPane );
    else if( type == "xc8" )       debugger = new Xc8Debugger        ( ce, &m_outPane );
    else if( type == "sdcc" )      debugger = new SdccDebugger       ( ce, &m_outPane );
    else if( type == "gcbasic" )   debugger = new GcbDebugger        ( ce, &m_outPane );
    else if( type == "ascript" )   debugger = new asDebugger         ( ce, &m_outPane );
    else{
        debugger = new BaseDebugger( ce, &m_outPane );
        if( name != "None" ) code = type.right( 2 );
        debugger->setLstType( code.right( 1 ).toInt() );
        debugger->setLangLevel( code.left( 1 ).toInt() );
    }
    if( name != "None" ) debugger->loadCompiler( file );
    return debugger;
}

void EditorWindow::loadCompilers()
{
    m_compilers.insert("Arduino", {":/arduino.xml", "arduino"} );
    m_compilers.insert("AScript", {":/angelscript.xml", "ascript"} );
    // Generic: no local toolchain. Used for non-Arduino MCU drops so .cpp
    // files have a build target — actual compile is performed server-side.
    m_compilers.insert("Generic", {":/generic.xml", "generic"} );
    // Generic-AVR: same remote-compile path as Generic, but attaches the
    // AvrGccDebugger-derived GenericAvrDebugger so DWARF stepping works for
    // ATtiny/ATmega .c/.cpp drops.
    m_compilers.insert("Generic-AVR", {":/generic-avr.xml", "genericavr"} );
    m_compilers.insert("XC8", {":/xc8.xml", "xc8"} );
    // SDCC: no local toolchain either. Used for MCS-51 (8051) drops;
    // remoteCompile routes to /esm-api/mcs51/compile and SdccDebugger maps
    // lines from the returned .lst/.map.
    m_compilers.insert("SDCC", {":/sdcc.xml", "sdcc"} );

    // User compiler data
    QString compilsPath = MainWindow::self()->getUserFilePath("codeeditor/compilers");
    loadCompilerSet( compilsPath, &m_compilers );
    compilsPath = MainWindow::self()->getUserFilePath("codeeditor/compilers/compilers");
    loadCompilerSet( compilsPath, &m_compilers );
    compilsPath = MainWindow::self()->getUserFilePath("codeeditor/compilers/assemblers");
    loadCompilerSet( compilsPath, &m_assemblers );

    // Embeed compiler data
    compilsPath = MainWindow::self()->getConfigPath("data/codeeditor/compilers/compilers");
    loadCompilerSet( compilsPath, &m_compilers );
    compilsPath = MainWindow::self()->getConfigPath("data/codeeditor/compilers/assemblers");
    loadCompilerSet( compilsPath, &m_assemblers );
}

void EditorWindow::loadCompilerSet( QString compilsPath, QMap<QString, compilData_t>* compList )
{
    if( compilsPath.isEmpty() ) return;

    QDir compilsDir = QDir( compilsPath );
    if( !compilsDir.exists() ) return;

    compilsDir.setNameFilters( QStringList( "*.xml" ) );

    QStringList xmlList = compilsDir.entryList( QDir::Files, QDir::Name );
    if( xmlList.isEmpty() ) return;                  // No compilers to load
    qDebug() <<"\n"<<tr("    Loading Compilers at:")<<"\n"<<compilsPath<<"\n";

    for( QString compilFile : xmlList )
    {
        QString compilFilePath = compilsDir.absoluteFilePath( compilFile );
        if( !compilFilePath.isEmpty( ))
        {
            QDomDocument domDoc = fileToDomDoc( compilFilePath, "EditorWindow::loadCompilers");
            if( domDoc.isNull() ) continue;

            QDomElement el = domDoc.documentElement();
            if( (el.tagName() == "compiler")
              && el.hasAttribute( "name" )
              && el.hasAttribute( "type" )  )
            {
                QString compiler = el.attribute( "name" ) ;
                if( compList->contains( compiler ) ) continue;

                compilData_t compilData;
                compilData.file = compilFilePath;
                compilData.type = el.attribute( "type" ) ;

                compList->insert( compiler, compilData );
                qDebug() << tr("        Found Compiler: ") << compiler;
            }
            else qDebug() << tr("Error Loading Compiler at:") <<"\n" << compilFilePath <<"\n";
}   }   }

#include  "moc_editorwindow.cpp"
