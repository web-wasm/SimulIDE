/***************************************************************************
 *   Copyright (C) 2021 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QRegularExpression>
#include <QDomDocument>
#include <QFileDialog>
#include <QSettings>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

#ifdef __EMSCRIPTEN__
#include <QFile>
#include <QDirIterator>
#include <QPointer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMetaObject>
#include <QSet>
#include <QCryptographicHash>
#include <QVector>
#include <algorithm>
#include <emscripten/fetch.h>
#include <emscripten/val.h>
#include <string.h>
using emscripten::val;
#endif

#include "compiler.h"
#include "mcu.h"
#include "simulator.h"
#include "editorwindow.h"
#include "circuitwidget.h"
#ifdef __EMSCRIPTEN__
#include "jsbridge.h"
#endif
#include "outpaneltext.h"
#include "propdialog.h"
#include "mainwindow.h"
#include "utils.h"

#include "stringprop.h"
#ifdef __EMSCRIPTEN__
#include "qzipreader.h"
#endif

Compiler::Compiler( CodeEditor* editor, OutPanelText* outPane )
        : QObject( editor )
        , CompBase( "Compiler", "" )
#ifndef __EMSCRIPTEN__
        , m_compProcess( this )
#endif
{
    m_editor = editor;
    m_outPane = outPane;

    m_file     = editor->getFile();
    m_fileDir  = getFileDir( m_file );
    m_fileExt  = getFileExt( m_file );
    m_fileName = getBareName( m_file );
    m_firmware = "";
    m_buildPath = m_fileDir;
    m_fileProps = false;

    clearCompiler();

    addPropGroup( { "Hidden", {
        new StrProp<Compiler>("itemtype","" ,""
                             , this, &Compiler::itemType, &Compiler::setItemType ),

        new StrProp<Compiler>("compilertype","" ,""
                             , this, &Compiler::compName, &Compiler::setCompName ),
    }, groupHidden} );

    addPropGroup( { tr("Compiler Settings"), {
        new ComProperty("", tr("For this compiler type:"),"","",0),

        new StrProp<Compiler>("ToolPath", tr("Tool Path"),""
                             , this, &Compiler::toolPath, &Compiler::setToolPath, 0,"path"),
    }, 0} );
}
Compiler::~Compiler(){}

void Compiler::clearCompiler()
{
    m_toolPath.clear();
    m_command.clear();
    m_arguments.clear();
    m_argsDebug.clear();
    m_compilerType.clear();
}

QString Compiler::replaceData( QString str )
{
    QString filePath  = addQuotes( m_file );
    QString inclPath  = addQuotes( m_inclPath );
    QString buildPath = addQuotes( m_buildPath );

    str = str.replace( "$filePath" , filePath )
             .replace( "$fileDir"  , m_fileDir )
             .replace( "$fileName" , m_fileName )
             .replace( "$fileExt"  , m_fileExt )
             .replace( "$inclPath" , inclPath )
             .replace( "$buildPath", buildPath )
             .replace( "$extraArgs", m_extraArgs );
    return str;
}

void Compiler::loadCompiler( QString file )
{
    clearCompiler();
    if( file.isEmpty() ) return;

    QDomDocument domDoc = fileToDomDoc( file, "Compiler::loadCompiler" );
    if( domDoc.isNull() )
    {
        m_outPane->appendLine( "ERROR: Compiler file not valid:\n"+file+"\n" );
        return;
    }
    QDomElement compiler = domDoc.documentElement();

    m_uploadHex = compiler.attribute( "uploadhex" ) != "false";
    QString inclPath = "";

    m_compName = compiler.attribute( "name" );
    m_id = m_compName;

    m_compilerType = compiler.attribute( "type" );

    if( compiler.hasAttribute("syntax") ) m_editor->setSyntaxFile( compiler.attribute( "syntax" )+".syntax" );
    if( compiler.hasAttribute("buildPath") )
    {
        QString path = replaceData( compiler.attribute( "buildPath" ) );
        QDir buildDir= QFileInfo( m_file ).absoluteDir();
        if( !buildDir.cd( path ) )
        {
            buildDir.mkpath( m_fileDir+QDir::separator()+path); // Create build Dir
            buildDir.cd( path );
        }
        m_buildPath = buildDir.absolutePath()+QDir::separator();
    }
    if( compiler.hasAttribute("inclPath") ) inclPath = compiler.attribute( "inclPath" );
    if( !inclPath.isEmpty() ) m_inclPath = inclPath;

    QDomNode node = compiler.firstChild();
    while( !node.isNull() )
    {
        QDomElement step = node.toElement();
        if( step.tagName() == "step")
        {
            QString args;
            QString command   = step.attribute("command");
            QString arguments = step.attribute("arguments");
            QString argsDebug = step.attribute("argsDebug");
            if( argsDebug.isEmpty() ) args = argsDebug = arguments ;
            else args = arguments + argsDebug;

            if( args.contains("$inclPath") )
            {
                addProperty( tr("Compiler Settings"),
                new StrProp<Compiler> ("InclPath", tr("Include Path"),"", this
                                       , &Compiler::includePath, &Compiler::setIncludePath, 0) );
            }
            if( args.contains("$extraArgs") )
            {
                addFilePropHead();
                addProperty( tr("Compiler Settings"),
                new StrProp<Compiler> ("extraArgs", tr("Extra build arguments"),"", this
                                       , &Compiler::extraArgs, &Compiler::setextraArgs, 0) );
            }
            if( args.contains("$device") )
            {
                addFilePropHead();
                addProperty( tr("Compiler Settings"),
                new StrProp<Compiler>("Device"  , tr("Device")  ,"", this
                                      , &Compiler::device,   &Compiler::setDevice, 0 ) );
            }
            if( args.contains("$family") )
            {
                addFilePropHead();
                addProperty( tr("Compiler Settings"),
                new StrProp<Compiler>("Family"  , tr("Family")  ,""
                                      , this, &Compiler::family,   &Compiler::setFamily, 0 ) );
            }
            m_command.append( command );
            m_arguments.append( arguments );
            m_argsDebug.append( argsDebug );
        }
        node = node.nextSibling();
    }
    readSettings();
    //m_outPane->appendLine( "-------------------------------------------------------" );
    m_outPane->appendLine( m_compName+tr(" Compiler successfully loaded.\n") );
}

void Compiler::addFilePropHead()
{
    if( m_fileProps ) return;
    m_fileProps = true;

    addProperty( tr("Compiler Settings"),
    new ComProperty("", "separator","","",0) );

    addProperty( tr("Compiler Settings"),
    new ComProperty("", tr("For this file:"),"","",0) );
}

int Compiler::compile( bool debug )
{
    if     ( m_compName == "None" ) m_outPane->appendLine( tr("     No Compiler Defined") );
    else if( m_command.isEmpty() )  m_outPane->appendLine( tr("     No command Defined") );

    int error = 0;
    QApplication::setOverrideCursor( Qt::WaitCursor );

    m_fileList.clear();
    preProcess();

    for( int i=0; i<m_command.size(); ++i )
    {
        QString command = m_toolPath + m_command.at(i);
        if( !checkCommand( command ) )
        {
            m_outPane->appendLine( "ERROR: "+command );
            toolChainNotFound();
            error = -1;
            break;
        }
        command = addQuotes( command );

        QString arguments = debug ? m_argsDebug.at(i) : m_arguments.at(i);
        arguments = replaceData( arguments );

        if( arguments.contains("$family") )
        {
            if( m_family.isEmpty() )
            {
                m_outPane->appendLine( tr("     ERROR: Family not defined") );
                error = -1;
                break;
            }
            else arguments = arguments.replace( "$family", m_family );
        }
        if( arguments.contains("$device") )
        {
            if( m_device.isEmpty() )
            {
                m_outPane->appendLine( tr("     ERROR: Device not defined") );
                error = -1;
                break;
            }
            else arguments = arguments.replace( "$device", m_device );
        }
        error = runBuildStep( command + arguments );
        if( error > 0 ) break;
    }
    if( error == 0 ) compiled( m_buildPath+m_fileName+".hex" );

    QApplication::restoreOverrideCursor();
    return error;
}

#ifdef __EMSCRIPTEN__

// Fetch context kept alive across the async call. emscripten_fetch holds
// pointers to requestData/requestHeaders for the duration of the call,
// so the request body must outlive the synchronous emscripten_fetch()
// invocation; we own it here. QPointer<Compiler> auto-nullifies if the
// editor (and thus this Compiler) is destroyed mid-flight, so the
// callbacks won't dereference a dangling pointer.
namespace {
struct CompileFetchCtx {
    QPointer<Compiler> compiler;
    QByteArray         requestBody;
    QString            tmpHex;
    QString            tmpZippedBuild;
};

static void compileFetchDispatch( emscripten_fetch_t* f, bool isError )
{
    auto* ctx = static_cast<CompileFetchCtx*>( f->userData );

    QString err;
    if( isError ){
        err = QString( "HTTP %1 %2" )
                  .arg( f->status )
                  .arg( QString::fromUtf8( f->statusText ) );
    }
    QByteArray body;
    if( f->data && f->numBytes > 0 ){
        body = QByteArray( f->data, static_cast<int>(f->numBytes) );
    }

    QPointer<Compiler> guard = ctx->compiler;
    QString tmpHex = ctx->tmpHex;
    QString tmpZippedBuild = ctx->tmpZippedBuild;


    emscripten_fetch_close( f );
    delete ctx;

    if( !guard ) return;

    // Marshal the response onto the Qt main thread. The callbacks fire
    // from emscripten's main loop already, but the queued invocation is
    // safe under both pthread / non-pthread fetch configurations and
    // auto-cancels if the Compiler is destroyed before delivery.
    QMetaObject::invokeMethod( guard.data(),
        [guard, body, err, tmpHex, tmpZippedBuild](){
            if( guard ) guard->handleRemoteBuildResponse( body, err, tmpHex, tmpZippedBuild );
        }, Qt::QueuedConnection );
}

static void onCompileFetchSuccess( emscripten_fetch_t* f )
{
    compileFetchDispatch( f, false );
}

static void onCompileFetchError( emscripten_fetch_t* f )
{
    compileFetchDispatch( f, true );
}
} // namespace

// Fully async remote build via emscripten_fetch.
//
// Why not QNetworkAccessManager? Qt 5.15 + ASYNCIFY uses internal
// emscripten_sleep() loops to wait on the XHR; the WASM stack is held
// suspended and the QNetworkReply::finished signal never delivers — even
// when the HTTP 200 response is already in browser memory. Symptom is a
// frozen UI for the timeout duration ending in an exit error.
// emscripten_fetch is truly callback-driven and avoids the trap.
//
// Return codes:
//   0  : request dispatched (or already in flight; benign no-op)
//   -1 : pre-flight failure (no compiler, empty buffer)
int Compiler::remoteCompile( bool debug )
{
    if( m_remoteBusy ){
        m_outPane->appendLine( "Build already in progress, ignoring duplicate request." );
        return 0;
    }

    // Preserve the caller's intent (Debug session vs plain Run) before we
    // override the build flag below. It decides, further down, whether the
    // incremental-build cache may be consulted at all: a Debug session always
    // bypasses the cache and forces a fresh remote compile, so the server
    // re-ships the DWARF .elf and the debug sources every time Debug is pressed
    // (this is the requested "debug always recompiles" behaviour). A plain
    // Run/Start is free to reuse a cached build.
    const bool wantDebugSession = debug;

    // Always build with debugging enabled (server-side -g), regardless of how
    // we were invoked (Run, Debug, plain upload or the Start queue). Debugging
    // is a first-class feature: the user can press Debug at any moment after a
    // Run, and the step-into / variables / disassembly views all need the
    // DWARF-annotated .elf plus the server-shipped debug sources. Two practical
    // consequences make forcing this the production-correct choice:
    //   * A "Run" firmware compiled without debug info would force a second,
    //     different compile the instant the user starts debugging.
    //   * `debug` is part of the build hash below, so allowing it to vary would
    //     split the incremental-build cache into debug / non-debug entries that
    //     evict each other on every Run<->Debug toggle (this is a big part of
    //     why caching appeared "broken" in the multi-MCU Start flow).
    // One firmware, one cache entry, always debuggable.
    debug = true;

    if( m_compName == "None" ){
        m_outPane->appendLine( tr("     No Compiler Defined") );
        return -1;
    }

    QByteArray source = m_editor->toPlainText().toUtf8();
    if( source.isEmpty() ){
        m_outPane->appendLine( "ERROR: editor buffer is empty" );
        return -1;
    }

    // Server contract:
    //   request:  { sketch, board, mcu, family, extra_args, debug, filename }
    //   response: { hex: "<intel-hex text>", stderr: "<verbose log>" }
    // Live MCU clock so the server can pass -DF_CPU=<hz> to avr-gcc.
    // Without this, the firmware uses the board's default F_CPU (Uno =
    // 16 MHz) and any UART/timer/delay code targeting a different
    // simulated clock runs at the wrong rate (e.g. Serial garbage when
    // the user dials the chip down to 8 MHz). Mcu::uiFreq() already
    // returns the value in Hz; the property's "MHz" suffix is just a
    // display label, not a unit conversion.
    qint64 fCpuHz = 0;
    if( Mcu* mcu = Mcu::self() ){
        const double hz = mcu->uiFreq();
        if( hz > 0 ) fCpuHz = static_cast<qint64>( hz );
    }

    // Companion source/header files in the same directory as the open
    // file. Sent so multi-file projects (e.g. main.cpp + utils.h +
    // helpers.cpp) compile correctly: arduino-cli picks up siblings in a
    // sketch folder automatically; the bare-metal avr-gcc path links all
    // .c/.cpp sources together server-side. The main file is sent via
    // the "sketch" field above and skipped here to avoid duplication.
    //
    // On WASM the editor's buffer can be ahead of MEMFS (the user typed
    // into a tab but never invoked Save), so we prefer each open tab's
    // live toPlainText() over the on-disk content and only fall back to
    // a disk read for files that aren't currently open in a tab.
    QJsonArray companionFiles;
    const QString mainFileName = m_fileName + m_fileExt;
    const QString fileDirAbs   = QDir( m_fileDir ).absolutePath();
    const QStringList allowedExts = {"ino","c","cpp","cc","h","hpp"};

    QSet<QString> capturedNames;

    if( EditorWindow* ew = EditorWindow::self() ){
        for( CodeEditor* ce : ew->openEditors() ){
            if( !ce ) continue;
            const QString openPath = ce->getFile();
            if( openPath.isEmpty() ) continue;
            const QFileInfo ofi( openPath );
            if( QDir( ofi.absolutePath() ).absolutePath() != fileDirAbs ) continue;
            const QString name = ofi.fileName();
            if( name == mainFileName ) continue;
            if( !allowedExts.contains( ofi.suffix().toLower() ) ) continue;
            QJsonObject obj;
            obj["path"]    = name;
            obj["content"] = ce->toPlainText();
            companionFiles.append( obj );
            capturedNames.insert( name );
        }
    }

    {
        QDir srcDir( m_fileDir );
        const QStringList filters = {
            "*.ino", "*.c", "*.cpp", "*.cc", "*.h", "*.hpp"
        };
        const auto entries = srcDir.entryInfoList( filters,
                                                   QDir::Files | QDir::NoSymLinks,
                                                   QDir::Name );
        for( const QFileInfo& fi : entries ){
            const QString name = fi.fileName();
            if( name == mainFileName ) continue;
            if( capturedNames.contains( name ) ) continue; // live buffer wins
            QFile f( fi.absoluteFilePath() );
            if( !f.open( QIODevice::ReadOnly | QIODevice::Text ) ) continue;
            QJsonObject obj;
            obj["path"]    = name;
            obj["content"] = QString::fromUtf8( f.readAll() );
            companionFiles.append( obj );
            f.close();
        }
    }

    // Sort companion files by path: openEditors() iterates a QHash (arbitrary
    // order), so without this the same set of files could serialise differently
    // between builds and defeat the unchanged-source cache below. Sort via a
    // plain vector (QJsonArray's in-place iterators are proxy refs).
    {
        QVector<QJsonObject> objs;
        objs.reserve( companionFiles.size() );
        for( const QJsonValue& v : companionFiles ) objs.append( v.toObject() );
        std::sort( objs.begin(), objs.end(),
            []( const QJsonObject& a, const QJsonObject& b ){
                return a.value("path").toString() < b.value("path").toString();
            });
        companionFiles = QJsonArray();
        for( const QJsonObject& o : objs ) companionFiles.append( o );
    }

    QJsonObject reqObj;
    reqObj["sketch"]     = QString::fromUtf8( source );
    reqObj["board"]      = m_boardName;
    reqObj["mcu"]        = m_device;
    reqObj["family"]     = m_family;
    reqObj["f_cpu"]      = fCpuHz;
    reqObj["extra_args"] = m_extraArgs;
    reqObj["debug"]      = debug;
    reqObj["filename"]   = mainFileName;
    reqObj["files"]      = companionFiles;
    // Which step-into sources the server should bundle:
    //   "srconly"     - only the sketch .ino/src files (no library, no core)
    //   "withlibrary" - sketch + the libraries it includes (no core)
    //   "all"         - everything (libraries + Arduino core + variants)
    // Configurable via Debug/sourceScope; defaults to withlibrary to keep the
    // build zip small while still allowing step-into for the user's libraries.
    QString scope = MainWindow::self()->settings()
                        ->value( "Debug/sourceScope", "withlibrary" ).toString();
    reqObj["debug_sources"] = scope;
    QByteArray body = QJsonDocument( reqObj ).toJson( QJsonDocument::Compact );

    // Incremental build: the request body captures every input that affects the
    // firmware (all source/companion files plus board, mcu, family, f_cpu,
    // extra_args, debug and debug_sources). If it hashes the same as the last
    // successful build and that build's artifacts are still on disk, skip the
    // network compile entirely and reuse the cached firmware — this is the
    // common Start case where the user re-runs without touching the code.
    const QString buildHash = QString::fromLatin1(
        QCryptographicHash::hash( body, QCryptographicHash::Sha1 ).toHex() );
    const QString cachedHex = m_buildPath + "/" + m_fileName + ".hex";

    // The cache key must survive this Compiler being destroyed and recreated,
    // which happens on every MCU switch (selectMcu() -> showMcuFiles() closes
    // the old MCU's editor tabs, and the Compiler is parented to its
    // CodeEditor). An in-memory-only hash therefore always misses in a
    // multi-MCU project and rebuilds every MCU on each Start. So consult the
    // durable per-build sidecar first, and accept the in-memory mirror too in
    // case the sidecar write failed but the artifacts are still valid.
    const QString cachedHash = readBuildHash();
    const bool hashHit = ( !cachedHash.isEmpty()      && buildHash == cachedHash )
                      || ( !m_lastBuildHash.isEmpty() && buildHash == m_lastBuildHash );

    // Reuse the cached firmware only for a plain Run/Start, when the source is
    // unchanged (hashHit) and the .hex it needs is still on disk. A Debug
    // session (wantDebugSession) deliberately skips this and forces a fresh
    // remote compile so the DWARF .elf + debug sources are re-shipped every
    // time — debugging must never be served a stale/abandoned build tree.
    if( !wantDebugSession && hashHit && QFileInfo::exists( cachedHex ) )
    {
        m_outPane->appendLine( "-------------------------------------------------------" );
        m_outPane->appendLine( tr("No source changes: reusing last compiled firmware.") );

        const bool doUpload = m_uploadAfterBuild;
        const bool doNotify = m_notifyEditorOnBuild;
        m_uploadAfterBuild  = false;
        m_notifyEditorOnBuild = false;

        // A freshly-recreated Compiler (e.g. after switching back to this MCU)
        // has an empty m_fileList, so re-register the shipped library/debug
        // sources from the existing build tree BEFORE completeBuild() -> upload()
        // -> postProcess() runs mapFlashToSourceBfd(). Skipping this would leave
        // step-into broken on a cache hit even though the firmware itself is fine.
        addDebugSources( m_buildPath );

        m_lastBuildHash = buildHash;           // keep the in-memory mirror warm
        m_hexPath = cachedHex;
        compiled( cachedHex );                 // set m_firmware for upload()
        completeBuild( true, doUpload, doNotify );
        return 0;
    }
    m_pendingHash = buildHash;                  // promoted to m_lastBuildHash on success

    //m_outPane->appendLine( "-------------------------------------------------------" );
    //m_outPane->appendLine( QString( "Remote build: POST /esm-api/compile/avr (sketch %1 bytes, %2)" )
    //                          .arg( source.size() ).arg( m_compName ) );

    // Allocate the per-request context. Owns the body buffer (kept alive
    // for the duration of emscripten_fetch) and a QPointer back to the
    // Compiler so callbacks can safely re-enter the instance.
    auto* ctx = new CompileFetchCtx;
    ctx->compiler    = this;
    ctx->requestBody = body;
    // Keep build artifacts next to the source file (the MCU-specific folder)
    // so each MCU's hex/zip and extracted build files stay separated per MCU.
    // m_buildPath has no trailing slash here, so add the separator explicitly.
    ctx->tmpHex         = m_buildPath + "/" + m_fileName + ".hex";
    ctx->tmpZippedBuild = m_buildPath + "/" + m_fileName + ".zip";

    emscripten_fetch_attr_t attr;
    emscripten_fetch_attr_init( &attr );
    strcpy( attr.requestMethod, "POST" );
    attr.attributes      = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
    attr.userData        = ctx;
    attr.requestData     = ctx->requestBody.constData();
    attr.requestDataSize = ctx->requestBody.size();
    attr.timeoutMSecs    = 60000;
    attr.onsuccess       = onCompileFetchSuccess;
    attr.onerror         = onCompileFetchError;

    // Header array: alternating key/value with a NULL terminator. The
    // strings must outlive the call; static const literals are fine.
    // Accept tells Laravel to return JSON for *all* responses, including
    // validation errors — otherwise it would respond with an HTML redirect
    // and the body parser here would choke on the "<!doctype html>" prefix.
    static const char* kHeaders[] = {
        "Content-Type", "application/json",
        "Accept",       "application/json",
        nullptr
    };
    attr.requestHeaders = kHeaders;

    m_remoteBusy = true;

    QString devStr  = m_device;
    QString famStr  = m_family;
    QString compStr = m_compName;
    if( Mcu* mcu = Mcu::self() ){
        if( devStr.isEmpty() ) devStr = mcu->device();
    }
    const QString devLower  = devStr.toLower();
    const QString famLower  = famStr.toLower();
    const QString compLower = compStr.toLower();

    // MCS-51 (8051) served by the server-side SDCC compile service. Resolved by device (set
    // from the dropped MCU), family (from a file header line) or an explicit
    // SDCC compiler — checked before the PIC heuristic so it never lands on /pic.
    const bool is8051 = famLower.contains("8051")
                     || famLower.contains("mcs51")
                     || devLower.contains("8051")
                     || devLower.contains("mcs51")
                     || devLower.startsWith("at89")
                     || compLower.contains("sdcc");

    const bool isPic = !is8051
                    && ( famLower.contains("pic")
                      || devLower.contains("pic")
                      || devLower.contains("16f")
                      || devLower.contains("12f")
                      || devLower.contains("10f")
                      || devLower.contains("18f")
                      || devLower.startsWith("p16")
                      || devLower.startsWith("p18")
                      || devLower.startsWith("p12")
                      || devLower.startsWith("p10")
                      || compLower.contains("xc8")
                      || compLower.contains("gpasm") );

    const char* endpoint = is8051 ? "/esm-api/mcs51/compile"
                         : isPic  ? "/esm-api/pic/compile"
                                  : "/esm-api/compile/avr";

    emscripten_fetch( &attr, endpoint );

    return 0; // dispatched
}

void Compiler::handleRemoteBuildResponse( const QByteArray& respBody,
                                          const QString&    errText,
                                          const QString&    tmpHex, 
                                          const QString&    tmpZippedBuild)
{
    // Consume the upload-chain flag once per build, regardless of
    // outcome. If we succeed below, we trigger upload(); if we fail,
    // the flag is dropped so a subsequent fresh "Compile" click
    // doesn't inadvertently auto-upload.
    const bool doUpload = m_uploadAfterBuild;
    const bool doNotify = m_notifyEditorOnBuild;
    m_uploadAfterBuild  = false;
    m_notifyEditorOnBuild = false;

    bool buildOk = false;

    if( !errText.isEmpty() ){
        m_outPane->appendLine( "ERROR: " + errText );
        if( !respBody.isEmpty() ) m_outPane->appendLine( QString::fromUtf8( respBody ) );
    } else {
        QJsonParseError parseErr;
        QJsonDocument respDoc = QJsonDocument::fromJson( respBody, &parseErr );
        if( parseErr.error != QJsonParseError::NoError ){
            m_outPane->appendLine( "ERROR: invalid JSON response: " + parseErr.errorString() );
            if( !respBody.isEmpty() ) m_outPane->appendLine( QString::fromUtf8( respBody ) );
        } else {
            QJsonObject respObj = respDoc.object();
            QString stdoutText  = respObj.value( "stdout" ).toString();
            QString stderrText  = respObj.value( "stderr" ).toString();
            QString hexText     = respObj.value( "hex" ).toString();
            QString buildlinkText = respObj.value( "buildlink" ).toString();

            // Echo the build log AND parse gcc-style diagnostics out of it, so
            // errors/warnings get gutter markers, squiggles and hover tooltips
            // in the editor (the remote build has no QProcess/getErrors() path).
            if( !stderrText.isEmpty() ) getErrorLine( stderrText );

            if( hexText.isEmpty() ){
                // m_outPane->appendLine( "ERROR: build failed (empty hex)" );
            } else {
                QFile out( tmpHex );
                if( !out.open( QIODevice::WriteOnly ) ){
                    m_outPane->appendLine( "ERROR: cannot stage hex at " + tmpHex );
                } else {
                    QByteArray hexBytes = hexText.toUtf8();
                    out.write( hexBytes );
                    out.close();
                    // Build summary (sketch size / memory usage) is on stdout.
                    if( !stdoutText.isEmpty() ) m_outPane->appendLine( stdoutText );
                    m_outPane->appendLine( tr("SUCCESS: Compilation successful.") );
                    if( CircuitWidget::self() )
                    {
                        if( Simulator::self()->isRunning() ) CircuitWidget::self()->setMsg( " "+tr("Running")+" ", 0 );
                        else                                 CircuitWidget::self()->setMsg( "", 1 );
                    }
                    m_hexPath = tmpHex;
                    compiled( tmpHex );
                    buildOk = true;
                }

                if( buildOk && !buildlinkText.isEmpty() ){
                    //m_outPane->appendLine( "Downloading zipped build from: " + buildlinkText );
                    // Download the zip file and extract it
                    // const QString extractdir = MainWindow::self()->getConfigPath("build");
                    downloadZippedBuild( buildlinkText, tmpZippedBuild );
                }
            }
        }
    }

    // Remember the inputs that produced this firmware so an unchanged rebuild
    // can skip the network round-trip next time (see remoteCompile()). The hash
    // is also written to a sidecar next to the .hex so the cache survives this
    // Compiler being destroyed on an MCU switch and recreated later. Only the
    // plain Run/Start path ever reuses this hash; a Debug session always forces
    // a fresh compile, so the cache never serves a build missing its .elf.
    if( buildOk ){
        m_lastBuildHash = m_pendingHash;
        writeBuildHash( m_pendingHash );
    }
    m_pendingHash.clear();

    completeBuild( buildOk, doUpload, doNotify );
}

// Durable incremental-build cache key. Stored as a sidecar next to the .hex
// (one per MCU build folder) so the cache outlives the Compiler instance,
// which is destroyed and recreated whenever the user switches MCUs.
QString Compiler::buildHashFile() const
{
    return m_buildPath + "/" + m_fileName + ".buildhash";
}

QString Compiler::readBuildHash() const
{
    QFile f( buildHashFile() );
    if( !f.open( QIODevice::ReadOnly | QIODevice::Text ) ) return QString();
    const QString h = QString::fromLatin1( f.readAll() ).trimmed();
    f.close();
    return h;
}

void Compiler::writeBuildHash( const QString& hash ) const
{
    QFile f( buildHashFile() );
    if( !f.open( QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text ) ) return;
    f.write( hash.toLatin1() );
    f.close();
}

void Compiler::completeBuild( bool buildOk, bool doUpload, bool doNotify )
{
    m_remoteBusy = false;
    if( !buildOk )
    {
        m_outPane->appendLine( tr("ERROR: Compilation failed (Compilation Error).") );
        if( CircuitWidget::self() ) CircuitWidget::self()->setMsg( " "+tr("Compilation Error")+" ", 2 );
    }
    if( doUpload && buildOk ) upload();

    // Report completion to the Start orchestrator (set only for the Start
    // chain, never the plain upload button). Success = firmware actually
    // loaded into flash, independent of postProcess()/.lst availability.
    if( doNotify && EditorWindow::self() )
        EditorWindow::self()->onMcuBuilt( buildOk && firmwareLoaded() );

    // Notify any JS subscriber on the bridge that the build round-trip is
    // done. Parent webapp can listen via Module.SimulIDEBridge.instance()
    //   .onCompiled(ok => ...). Buffered after upload() so onStateChange
    // notifications from a chained start/upload have a stable ordering.
    SimulIDEBridge::instance()->emitCompiled( buildOk );
}
#endif

int Compiler::runBuildStep( QString fullCommand )
{
#ifdef __EMSCRIPTEN__
    Q_UNUSED(fullCommand);
    m_outPane->appendLine( "runBuildStep: native toolchain not available on WASM\n" );
    return 0;
#else
    m_outPane->appendLine( "Executing:\n"+fullCommand+"\n" );
    m_compProcess.setWorkingDirectory( m_fileDir );
    m_compProcess.start( fullCommand  );
    m_compProcess.waitForFinished(-1);

    return getErrors();
#endif
}

void Compiler::compiled( QString firmware )
{
    //m_fileList.clear();
    //m_fileList.append( m_file ); //( m_fileName+m_fileExt );
    if( m_fileExt == ".hex" ) m_uploadHex = true;
    if( m_uploadHex ) m_firmware = firmware;
    else              m_firmware = "";
}

int Compiler::getErrors()
{
    int error = 0;
#ifndef __EMSCRIPTEN__
    QString p_stdout = m_compProcess.readAllStandardOutput();
    if( !p_stdout.isEmpty() ) error = getErrorLine( p_stdout );
    if( error ) return error;

    QString p_stderr = m_compProcess.readAllStandardError();
    if( !p_stderr.isEmpty() ) error = getErrorLine( p_stderr );
#endif
    return error;
}

int Compiler::getErrorLine( QString txt )
{
    m_outPane->appendLine( txt );

    int error = 0;
    const QString mainFile = m_fileName + m_fileExt;

    // gcc/avr-gcc/arduino-cli diagnostic: <path>:<line>[:<col>]: <sev>: <message>
    // Captured so the editor can squiggle the offending token and show the
    // message on hover (VS Code style).
    static const QRegularExpression diagRe(
        R"(^(.+?):(\d+)(?::(\d+))?:\s*(?:fatal\s+)?(error|warning|note):\s*(.*)$)",
        QRegularExpression::CaseInsensitiveOption );

    for( QString line : txt.split("\n") )
    {
        QRegularExpressionMatch m = diagRe.match( line.trimmed() );
        if( m.hasMatch() )
        {
            // Only diagnostics of the file open in this editor; ".ino.cpp" is
            // arduino-cli's preprocessed sketch, reported on the .ino's lines.
            const QString base = QFileInfo( m.captured(1) ).fileName();
            if( base != mainFile && base != mainFile+".cpp" ) continue;

            const int     errLine = m.captured(2).toInt();
            const int     col     = m.captured(3).toInt();   // 0 when absent
            const QString sev     = m.captured(4).toLower();
            const QString msg     = m.captured(5).trimmed();
            if( errLine <= 0 ) continue;

            if( sev == "error" )
            {
                if( error == 0 ) error = errLine;
                m_editor->addError( errLine, msg, col );
            }
            else if( sev == "warning" ) m_editor->addWarning( errLine, msg, col );
            continue;                       // "note" lines: printed, not marked
        }

        // Fallback for toolchains without the gcc format (assemblers etc.):
        // first number after the file name + an error/warning keyword.
        if( !line.contains( mainFile ) ) continue;
        line = line.split( mainFile ).last();

        int errorLine = getFirstNumber( line );
        if( errorLine != 0 )
        {
            const QString low = line.toLower();          // Make it case insensitive
            if( low.contains("error")   )
            {
                if( error == 0 ) error = errorLine;
                m_editor->addError( errorLine, line.trimmed() );
            }
            else if( low.contains("warning") ) m_editor->addWarning( errorLine, line.trimmed() );
        }
    }
    return error;
}

int Compiler::getFirstNumber( QString txt )
{
    int number = 0;
    QRegularExpression rx("[0-9]+");
    QRegularExpressionMatch match = rx.match( txt );
    if ( match.hasMatch()  ) number = match.captured(0).toInt();
    return number;
}

void Compiler::setToolPath( QString path )
{
    m_toolPath = path;
    MainWindow::self()->settings()->setValue( m_compName+"_toolPath", m_toolPath );
}

/*void Compiler::getIncludePath()
{
    QString oldPath = m_inclPath.isEmpty() ? m_fileDir : m_inclPath;
    QString path = getPath( tr("Select Compiler Include directory"), oldPath );
    if( !path.isEmpty() ) setIncludePath( path );
}*/

