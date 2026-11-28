/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QApplication>
#include <QSettings>
#include <QStandardPaths>
//#include <QDebug>
#include <QtGlobal>
#ifdef __EMSCRIPTEN__
#include <QUrl>
#include <QPointer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMetaObject>
#include <emscripten/fetch.h>
#include <string.h>
#endif
#include "inodebugger.h"
#include "codeeditor.h"
#include "outpaneltext.h"
#include "propdialog.h"
#include "mainwindow.h"
#include "circuit.h"
#include "utils.h"

#include "stringprop.h"
#include "enumval.h"

InoDebugger::InoDebugger( CodeEditor* parent, OutPanelText* outPane )
           : AvrGccDebugger( parent, outPane )
{
    m_version = 0;
    m_board = "Uno";

#ifdef __EMSCRIPTEN__
    // WASM: keep build artifacts in the source file's (MCU-specific) folder so
    // each MCU stays separated. No trailing slash — append logic adds it.
    m_buildPath = QFileInfo( m_file ).absolutePath();
#else
    m_buildPath = MainWindow::self()->getConfigPath("codeeditor/buildIno");
#endif

    QMap<QString, QStringList> mb;
    mb.insert("Serial", {
              "available()",
              "availableForWrite()",
              "begin( speed, config=SERIAL_8N1 )",
              "end()",
              "find( target, length )",
              "findUntil( target, terminal )",
              "flush()",
              "parseFloat( lookahead, ignore )",
              "parseInt( lookahead, ignore )",
              "peek()",
              "print( val, format )",
              "println( val, format )",
              "read()",
              "readBytes( buffer, length )",
              "readBytesUntil( character, buffer, length )",
              "readString()",
              "readStringUntil( terminator )",
              "setTimeout( time )",
              "write( buf, len )"
          });
    m_editor->setMemberWords( mb );

    QStringList functions;
    functions
            << "setup()"
            << "loop()"
            << "digitalRead( pin )"
            << "digitalWrite( pin, value )"
            << "pinMode( pin, mode )"
            << "analogRead( pin )"
            << "analogReadResolution( bits )"
            << "analogReference( type )"
            << "analogWrite( pin, value )"
            << "analogWriteResolution( bits ) "
            << "noTone( pin )"
            << "pulseIn( pin, value, timeout=1s )"
            << "pulseInLong( pin, value, timeout=1s )"
            << "shiftIn( dataPin, clockPin, bitOrder )"
            << "shiftOut( dataPin, clockPin, bitOrder, value )"
            << "tone( pin, frequency, duration ) "
            << "delay( ms )"
            << "delayMicroseconds( us )"
            << "micros()"
            << "millis() "
            << "abs( x )"
            << "constrain( x, a, b )"
            << "map( value, fromLow, fromHigh, toLow, toHigh )"
            << "max( x, y )"
            << "min( x, y )"
            << "pow( base, exponent )"
            << "sq( x )"
            << "sqrt( x )"
            << "cos( rad )"
            << "sin( rad )"
            << "tan( rad ) "
            << "isAlpha( thisChar )"
            << "isAlphaNumeric( thisChar )"
            << "isAscii( thisChar )"
            << "isControl( thisChar )"
            << "isDigit( thisChar )"
            << "isGraph( thisChar )"
            << "isHexadecimalDigit( thisChar )"
            << "isLowerCase( thisChar )"
            << "isPrintable( thisChar )"
            << "isPunct( thisChar )"
            << "isSpace( thisChar )"
            << "isUpperCase( thisChar )"
            << "isWhitespace( thisChar )"
            << "random( min, max )"
            << "randomSeed( seed )"
            << "bit( n )"
            << "bitClear( x, n )"
            << "bitRead( x, n )"
            << "bitSet( x, n )"
            << "bitWrite( x, n, b )"
            << "highByte( x )"
            << "lowByte( x )"
            << "attachInterrupt( interrupt, ISR, mode )"
            << "detachInterrupt( interrupt )"
            << "digitalPinToInterrupt( pin )"
            << "interrupts()"
            << "noInterrupts()";
    m_editor->setFunctions( functions );

    m_boardMap.insert( "Uno", "arduino:avr:uno" );
    m_boardMap.insert( "Mega", "arduino:avr:megaADK" );
    m_boardMap.insert( "Nano", "arduino:avr:nano" );
    //m_boardMap.insert( "Duemilanove", "arduino:avr:diecimila" ); // Disabled: Duemilanove not wanted

    m_defaultBoards = "Uno,Mega,Nano";

    addProperty( tr("Compiler Settings"),
    new StrProp<Compiler>("InclPath", tr("Custom Library Path"),"", this
                         , &Compiler::includePath, &Compiler::setIncludePath, 0,"path") );

    addFilePropHead();

    addProperty( tr("Compiler Settings"),
    new StrProp<InoDebugger>("Board", tr("Board"), m_defaultBoards+",Custom;"+m_defaultBoards+","+tr("Custom")
                             , this, &InoDebugger::getBoard, &InoDebugger::setBoard, 0,"enum") );

    addProperty( tr("Compiler Settings"),
    new StrProp<InoDebugger>("CustomBoard", tr("Custom Board"),"", this, &InoDebugger::customBoard, &InoDebugger::setCustomBoard, 0 ) );
}
InoDebugger::~InoDebugger() {}