void Compiler::setIncludePath( QString path )
{
    m_inclPath = path;
    MainWindow::self()->settings()->setValue( m_compName+"_inclPath", m_inclPath );
}

void Compiler::toolChainNotFound()
{
    m_outPane->appendLine( "     : "+tr("Executable not found") );
    m_outPane->appendLine( "     : "+tr("Check that Tool Path is correct")+"\n" );
}

void Compiler::readSettings()
{
    QSettings* settings = MainWindow::self()->settings();

    QString prop = m_compName+"_toolPath";
    if( settings->contains( prop ) ) setToolPath( settings->value( prop ).toString() );
    prop = m_compName+"_inclPath";
    if( settings->contains( prop ) ) m_inclPath = settings->value( prop ).toString();
}

void Compiler::compilerProps()
{
    if( m_compName == "None" ) return;
    if( !m_propDialog )
    {
        if( m_help == "" ) m_help = MainWindow::self()->getHelp( m_compName );
        m_propDialog = new PropDialog( m_editor, m_help );
        m_propDialog->setComponent( this, false );
    }
    m_propDialog->show();
}

bool Compiler::checkCommand( QString executable )
{
    if( QFile::exists( executable ) ) return true;
#ifdef __EMSCRIPTEN__
    return false;
#else
    QProcess check;
    check.start( executable  );
    bool started = check.waitForStarted();
    if( started && !check.waitForFinished(1000) ) check.kill();
    check.readAllStandardError();
    check.readAllStandardOutput();

    return started;
#endif
}

#ifdef __EMSCRIPTEN__
void Compiler::downloadZippedBuild( const QString& downloadUrl, const QString& tmpZipPath )
{
    //m_outPane->appendLine( "===== DOWNLOAD DEBUG =====" );
    //m_outPane->appendLine( "URL: " + downloadUrl );
    //m_outPane->appendLine( "Target: " + tmpZipPath );
    //m_outPane->appendLine( "URL length: " + QString::number(downloadUrl.length()) );

    struct DownloadCtx {
        QPointer<Compiler> compiler;
        QString tmpZipPath;
        QString downloadUrl;
    };

    auto* ctx = new DownloadCtx;
    ctx->compiler = this;
    ctx->tmpZipPath = tmpZipPath;
    ctx->downloadUrl = downloadUrl;

    emscripten_fetch_attr_t attr;
    emscripten_fetch_attr_init(&attr);
    attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
    attr.userData = ctx;
    attr.timeoutMSecs = 120000;

    attr.onsuccess = [](emscripten_fetch_t* fetch) {
        auto* ctx = static_cast<DownloadCtx*>(fetch->userData);
        QPointer<Compiler> guard = ctx->compiler;
        QString tmpZipPath = ctx->tmpZipPath;

        //if( guard ) {
        //    guard->m_outPane->appendLine( QString("SUCCESS: HTTP %1").arg(fetch->status) );
        //}

        if( guard && fetch->data && fetch->numBytes > 0 ) {
            QFile zipFile(tmpZipPath);
            if( zipFile.open(QIODevice::WriteOnly) ) {
                zipFile.write(fetch->data, fetch->numBytes);
                zipFile.close();
                //guard->m_outPane->appendLine(QString("Saved: %1 bytes").arg(fetch->numBytes));

                // Extract into the same (MCU-specific) build folder as the
                // source/hex, so the downloaded build files stay separated
                // per MCU rather than landing in the shared config root.
                const QString extractdir = guard->m_buildPath;
                bool extractok = guard->extractZippedBuild(tmpZipPath, extractdir);
                if(extractok){
                    // Register shipped library sources so postProcess()/
                    // mapFlashToSourceBfd() can resolve library flash addresses
                    // for step-into.
                    guard->addDebugSources( extractdir );

                    // The build zip (DWARF .elf + debug sources) lands well
                    // AFTER the hex was already loaded into flash by the earlier
                    // upload() in completeBuild(). At this point the only thing
                    // still missing is the flash->source map, which needs the
                    // now-extracted .elf. Do NOT run a second full upload() when
                    // the simulation is already running: upload() -> Mcu::load()
                    // powers a running sim OFF (Mcu::load() force-powers-off on a
                    // reload so the PC can't land in freshly-rewritten flash).
                    // That was the "Start needs a second click" bug — the Start
                    // flow powers the circuit ON as soon as the hex is uploaded,
                    // then this late zip callback flipped it straight back OFF.
                    // Debug sessions are exempt (Mcu::load() keeps the paused
                    // debug context), and a plain Compile leaves the sim stopped,
                    // so in those cases a full upload() is still safe.
                    const bool simRunning =
                        Simulator::self()->simState() > SIM_STARTING
                        && !( eMcu::self() && eMcu::self()->isDebugging() );

                    if( simRunning ) guard->postProcess();  // refresh map only
                    else { guard->compiled( guard->m_hexPath ); guard->upload(); }
                }
            } else {
                guard->m_outPane->appendLine("ERROR: cannot open file: " + tmpZipPath);
            }
        } else {
            if( guard ) {
                guard->m_outPane->appendLine(QString("ERROR: no data (bytes=%1, ptr=%2)")
                                             .arg(fetch->numBytes)
                                             .arg((long long)fetch->data));
            }
        }

        emscripten_fetch_close(fetch);
        delete ctx;
    };

    attr.onerror = [](emscripten_fetch_t* fetch) {
        auto* ctx = static_cast<DownloadCtx*>(fetch->userData);
        QPointer<Compiler> guard = ctx->compiler;
        QString url = ctx->downloadUrl;

        if( guard ) {
            guard->m_outPane->appendLine( QString("FETCH ERROR:") );
            guard->m_outPane->appendLine( QString("  URL: %1").arg(url) );
            guard->m_outPane->appendLine( QString("  Status Code: %1").arg(fetch->status) );
            guard->m_outPane->appendLine( QString("  Status Text: %1").arg(QString::fromUtf8(fetch->statusText)) );
            guard->m_outPane->appendLine( QString("  Ready State: %1").arg(fetch->readyState) );
            if( fetch->data && fetch->numBytes > 0 ) {
                QString body = QString::fromUtf8(fetch->data, fetch->numBytes);
                if( body.length() > 200 ) body = body.left(200) + "...";
                guard->m_outPane->appendLine( QString("  Response: %1").arg(body) );
            }
        }

        emscripten_fetch_close(fetch);
        delete ctx;
    };

    //m_outPane->appendLine( "Starting emscripten_fetch..." );
    emscripten_fetch(&attr, downloadUrl.toStdString().c_str());
}