void InoDebugger::setToolPath( QString path )
{
#ifdef __EMSCRIPTEN__
    Q_UNUSED(path);
    m_outPane->appendLine( "InoDebugger::setToolPath: Arduino tool detection not available on WASM" );
    return;
#else
    QString builder = "arduino-builder";
    #ifndef Q_OS_UNIX
    builder += ".exe";
    #endif
    if( QFile::exists( path+builder) )
    {
        m_version = 1;
        m_toolPath = path+"hardware/tools/avr/bin/";

        // Find sketchBook
        QString Scommand = path+"arduino";
        #ifndef Q_OS_UNIX
        Scommand += "_debug.exe";
        #endif
        Scommand = addQuotes( Scommand );
        Scommand += " --get-pref sketchbook.path";

        QProcess getSkBook( this );  // Get sketchBook Path
        getSkBook.start( Scommand );
        getSkBook.waitForFinished();
        m_sketchBook = getSkBook.readAllStandardOutput();
        m_sketchBook = m_sketchBook.remove("\r").remove("\n");
        getSkBook.close();

        m_outPane->appendLine( "Found Arduino Version 1" );
    }
    else{
        builder = "arduino-cli";
        #ifndef Q_OS_UNIX
        builder += ".exe";
        #endif

        builder = findFile( path+"resources/app/", builder );

        if( QFile::exists( builder) )
        {
            m_version = 2;
            QString command = builder;
            command = addQuotes( command );
            command += " config dump";

            QProcess getConfig( this );  // Get config
            getConfig.start( command );
            getConfig.waitForFinished();
            QString config = getConfig.readAllStandardOutput();
            getConfig.close();
            //qDebug() << config;

            QStringList configLines = config.split( "\n" );
            for( QString line : configLines )
            {
                if( !line.contains("data: ") ) continue;
                m_toolPath = QDir::fromNativeSeparators( line. split("data: ").last() );
                break;
            }

            if (m_toolPath.isEmpty()) // Fix empty config
            {
#ifndef Q_OS_UNIX   // Windows
                m_toolPath = QStandardPaths::writableLocation( QStandardPaths::GenericDataLocation )+"/Arduino15";
#else
  #ifdef Q_OS_LINUX // Linux
                m_toolPath = QStandardPaths::writableLocation( QStandardPaths::HomeLocation )+"/.arduino15";
  #else             // MacOS
                m_toolPath = QStandardPaths::writableLocation( QStandardPaths::GenericDataLocation )+"/../Arduino15";
  #endif
#endif
            }

            if (!m_toolPath.isEmpty())
            {
                m_toolPath += "/packages/arduino/tools/avr-gcc/";
                QDir toolDir( m_toolPath );
                QStringList dirList = toolDir.entryList( QDir::Dirs, QDir::Name | QDir::Reversed );
                if( !dirList.isEmpty() ) m_toolPath += dirList[0]+"/bin/";
            }

            command = builder;
            command = addQuotes( command );
            command += " board listall";

            QProcess getBoards( this );  // Get config
            getBoards.start( command );
            getBoards.waitForFinished();
            QString boards = getBoards.readAllStandardOutput();
            getBoards.close();

            QStringList boardList = boards.split("\n");
            boardList.takeFirst();
            for( QString b : boardList )
            {
                QStringList boardData = b.split(" ");
                boardData.removeAll("");
                if( boardData.isEmpty() ) continue;

                QString sign = boardData.takeLast();
                QString name = boardData.join(" ");
                name.remove(",").remove(";");

                if( !m_boardMap.contains( name ) )
                {
                    m_boardMap.insert( name, sign );
                    m_userBoards.append( name );
                }
            }

            QDir pathDir( path );
            builder = pathDir.relativeFilePath( builder );
            m_outPane->appendLine( "Found Arduino Version 2" );
        }
        else{                                          // Executable not found
            m_outPane->appendText( "\nArduino" );
            toolChainNotFound();
            return;
        }
    }
    m_builder = builder;
    m_arduinoPath = path;
    MainWindow::self()->settings()->setValue( m_compName+"_toolPath", path );

    QString line = m_editor->document()->findBlockByLineNumber(0).text(); // Board name in file first line
    setBoard( BaseDebugger::getValueInFile( line, "board" ) );
#endif
}