bool Compiler::extractZippedBuild( const QString& zipPath, const QString extractPath )
{
    // m_outPane->appendLine( "===== ZIP EXTRACTION DEBUG =====" );
    
    QFileInfo zipInfo( zipPath );
    if( !zipInfo.exists() )
    {
        m_outPane->appendLine( "ERROR: zip file not found: " + zipPath );
        return false;
    }

    //m_outPane->appendLine( "Build found: " + zipPath );
    //m_outPane->appendLine( QString( "File size: %1 bytes" ).arg( zipInfo.size() ) );

    // Verify it's a valid zip by checking magic bytes
    QFile zipFile( zipPath );
    if( !zipFile.open( QIODevice::ReadOnly ) )
    {
        m_outPane->appendLine( "ERROR: cannot open zip file for reading" );
        return false;
    }

    QByteArray header = zipFile.read( 4 );
    zipFile.close();
    
    // ZIP magic number: 0x04034b50 (PK\x03\x04)
    if( header.size() < 4 || header[0] != 'P' || header[1] != 'K' )
    {
        m_outPane->appendLine( QString( "ERROR: invalid zip magic (got: %1,%2,%3,%4)" )
                              .arg( (int)header[0] ).arg( (int)header[1] )
                              .arg( (int)header[2] ).arg( (int)header[3] ) );
        m_outPane->appendLine( "First 4 bytes as hex: " + header.toHex() );
        return false;
    }

    // m_outPane->appendLine( "Zip magic bytes OK (PK signature found)" );

    // Create extraction directory
    QString extractDir = extractPath.isEmpty() ? (zipInfo.absoluteDir().absolutePath() + QDir::separator()
                         + zipInfo.baseName() + "_extracted") : extractPath;
    QDir dir;
    if( !dir.exists( extractDir ) )
    {
        if( !dir.mkpath( extractDir ) )
        {
            m_outPane->appendLine( "ERROR: cannot create extraction directory: " + extractDir );
            return false;
        }
    }

    // Wipe any previous extracted build/ first. Across repeated debug
    // start/stop cycles a stale tree (e.g. a library dropped from the sketch,
    // or shifted line info) would otherwise linger and mismatch the new build's
    // debug line mapping. Files are overwritten on extraction, but removed ones
    // would survive — so clear the whole tree and re-extract from scratch.
    QDir( extractDir + QDir::separator() + "build" ).removeRecursively();

    // m_outPane->appendLine( "Extract to: " + extractDir );

    // Read zip and manually extract files
    qZipReader zipReader( zipPath );
    if( !zipReader.isReadable() )
    {
        m_outPane->appendLine( "ERROR: qZipReader cannot read zip file" );
        return false;
    }

    QList<qZipReader::FileInfo> fileList = zipReader.fileInfoList();
    // m_outPane->appendLine( QString( "Zip contains %1 entries:" ).arg( fileList.count() ) );
    
    int extractedCount = 0;
    int errorCount = 0;
    
    for( int i = 0; i < fileList.count(); ++i )
    {
        const qZipReader::FileInfo& info = fileList[i];
        QString targetPath = extractDir + QDir::separator() + info.filePath;
        
        //m_outPane->appendLine( QString( "  Extracting: %1 (%2 bytes)" )
        //                      .arg( info.filePath ).arg( info.size ) );

        // Create parent directory if needed
        QFileInfo targetInfo( targetPath );
        QDir targetDir = targetInfo.absoluteDir();
        if( !targetDir.exists() )
        {
            if( !targetDir.mkpath( "." ) )
            {
                m_outPane->appendLine( QString( "    ERROR: cannot create dir: %1" ).arg( targetDir.absolutePath() ) );
                errorCount++;
                continue;
            }
        }

        // Skip directories (they end with /)
        if( info.isDir )
        {
            //m_outPane->appendLine( QString( "    (directory, skipped)" ) );
            continue;
        }

        // Extract file
        QByteArray fileData = zipReader.fileData( info.filePath );
        if( fileData.isEmpty() && info.size > 0 )
        {
            m_outPane->appendLine( QString( "    ERROR: fileData() returned empty (%1 bytes expected)" )
                                  .arg( info.size ) );
            errorCount++;
            continue;
        }

        QFile outFile( targetPath );
        if( !outFile.open( QIODevice::WriteOnly ) )
        {
            m_outPane->appendLine( QString( "    ERROR: cannot open for writing" ) );
            errorCount++;
            continue;
        }

        int written = outFile.write( fileData );
        outFile.close();

        if( written != fileData.size() )
        {
            m_outPane->appendLine( QString( "    ERROR: wrote %1 of %2 bytes" )
                                  .arg( written ).arg( fileData.size() ) );
            errorCount++;
        }
        else
        {
            // m_outPane->appendLine( QString( "    OK" ) );
            extractedCount++;
        }
    }

    // m_outPane->appendLine( QString( "Extraction complete: %1 OK, %2 errors" )
    //                       .arg( extractedCount ).arg( errorCount ) );
    
    if( errorCount == 0 && extractedCount > 0 )
    {
        // m_outPane->appendLine( "Successfully received all build files!" );
        return true;
    }

    return false;
}

void Compiler::addDebugSources( const QString& extractDir )
{
    // Register the debug sources the server shipped so mapFlashToSourceBfd()
    // (which matches DWARF basenames against m_fileList) maps their flash
    // addresses and the debugger can step into them. Two layouts, per the
    // requested scope: build/src/libraries/ (libraries only) and build/debugsrc/
    // (full: libraries + core + variants). We scan both; only one is populated.
    // The user's own files still map to their open originals (matched first in
    // mapFlashToSourceBfd), so these copies don't shadow them.
    static const QStringList exts = {
        "*.c", "*.cpp", "*.cc", "*.cxx", "*.h", "*.hpp", "*.hh",
        "*.hxx", "*.ino", "*.inl", "*.ipp", "*.s", "*.S"
    };

    // Drop any debug-source entries registered by a previous debug session so
    // m_fileList exactly reflects this build (no stale basenames lingering to
    // mis-map after the build tree was re-extracted).
    m_fileList.removeIf( []( const QString& f ){
        return f.contains( "/build/debugsrc/" )
            || f.contains( "/build/src/libraries/" );
    });

    int added = 0;
    for( const QString& root : { extractDir + "/build/src/libraries",
                                 extractDir + "/build/debugsrc" } )
    {
        if( !QFileInfo::exists( root ) ) continue;
        QDirIterator it( root, exts, QDir::Files, QDirIterator::Subdirectories );
        while( it.hasNext() ){
            const QString f = it.next();
            if( !m_fileList.contains( f ) ){ m_fileList.append( f ); ++added; }
        }
    }
    if( added )
        m_outPane->appendLine( QString( "Registered %1 source file(s) for step-into debugging." )
                                   .arg( added ) );
}
#endif

#include "moc_compiler.cpp"