bool InoDebugger::upload() // Copy hex file to Circuit folder, then upload
{
    QString circDir  = Circuit::self()->getFilePath();
    if( !circDir.isEmpty() )
    {
        QString firmPath =  m_firmware;

        QDir circuitDir = QFileInfo( circDir ).absoluteDir();
        m_firmware = circuitDir.absolutePath()+"/"+m_fileName+".hex";
        circuitDir.remove( m_fileName+".hex" );
        QFile::copy( firmPath, m_firmware );
    }
    return BaseDebugger::upload();
}

int InoDebugger::compile( bool debug )
{
    if( m_version == 0 ) { toolChainNotFound(); return -1; }
    QApplication::setOverrideCursor(Qt::WaitCursor);

    m_fileList.clear();
    m_fileList.append( m_file );
    preProcess();

    QString cBuildPath = m_buildPath+"/build";
    QString cCachePath = m_buildPath+"/cache";

    QDir dir( m_buildPath );
    bool b = dir.cd( "build" );
    if( b ) dir.removeRecursively();   // Remove old files
    dir.mkpath( cBuildPath );  // Create build folder
    dir.mkpath( cCachePath );  // Create cache folder ( if doesn't exist )

    if( !QFile::exists( cBuildPath ) || !QFile::exists( cCachePath ) )
    {
        m_outPane->appendLine( "\n    ERROR: Build folders NOT found at:\n    "+m_buildPath );
        QApplication::restoreOverrideCursor();
        return -1;
    }
    cBuildPath = addQuotes( cBuildPath );
    cCachePath = addQuotes( cCachePath );

    QString boardSource;
    QString boardName = m_board.toLower();

    if( boardName == "custom" )
    {
        boardName = m_customBoard;
        boardSource = "Custom ";
    }else{
        boardName = m_boardMap.value( m_board );
        boardSource = "Arduino";
    }

    QString command = addQuotes( m_arduinoPath+m_builder );
    if( m_version == 1 )
    {
        QString hardware   = addQuotes( m_arduinoPath+"hardware" );
        QString toolsBuild = addQuotes( m_arduinoPath+"tools-builder" );
        QString toolsAvr   = addQuotes( m_arduinoPath+"hardware/tools/avr" );
        QString libraries  = addQuotes( m_arduinoPath+"libraries" );
        QString userLibrar;
        QString userHardwa = "";

        if( !m_sketchBook.isEmpty() ){
            if( m_inclPath.isEmpty() ) userLibrar = addQuotes( m_sketchBook+"/libraries" );
            else                       userLibrar = addQuotes( m_inclPath );

            if( QDir( m_sketchBook+"/hardware" ).exists() )
                userHardwa = addQuotes( m_sketchBook+"/hardware" );
        }

        command += " -compile";
        //if( debug ) command += " -prefs={compiler.optimization_flags=-Og"};
        command += " -hardware "+hardware;
        if( !userHardwa.isEmpty() ) command += " -hardware "+userHardwa;

        command += " -tools "+toolsBuild;
        command += " -tools "+toolsAvr;
        command += " -built-in-libraries "+libraries;
        if( !userLibrar.isEmpty() ) command += " -libraries "+userLibrar;

        command += " -fqbn="+boardName;
        command += " -build-path "+cBuildPath;
        command += " -build-cache "+cCachePath;
    }
    else if( m_version == 2 )
    {
        command += " compile";
        command += " --no-color";
        /// if( debug ) command += " --optimize-for-debug"; // Maybe problems in Arduino 2.2.1: Mapping Flash to Source... 0 lines mapped
        command += " --fqbn="+boardName;
        command += " --build-path "+cBuildPath;
        command += " --build-cache-path "+cCachePath;
        if( !m_inclPath.isEmpty() )
            command += " --libraries "+addQuotes( m_inclPath );
    }
    command += " "+addQuotes( m_file );
    m_firmware = "";

    m_outPane->appendLine( "\nExecuting:\n"+command+"\n" );
#ifndef __EMSCRIPTEN__
    m_compProcess.start( command );
    m_compProcess.waitForFinished(-1);
#endif

    m_outPane->appendLine( "Build folder: "+m_buildPath );
    m_outPane->appendLine( "SketchBook:   "+m_sketchBook );
    m_outPane->appendLine( boardSource+" Board "+addQuotes( boardName ) );
    m_outPane->appendLine( "" );

    int error = getErrors();
    if( error == 0 ) compiled( m_buildPath+"/build/"+m_fileName+".ino.hex");

    QApplication::restoreOverrideCursor();
    return error;
}

bool InoDebugger::postProcess()
{
    QString oldBuildPath = m_buildPath;
    QString oldFileName  = m_fileName;

    m_buildPath = m_buildPath+"/build/";
    m_fileName  = m_fileName+".ino";

    bool ok = AvrGccDebugger::postProcess();

    m_buildPath = oldBuildPath;
    m_fileName  = oldFileName;
    return ok;
}

void InoDebugger::compilerProps()
{
    Compiler::compilerProps();
    m_propDialog->showProp("CustomBoard", m_board == "Custom");

    Compiler::compilerProps();
    EnumVal* boardWidget = (EnumVal*)m_propDialog->getPropWidget("Board");
    QString userBoards = m_userBoards.join(",");
    QString enums = m_defaultBoards+",Custom,"+userBoards+";"+m_defaultBoards+","+tr("Custom")+","+userBoards;
    boardWidget->setEnums( enums );
    m_propDialog->showProp("CustomBoard", m_board == "Custom" );
}

void InoDebugger::setBoard( QString board )
{
    if( board.isEmpty() ) return;
    m_board = board;
    if( m_propDialog )
        m_propDialog->showProp("CustomBoard", board == "Custom");

    m_outPane->appendLine("\nBoard: "+board+"\n");
}

#ifdef __EMSCRIPTEN__

// Async Arduino library search via emscripten_fetch. Same rationale as
// Compiler::remoteCompile(): QNetworkAccessManager deadlocks under Qt +
// ASYNCIFY, so we use the truly callback-driven fetch API. The per-request
// context owns the query string and a QPointer back to the debugger so the
// callbacks can re-enter safely (or no-op if the editor closed mid-flight).
namespace {
struct LibFetchCtx {
    QPointer<InoDebugger> dbg;
    QString               query;
};

static void libFetchDispatch( emscripten_fetch_t* f, bool isError )
{
    auto* ctx = static_cast<LibFetchCtx*>( f->userData );

    QString err;
    if( isError )
        err = QString( "HTTP %1 %2" ).arg( f->status ).arg( QString::fromUtf8( f->statusText ) );

    QByteArray body;
    if( f->data && f->numBytes > 0 )
        body = QByteArray( f->data, static_cast<int>( f->numBytes ) );

    QPointer<InoDebugger> guard = ctx->dbg;
    QString query = ctx->query;

    emscripten_fetch_close( f );
    delete ctx;

    if( !guard ) return;

    // Marshal back onto the Qt main thread (safe under both pthread and
    // non-pthread fetch configs; auto-cancels if the debugger is destroyed).
    QMetaObject::invokeMethod( guard.data(),
        [guard, body, err, query](){
            if( guard ) guard->handleLibrarySearchResponse( body, err, query );
        }, Qt::QueuedConnection );
}

static void onLibFetchSuccess( emscripten_fetch_t* f ){ libFetchDispatch( f, false ); }
static void onLibFetchError(   emscripten_fetch_t* f ){ libFetchDispatch( f, true  ); }
} // namespace

void InoDebugger::fetchIncludeLibraries( const QString& query )
{
    if( query.isEmpty() ) return;

    // GET /esm-api/arduino/libraries/search?q=<query>&limit=50
    QByteArray url = "/esm-api/arduino/libraries/search?q="
                   + QUrl::toPercentEncoding( query )
                   + "&limit=50";

    auto* ctx = new LibFetchCtx;
    ctx->dbg   = this;
    ctx->query = query;

    emscripten_fetch_attr_t attr;
    emscripten_fetch_attr_init( &attr );
    strcpy( attr.requestMethod, "GET" );
    attr.attributes   = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
    attr.userData     = ctx;
    attr.timeoutMSecs = 15000;
    attr.onsuccess    = onLibFetchSuccess;
    attr.onerror      = onLibFetchError;

    // Accept JSON so Laravel returns JSON for validation errors too, rather
    // than an HTML redirect the parser below would choke on.
    static const char* kHeaders[] = { "Accept", "application/json", nullptr };
    attr.requestHeaders = kHeaders;

    emscripten_fetch( &attr, url.constData() );
}

void InoDebugger::handleLibrarySearchResponse( const QByteArray& body,
                                               const QString&    error,
                                               const QString&    query )
{
    // Autocompletion is best-effort: on any failure just leave the popup as
    // is (no error spam in the output pane for a background keystroke query).
    if( !error.isEmpty() ) return;

    QJsonParseError parseErr;
    const QJsonDocument doc = QJsonDocument::fromJson( body, &parseErr );
    if( parseErr.error != QJsonParseError::NoError ) return;

    // Server contract:
    //   { data: [ { name, header, includes, sentence, version, status, ... } ] }
    const QJsonArray arr = doc.object().value( "data" ).toArray();
    QList<CodeEditor::IncludeLib> libs;
    for( const QJsonValue& v : arr )
    {
        const QJsonObject o = v.toObject();
        const QString name = o.value( "name" ).toString();
        if( name.isEmpty() ) continue;

        CodeEditor::IncludeLib lib;
        lib.name     = name;
        lib.sentence = o.value( "sentence" ).toString();
        lib.author   = o.value( "author" ).toString();
        lib.version  = o.value( "version" ).toString();
        lib.status   = o.value( "status" ).toString();
        lib.link     = o.value( "link" ).toString();

        // All headers the library provides, per the index. May be empty when
        // the registry entry had no provides_includes; in that case we do NOT
        // guess a header from the name (the guess is frequently wrong, e.g.
        // LiquidCrystal_AIP31068 actually ships LiquidCrystal_AIP31068_I2C.h).
        // The real headers are resolved from the server on select instead.
        for( const QJsonValue& iv : o.value( "includes" ).toArray() ){
            const QString h = iv.toString();
            if( !h.isEmpty() ) lib.includes.append( h );
        }

        // The card's header pill is driven solely by `includes` — never by the
        // response's `header` field, which can still carry a stale name-derived
        // guess (e.g. from a cached index). Empty includes → empty pill → the
        // real header(s) are resolved on select.
        lib.header = lib.includes.isEmpty() ? QString() : lib.includes.first();

        libs.append( lib );
    }

    if( m_editor ) m_editor->setIncludeLibraries( libs, query );
}

// Async resolve of a library's real header(s) by name. Same fetch rationale
// and main-thread marshalling as fetchIncludeLibraries(); the per-request
// context carries the library name so the reply can be routed back to the
// right pending selection.
namespace {
struct LibHeadersFetchCtx {
    QPointer<InoDebugger> dbg;
    QString               libName;
};

static void libHeadersFetchDispatch( emscripten_fetch_t* f, bool isError )
{
    auto* ctx = static_cast<LibHeadersFetchCtx*>( f->userData );

    QString err;
    if( isError )
        err = QString( "HTTP %1 %2" ).arg( f->status ).arg( QString::fromUtf8( f->statusText ) );

    QByteArray body;
    if( f->data && f->numBytes > 0 )
        body = QByteArray( f->data, static_cast<int>( f->numBytes ) );

    QPointer<InoDebugger> guard = ctx->dbg;
    QString libName = ctx->libName;

    emscripten_fetch_close( f );
    delete ctx;

    if( !guard ) return;

    QMetaObject::invokeMethod( guard.data(),
        [guard, body, err, libName](){
            if( guard ) guard->handleLibraryHeadersResponse( body, err, libName );
        }, Qt::QueuedConnection );
}

static void onLibHeadersFetchSuccess( emscripten_fetch_t* f ){ libHeadersFetchDispatch( f, false ); }
static void onLibHeadersFetchError(   emscripten_fetch_t* f ){ libHeadersFetchDispatch( f, true  ); }
} // namespace

void InoDebugger::fetchLibraryHeaders( const QString& libName )
{
    if( libName.isEmpty() ) return;

    // GET /esm-api/arduino/libraries/headers?name=<libName>
    QByteArray url = "/esm-api/arduino/libraries/headers?name="
                   + QUrl::toPercentEncoding( libName );

    auto* ctx = new LibHeadersFetchCtx;
    ctx->dbg     = this;
    ctx->libName = libName;

    emscripten_fetch_attr_t attr;
    emscripten_fetch_attr_init( &attr );
    strcpy( attr.requestMethod, "GET" );
    attr.attributes   = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
    attr.userData     = ctx;
    // Resolving may install the library server-side (download), so allow more
    // time than the per-keystroke search does.
    attr.timeoutMSecs = 60000;
    attr.onsuccess    = onLibHeadersFetchSuccess;
    attr.onerror      = onLibHeadersFetchError;

    static const char* kHeaders[] = { "Accept", "application/json", nullptr };
    attr.requestHeaders = kHeaders;

    emscripten_fetch( &attr, url.constData() );
}

void InoDebugger::handleLibraryHeadersResponse( const QByteArray& body,
                                                const QString&    error,
                                                const QString&    libName )
{
    QStringList headers;

    if( error.isEmpty() ){
        QJsonParseError parseErr;
        const QJsonDocument doc = QJsonDocument::fromJson( body, &parseErr );
        if( parseErr.error == QJsonParseError::NoError ){
            // Server contract: { name, headers: [ "Foo.h", ... ], status }
            const QJsonArray arr = doc.object().value( "headers" ).toArray();
            for( const QJsonValue& v : arr ){
                const QString h = v.toString();
                if( !h.isEmpty() ) headers.append( h );
            }
        }
    }

    if( m_editor ) m_editor->setResolvedHeaders( libName, headers );
}

#endif // __EMSCRIPTEN__
