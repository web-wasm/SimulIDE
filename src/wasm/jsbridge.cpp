#ifdef __EMSCRIPTEN__

#include <emscripten.h>
#include <emscripten/fetch.h>
#include <cstdlib>
#include <cstring>
#include <memory>

#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QByteArray>
#include <QBuffer>
#include <QPixmap>
#include <QPainter>
#include <QGraphicsItem>
#include <QStyleOptionGraphicsItem>
#include <QStyle>
#include <QPoint>
#include <QHash>
#include <QRegularExpression>
#include <QIODevice>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTimer>
#include <QPointer>
#include <cmath>

#include "jsbridge.h"
#include "circuit.h"
#include "spicenetlister.h"
#include "spiceengine.h"
#include "spiceannotate.h"
#include "spiceplot.h"
#include "spicecosim.h"
#include "chip.h"
#include "comproperty.h"
#include "circuitview.h"
#include "circuitwidget.h"
#include "mainwindow.h"
#include "editorwindow.h"
#include "codeeditor.h"
#include "simulator.h"
#include "e-node.h"
#include "component.h"
#include "componentprobe.h"
#include "pin.h"
#include "mcu.h"
#include "meter.h"
#include "probe.h"
#include "freqmeter.h"
#include "mainwindow.h"

// Visual output components exposed as read-only meters for validation
#include "sevensegment_bcd.h"
#include "led.h"
#include "ledbar.h"
#include "ledmatrix.h"

// Display panels — captured as images by listDisplays / getDisplayImage
#include "hd44780_base.h"
// Serial capture. SerialPort is deliberately absent: it is compiled out of the
// wasm build (#ifndef __EMSCRIPTEN__), so SerialTerm is the only endpoint here.
#include "serialterm.h"
#include "transmodule.h"
#include "oledcontroller.h"
#include "tftcontroller.h"

// Sources
#include "fixedvolt.h"
#include "battery.h"
#include "digitalinput.h"
#include "digitalinputbus.h"
#include "digitaloutput.h"
#include "digitaloutputbus.h"
#include "rail.h"
#include "varsource.h"
#include "clock.h"
#include "wavegen.h"
#include "csource.h"
#include "acsource.h"

// Switches
#include "switch.h"
#include "push.h"
#include "push_base.h"
#include "mech_contact.h"
#include "switchdip.h"
#include "relay.h"

// Dial-driven parts: adjustable passives and resistive sensors. Every one of
// them derives from Dialed, which is where the value/min/max/step contract
// lives, so the shared half of their property bag is read and written through
// that base and only the per-type parameters need a branch of their own.
#include "dialed.h"
#include "potentiometer.h"
#include "varresbase.h"
#include "varresistor.h"
#include "varcapacitor.h"
#include "varinductor.h"
#include "ldr.h"
#include "thermistor.h"
#include "rtd.h"
#include "strain.h"
#include "dial.h"

// Defined near the bottom next to the EM_JS shim it wraps; forward-declared
// here so code above can raise events other than "error".
static void emitEvent( const std::string& event, const QJsonValue& value );

// ---------------------------------------------------------------------------
// Singleton
// ---------------------------------------------------------------------------

SimulIDEBridge* SimulIDEBridge::instance()
{
    static SimulIDEBridge* s_instance = nullptr;
    if( !s_instance ) s_instance = new SimulIDEBridge();
    return s_instance;
}

// ---------------------------------------------------------------------------
// Circuit
// ---------------------------------------------------------------------------

// Arm a one-shot zoom-to-fit for the next successful circuit load instead of
// calling zoomToFit() synchronously after loadProject()/loadCirc(). The flag
// lives on CircuitView (NOT as a connection on Circuit::self(): the load flows
// go through CircuitView::clear(), which deletes and recreates the Circuit, so
// a connection armed here would die before the new instance emits
// circuitLoaded). CircuitView re-wires each new Circuit to consume the flag;
// a failed/aborted load never fits, the next successful one consumes it.
static void fitAfterCircuitLoad()
{
    if( CircuitView::self() ) CircuitView::self()->armFitOnLoad();
}

bool SimulIDEBridge::setCircuit( const std::string& sim2Xml )
{
    // The existing Circuit::loadCircuit() reads from a file path. Stage the
    // parent's XML to a known path on MEMFS and reuse the existing loader so
    // we get exactly the same parse path and side effects (recent-files,
    // backup file, etc.). A future cleanup could refactor loadCircuit() to
    // accept a string and skip this step.
    // const QString tmpPath = "/tmp/parent_circuit.sim2";
    const QString tmpPath = MainWindow::self()->getTempPath( "parent_circuit.sim2" );
    QFile f( tmpPath );
    if( !f.open( QIODevice::WriteOnly | QIODevice::Text ) ){
        emitError( std::string("setCircuit: cannot stage XML at ")
                   + tmpPath.toStdString() );
        return false;
    }
    f.write( sim2Xml.c_str(), static_cast<qint64>( sim2Xml.size() ) );
    f.close();

    if( !CircuitWidget::self() ){
        emitError( "setCircuit: CircuitWidget not ready" );
        return false;
    }
    // Defer the actual load to the next Qt event-loop tick. loadCirc walks
    // into deep Qt code (component creation, scene paint) that transitively
    // suspends via ASYNCIFY; under pthread + ASYNCIFY the resumption path
    // is broken and freezes the app. By posting the work as a QTimer event,
    // this bridge call returns immediately (no suspension) and loadCirc
    // runs from within Qt's own event loop where suspension is expected.
    QTimer::singleShot( 0, [tmpPath](){
        // setCircuit is an automated request from the parent app and must never
        // raise the "Unsaved Changes" dialog: under Qt's WASM ASYNCIFY build a
        // modal QMessageBox suspends the event loop and freezes the embedded app.
        // newCircuit() (reached via loadCirc) only prompts when the window title
        // ends with '*', so clear that modified marker first — same approach as
        // onProjectFetchDone() in openProjectFromUrl below.
        if( MainWindow::self() ){
            QString title = MainWindow::self()->windowTitle();
            if( title.endsWith('*') ){
                title.chop( 1 );
                MainWindow::self()->setWindowTitle( title );
            }
        }
        if( !CircuitWidget::self() ) return;
        fitAfterCircuitLoad();
        // A held sketch is NOT applied here. loadCirc() returns without doing
        // anything for a non-.sim path or a refused newCircuit(), and applying
        // on those paths would write the held source into the editor of the
        // circuit that was never replaced. Circuit::circuitLoaded fires only on
        // a load that actually succeeded, so onCircuitLoaded() hangs off that
        // instead — see CircuitView::clear().
        CircuitWidget::self()->loadCirc( tmpPath );
    });
    return true;
}

std::string SimulIDEBridge::getCircuit()
{
    if( !Circuit::self() ) return std::string();
    return Circuit::self()->circuitToString().toStdString();
}

// ---------------------------------------------------------------------------
// Sketch
// ---------------------------------------------------------------------------

// Every completed circuit load, from any path: setCircuit, openProjectFromUrl,
// or the user opening a .sim2 from the UI.
void SimulIDEBridge::onCircuitLoaded()
{
    if( !m_hasPendingSketch ) return;

    // Apply-or-DROP. A held sketch belongs to the circuit the parent handed
    // over alongside it and to nothing else; carrying it past this point would
    // let a source staged for one exercise land on whatever circuit happens to
    // load next and silently replace the source that circuit shipped with.
    // One load is the whole lifetime of the hold.
    if( Mcu::self() ){ applyPendingSketch(); return; }

    m_hasPendingSketch = false;
    m_pendingSketch.clear();
    emitError( "setSketch: circuit finished loading with no MCU on it"
               " — the held sketch was discarded" );
}

void SimulIDEBridge::applyPendingSketch()
{
    if( !m_hasPendingSketch ) return;
    if( !Mcu::self() ) return;              // still nothing to put it on

    const std::string source = m_pendingSketch;
    // Cleared BEFORE the call, not after: setSketch() re-enters this object,
    // and leaving the flag set would both recurse and let a later, unrelated
    // circuit load overwrite whatever the student has typed since.
    m_hasPendingSketch = false;
    m_pendingSketch.clear();

    setSketch( source );
}

bool SimulIDEBridge::setSketch( const std::string& source )
{
    if( !Mcu::self() ){
        // Hold it rather than drop it. The parent app seeds the sketch right
        // after handing over the circuit, and setCircuit's load is deferred —
        // so arriving before the board exists is the normal case, not an
        // error, and losing the source here left the editor blank for good.
        m_pendingSketch    = source;
        m_hasPendingSketch = true;
        // NOT an error event. The documented order — setCircuit() then
        // setSketch() — always lands here, because setCircuit defers its load,
        // so raising "error" would fail every parent that surfaces error events
        // to the user or counts them in a test run. A distinct kind says
        // "deferred, not lost"; a parent with no sketchPending callback sees
        // nothing at all, which is the right default for a normal step.
        emitEvent( "sketchPending", QJsonValue( QString(
                   "no MCU on circuit yet — sketch held until one loads") ) );
        return false;
    }
    EditorWindow* ew = EditorWindow::self();
    if( !ew ){
        // Same reasoning as the missing-MCU case: hold it, don't lose it.
        m_pendingSketch    = source;
        m_hasPendingSketch = true;
        emitEvent( "sketchPending", QJsonValue( QString(
                   "editor not ready — sketch held") ) );
        return false;
    }

    // Past every early return, so this call is going to place the source. Drop
    // anything still held from an earlier failed attempt, or a later circuit
    // load would apply that stale copy over what is about to be written.
    m_hasPendingSketch = false;
    m_pendingSketch.clear();

    // If an editor tab is already open (auto-spawned when the MCU was placed),
    // overwrite its buffer in place. Otherwise stage a file under the MCU's
    // preferred extension and load it via the existing path-based flow so
    // CodeEditor::setFile auto-attaches the right compiler.
    CodeEditor* ce = ew->getCodeEditor();
    if( ce ){
        // setPlainText emits document-change signals that wake highlighters
        // and the line-number widget — same suspension risk as loadCirc.
        // Defer it so this bridge call returns without entering Qt's UI code.
        //
        // QPointer, never a raw pointer: this body runs an event-loop hop
        // later, and loading a circuit in the meantime calls resetEditor(),
        // which DELETES every CodeEditor. A raw capture then wrote into freed
        // memory and took the whole app down with
        // "RuntimeError: null function" from QWidgetTextControl::setContent.
        QPointer<CodeEditor> doc( ce );
        QString text = QString::fromStdString( source );
        QTimer::singleShot( 0, [this, doc, text](){
            if( doc ){ doc->setPlainText( text ); return; }

            // The tab was destroyed before this ran — a circuit load closed it
            // and opened its own. Re-hold the source and place it again right
            // away: waiting for the next setCircuit would strand it, because
            // the load that closed the tab has already run its own
            // applyPendingSketch().
            //
            // This terminates. Each extra pass needs a live editor to target,
            // and applyPendingSketch() gives up when there is no MCU, so the
            // chain ends at the first tab that survives its own event-loop hop.
            m_pendingSketch    = text.toStdString();
            m_hasPendingSketch = true;
            applyPendingSketch();
        });
        return true;
    }

    const QString ext  = Mcu::self()->defaultExtension();
    const QString path = MainWindow::self()->getTempPath( "parent_sketch" + ext );
    QFile f( path );
    if( !f.open( QIODevice::WriteOnly | QIODevice::Text ) ){
        emitError( std::string("setSketch: cannot stage source at ")
                   + path.toStdString() );
        return false;
    }
    f.write( source.c_str(), static_cast<qint64>( source.size() ) );
    f.close();
    // Same deferral as the loadCirc path above — loadFile walks into the
    // editor's open-file machinery (auto-compiler attach, highlighter rebuild)
    // which suspends. Post and return immediately.
    QTimer::singleShot( 0, [ew, path](){ ew->loadFile( path ); });
    return true;
}

std::string SimulIDEBridge::getSketch()
{
    EditorWindow* ew = EditorWindow::self();
    if( !ew ) return std::string();
    CodeEditor* ce = ew->getCodeEditor();
    if( !ce ) return std::string();
    return ce->toPlainText().toStdString();
}

std::string SimulIDEBridge::getProjectZip()
{
    // Delegate to CircuitWidget::buildProjectZip() so the web Share flow gets
    // exactly the same archive as the desktop "Save Project" download (circuit
    // .sim2 + one folder per MCU + project.json). Return it as base64 text so
    // the JS side can turn it back into bytes and upload it.
    if( !CircuitWidget::self() ) return std::string();
    return CircuitWidget::self()->buildProjectZip().toBase64().toStdString();
}

// ---------------------------------------------------------------------------
// Build + flash
// ---------------------------------------------------------------------------

void SimulIDEBridge::compileAndFlash()
{
    if( !EditorWindow::self() ){
        emitError( "compileAndFlash: editor not ready" );
        return;
    }
    // Async path: returns immediately, the build-finished lambda inside
    // Compiler::handleRemoteBuildResponse calls emitCompiled() once the
    // server reply lands.
    EditorWindow::self()->upload();
}

// ---------------------------------------------------------------------------
// Simulation lifecycle
// ---------------------------------------------------------------------------

void SimulIDEBridge::startSimulation()
{
    if( CircuitWidget::self() ) CircuitWidget::self()->powerCircOn();
}

void SimulIDEBridge::stopSimulation()
{
    if( CircuitWidget::self() ) CircuitWidget::self()->powerCircOff();
}

void SimulIDEBridge::pauseSimulation()
{
    if( CircuitWidget::self() ) CircuitWidget::self()->pauseCirc();
}

std::string SimulIDEBridge::getSimulationState()
{
    if( !Simulator::self() ) return "stopped";
    switch( Simulator::self()->simState() ){
        case SIM_RUNNING:  return "running";
        case SIM_PAUSED:   return "paused";
        case SIM_DEBUG:    return "debug";
        case SIM_STARTING: return "starting";
        case SIM_WAITING:  return "waiting";
        case SIM_ERROR:    return "error";
        case SIM_STOPPED:
        default:           return "stopped";
    }
}

// ---------------------------------------------------------------------------
// Timed run
// ---------------------------------------------------------------------------

// Picoseconds per time unit. The simulator counts circuit time in ps, so every
// unit here is exact — nothing in this API is millisecond-bound.
static bool psPerUnit( const QString& unit, double& mult )
{
    // "µs" spelled via its code point so the multiplier never depends on how
    // this file happens to be encoded/compiled.
    static const QString micro = QString( QChar(0x00B5) ) + "s";  // µs
    static const QString mu    = QString( QChar(0x03BC) ) + "s";  // Greek mu, some keyboards

    if( unit.isEmpty() || unit == "ms" ){ mult = 1e9; return true; }
    if( unit == "s"  )                  { mult = 1e12; return true; }
    if( unit == "us" || unit == micro
                     || unit == mu )    { mult = 1e6; return true; }
    if( unit == "ns" )                  { mult = 1e3; return true; }
    if( unit == "ps" )                  { mult = 1.0; return true; }
    return false;
}

// Circuit time in every unit, on one object, so parents don't re-derive it.
// NOTE on precision: JSON numbers are doubles, exact for integers below 2^53 —
// i.e. ps values stay exact up to ~2.5 hours of circuit time. The *Ms / *Us
// fields are convenience conversions and are fractional by nature.
static void addTimeFields( QJsonObject& obj, const char* prefix, uint64_t ps )
{
    obj[ QString(prefix)+"Ps" ] = (double)ps;
    obj[ QString(prefix)+"Ns" ] = (double)ps/1e3;
    obj[ QString(prefix)+"Us" ] = (double)ps/1e6;
    obj[ QString(prefix)+"Ms" ] = (double)ps/1e9;
}

bool SimulIDEBridge::runFor( double amount, const std::string& unit )
{
    Simulator* sim = Simulator::self();
    if( !sim || !CircuitWidget::self() ){
        emitError( "runFor: app not ready" );
        return false;
    }
    const QString u = QString::fromStdString( unit ).trimmed().toLower();
    double mult = 0;
    if( !psPerUnit( u, mult ) ){
        emitError( std::string("runFor: unknown unit '") + unit
                   + "' (expected s | ms | us | ns | ps)" );
        return false;
    }
    if( !(amount > 0) ){
        emitError( "runFor: amount must be > 0" );
        return false;
    }
    const double psD = amount*mult;
    if( psD < 1 ){
        emitError( "runFor: window rounds to 0 ps (1 ps is the smallest step)" );
        return false;
    }
    // Arm BEFORE starting: Simulator::runFor sets the frame rate for the window,
    // and startSim() reads it when it creates the sim timer.
    sim->runFor( (uint64_t)psD );

    // Get into a running state through CircuitWidget rather than
    // Simulator::startSim/resumeSim directly, so the toolbar, the status badge
    // and the "stateChange" event match what a manual Start/Resume would do.
    if( !sim->isRunning() )    CircuitWidget::self()->powerCircOn();
    else if( sim->isPaused() ) CircuitWidget::self()->pauseCirc();  // toggles: paused -> running
    return true;
}

void SimulIDEBridge::cancelRun()
{
    if( Simulator::self() ) Simulator::self()->cancelRunFor();
}

std::string SimulIDEBridge::getRunStatus()
{
    QJsonObject obj;
    obj["state"] = QString::fromStdString( getSimulationState() );

    Simulator* sim = Simulator::self();
    if( !sim ){
        obj["armed"] = false;
        addTimeFields( obj, "circTime", 0 );
        return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
    }
    const uint64_t now = sim->circTime();
    addTimeFields( obj, "circTime", now );
    obj["fps"]   = (double)sim->fps();
    obj["armed"] = sim->runForArmed();
    if( sim->runForArmed() ){
        addTimeFields( obj, "window", sim->runForWindow() );
        // A freshly armed window resolves its absolute target on the next frame;
        // until then the whole window is what remains.
        const uint64_t target = sim->runForTarget();
        if( target > now ){
            addTimeFields( obj, "target", target );
            addTimeFields( obj, "remaining", target-now );
        }
        else addTimeFields( obj, "remaining", sim->runForWindow() );
    }
    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

// ---------------------------------------------------------------------------
// View / zoom
// ---------------------------------------------------------------------------

bool SimulIDEBridge::zoom( const std::string& mode )
{
    if( !CircuitView::self() ){
        emitError( "zoom: CircuitView not ready" );
        return false;
    }
    // fitInView/resetTransform walk into Qt graphics code (scene layout,
    // viewport repaint) that can suspend via ASYNCIFY. Defer to the next
    // event-loop tick so this call returns synchronously — same pattern
    // as setCircuit / setSketch above.
    const QString m = QString::fromStdString( mode ).toLower();
    if( m == "fit" ){
        QTimer::singleShot( 0, [](){ if( CircuitView::self() ) CircuitView::self()->zoomToFit(); });
        return true;
    }
    if( m == "selected" ){
        QTimer::singleShot( 0, [](){ if( CircuitView::self() ) CircuitView::self()->zoomSelected(); });
        return true;
    }
    if( m == "scale1" || m == "1" || m == "reset" ){
        QTimer::singleShot( 0, [](){ if( CircuitView::self() ) CircuitView::self()->zoomOne(); });
        return true;
    }
    emitError( std::string("zoom: unknown mode '") + mode
               + "' (expected fit | scale1 | selected)" );
    return false;
}

bool SimulIDEBridge::setTheme( const std::string& mode )
{
    const QString m = QString::fromStdString( mode ).toLower();
    if( m != "light" && m != "dark" ){
        emitError( std::string("setTheme: unknown mode '") + mode
                   + "' (expected light | dark)" );
        return false;
    }
    if( !MainWindow::self() ){
        emitError( "setTheme: MainWindow not ready" );
        return false;
    }
    // applyTheme re-applies the stylesheet and repaints — Qt work that can
    // suspend under ASYNCIFY — so defer to the next event-loop tick and
    // return synchronously, matching zoom()/setCircuit() above.
    QTimer::singleShot( 0, [m](){ if( MainWindow::self() ) MainWindow::self()->applyTheme( m ); });
    return true;
}

std::string SimulIDEBridge::getCircuitImage( const std::string& mode )
{
    if( !CircuitView::self() ){
        emitError( "getCircuitImage: CircuitView not ready" );
        return std::string();
    }
    if( !Circuit::self() ){
        emitError( "getCircuitImage: Circuit not ready" );
        return std::string();
    }

    const QString m = mode.empty() ? QStringLiteral("view")
                                   : QString::fromStdString( mode ).toLower();

    // Drop any active selection before rendering: selected components/connectors
    // draw a highlight outline that would otherwise bleed into the captured
    // image. clearSelection() deselects every item so the snapshot shows the
    // circuit in its clean, unselected state. (QGraphicsScene::render below
    // repaints synchronously, so the deselect is reflected in this frame.)
    Circuit::self()->clearSelection();

    QPixmap pix;
    if( m == "view" || m.isEmpty() ){
        // The current viewport at the user's zoom/scroll, but CANVAS ONLY.
        // grab() would capture the CircuitView widget including the floating
        // component panel that overlays its left side (rendered as a grey
        // block). Render the SCENE for the visible area instead: overlay
        // widgets aren't scene items, so only the canvas + components appear.
        CircuitView* view = CircuitView::self();
        const QRectF source = view->mapToScene( view->viewport()->rect() ).boundingRect();
        const QSize  outSize = view->viewport()->size();
        pix = QPixmap( outSize );
        pix.fill( QColor( 255, 255, 255 ) );   // fallback; Circuit::drawBackground repaints it
        QPainter painter( &pix );
        painter.setRenderHint( QPainter::Antialiasing, true );
        Circuit::self()->render( &painter, QRectF( QPointF(0,0), outSize ), source );
        painter.end();
    }
    else if( m == "fit" ){
        // Render the full scene (itemsBoundingRect) into a fixed-resolution
        // pixmap so the parent gets the whole circuit regardless of how
        // the viewport is currently positioned.
        QRectF rect = Circuit::self()->itemsBoundingRect();
        if( rect.isEmpty() ) rect = QRectF( 0, 0, 800, 600 );
        // 2x pixel density on each side for a sharper image (capped at a
        // reasonable upper bound so we don't allocate a huge bitmap).
        const int maxDim = 4096;
        qreal scale = 2.0;
        if( rect.width() * scale > maxDim ) scale = maxDim / rect.width();
        if( rect.height()* scale > maxDim ) scale = qMin( scale, maxDim / rect.height() );

        // A fixed 24px margin on every side, so the circuit never touches the
        // image edge. The circuit renders into the inset inner rect.
        const int margin = 24;
        QSize inner( int(rect.width() * scale), int(rect.height() * scale) );
        QSize outSize( inner.width() + 2*margin, inner.height() + 2*margin );
        pix = QPixmap( outSize );
        pix.fill( QColor( 255, 255, 255 ) );   // light canvas background (Theme::canvasBg light)
        QPainter painter( &pix );
        painter.setRenderHint( QPainter::Antialiasing, true );
        Circuit::self()->render( &painter,
                                 QRectF( margin, margin, inner.width(), inner.height() ),
                                 rect );
        painter.end();
    }
    else {
        emitError( std::string("getCircuitImage: unknown mode '") + mode
                   + "' (expected view | fit)" );
        return std::string();
    }

    QByteArray bytes;
    QBuffer buf( &bytes );
    if( !buf.open( QIODevice::WriteOnly )
     || !pix.save( &buf, "PNG" ) )
    {
        emitError( "getCircuitImage: PNG encode failed" );
        return std::string();
    }
    // Return as a data URL so the parent can use it directly as <img src>.
    QByteArray b64 = bytes.toBase64();
    std::string out;
    out.reserve( 22 + b64.size() );
    out.append( "data:image/png;base64," );
    out.append( b64.constData(), b64.size() );
    return out;
}

// ---------------------------------------------------------------------------
// Component inventory
// ---------------------------------------------------------------------------
//
// listMeters and listControllables each expose a *slice* of the schematic:
// what can be read, and what can be driven. Neither of them sees a Resistor, a
// Capacitor or a Diode, so a parent asking "did the student actually use a
// capacitor?" has nothing to check against. listComponents fills that gap.
//
// Parts are keyed by the type id the component picker uses
// (LibraryItem::type()): ItemLibrary::createItem() hands it to the constructor,
// so Component::itemType() carries it verbatim. That is the same vocabulary the
// parent already uses for its component allowlist (FeatureGate, from
// sessionStorage["simulide_features"]), so a task can reuse those strings.
//
// Circuit::compList() holds top-level components only — a SubCircuit keeps its
// internal parts in its own list — so a 74xx chip never satisfies a requirement
// for the gates hidden inside it.

// Items that live in compList but are annotations or wiring plumbing rather
// than parts the user placed to build the circuit. The list lives in
// ComponentProbe so listComponents() and readAllComponents() cover exactly the
// same set of parts and cannot drift apart.
static bool isAnnotationItem( const QString& type )
{
    return ComponentProbe::isAnnotationItem( type );
}

// The part's primary numeric property. Defined in ComponentProbe so
// listComponents() and readComponent() cannot report different values for the
// same part; see componentprobe.h.
static ComProperty* mainValueProp( Component* c )
{
    return ComponentProbe::mainValueProp( c );
}

std::string SimulIDEBridge::listComponents()
{
    QJsonArray arr;
    if( Circuit::self() ){
        for( Component* c : *Circuit::self()->compList() ){
            if( !c ) continue;
            const QString type = c->itemType();
            if( isAnnotationItem( type ) ) continue;

            QJsonObject obj;
            obj["id"]    = c->getUid();
            obj["label"] = c->idLabel();
            obj["type"]  = type;

            // Chips carry their identity in the device name, not the type id:
            // every 74xx / optocoupler / digipot is itemType "Subcircuit" and
            // every AVR/PIC is "MCU". Report it so a task can require "74HC00"
            // or "atmega328" instead of merely "some subcircuit". static_cast,
            // not dynamic_cast: RTTI is intentionally limited in WASM builds
            // and itemType() is the project-wide identity check (same rule as
            // readMeterValue / readControllableProps below).
            if( type == "Subcircuit" || type == "MCU" ){
                const QString device = static_cast<Chip*>(c)->name();
                if( !device.isEmpty() ) obj["device"] = device;
            }

            // Primary value in base SI units, so a parent can validate "a 1 kΩ
            // resistor" and not just "a resistor". valueStr is what the user
            // sees on the canvas ("1 kΩ"), unit is the displayed unit.
            if( ComProperty* vp = mainValueProp( c ) ){
                obj["valueProp"] = vp->name();
                obj["value"]     = vp->getValue();
                obj["valueStr"]  = vp->getValStr();
                obj["unit"]      = vp->unit();
            }
            arr.append( obj );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

// ---------------------------------------------------------------------------
// Component probe — live voltages and currents
// ---------------------------------------------------------------------------
//
// See the long contract note in jsbridge.h and planning/COMPONENT_PROBE_PLAN.md.
// The only thing worth repeating at the call site: the refresh below is what
// makes these readings LIVE rather than one animation frame stale, and it joins
// the simulation worker — hence exactly one refresh per call, and one call per
// batch. All three are pure reads; nothing here suspends, so no deferral is
// needed (see the ASYNCIFY rule at the top of jsbridge.h).

static void refreshCurrents()
{
    if( Simulator::self() ) Simulator::self()->updateCurrentsNow();
}

std::string SimulIDEBridge::readComponent( const std::string& id )
{
    if( !Circuit::self() ) return "null";
    Component* c = Circuit::self()->getCompById( QString::fromStdString( id ) );
    if( !c ) return "null";

    refreshCurrents();

    QJsonObject obj = ComponentProbe::probe( c );
    if( obj.isEmpty() ) return "null";
    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::readAllComponents()
{
    if( !Circuit::self() ) return "[]";

    refreshCurrents();   // ONCE for the whole sweep — see the note above

    QJsonArray arr = ComponentProbe::probeAll();
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::readPin( const std::string& pinId )
{
    if( !Circuit::self() ) return "null";
    Pin* pin = Circuit::self()->getPin( QString::fromStdString( pinId ) );
    if( !pin ) return "null";

    refreshCurrents();

    QJsonObject obj = ComponentProbe::probePin( pin );
    if( obj.isEmpty() ) return "null";
    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

// ---------------------------------------------------------------------------
// Meter readings
// ---------------------------------------------------------------------------

// Returns true if `c` is one of the recognised meter types and fills
// `value` and `unit` with its current reading. Probe and FreqMeter aren't
// Meter subclasses, so the dispatch is by itemType() string rather than
// dynamic_cast (RTTI is intentionally limited in WASM builds).
//
// With `live` set, a Voltimeter/Amperimeter is read straight from its pins
// instead of from the value it last displayed. That matters to any caller
// driving the circuit programmatically: the displayed value is refreshed by
// updateStep(), which Simulator::timerEvent calls at the GUI frame rate
// (m_fps = 20, so every 50 ms and longer under load), so a read taken shortly
// after changing an input returns the value from before the change. Every
// other meter type here already reports live, or is time-averaged by nature
// (FreqMeter) and so ignores the flag.
static bool readMeterValue( Component* c, double& value, QString& unit, bool live = false )
{
    const QString t = c->itemType();
    if( t == "Voltimeter" || t == "Amperimeter" ){
        Meter* m = static_cast<Meter*>(c);
        value = live ? m->liveValue() : m->getReading();
        unit  = m->getUnit();
        return true;
    }
    if( t == "Probe" ){
        value = static_cast<Probe*>(c)->getVoltage();
        unit  = "V";
        return true;
    }
    if( t == "FreqMeter" ){
        value = static_cast<FreqMeter*>(c)->getFrequency();
        unit  = "Hz";
        return true;
    }
    if( t == "DigitalOutput" ){
        // Surface the digital state as a plain 0/1 numeric so parents can
        // read it the same way as Probe (value+unit). The actual analog
        // voltage is exposed alongside via meterDescriptor's extras below.
        value = static_cast<DigitalOutput*>(c)->out() ? 1.0 : 0.0;
        unit  = "";
        return true;
    }
    if( t == "DigitalOutputBus" ){
        // Encode the MSB-first bit string as an integer in `value` so the
        // common meter shape still works; meterDescriptor adds `state` and
        // `bits` alongside for parents that want the raw string.
        value = (double)static_cast<DigitalOutputBus*>(c)->stateInt();
        unit  = "";
        return true;
    }
    if( t == "7 Seg BCD" || t == "7-Seg BCD" ){
        // Displayed hex digit 0..15. meterDescriptor adds the "hex" char
        // (0-9,A-F) alongside so parents can validate against what the user
        // sees on the display.
        value = (double)static_cast<SevenSegmentBCD*>(c)->value();
        unit  = "";
        return true;
    }
    if( t == "Led" ){
        // Single LED as a digital 0/1 output.
        value = static_cast<LedBase*>(c)->isOn() ? 1.0 : 0.0;
        unit  = "";
        return true;
    }
    if( t == "LedBar" ){
        // Encode the bar's bit pattern (index 0 first) as an integer so the
        // common meter shape still works; meterDescriptor adds `state` and
        // `bits` for parents that validate against the raw bit string.
        QString s = static_cast<LedBar*>(c)->state();
        value = (double)s.toInt( nullptr, 2 );
        unit  = "";
        return true;
    }
    if( t == "LedMatrix" ){
        // Count of lit LEDs as a representative numeric; the full pattern is
        // surfaced via `state` / `rows` / `cols` in meterDescriptor.
        QString s = static_cast<LedMatrix*>(c)->state();
        value = (double)s.count( '1' );
        unit  = "";
        return true;
    }
    return false;
}

static QJsonObject meterDescriptor( Component* c, bool withValue, bool live = false )
{
    double value = 0;
    QString unit;
    bool ok = readMeterValue( c, value, unit, live );
    if( !ok ) return QJsonObject();

    QJsonObject obj;
    obj["id"]    = c->getUid();
    obj["label"] = c->idLabel();
    obj["type"]  = c->itemType();
    obj["unit"]  = unit;
    if( withValue ){
        obj["value"] = value;
        // Digital meters expose extra fields alongside the numeric value
        // so parents don't have to re-derive bit patterns from an int.
        const QString t = c->itemType();
        if( t == "DigitalOutput" ){
            DigitalOutput* x = static_cast<DigitalOutput*>(c);
            obj["state"]   = x->out();
            obj["voltage"] = x->voltage();
        }
        else if( t == "DigitalOutputBus" ){
            DigitalOutputBus* x = static_cast<DigitalOutputBus*>(c);
            obj["state"] = x->state();   // MSB-first "0"/"1" string
            obj["bits"]  = x->bits();
        }
        else if( t == "7 Seg BCD" || t == "7-Seg BCD" ){
            int v = static_cast<SevenSegmentBCD*>(c)->value() & 0x0F;
            // Hex character the display shows: 0-9 then A-F.
            obj["hex"] = QString( QChar( v < 10 ? ('0'+v) : ('A'+v-10) ) );
        }
        else if( t == "Led" ){
            obj["state"] = static_cast<LedBase*>(c)->isOn();
        }
        else if( t == "LedBar" ){
            LedBar* x = static_cast<LedBar*>(c);
            obj["state"] = x->state();   // one char per LED, index 0 first
            obj["bits"]  = x->size();
        }
        else if( t == "LedMatrix" ){
            LedMatrix* x = static_cast<LedMatrix*>(c);
            obj["state"] = x->state();   // rows*cols chars, row-major
            obj["rows"]  = x->rows();
            obj["cols"]  = x->cols();
        }
    }
    return obj;
}

std::string SimulIDEBridge::listMeters()
{
    QJsonArray arr;
    if( Circuit::self() ){
        for( Component* c : *Circuit::self()->compList() ){
            QJsonObject obj = meterDescriptor( c, /*withValue*/ false );
            if( !obj.isEmpty() ) arr.append( obj );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::readMeter( const std::string& id )
{
    if( !Circuit::self() ) return "null";
    Component* c = Circuit::self()->getCompById( QString::fromStdString( id ) );
    if( !c ) return "null";

    QJsonObject obj = meterDescriptor( c, /*withValue*/ true );
    if( obj.isEmpty() ) return "null";
    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

// Same shape as readMeter(), but reads the meter at this instant instead of
// returning the value it last displayed.
//
// readMeter() is bounded by the GUI frame rate — see readMeterValue() — which
// makes it unsuitable for a testbench that sets an input and then measures the
// response: within one frame of the change it still reports the previous
// value. This is the call to use when driving the circuit programmatically.
std::string SimulIDEBridge::readMeterLive( const std::string& id )
{
    if( !Circuit::self() ) return "null";
    Component* c = Circuit::self()->getCompById( QString::fromStdString( id ) );
    if( !c ) return "null";

    QJsonObject obj = meterDescriptor( c, /*withValue*/ true, /*live*/ true );
    if( obj.isEmpty() ) return "null";
    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::readAllMeters()
{
    QJsonArray arr;
    if( Circuit::self() ){
        for( Component* c : *Circuit::self()->compList() ){
            QJsonObject obj = meterDescriptor( c, /*withValue*/ true );
            if( !obj.isEmpty() ) arr.append( obj );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

// ---------------------------------------------------------------------------
// Display capture
// ---------------------------------------------------------------------------
//
// Every screen-like part draws its visible state inside its own paint():
// the character LCDs rasterise DDRAM through a font atlas, the OLED/GLCD
// controllers blit their frame buffer, the TFTs push a QImage, and the LED
// modules fill one shape per LED. So "what does the display show?" is
// answerable by re-running that paint into an offscreen pixmap — no extra
// per-controller readback API, and the picture is by construction identical
// to what the user sees on the canvas.
//
// We deliberately do NOT go through QGraphicsScene::render() here (the way
// getCircuitImage does). render() would draw Circuit::drawBackground — the
// canvas colour and grid — plus any neighbouring component whose bounds
// overlap the display's. Walking the item's own subtree instead yields the
// part alone on a transparent background, which is what a parent wants to
// drop into a report or an <img> next to the schematic.

// Type id -> coarse display family. Empty string means "not a display", so
// this doubles as the membership test. Keys are Component::itemType() values,
// i.e. LibraryItem::type() — the same vocabulary listComponents() reports.
static QString displayKind( const QString& type )
{
    // Character LCD modules (DDRAM + character generator).
    if( type == "Hd44780"       ) return "lcd";
    if( type == "Aip31068_i2c"  ) return "lcd";

    // Monochrome graphic LCDs (fixed-resolution, 1 bit per pixel).
    if( type == "Ks0108"        ) return "glcd";
    if( type == "Pcd8544"       ) return "glcd";

    // OLED panels (SSD1306-family controllers).
    if( type == "Ssd1306"       ) return "oled";
    if( type == "Sh1107"        ) return "oled";

    // Colour TFT panels.
    if( type == "Ili9341"       ) return "tft";
    if( type == "St7735"        ) return "tft";
    if( type == "Pcf8833"       ) return "tft";
    if( type == "GC9A01A"       ) return "tft";
    if( type == "St7789"        ) return "tft";   // St77xx -> TftController

    // LED modules. Not "displays" in the panel sense, but they are the parts
    // a beginner's sketch actually lights up, and a parent asking for "the
    // display images" wants these in the same sweep.
    if( type == "LedMatrix"       ) return "matrix";
    if( type == "Max72xx_matrix"  ) return "matrix";
    if( type == "WS2812"          ) return "matrix";
    if( type == "Seven Segment"   ) return "segment";
    if( type == "7 Seg BCD" || type == "7-Seg BCD" ) return "segment";
    if( type == "LedBar"          ) return "led";
    if( type == "Led"             ) return "led";
    if( type == "LedRgb"          ) return "led";
    if( type == "GroundedLed"     ) return "led";

    return QString();
}

// Paint one QGraphicsItem and its children into `p`, positioning each by its
// own sceneTransform(). The caller has already set the world transform that
// maps scene coordinates into the pixmap, so combining (combine = true) puts
// every item exactly where it sits on the canvas relative to its siblings.
//
// childItems() is returned in stacking order, so painting the parent first
// and then walking the list reproduces the scene's z-order within the subtree.
static void paintItemTree( QGraphicsItem* item, QPainter* p, bool withChildren = true )
{
    if( !item || !item->isVisible() ) return;

    p->save();
    p->setWorldTransform( item->sceneTransform(), /*combine*/ true );
    p->setOpacity( item->effectiveOpacity() );

    QStyleOptionGraphicsItem opt;
    opt.exposedRect = item->boundingRect();
    opt.rect        = item->boundingRect().toRect();
    opt.state       = QStyle::State_None;   // never the "selected" look
    item->paint( p, &opt, nullptr );
    p->restore();

    if( !withChildren ) return;
    for( QGraphicsItem* child : item->childItems() ) paintItemTree( child, p );
}

// PNG data URL of what `c` DISPLAYS — the LCD glass / OLED panel / TFT image
// alone, cropped by Component::screenRect(), with no PCB, bezel, pins or id
// label around it. Transparent background, `scale` device pixels per scene
// unit. Empty string if the component has no drawable area or the encode
// fails.
//
// Parts that report an empty screenRect() have no distinct screen (the LED
// modules: a matrix, a 7-segment, a bar — the part itself is the picture), so
// those fall back to the component body. Nothing else changes for them.
static std::string renderComponentImage( Component* c, double scale )
{
    if( !c ) return std::string();

    if( scale <= 0 )  scale = 3.0;    // sane default: readable LCD text
    if( scale <  0.5 ) scale = 0.5;
    if( scale > 16.0 ) scale = 16.0;

    // The screen, if the part has one. Everything a real panel shows is drawn
    // by the component's own paint(), never by a child item — so when we crop
    // to the glass we also skip the subtree (pins and the id label), which is
    // outside the crop anyway and only costs paint calls.
    QRectF localRect     = c->screenRect();
    const bool isScreen  = !localRect.isEmpty();
    qreal pad            = 0;         // a screen capture is flush to the glass

    if( !isScreen ){
        // No distinct screen: fall back to the whole part. boundingRect() is
        // the body the component draws itself, childrenBoundingRect() adds the
        // pins and label items.
        localRect = c->boundingRect() | c->childrenBoundingRect();
        pad = 2.0;                    // room for antialiased edges / pin caps
    }
    if( localRect.isEmpty() ) return std::string();

    // Mapped to the scene so a rotated or flipped part still gets a tight
    // upright frame.
    QRectF sceneRect = c->mapToScene( localRect ).boundingRect();
    if( sceneRect.isEmpty() ) return std::string();
    sceneRect.adjust( -pad, -pad, pad, pad );

    // Cap the allocation: a 16x capture of a big TFT could otherwise ask for
    // a bitmap far larger than anything a parent page can use.
    const int maxDim = 4096;
    if( sceneRect.width()  * scale > maxDim ) scale = maxDim / sceneRect.width();
    if( sceneRect.height() * scale > maxDim ) scale = qMin( scale, maxDim / sceneRect.height() );

    const int w = qMax( 1, int( std::ceil( sceneRect.width()  * scale ) ) );
    const int h = qMax( 1, int( std::ceil( sceneRect.height() * scale ) ) );

    QPixmap pix( w, h );
    pix.fill( Qt::transparent );

    QPainter painter( &pix );
    painter.setRenderHint( QPainter::Antialiasing, true );
    painter.setRenderHint( QPainter::SmoothPixmapTransform, true );
    painter.scale( scale, scale );
    painter.translate( -sceneRect.topLeft() );   // scene coords -> pixmap
    paintItemTree( c, &painter, /*withChildren*/ !isScreen );
    painter.end();

    QByteArray bytes;
    QBuffer buf( &bytes );
    if( !buf.open( QIODevice::WriteOnly ) || !pix.save( &buf, "PNG" ) )
        return std::string();

    QByteArray b64 = bytes.toBase64();
    std::string out;
    out.reserve( 22 + b64.size() );
    out.append( "data:image/png;base64," );
    out.append( b64.constData(), b64.size() );
    return out;
}

// Descriptor for one display: identity, geometry, and whatever structured
// state the concrete type can report. `kind` must be non-empty (caller has
// already run displayKind).
static QJsonObject displayDescriptor( Component* c, const QString& kind )
{
    QJsonObject obj;
    obj["id"]    = c->getUid();
    obj["label"] = c->idLabel();
    obj["type"]  = c->itemType();
    obj["kind"]  = kind;

    // What getDisplayImage() will actually return for this part: the glass
    // alone (screenOnly true) or, for the LED modules that have no distinct
    // screen, the whole part. width/height are that capture's footprint in
    // scene units, so a parent can lay out a preview grid before fetching any
    // image.
    QRectF r = c->screenRect();
    const bool screenOnly = !r.isEmpty();
    if( !screenOnly ) r = c->boundingRect() | c->childrenBoundingRect();

    obj["screenOnly"] = screenOnly;
    obj["width"]      = r.width();
    obj["height"]     = r.height();

    // Panel geometry, where the controller exposes it. static_cast by
    // itemType() (not dynamic_cast) — same RTTI rule as readMeterValue.
    const QString t = c->itemType();
    if( t == "Hd44780" || t == "Aip31068_i2c" ){
        Hd44780_Base* d = static_cast<Hd44780_Base*>(c);
        obj["rows"] = d->rows();
        obj["cols"] = d->cols();
    }
    else if( t == "Ssd1306" || t == "Sh1107" ){
        OledController* d = static_cast<OledController*>(c);
        obj["pixelWidth"]  = d->width();
        obj["pixelHeight"] = d->height();
    }
    else if( kind == "tft" ){
        // Every colour panel here derives from TftController (St77xx for the
        // St77xx family, directly for Pcf8833), which tracks the resolution
        // the sketch configured.
        TftController* d = static_cast<TftController*>(c);
        obj["pixelWidth"]  = d->displayWidth();
        obj["pixelHeight"] = d->displayHeight();
    }
    else if( t == "Ks0108" ){    // controller-fixed geometry
        obj["pixelWidth"]  = 128;
        obj["pixelHeight"] = 64;
    }
    else if( t == "Pcd8544" ){
        obj["pixelWidth"]  = 84;
        obj["pixelHeight"] = 48;
    }

    // The LED family already reports a machine-readable state through the
    // meter surface (bit strings, segment digit, on/off). Carry those fields
    // across so a parent can assert on the value AND show the picture without
    // a second call into listMeters/readMeter.
    QJsonObject meter = meterDescriptor( c, /*withValue*/ true );
    for( const QString& key : { QStringLiteral("value"), QStringLiteral("state"),
                                QStringLiteral("bits"),  QStringLiteral("hex"),
                                QStringLiteral("rows"),  QStringLiteral("cols") } )
    {
        if( meter.contains( key ) && !obj.contains( key ) ) obj[key] = meter.value( key );
    }
    return obj;
}

std::string SimulIDEBridge::listDisplays()
{
    QJsonArray arr;
    if( Circuit::self() ){
        for( Component* c : *Circuit::self()->compList() ){
            if( !c ) continue;
            const QString kind = displayKind( c->itemType() );
            if( kind.isEmpty() ) continue;
            arr.append( displayDescriptor( c, kind ) );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

// ---------------------------------------------------------------------------
// Custom glyph resolution (CGRAM -> characters)
// ---------------------------------------------------------------------------
//
// A sketch that renders a non-Latin script on an HD44780 uploads its own 5x8
// bitmaps into CGRAM and prints codes 0-7. The controller has no idea those
// cells mean "मे" or "र" — that mapping exists only in the sketch. Decoding it
// back is a dictionary lookup, not a hard problem, PROVIDED the dictionary is
// available. Two ways to get one, tried in this order:
//
//   1. setGlyphMap( json ) — the parent hands over { "<bitmap>": "<text>" }
//      once. Exact, and the obvious choice when the font is fixed and known.
//
//   2. Failing that, the glyph tables are harvested straight out of the loaded
//      sketch: an 8-element byte array whose values all fit in 5 bits is a
//      CGRAM glyph and essentially nothing else, so each one is keyed by its
//      bitmap and labelled with the variable name the author gave it. Zero
//      setup, and the names come from the user's own source.
//
// Keys are the bitmap strings cgramGlyphs() produces ("01110/10001/...").
// A fixed font uploads byte-identical bitmaps every time, so the key is stable.

static QHash<QString, QString> s_glyphMap;   // explicit, from setGlyphMap

// One CGRAM glyph's bitmap key from its 8 row bytes, in the same shape
// Hd44780_Base::cgramGlyphs() emits: 8 rows of 5 chars, MSB leftmost, '/'-joined.
static QString glyphKeyFromBytes( const QVector<int>& rows )
{
    QStringList out;
    for( int v : rows ){
        QString bits;
        for( int x=4; x>=0; x-- ) bits.append( (v >> x) & 1 ? '1' : '0' );
        out.append( bits );
    }
    return out.join( '/' );
}

// Parse one initialiser value: 0x0E, 0b01110, B01110 (Arduino), or decimal.
// Returns -1 for anything else, which disqualifies the whole array.
static int parseGlyphByte( QString tok )
{
    tok = tok.trimmed();
    if( tok.isEmpty() ) return -1;

    bool ok = false;
    int v = -1;
    if(      tok.startsWith( "0x", Qt::CaseInsensitive ) ) v = tok.mid(2).toInt( &ok, 16 );
    else if( tok.startsWith( "0b", Qt::CaseInsensitive ) ) v = tok.mid(2).toInt( &ok, 2 );
    else if( tok.startsWith( "B" ) && tok.size() > 1 )     v = tok.mid(1).toInt( &ok, 2 );
    else                                                   v = tok.toInt( &ok, 10 );

    return ok ? v : -1;
}

// Every "{ v0, ..., v7 }" group inside `body`, as bitmap keys. Groups that
// aren't 8 values, or hold a value wider than 5 bits, are skipped — that
// filter is what keeps ordinary byte arrays out of the glyph table.
static QStringList glyphKeysInBraces( const QString& body )
{
    QStringList keys;
    static const QRegularExpression group( "\\{([^{}]*)\\}" );

    QRegularExpressionMatchIterator it = group.globalMatch( body );
    while( it.hasNext() )
    {
        const QStringList toks = it.next().captured(1).split( ',' );
        if( toks.size() != 8 ){ keys.append( QString() ); continue; }

        QVector<int> rows;
        bool good = true;
        for( const QString& t : toks ){
            int v = parseGlyphByte( t );
            if( v < 0 || v > 0x1F ){ good = false; break; }
            rows.append( v );
        }
        keys.append( good ? glyphKeyFromBytes( rows ) : QString() );
    }
    return keys;
}

// bitmap -> the name the sketch gave that glyph. Recomputed per call: the user
// can edit and re-flash between reads, and the sketch is a few KB of text.
static QHash<QString, QString> sketchGlyphNames()
{
    QHash<QString, QString> names;

    EditorWindow* ew = EditorWindow::self();
    if( !ew ) return names;
    CodeEditor* ce = ew->getCodeEditor();
    if( !ce ) return names;
    const QString src = ce->toPlainText();
    if( src.isEmpty() ) return names;

    // byte name[8] = {...};  |  const uint8_t name[][8] PROGMEM = {{...},{...}};
    static const QRegularExpression decl(
        "(?:const\\s+)?(?:static\\s+)?(?:unsigned\\s+)?"
        "(?:byte|uint8_t|u8|char)\\s+(\\w+)\\s*"
        "(\\[[^\\]]*\\]\\s*)+(?:PROGMEM\\s*)?=\\s*(\\{(?:[^{}]|\\{[^{}]*\\})*\\})" );

    QRegularExpressionMatchIterator it = decl.globalMatch( src );
    while( it.hasNext() )
    {
        QRegularExpressionMatch m = it.next();
        const QString name = m.captured(1);
        const QStringList keys = glyphKeysInBraces( m.captured(3) );

        // A single glyph keeps the plain variable name; a table of them gets
        // an index, so "glyphs[3]" still points at a specific row of source.
        const bool many = keys.size() > 1;
        for( int i=0; i<keys.size(); i++ ){
            if( keys.at(i).isEmpty() ) continue;
            const QString label = many ? QString("%1[%2]").arg( name ).arg( i ) : name;
            names.insert( keys.at(i), label );   // later definition wins
        }
    }
    return names;
}

// The text a CGRAM bitmap stands for, or an empty string when nothing knows.
static QString resolveGlyph( const QString& bitmap,
                             const QHash<QString, QString>& fromSketch )
{
    if( bitmap.isEmpty() ) return QString();
    if( s_glyphMap.contains( bitmap ) ) return s_glyphMap.value( bitmap );
    return fromSketch.value( bitmap );
}

bool SimulIDEBridge::setGlyphMap( const std::string& jsonMap )
{
    // Empty string / "null" / "{}" clears it and falls back to sketch names.
    const QByteArray raw = QByteArray::fromStdString( jsonMap );
    if( raw.trimmed().isEmpty() ){ s_glyphMap.clear(); return true; }

    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson( raw, &err );
    if( err.error != QJsonParseError::NoError ){
        emitError( std::string("setGlyphMap: bad JSON: ")
                   + err.errorString().toStdString() );
        return false;
    }
    if( doc.isNull() ){ s_glyphMap.clear(); return true; }
    if( !doc.isObject() ){
        emitError( "setGlyphMap: expected an object of { bitmap: text }" );
        return false;
    }

    s_glyphMap.clear();
    const QJsonObject obj = doc.object();
    for( auto it = obj.begin(); it != obj.end(); ++it )
        s_glyphMap.insert( it.key(), it.value().toString() );
    return true;
}

std::string SimulIDEBridge::getGlyphMap()
{
    // Both layers, so a parent can see what the sketch scan found on its own
    // and turn it into an explicit map without guessing the key format.
    QJsonObject explicitMap;
    for( auto it = s_glyphMap.begin(); it != s_glyphMap.end(); ++it )
        explicitMap.insert( it.key(), it.value() );

    QJsonObject sketchMap;
    const QHash<QString, QString> found = sketchGlyphNames();
    for( auto it = found.begin(); it != found.end(); ++it )
        sketchMap.insert( it.key(), it.value() );

    QJsonObject out;
    out["explicit"] = explicitMap;   // from setGlyphMap
    out["sketch"]   = sketchMap;     // harvested from the loaded source
    return QJsonDocument( out ).toJson( QJsonDocument::Compact ).toStdString();
}

// ---------------------------------------------------------------------------
// Serial
// ---------------------------------------------------------------------------
//
// A serial terminal is how most microcontroller exercises report anything, so
// this is the surface a testbench asserts on most often. The capture itself
// lives in TransModule (headless, always on, cleared at stamp); everything here
// is presentation.

// The endpoint behind a component, or nullptr if it is not a serial terminal.
//
// SerialTerm only. SerialPort is compiled out of this build entirely
// (#ifndef __EMSCRIPTEN__ — it proxies a real host port), so there is nothing
// to branch on here and nothing to include.
static TransModule* serialEndpoint( Component* c )
{
    if( !c || c->itemType() != "SerialTerm" ) return nullptr;
    return static_cast<SerialTerm*>( c );
}

// Latin-1 rather than UTF-8, deliberately.
//
// A serial log is bytes, not text: a sketch may print 0x80-0xFF for a degree
// sign, a checksum or plain binary. Decoding as UTF-8 would turn every such
// byte into U+FFFD and — worse — silently merge adjacent bytes into one
// replacement character, so a testbench could not count what it received.
// Latin-1 maps every byte 1:1 to a codepoint, so the string round-trips and
// its length is the byte count.
static QString serialText( const QByteArray& raw )
{
    return QString::fromLatin1( raw );
}

// `dropped` is the head of `text` — the bytes the MCU sent that the cap threw
// away — and nothing else, because that is the number a reader has to act on:
// non-zero means the log it is looking at is missing its beginning. The other
// direction is reported separately rather than summed into it: adding the two
// made a caller that only ever overflowed the buffer it WRITES conclude that
// the output it READS was truncated, and made a real truncation of the output
// indistinguishable from one of the input.
static QJsonObject serialDescriptor( Component* c, TransModule* t )
{
    QJsonObject obj;
    obj["id"]          = c->getUid();
    obj["label"]       = c->idLabel();
    obj["type"]        = c->itemType();
    obj["baud"]        = static_cast<SerialTerm*>( c )->baudRate();
    obj["bytesIn"]     = t->inBuffer().size();
    obj["bytesOut"]    = t->outBuffer().size();
    obj["dropped"]     = (double)t->inDropped();
    obj["droppedSent"] = (double)t->outDropped();
    return obj;
}

// Resolve a component id to its serial endpoint, reporting why it failed.
// readSerial / writeSerial / clearSerial all need exactly this preamble and
// only ever differed in the name they put in the message.
static TransModule* serialById( const std::string& id, const char* who,
                                Component** comp=nullptr )
{
    const std::string prefix = std::string( who )+": ";
    if( !Circuit::self() ){
        SimulIDEBridge::instance()->emitError( prefix+"no circuit" );
        return nullptr;
    }
    Component* c = Circuit::self()->getCompById( QString::fromStdString( id ) );
    TransModule* t = serialEndpoint( c );
    if( !t ){
        SimulIDEBridge::instance()->emitError( prefix+"not a serial terminal: "+id );
        return nullptr;
    }
    if( comp ) *comp = c;
    return t;
}

std::string SimulIDEBridge::listSerials()
{
    QJsonArray arr;
    if( Circuit::self() ){
        for( Component* c : *Circuit::self()->compList() ){
            TransModule* t = serialEndpoint( c );
            if( !t ) continue;
            arr.append( serialDescriptor( c, t ) );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::readSerial( const std::string& id )
{
    Component* c = nullptr;
    // "null", not "": this method's contract is a JSON document, and a caller
    // doing JSON.parse on the result would throw a SyntaxError on an empty
    // string — which is what a stale id after a circuit reload produces.
    TransModule* t = serialById( id, "readSerial", &c );
    if( !t ) return "null";

    QJsonObject obj = serialDescriptor( c, t );

    const QString text = serialText( t->inBuffer() );
    obj["text"] = text;
    obj["sent"] = serialText( t->outBuffer() );

    // Split into COMPLETE lines only. The trailing fragment is handed back
    // separately as `partial`: a half-printed line is not a line yet, and a
    // parent polling in the middle of a println would otherwise match on it and
    // report a pass the sketch has not earned.
    QJsonArray lines;
    QString partial;
    if( !text.isEmpty() )
    {
        // Keep empty parts: a blank line between two prints is real output and
        // dropping it would shift every index a testbench counts on.
        QStringList parts = text.split( '\n' );
        partial = parts.takeLast();               // after the last \n, possibly ""
        for( QString& l : parts ){
            if( l.endsWith( '\r' ) ) l.chop( 1 ); // CRLF and bare LF read alike
            lines.append( l );
        }
    }
    obj["lines"]   = lines;
    obj["partial"] = partial;

    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

bool SimulIDEBridge::writeSerial( const std::string& id, const std::string& text )
{
    Component* c = nullptr;
    TransModule* t = serialById( id, "writeSerial", &c );
    if( !t ) return false;

    // Same byte-for-byte rule as reading: whatever the caller put in the string
    // is what goes on the wire. A codepoint above U+00FF has no byte to go to —
    // toLatin1() substitutes '?' (0x3F) for it and reports nothing, so the MCU
    // would receive a byte the caller never sent while writeSerial returned
    // true. An em-dash or an accented character pasted into a payload is enough
    // to hit it. Refuse the whole write and say which character did it, rather
    // than send a corrupted one.
    const QString str = QString::fromStdString( text );
    for( const QChar ch : str )
    {
        if( ch.unicode() <= 0xFF ) continue;
        emitError( "writeSerial: payload is not byte data — U+"
                 + QString::number( ch.unicode(), 16 ).toUpper().rightJustified( 4, '0' )
                       .toStdString()
                 + " has no single-byte encoding (a serial line carries 0x00-0xFF)" );
        return false;
    }
    QByteArray data = str.toLatin1();
    if( data.isEmpty() ) return true;   // nothing to send is not a failure

    static_cast<SerialTerm*>( c )->sendByteArray( data );
    return true;
}

bool SimulIDEBridge::clearSerial( const std::string& id )
{
    TransModule* t = serialById( id, "clearSerial" );
    if( !t ) return false;

    t->clearBuffers();
    return true;
}


// Descriptor + the screen's CONTENT: the characters a character LCD shows,
// the lit/dark grid a monochrome panel shows. Built on the Component virtuals
// (screenText / screenPixels / displayOn), so a display type that implements
// them is picked up here without another branch.
static QJsonObject displayReading( Component* c, const QString& kind )
{
    QJsonObject obj = displayDescriptor( c, kind );
    obj["on"] = c->displayOn();

    const QStringList text = c->screenText();
    if( !text.isEmpty() ){
        QJsonArray lines;
        for( const QString& l : text ) lines.append( l );
        obj["text"] = lines;
    }

    // Raw character codes alongside the text: CGRAM glyphs and the extended
    // ROM have no Unicode equivalent, so screenText() renders them as U+FFFD
    // and the exact byte only survives here.
    if( c->itemType() == "Hd44780" || c->itemType() == "Aip31068_i2c" ){
        Hd44780_Base* d = static_cast<Hd44780_Base*>(c);

        QJsonArray codes;
        for( int code : d->screenCodes() ) codes.append( code );
        obj["codes"] = codes;

        // The eight custom glyphs, plus whatever each one is known to mean.
        const QStringList glyphBitmaps = d->cgramGlyphs();
        const QHash<QString, QString> fromSketch = sketchGlyphNames();

        QJsonArray  cgram;
        QJsonArray  glyphs;
        QStringList slotText;          // per slot, "" when unresolved
        bool anyResolved = false;

        for( int slot=0; slot<glyphBitmaps.size(); slot++ )
        {
            const QString bitmap = glyphBitmaps.at( slot );
            const QString text   = resolveGlyph( bitmap, fromSketch );
            if( !text.isEmpty() ) anyResolved = true;
            slotText.append( text );

            cgram.append( bitmap );

            QJsonObject g;
            g["slot"]   = slot;
            g["bitmap"] = bitmap;
            if( text.isEmpty() ) g["text"] = QJsonValue();   // null: nothing knows
            else                 g["text"] = text;
            glyphs.append( g );
        }
        obj["cgram"]  = cgram;
        obj["glyphs"] = glyphs;

        // The rows again with every resolved CGRAM cell substituted, so a
        // custom-font display reads as its real script instead of slot
        // markers. Cells are no longer one character wide here — that is the
        // point of keeping `text` alongside, which stays column-aligned.
        if( anyResolved ){
            QJsonArray decoded;
            for( const QString& row : d->screenText() )
            {
                QString out;
                for( const QChar& ch : row ){
                    const ushort u = ch.unicode();
                    if( u >= 0xE000 && u <= 0xE007 && !slotText.at( u - 0xE000 ).isEmpty() )
                         out.append( slotText.at( u - 0xE000 ) );
                    else out.append( ch );
                }
                decoded.append( out );
            }
            obj["textDecoded"] = decoded;
        }

        const QPoint cur = d->cursorPos();
        QJsonObject cursor;
        cursor["row"]      = cur.y();          // -1 when scrolled off screen
        cursor["col"]      = cur.x();
        cursor["visible"]  = d->cursorVisible();
        cursor["blinking"] = d->cursorBlinking();
        obj["cursor"] = cursor;
    }

    const QStringList pixels = c->screenPixels();
    if( !pixels.isEmpty() ){
        QJsonArray rows;
        int lit = 0;
        for( const QString& r : pixels ){
            rows.append( r );
            lit += r.count( '1' );
        }
        obj["pixels"]    = rows;
        obj["litPixels"] = lit;
    }
    else if( kind == "tft" ){
        // Colour panels deliberately report no pixel grid — see
        // TftController's header. Say so rather than leaving a silent gap.
        obj["note"] = QStringLiteral(
            "colour panel: use getDisplayImage() for pixel content" );
    }
    return obj;
}

std::string SimulIDEBridge::readDisplay( const std::string& id )
{
    if( !Circuit::self() ) return "null";
    Component* c = Circuit::self()->getCompById( QString::fromStdString( id ) );
    if( !c ) return "null";

    const QString kind = displayKind( c->itemType() );
    if( kind.isEmpty() ) return "null";

    return QJsonDocument( displayReading( c, kind ) )
             .toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::readAllDisplays()
{
    QJsonArray arr;
    if( Circuit::self() ){
        for( Component* c : *Circuit::self()->compList() ){
            if( !c ) continue;
            const QString kind = displayKind( c->itemType() );
            if( kind.isEmpty() ) continue;
            arr.append( displayReading( c, kind ) );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::getDisplayImage( const std::string& id, double scale )
{
    if( !Circuit::self() ){
        emitError( "getDisplayImage: Circuit not ready" );
        return std::string();
    }
    Component* c = Circuit::self()->getCompById( QString::fromStdString( id ) );
    if( !c ){
        emitError( std::string("getDisplayImage: no component with id '") + id + "'" );
        return std::string();
    }
    if( displayKind( c->itemType() ).isEmpty() ){
        emitError( std::string("getDisplayImage: '") + id + "' is a "
                   + c->itemType().toStdString() + ", not a display" );
        return std::string();
    }

    // A selected part paints a highlight outline over itself; drop the
    // selection first so the capture shows the clean component (same reason
    // getCircuitImage does it).
    Circuit::self()->clearSelection();

    std::string img = renderComponentImage( c, scale );
    if( img.empty() ) emitError( std::string("getDisplayImage: render failed for '") + id + "'" );
    return img;
}

std::string SimulIDEBridge::getAllDisplayImages( double scale )
{
    QJsonArray arr;
    if( Circuit::self() ){
        Circuit::self()->clearSelection();
        for( Component* c : *Circuit::self()->compList() ){
            if( !c ) continue;
            const QString kind = displayKind( c->itemType() );
            if( kind.isEmpty() ) continue;

            QJsonObject obj = displayDescriptor( c, kind );
            obj["image"] = QString::fromStdString( renderComponentImage( c, scale ) );
            arr.append( obj );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

// ---------------------------------------------------------------------------
// Node voltages
// ---------------------------------------------------------------------------

std::string SimulIDEBridge::listNodes()
{
    QJsonArray arr;
    if( Simulator::self() ){
        for( eNode* n : *Simulator::self()->getENodeList() ){
            if( !n ) continue;
            QJsonObject obj;
            obj["id"]     = n->itemId();
            obj["number"] = n->getNodeNumber();
            arr.append( obj );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::getSpiceNetlist( const std::string& analysis )
{
    SpiceNetlister::Result r = SpiceNetlister::build(
        "SimulIDE circuit", QString::fromStdString( analysis ) );

    QJsonObject obj;
    obj["ok"]      = r.ok();
    obj["netlist"] = r.netlist;
    obj["error"]   = r.error;
    obj["warnings"] = QJsonArray::fromStringList( r.warnings );
    obj["skipped"]  = QJsonArray::fromStringList( r.skipped );
    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

// Shared by runSpiceAnalysis() and plotSpiceAnalysis() so the table and the plot
// can never disagree about what was run. `res` is filled on success; `deck`, when
// given, receives the netlist it was run from, so a caller that plots can also
// label the schematic.
static QJsonObject spiceRunToJson( const std::string& analysis,
                                   const std::string& vectors,
                                   SpiceEngine::Result& res,
                                   SpiceNetlister::Result* deck = nullptr )
{
    QJsonObject obj;

    QString cmd = QString::fromStdString( analysis ).trimmed();
    if( cmd.isEmpty() ){
        obj["ok"] = false;
        obj["error"] = "No analysis given (e.g. \"ac dec 100 1 1G\", \"op\").";
        return obj;
    }
    if( !SpiceEngine::available() ){
        obj["ok"] = false;
        obj["error"] = "This build has no SPICE engine: libngspice was not linked "
                       "in. See scripts/build-ngspice-wasm.sh.";
        return obj;
    }

    // A bare command is wrapped; a caller that already supplies .control keeps
    // full control of the block. Never append `exit` — shared-mode ngspice
    // ignores it, so relying on it would mean the run never reports completion.
    QString block = cmd.contains(".control")
                  ? cmd
                  : QString(".control\n%1\n.endc").arg( cmd );

    SpiceNetlister::Result nl = SpiceNetlister::build( "SimulIDE analysis", block );
    if( !nl.ok() ){
        obj["ok"] = false;
        obj["error"] = nl.error;
        obj["warnings"] = QJsonArray::fromStringList( nl.warnings );
        return obj;
    }

    if( deck ) *deck = nl;

    QStringList wanted;
    QString vs = QString::fromStdString( vectors ).trimmed();
    if( !vs.isEmpty() )
        for( const QString& v : vs.split(',', Qt::SkipEmptyParts) ) wanted << v.trimmed();

    res = SpiceEngine::run( nl.netlist, wanted );

    QJsonArray arr;
    for( const SpiceEngine::Vector& v : res.vectors )
    {
        QJsonObject vo;
        vo["name"]    = v.name;
        vo["plot"]    = v.plot;   // REQUIRED: without it the UI cannot tell
                                  // noise1 from noise2 and merges plots of
                                  // different lengths into one table.
        vo["complex"] = v.isComplex;
        QJsonArray re, im;
        for( double d : v.re ) re.append( d );
        for( double d : v.im ) im.append( d );
        vo["re"] = re;
        if( v.isComplex ) vo["im"] = im;
        arr.append( vo );
    }
    obj["plots"] = QJsonArray::fromStringList( res.plots );

    obj["ok"]       = res.ok;
    obj["error"]    = res.error;
    obj["log"]      = res.log;
    obj["netlist"]  = nl.netlist;
    obj["vectors"]  = arr;
    obj["warnings"] = QJsonArray::fromStringList( nl.warnings );
    obj["skipped"]  = QJsonArray::fromStringList( nl.skipped );
    return obj;
}

std::string SimulIDEBridge::runSpiceAnalysis( const std::string& analysis,
                                              const std::string& vectors )
{
    SpiceEngine::Result res;
    QJsonObject obj = spiceRunToJson( analysis, vectors, res );
    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::plotSpiceAnalysis( const std::string& analysis,
                                               const std::string& vectors )
{
    SpiceEngine::Result res;
    SpiceNetlister::Result deck;
    QJsonObject obj = spiceRunToJson( analysis, vectors, res, &deck );

    const bool ok = obj["ok"].toBool() && !res.vectors.isEmpty();
    if( ok ) SpicePlotWindow::self()->showResult(
                 QString::fromStdString( analysis ).trimmed().replace('\n', " ; "), res, &deck );
    obj["plotted"] = ok;

    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::runSpiceCoSim( const std::string& tranCmd )
{
    SpiceCoSim::Result res = SpiceCoSim::run( QString::fromStdString( tranCmd ) );

    QJsonObject obj;
    obj["ok"]      = res.ok;
    obj["error"]   = res.error;
    obj["log"]     = res.log;
    obj["netlist"] = res.netlist;
    obj["warnings"]= QJsonArray::fromStringList( res.warnings );
    obj["steps"]   = res.steps;
    obj["redos"]   = res.redos;
    obj["clamps"]  = res.clamps;
    obj["events"]  = res.events;
    obj["endTime"] = res.endTime;

    QJsonArray arr;
    for( const SpiceEngine::Vector& v : res.vectors ){
        QJsonObject vo;
        vo["name"]    = v.name;
        vo["plot"]    = v.plot;
        vo["complex"] = v.isComplex;
        QJsonArray re, im;
        for( double d : v.re ) re.append( d );
        for( double d : v.im ) im.append( d );
        vo["re"] = re;
        if( v.isComplex ) vo["im"] = im;
        arr.append( vo );
    }
    obj["vectors"] = arr;

    // Show the curves in the same window every other analysis uses.
    if( res.ok ){
        SpiceEngine::Result shown;
        shown.ok      = true;
        shown.vectors = res.vectors;
        for( const SpiceEngine::Vector& v : res.vectors )
            if( !shown.plots.contains( v.plot ) ) shown.plots << v.plot;

        SpicePlotWindow::self()->showResult(
            QString("Co-simulated transient — %1  (%2 host events, %3 clamps)")
            .arg( QString::fromStdString( tranCmd ) ).arg( res.events ).arg( res.clamps ),
            shown, &res.deck );
    }

    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::getSpiceModels()
{
    if( !Circuit::self() ) return std::string();
    return Circuit::self()->spiceModels().toStdString();
}

bool SimulIDEBridge::setSpiceModels( const std::string& text )
{
    if( !Circuit::self() ) return false;
    Circuit::self()->setSpiceModels( QString::fromStdString( text ) );
    return true;
}

std::string SimulIDEBridge::getSpiceSources()
{
    // Topology-only build: no analysis card, nothing is run.
    SpiceNetlister::Result r = SpiceNetlister::build( "SimulIDE inventory" );

    QJsonObject obj;
    obj["ok"]    = r.ok();
    obj["error"] = r.error;

    QJsonArray srcs;
    for( const SpiceNetlister::Result::Source& s : r.sources ){
        QJsonObject o;
        o["ref"]   = s.ref;
        o["uid"]   = s.uid;
        o["type"]  = s.type;
        o["kind"]  = s.kind;
        o["value"] = s.value;
        o["freq"]  = s.freq;
        srcs.append( o );
    }
    obj["sources"] = srcs;

    QJsonArray nets;
    for( const SpiceNetlister::Result::Net& n : r.nets ){
        QJsonObject o;
        o["name"] = n.name;
        o["node"] = n.nodeNum;
        o["pin"]  = n.pinId;
        nets.append( o );
    }
    obj["nets"] = nets;

    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::runSpiceOp( bool annotate )
{
    QJsonObject obj;

    if( !SpiceEngine::available() ){
        obj["ok"] = false;
        obj["error"] = "This build has no SPICE engine: libngspice was not linked "
                       "in. See scripts/build-ngspice-wasm.sh.";
        return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
    }

    SpiceNetlister::Result nl = SpiceNetlister::build(
        "SimulIDE operating point", ".control\nop\n.endc" );

    if( !nl.ok() ){
        obj["ok"] = false;
        obj["error"] = nl.error;
        return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
    }

    SpiceEngine::Result res = SpiceEngine::run( nl.netlist );

    obj["ok"]      = res.ok;
    obj["error"]   = res.error;
    obj["log"]     = res.log;
    obj["netlist"] = nl.netlist;

    if( !res.ok ) return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();

    // Mapping + annotation live in SpiceAnnotator::showOp() so the bridge and
    // the Analysis panel cannot disagree about signs or which nets get a label.
    QList<SpiceAnnotator::OpNode>    opNodes;
    QList<SpiceAnnotator::OpCurrent> opCurrs;
    const int drawn = SpiceAnnotator::showOp( nl, res, &opNodes, &opCurrs, annotate );

    QJsonArray nodes;
    for( const SpiceAnnotator::OpNode& n : opNodes ){
        QJsonObject o;
        o["net"]   = n.net;
        o["node"]  = n.node;
        o["volts"] = n.volts;
        nodes.append( o );
    }
    obj["nodes"] = nodes;

    QJsonArray currents;
    for( const SpiceAnnotator::OpCurrent& c : opCurrs ){
        QJsonObject o;
        o["ref"]  = c.ref;
        o["uid"]  = c.uid;
        o["amps"] = c.amps;
        currents.append( o );
    }
    obj["currents"] = currents;

    // An all-zero operating point on an AC-driven circuit is correct, not a
    // failure: .op solves the DC bias, and an AcSource is emitted as "DC 0 AC ..."
    // while a capacitor is an open circuit. Say so, because it looks broken next
    // to a voltmeter showing a live sine.
    bool anyDc = false;
    for( const SpiceNetlister::Result::Source& s : nl.sources )
        if( s.value != 0 ){ anyDc = true; break; }

    if( !anyDc && !nl.sources.isEmpty() )
        obj["note"] = "Every node is 0 V because no source has a DC value — an "
                      "AcSource is 'DC 0 AC ...', and .op solves the DC bias only. "
                      "This is the correct operating point. Use ac/tf/tran to see "
                      "the signal; the meters show Engine A's live time-domain value.";

    obj["annotated"] = drawn;

    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

void SimulIDEBridge::clearSpiceAnnotation(){ SpiceAnnotator::clear(); }

bool SimulIDEBridge::hasSpiceAnnotation(){ return SpiceAnnotator::visible(); }

double SimulIDEBridge::getNodeVoltage( const std::string& id )
{
    if( !Simulator::self() ) return std::nan("");
    const QString needle = QString::fromStdString( id );
    for( eNode* n : *Simulator::self()->getENodeList() ){
        if( n && n->itemId() == needle ) return n->getVolt();
    }
    return std::nan("");
}

std::string SimulIDEBridge::readAllNodes()
{
    QJsonArray arr;
    if( Simulator::self() ){
        for( eNode* n : *Simulator::self()->getENodeList() ){
            if( !n ) continue;
            QJsonObject obj;
            obj["id"]      = n->itemId();
            obj["number"]  = n->getNodeNumber();
            obj["voltage"] = n->getVolt();
            arr.append( obj );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

// ---------------------------------------------------------------------------
// Controllables — read/apply property bag
// ---------------------------------------------------------------------------
//
// Everything on the schematic a parent can DRIVE: sources, switches, the
// user-adjustable passives (potentiometer, variable resistor/capacitor/
// inductor), the resistive sensors (LDR, thermistor, RTD, strain gauge) and
// the bare Dial. Together with listMeters (what can be read) and
// listComponents (what was placed) this is the third face of the schematic.
//
// Dispatch is keyed off itemType() rather than dynamic_cast (RTTI is
// limited in WASM builds and itemType() is the project-wide identity used
// elsewhere on the bridge). Each branch reads/writes the public setters
// already exposed on the component class.
//
// TIMING: a write lands on the component immediately, but the electrical
// effect of a dial-driven part (its resistance / capacitance / inductance)
// is recomputed by that component's updateStep(), which the Simulator runs
// once per GUI frame. While the sim is RUNNING, a "resistance" read taken in
// the same tick as the write still reports the previous value — exactly the
// readMeter vs readMeterLive distinction. Give it a runFor() before
// measuring. While the sim is STOPPED the write is applied synchronously.

// Which slice of the controllable surface a type belongs to. The kind is
// advisory — every kind is read AND written the same way — but it tells a
// parent what the numbers MEAN, which differs sharply between them:
//
//   source   the part drives the circuit; its value is volts / amps / hertz.
//   switch   a mechanical contact; its value is a position, not a quantity.
//   passive  a user-adjustable part; the dial sets the part's OWN value
//            (ohms, farads, henries) — this is a component under test.
//   sensor   a resistive sensor; the dial sets the PHYSICAL STIMULUS (lux,
//            °C, newtons) and the resistance FOLLOWS from it via the sensor
//            curve. Writing "value" on an LDR means "shine 500 lux at it",
//            NOT "make it 500 Ω" — the resulting ohms come back read-only as
//            "resistance".
//   dial     a bare Dial wired to other components through Linker; its value
//            is whatever the linked component makes of it.
static QString componentKind( const QString& type )
{
    if( type == "Fixed Voltage"  || type == "Battery"        || type == "Rail"
     || type == "Voltage Source" || type == "Current Source" || type == "Clock"
     || type == "DigitalInput" || type == "DigitalInputBus"
     || type == "WaveGen"        || type == "Csource"
     || type == "AcSource" )                                 return "source";
    if( type == "Switch"    || type == "Push"     || type == "SwitchDip"
     || type == "Relay"     || type == "RelaySPST" )         return "switch";
    if( type == "Potentiometer" || type == "VarResistor"
     || type == "VarCapacitor"  || type == "VarInductor" )   return "passive";
    if( type == "LDR"  || type == "Thermistor"
     || type == "RTD"  || type == "Strain" )                 return "sensor";
    if( type == "Dial" )                                     return "dial";
    return QString();
}

// NOTE on the two Dialed types that do NOT use the shared helpers below:
// Potentiometer ignores Dialed's m_value entirely (its wiper travels
// 0..Resistance and lives in its own setValue/getValue), and Dial shadows
// min/max with an int API of its own. Reading either through readDialedProps
// would report untouched defaults that mean nothing, so both get an explicit
// branch in readControllableProps/applyControllableProps.

// What the controllable's "value" is measured in, in base SI units, reported
// as a top-level field next to "kind" (same place meterDescriptor puts it).
// This is what lets a parent tell an LDR's lux from a thermistor's °C without
// hard-coding a table of its own — and it is empty, not guessed, for the types
// whose bag has no single headline "value".
static QString controllableUnit( const QString& type )
{
    if( type == "VarResistor" || type == "Potentiometer" ) return "Ohm";
    if( type == "VarCapacitor" )                           return "F";
    if( type == "VarInductor" )                            return "H";
    if( type == "LDR" )                                    return "Lux";
    if( type == "Thermistor" || type == "RTD" )            return "degC";
    if( type == "Strain" )                                 return "N";
    if( type == "Voltage Source" )                         return "V";
    if( type == "Current Source" )                         return "A";
    return QString();
}

// The half of the bag every dial-driven part shares.
static void readDialedProps( Component* c, QJsonObject& p )
{
    Dialed* d = static_cast<Dialed*>( c );
    p["value"] = d->getVal();
    p["min"]   = d->minVal();
    p["max"]   = d->maxVal();
    p["step"]  = d->getStep();
}

// The range goes on BEFORE the value, because Dialed::setVal() clamps into
// [min,max] — a value sent together with a widened range would otherwise be
// clipped against the OLD range. Same rule as bits-before-state on
// DigitalInputBus.
template <typename GetD>
static int applyDialedProps( Component* c, GetD getD )
{
    Dialed* d = static_cast<Dialed*>( c );
    int applied = 0;

    double newMin = 0, newMax = 0;
    const bool hasMin = getD("min", newMin);
    const bool hasMax = getD("max", newMax);

    // ...and the two ends go on in the order the window is travelling. Each
    // of Dialed's range setters clips against the OTHER end AS IT STANDS, so
    // moving a [0,1000] window up to [2000,5000] min-first pins the min to
    // the old max of 1000. Setting the far end first leaves room for the near
    // one in both directions.
    if( hasMin && hasMax && newMin > d->maxVal() ){
        d->setMaxVal( newMax ); ++applied;
        d->setMinVal( newMin ); ++applied;
    }else{
        if( hasMin ){ d->setMinVal( newMin ); ++applied; }
        if( hasMax ){ d->setMaxVal( newMax ); ++applied; }
    }

    double v;
    if( getD("step", v) ){ d->setStep(v); ++applied; }
    if( getD("value",v) ){ d->setVal(v);  ++applied; }
    return applied;
}

static QJsonObject readControllableProps( Component* c )
{
    QJsonObject p;
    const QString t = c->itemType();

    // ---- sources ----
    if( t == "Fixed Voltage" ){
        FixedVolt* x = static_cast<FixedVolt*>(c);
        p["voltage"] = x->volt();
        p["out"]     = x->out();
    }
    else if( t == "Battery" ){
        Battery* x = static_cast<Battery*>(c);
        p["voltage"]    = x->voltage();
        p["resistance"] = x->resistance();
    }
    else if( t == "Rail" ){
        p["voltage"] = static_cast<Rail*>(c)->volt();
    }
    else if( t == "DigitalInput" ){
        DigitalInput* x = static_cast<DigitalInput*>(c);
        p["out"]     = x->out();
        p["voltage"] = x->volt();
    }
    else if( t == "DigitalInputBus" ){
        DigitalInputBus* x = static_cast<DigitalInputBus*>(c);
        p["bits"]    = x->bits();
        p["voltage"] = x->volt();
        p["state"]   = x->state();  // MSB-first "0"/"1" string, length == bits
    }
    else if( t == "Voltage Source" || t == "Current Source" ){
        VarSource* x = static_cast<VarSource*>(c);
        p["value"]   = x->getVal();
        p["min"]     = x->minValue();
        p["max"]     = x->maxValue();
        p["running"] = x->running();
    }
    else if( t == "Clock" ){
        // Elaborated 'class Clock': an unscoped enumerator named Clock (from
        // e-clocked_device.h, pulled in transitively via logiccomponent.h)
        // otherwise hides the Clock class in this scope.
        class Clock* x = static_cast<class Clock*>(c);
        p["frequency"] = x->freq();
        p["voltage"]   = x->volt();
        p["running"]   = x->running();
        p["alwaysOn"]  = x->alwaysOn();
    }
    else if( t == "WaveGen" ){
        WaveGen* x = static_cast<WaveGen*>(c);
        p["frequency"]  = x->freq();
        p["duty"]       = x->duty();
        p["phaseShift"] = x->phaseShift();
        p["waveType"]   = x->waveType();
        p["semiAmpli"]  = x->semiAmpli();
        p["midVolt"]    = x->midVolt();
        p["bipolar"]    = x->bipolar();
        p["floating"]   = x->floating();
        p["running"]    = x->running();
    }
    else if( t == "Csource" ){
        Csource* x = static_cast<Csource*>(c);
        p["gain"]        = x->gain();
        p["voltage"]     = x->volt();
        p["outCurrent"]  = x->outCurrent();
        p["currSource"]  = x->currSource();
        p["currControl"] = x->currControl();
    }
    else if( t == "AcSource" ){
        AcSource* x = static_cast<AcSource*>(c);
        p["voltage"]    = x->voltage();      // RMS, not peak
        p["frequency"]  = x->frequency();
        p["resistance"] = x->resistance();   // source output impedance
    }
    // ---- switches ----
    else if( t == "Switch" ){
        Switch* x = static_cast<Switch*>(c);
        p["checked"] = x->checked();
        p["key"]     = x->key();
        // Which way the contacts are thrown RIGHT NOW — read-only, and NOT
        // the same as nClose(), which is the configured rest position.
        p["closed"]  = x->closed();
        p["nClose"]  = x->nClose();
        p["poles"]   = x->poles();
    }
    else if( t == "Push" ){
        Push* x = static_cast<Push*>(c);
        p["key"]    = x->key();
        // A Push has no "checked" to read back — pressButton() is how it is
        // driven — so `closed` is the only way a parent can see whether the
        // button is down right now.
        p["closed"] = x->closed();
        p["nClose"] = x->nClose();
        p["poles"]  = x->poles();
    }
    else if( t == "SwitchDip" ){
        SwitchDip* x = static_cast<SwitchDip*>(c);
        p["state"]     = x->state();
        p["size"]      = x->size();
        p["exclusive"] = x->exclusive();
        p["commonPin"] = x->commonPin();
    }
    else if( t == "Relay" || t == "RelaySPST" ){
        Relay* x = static_cast<Relay*>(c);
        p["iTrig"]  = x->iTrig();
        p["iRel"]   = x->iRel();
        p["closed"] = x->closed();   // read-only: coil state right now
        p["nClose"] = x->nClose();
        p["poles"]  = x->poles();
    }
    // ---- adjustable passives ----
    //
    // Potentiometer first, because it is the one Dialed that does NOT use
    // Dialed's value/min/max: its wiper travels 0..Resistance and it keeps
    // that in its own getValue()/setValue(). `position` is the wiper as a
    // 0..1 fraction, which is what a parent usually wants ("set it to 50%")
    // and what survives a change of total resistance.
    else if( t == "Potentiometer" ){
        Potentiometer* x = static_cast<Potentiometer*>(c);
        const double total = x->resistance();
        p["resistance"] = total;              // end-to-end, A..B
        p["value"]      = x->getValue();      // wiper leg A..M, in ohms
        p["position"]   = total > 0 ? x->getValue()/total : 0.0;
    }
    else if( t == "VarResistor" ){
        readDialedProps( c, p );
        // Equal to "value" once the pending updateStep has run; kept so the
        // whole VarResBase family answers "what ohms is it right now?" the
        // same way, and so a read taken before the next frame is visibly the
        // stale one rather than silently wrong.
        p["resistance"] = static_cast<VarResBase*>(c)->resistance();
    }
    else if( t == "VarCapacitor" ){
        readDialedProps( c, p );                          // farads
        VarCapacitor* x = static_cast<VarCapacitor*>(c);
        p["seriesResistance"] = x->resist();
        p["initVolt"]         = x->initVolt();
    }
    else if( t == "VarInductor" ){
        readDialedProps( c, p );                          // henries
        VarInductor* x = static_cast<VarInductor*>(c);
        p["seriesResistance"] = x->resist();
        p["initVolt"]         = x->initVolt();
    }
    // ---- resistive sensors ----
    //
    // For all four, "value" is the STIMULUS the sensor is exposed to and
    // "resistance" is the read-only result of running it through the sensor
    // curve. The remaining fields are the curve's own parameters.
    else if( t == "LDR" ){
        readDialedProps( c, p );                          // lux
        Ldr* x = static_cast<Ldr*>(c);
        p["gamma"]      = x->gamma();
        p["r1"]         = x->r1();       // resistance at 1 lux
        p["resistance"] = x->resistance();
    }
    else if( t == "Thermistor" ){
        readDialedProps( c, p );                          // °C
        Thermistor* x = static_cast<Thermistor*>(c);
        p["b"]          = x->bVal();
        p["r25"]        = x->r25();
        p["ptc"]        = x->ptc();
        p["resistance"] = x->resistance();
    }
    else if( t == "RTD" ){
        readDialedProps( c, p );                          // °C
        RTD* x = static_cast<RTD*>(c);
        p["r0"]         = x->getR0();    // resistance at 0 °C (100 = Pt100)
        p["ptc"]        = x->ptc();
        p["resistance"] = x->resistance();
    }
    else if( t == "Strain" ){
        readDialedProps( c, p );                          // newtons
        Strain* x = static_cast<Strain*>(c);
        p["refTemp"]    = x->refTemp();
        p["temp"]       = x->getTemp();
        p["resistance"] = x->resistance();
    }
    // ---- bare dial ----
    //
    // Dial shadows Dialed's double min/max with an int API of its own and
    // drives whatever components it was linked to, so it is read through its
    // own accessors rather than readDialedProps.
    else if( t == "Dial" ){
        Dial* x = static_cast<Dial*>(c);
        const int steps = x->steps();
        // "value" is the DETENT INDEX (0..steps-1) — that is what Dial's own
        // "Value" property holds and what setValue() takes. The quantity the
        // linked components actually receive is the index mapped onto
        // [min,max], which is a different number entirely, so report it too
        // rather than leaving the parent to rediscover the mapping.
        p["value"]       = x->value();
        p["min"]         = x->minVal();
        p["max"]         = x->maxVal();
        p["steps"]       = steps;
        p["slider"]      = x->slider();
        p["linkedValue"] = steps > 1
            ? x->minVal() + x->value()*double(x->maxVal()-x->minVal())/(steps-1)
            : double(x->minVal());
    }
    return p;
}

static int applyControllableProps( Component* c, const QJsonObject& props )
{
    int applied = 0;
    const QString t = c->itemType();

    auto getD = [&](const char* k, double& out)->bool {
        QJsonValue v = props.value( QLatin1String(k) );
        if( !v.isDouble() ) return false;
        out = v.toDouble();
        return true;
    };
    auto getB = [&](const char* k, bool& out)->bool {
        QJsonValue v = props.value( QLatin1String(k) );
        if( !v.isBool() ) return false;
        out = v.toBool();
        return true;
    };
    auto getI = [&](const char* k, int& out)->bool {
        QJsonValue v = props.value( QLatin1String(k) );
        if( !v.isDouble() ) return false;
        out = v.toInt();
        return true;
    };
    auto getS = [&](const char* k, QString& out)->bool {
        QJsonValue v = props.value( QLatin1String(k) );
        if( !v.isString() ) return false;
        out = v.toString();
        return true;
    };

    double d; bool b; int i; QString s;

    if( t == "Fixed Voltage" ){
        FixedVolt* x = static_cast<FixedVolt*>(c);
        if( getD("voltage", d) ){ x->setVolt(d); ++applied; }
        if( getB("out", b) )    { x->setOut(b);  ++applied; }
    }
    else if( t == "Battery" ){
        Battery* x = static_cast<Battery*>(c);
        if( getD("voltage", d) )    { x->setVoltage(d);    ++applied; }
        if( getD("resistance", d) ) { x->setResistance(d); ++applied; }
    }
    else if( t == "Rail" ){
        if( getD("voltage", d) ){ static_cast<Rail*>(c)->setVolt(d); ++applied; }
    }
    else if( t == "DigitalInput" ){
        DigitalInput* x = static_cast<DigitalInput*>(c);
        if( getD("voltage", d) ){ x->setVolt(d); ++applied; }
        if( getB("out", b) )    { x->setOut(b);  ++applied; }
    }
    else if( t == "DigitalInputBus" ){
        DigitalInputBus* x = static_cast<DigitalInputBus*>(c);
        // Set bits before state, otherwise a longer/shorter state string
        // gets truncated against the old bus width.
        if( getI("bits", i) )    { x->setBits(i); ++applied; }
        if( getD("voltage", d) ) { x->setVolt(d); ++applied; }
        if( getS("state", s) )   { x->setState(s); ++applied; }
    }
    else if( t == "Voltage Source" || t == "Current Source" ){
        VarSource* x = static_cast<VarSource*>(c);
        if( getD("min", d) )      { x->setMinValue(d); ++applied; }
        if( getD("max", d) )      { x->setMaxValue(d); ++applied; }
        if( getD("value", d) )    { x->setVal(d);      ++applied; }
        if( getB("running", b) )  { x->setRunning(b);  ++applied; }
    }
    else if( t == "Clock" ){
        // Elaborated 'class Clock': an unscoped enumerator named Clock (from
        // e-clocked_device.h, pulled in transitively via logiccomponent.h)
        // otherwise hides the Clock class in this scope.
        class Clock* x = static_cast<class Clock*>(c);
        if( getD("frequency", d) ){ x->setFreq(d);     ++applied; }
        if( getD("voltage", d) )  { x->setVolt(d);     ++applied; }
        if( getB("alwaysOn", b) ) { x->setAlwaysOn(b); ++applied; }
        if( getB("running", b) )  { x->setRunning(b);  ++applied; }
    }
    else if( t == "WaveGen" ){
        WaveGen* x = static_cast<WaveGen*>(c);
        if( getD("frequency", d) ) { x->setFreq(d);       ++applied; }
        if( getD("duty", d) )      { x->setDuty(d);       ++applied; }
        if( getD("phaseShift", d) ){ x->setPhaseShift(d); ++applied; }
        if( getS("waveType", s) )  { x->setWaveType(s);   ++applied; }
        if( getD("semiAmpli", d) ) { x->setSemiAmpli(d);  ++applied; }
        if( getD("midVolt", d) )   { x->setMidVolt(d);    ++applied; }
        if( getB("bipolar", b) )   { x->setBipolar(b);    ++applied; }
        if( getB("floating", b) )  { x->setFloating(b);   ++applied; }
        if( getB("running", b) )   { x->setRunning(b);    ++applied; }
    }
    else if( t == "Csource" ){
        Csource* x = static_cast<Csource*>(c);
        if( getD("gain", d) )       { x->setGain(d);        ++applied; }
        if( getD("voltage", d) )    { x->setVolt(d);        ++applied; }
        if( getD("outCurrent", d) ) { x->setOutCurrent(d);  ++applied; }
        if( getB("currSource", b) ) { x->setCurrSource(b);  ++applied; }
        if( getB("currControl", b)) { x->setCurrControl(b); ++applied; }
    }
    else if( t == "Switch" ){
        Switch* x = static_cast<Switch*>(c);
        // nClose before checked: it flips which contact "checked" closes, so
        // applying it afterwards would invert the position just requested.
        // `closed` and `poles` are read-only here — `closed` is an outcome,
        // and setPoles() rebuilds the pin set, which would silently orphan
        // whatever connectors are already wired to the removed pins.
        if( getB("nClose", b) ) { x->setNClose(b);  ++applied; }
        if( getB("checked", b) ){ x->setChecked(b); ++applied; }
        if( getS("key", s) )    { x->setKey(s);     ++applied; }
    }
    else if( t == "Push" ){
        Push* x = static_cast<Push*>(c);
        if( getB("nClose", b) ){ x->setNClose(b); ++applied; }
        if( getS("key", s) )   { x->setKey(s);    ++applied; }
    }
    else if( t == "SwitchDip" ){
        SwitchDip* x = static_cast<SwitchDip*>(c);
        if( getI("size", i) )      { x->setSize(i);      ++applied; }
        if( getI("state", i) )     { x->setState(i);     ++applied; }
        if( getB("exclusive", b) ) { x->setExclusive(b); ++applied; }
        if( getB("commonPin", b) ) { x->setCommonPin(b); ++applied; }
    }
    else if( t == "Relay" || t == "RelaySPST" ){
        Relay* x = static_cast<Relay*>(c);
        if( getD("iTrig", d) ){ x->setITrig(d); ++applied; }
        if( getD("iRel",  d) ){ x->setIRel(d);  ++applied; }
        if( getB("nClose", b) ){ x->setNClose(b); ++applied; }
    }
    else if( t == "AcSource" ){
        AcSource* x = static_cast<AcSource*>(c);
        if( getD("voltage", d) )   { x->setVoltage(d);    ++applied; }
        if( getD("frequency", d) ) { x->setFrequency(d);  ++applied; }
        if( getD("resistance", d) ){ x->setResistance(d); ++applied; }
    }
    // ---- adjustable passives ----
    else if( t == "Potentiometer" ){
        Potentiometer* x = static_cast<Potentiometer*>(c);
        // Total resistance first: the wiper is expressed in ohms of that
        // total and setValue() clamps against it, so a "make it 10 kΩ and
        // put the wiper at 7 kΩ" write applied the other way round would
        // clip the 7 kΩ against the previous total.
        if( getD("resistance", d) ){ x->setResistance(d); ++applied; }
        if( getD("value", d) )     { x->setValue(d);      ++applied; }
        // position wins over value when both are sent — it is the more
        // specific request ("halfway"), and it is what a slider UI emits.
        if( getD("position", d) ){
            if( d < 0 ) d = 0;
            else if( d > 1 ) d = 1;
            x->setValue( d*x->resistance() );
            ++applied;
        }
    }
    else if( t == "VarResistor" ){
        applied += applyDialedProps( c, getD );
    }
    else if( t == "VarCapacitor" ){
        applied += applyDialedProps( c, getD );
        VarCapacitor* x = static_cast<VarCapacitor*>(c);
        if( getD("seriesResistance", d) ){ x->setResist(d);   ++applied; }
        if( getD("initVolt", d) )        { x->setInitVolt(d); ++applied; }
    }
    else if( t == "VarInductor" ){
        applied += applyDialedProps( c, getD );
        VarInductor* x = static_cast<VarInductor*>(c);
        if( getD("seriesResistance", d) ){ x->setResist(d);   ++applied; }
        if( getD("initVolt", d) )        { x->setInitVolt(d); ++applied; }
    }
    // ---- resistive sensors ----
    //
    // "value" is the stimulus (lux / °C / N), never the ohms — "resistance"
    // is derived by the sensor curve and has no setter here on purpose.
    else if( t == "LDR" ){
        Ldr* x = static_cast<Ldr*>(c);
        // Curve parameters before the stimulus so one write lands as a single
        // consistent state: setGamma/setR1 only raise m_needUpdate, so the
        // resistance is recomputed once, from the new curve AND the new lux.
        if( getD("gamma", d) ){ x->setGamma(d); ++applied; }
        if( getI("r1", i) )   { x->setR1(i);    ++applied; }
        applied += applyDialedProps( c, getD );
    }
    else if( t == "Thermistor" ){
        Thermistor* x = static_cast<Thermistor*>(c);
        if( getI("b", i) )  { x->setBval(i); ++applied; }
        if( getI("r25", i) ){ x->setR25(i);  ++applied; }
        applied += applyDialedProps( c, getD );
    }
    else if( t == "RTD" ){
        RTD* x = static_cast<RTD*>(c);
        if( getD("r0", d) ){ x->setR0(d); ++applied; }
        applied += applyDialedProps( c, getD );
    }
    else if( t == "Strain" ){
        Strain* x = static_cast<Strain*>(c);
        if( getD("refTemp", d) ){ x->setRefTemp(d); ++applied; }
        if( getD("temp", d) )   { x->setTemp(d);    ++applied; }
        applied += applyDialedProps( c, getD );
    }
    // ---- bare dial ----
    else if( t == "Dial" ){
        Dial* x = static_cast<Dial*>(c);
        // steps before min/max/value: setSteps() re-ranges the widget, which
        // would otherwise clip a detent index sent alongside it.
        // "slider" stays read-only: Dial redeclares setSlider() and hides
        // Dialed's, and that redeclaration has no definition anywhere in the
        // tree — calling it here would be an undefined reference at link.
        if( getI("steps", i) ){ x->setSteps(i); ++applied; }

        // Dial::setMinVal/setMaxVal clip against the other end exactly like
        // Dialed's do, so the same far-end-first rule applies.
        int newMin = 0, newMax = 0;
        const bool hasMin = getI("min", newMin);
        const bool hasMax = getI("max", newMax);
        if( hasMin && hasMax && newMin > x->maxVal() ){
            x->setMaxVal( newMax ); ++applied;
            x->setMinVal( newMin ); ++applied;
        }else{
            if( hasMin ){ x->setMinVal( newMin ); ++applied; }
            if( hasMax ){ x->setMaxVal( newMax ); ++applied; }
        }
        if( getI("value", i) ){ x->setValue(i); ++applied; }
    }
    return applied;
}

std::string SimulIDEBridge::listControllables()
{
    QJsonArray arr;
    if( Circuit::self() ){
        for( Component* c : *Circuit::self()->compList() ){
            const QString kind = componentKind( c->itemType() );
            if( kind.isEmpty() ) continue;

            QJsonObject obj;
            obj["id"]    = c->getUid();
            obj["label"] = c->idLabel();
            obj["type"]  = c->itemType();
            obj["kind"]  = kind;
            const QString unit = controllableUnit( c->itemType() );
            if( !unit.isEmpty() ) obj["unit"] = unit;

            QJsonObject props = readControllableProps( c );
            QJsonArray names;
            for( const QString& k : props.keys() ) names.append( k );
            obj["properties"] = names;
            arr.append( obj );
        }
    }
    return QJsonDocument( arr ).toJson( QJsonDocument::Compact ).toStdString();
}

std::string SimulIDEBridge::getProperties( const std::string& id )
{
    if( !Circuit::self() ) return "null";
    Component* c = Circuit::self()->getCompById( QString::fromStdString(id) );
    if( !c ) return "null";
    const QString kind = componentKind( c->itemType() );
    if( kind.isEmpty() ) return "null";

    QJsonObject obj;
    obj["id"]    = c->getUid();
    obj["label"] = c->idLabel();
    obj["type"]  = c->itemType();
    obj["kind"]  = kind;
    const QString unit = controllableUnit( c->itemType() );
    if( !unit.isEmpty() ) obj["unit"] = unit;
    obj["props"] = readControllableProps( c );
    return QJsonDocument( obj ).toJson( QJsonDocument::Compact ).toStdString();
}

bool SimulIDEBridge::setProperty( const std::string& id, const std::string& jsonProps )
{
    if( !Circuit::self() ){ emitError("setProperty: no circuit"); return false; }
    Component* c = Circuit::self()->getCompById( QString::fromStdString(id) );
    if( !c ){ emitError("setProperty: component not found: "+id); return false; }
    if( componentKind( c->itemType() ).isEmpty() ){
        emitError("setProperty: not a controllable type: "+c->itemType().toStdString());
        return false;
    }

    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(
        QByteArray::fromStdString( jsonProps ), &err );
    if( err.error != QJsonParseError::NoError || !doc.isObject() ){
        emitError("setProperty: invalid JSON object");
        return false;
    }
    return applyControllableProps( c, doc.object() ) > 0;
}

bool SimulIDEBridge::pressButton( const std::string& id, bool down )
{
    if( !Circuit::self() ) return false;
    Component* c = Circuit::self()->getCompById( QString::fromStdString(id) );
    if( !c || c->itemType() != "Push" ) return false;
    PushBase* pb = static_cast<Push*>(c);
    if( down ) pb->onbuttonPressed();
    else       pb->onbuttonReleased();
    return true;
}

// ---------------------------------------------------------------------------
// Event emission — single generic path
// ---------------------------------------------------------------------------
//
// One EM_JS stub looks up Module.SimulIDEBridge._cb[event] and invokes it
// with the deserialized data. New event types need no C-side or JS-side
// plumbing: any string passed as `event` reaches the JS callback registered
// with bridge.on(event, cb).
//
// `dataJson` is a JSON-encoded value wrapped as { "v": <value> } so any
// JSON shape — string, number, bool, object, array — round-trips cleanly.

EM_JS( void, _simulide_emit, (const char* eventPtr, const char* dataJsonPtr), {
    var cb = Module && Module.SimulIDEBridge && Module.SimulIDEBridge._cb;
    if( !cb ) return;
    var fn = cb[ UTF8ToString(eventPtr) ];
    if( typeof fn !== 'function' ) return;
    var data;
    try { data = JSON.parse( UTF8ToString(dataJsonPtr) ).v; }
    catch (e) { data = undefined; }
    fn( data );
});

static void emitEvent( const std::string& event, const QJsonValue& value )
{
    QJsonObject env; env["v"] = value;
    std::string s = QJsonDocument( env )
                      .toJson( QJsonDocument::Compact ).toStdString();
    _simulide_emit( event.c_str(), s.c_str() );
}

// Named convenience wrappers preserved so existing C++ call sites
// (compiler.cpp, circuitwidget.cpp) don't need to change.
void SimulIDEBridge::emitStateChange( const std::string& state )
{
    emitEvent( "stateChange", QJsonValue( QString::fromStdString(state) ) );
}

void SimulIDEBridge::emitError( const std::string& message )
{
    emitEvent( "error", QJsonValue( QString::fromStdString(message) ) );
}

void SimulIDEBridge::emitCompiled( bool ok )
{
    emitEvent( "compiled", QJsonValue( ok ) );
}

void SimulIDEBridge::emitRunComplete( uint64_t circTimePs, uint64_t windowPs )
{
    QJsonObject obj;
    addTimeFields( obj, "circTime", circTimePs );
    addTimeFields( obj, "window",   windowPs );
    obj["state"] = QString::fromStdString( getSimulationState() );
    emitEvent( "runComplete", obj );
}

// ---------------------------------------------------------------------------
// Project zip from URL
// ---------------------------------------------------------------------------
// The parent app hands us a link to a project zip (as produced by Save
// Project: circuit .sim2 at the root + one folder per MCU). The download is
// async via emscripten_fetch — QNetworkAccessManager hangs under
// pthread+ASYNCIFY (see compiler.cpp) — with the full-window loading overlay
// shown while it runs. The heavy open (extract + circuit load) is deferred
// to a Qt event-loop tick, same rule as every other bridge entry point.

static void onProjectFetchDone( emscripten_fetch_t* fetch, bool isError )
{
    const unsigned short status = fetch->status;
    QByteArray data;
    if( !isError && fetch->data && fetch->numBytes > 0 )
        data = QByteArray( fetch->data, (int)fetch->numBytes );
    emscripten_fetch_close( fetch );

    if( isError || data.isEmpty() )
    {
        if( MainWindow::self() ) MainWindow::self()->hideLoadingOverlay();
        SimulIDEBridge::instance()->emitError(
            "openProjectFromUrl: download failed (HTTP "
            + std::to_string( status ) + ")" );
        emitEvent( "projectLoaded", QJsonValue( false ) );
        return;
    }

    const QString tmp = MainWindow::self()->getTempPath( "project_download.zip" );
    QFile f( tmp );
    if( !f.open( QIODevice::WriteOnly ) )
    {
        MainWindow::self()->hideLoadingOverlay();
        SimulIDEBridge::instance()->emitError( "openProjectFromUrl: cannot stage zip at "
                                               + tmp.toStdString() );
        emitEvent( "projectLoaded", QJsonValue( false ) );
        return;
    }
    f.write( data );
    f.close();

    // Defer the open to the event loop (ASYNCIFY rule: loadProject walks into
    // deep Qt code). Hide the overlay right before it: loadProject can raise
    // the unsaved-changes dialog, which must not sit under the overlay.
    QTimer::singleShot( 0, [tmp](){
        if( MainWindow::self() ) MainWindow::self()->hideLoadingOverlay();
        if( !CircuitWidget::self() ) return;
        // Strip the trailing asterisk '*' from the window title if present.
        // Opening a project via the web card UI is an automated request and should
        // never show the "Unsaved Changes" dialog. newCircuit() prompts for changes
        // only if the window title ends with '*', so clearing it here avoids the popup.
        if( MainWindow::self() )
        {
            QString title = MainWindow::self()->windowTitle();
            if( title.endsWith('*') )
            {
                title.chop( 1 );
                MainWindow::self()->setWindowTitle( title );
            }
        }
        fitAfterCircuitLoad();
        CircuitWidget::self()->loadProject( tmp );
        emitEvent( "projectLoaded", QJsonValue( true ) );
    });
}

static void onProjectFetchSuccess( emscripten_fetch_t* f ){ onProjectFetchDone( f, false ); }
static void onProjectFetchError  ( emscripten_fetch_t* f ){ onProjectFetchDone( f, true  ); }

static void onProjectFetchProgress( emscripten_fetch_t* f )
{
    if( !MainWindow::self() ) return;
    if( f->totalBytes > 0 )    // server sent Content-Length: show percentage
    {
        int pct = int( f->dataOffset * 100.0 / f->totalBytes );
        MainWindow::self()->showLoadingOverlay(
            QObject::tr("Loading Project... %1%").arg( pct ) );
    }
}

bool SimulIDEBridge::openProjectFromUrl( const std::string& url )
{
    if( url.empty() ){ emitError( "openProjectFromUrl: empty url" ); return false; }
    if( !CircuitWidget::self() || !MainWindow::self() ){
        emitError( "openProjectFromUrl: app not ready" );
        return false;
    }

    // Show the overlay and start the fetch from the event loop: the bridge
    // call itself must return without suspending (see deferral rule above).
    const QString u = QString::fromStdString( url );
    QTimer::singleShot( 0, [u](){
        MainWindow::self()->showLoadingOverlay( QObject::tr("Loading Project...") );

        emscripten_fetch_attr_t attr;
        emscripten_fetch_attr_init( &attr );
        strcpy( attr.requestMethod, "GET" );
        attr.attributes   = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY;
        attr.timeoutMSecs = 120000;
        attr.onsuccess    = onProjectFetchSuccess;
        attr.onerror      = onProjectFetchError;
        attr.onprogress   = onProjectFetchProgress;

        const QByteArray urlBytes = u.toUtf8();
        emscripten_fetch( &attr, urlBytes.constData() ); // fetch copies the url
    });
    return true;
}

// ---------------------------------------------------------------------------
// Single C export — generic dispatcher
// ---------------------------------------------------------------------------
//
// JS calls Module._simulide_call(actionPtr, argsJsonPtr) where:
//   - action is a C string naming the bridge method (e.g. "setCircuit")
//   - argsJson is a JSON array string of positional arguments (or "[]")
//
// Returns a malloc'd JSON string the JS shim frees after parsing:
//   { "ok": true,  "value": <json>   }   on success
//   { "ok": false, "error": "..."    }   on error / unknown action
//
// Adding a new bridge API = add one branch in dispatchCall() below. No
// changes to SimulIDE.pri's EXPORTED_FUNCTIONS, no changes to the JS shim,
// no changes to parent pages. They reach the new method automatically via
// bridge.<newMethod>(...) thanks to the Proxy in jsbridge_wrapper.js.

static char* dupStr( const std::string& s )
{
    char* buf = static_cast<char*>( std::malloc( s.size() + 1 ) );
    if( !buf ) return nullptr;
    std::memcpy( buf, s.data(), s.size() );
    buf[s.size()] = '\0';
    return buf;
}

static QJsonValue toJsonValue( const std::string& s )
{
    return QJsonValue( QString::fromStdString( s ) );
}

static std::string argStr( const QJsonArray& args, int i )
{
    return args.at(i).toString().toStdString();
}

static double argNum( const QJsonArray& args, int i )
{
    QJsonValue v = args.at(i);
    if( v.isDouble() ) return v.toDouble();
    if( v.isString() ) return v.toString().toDouble();   // parents may pass "10"
    return 0.0;
}

static bool argBool( const QJsonArray& args, int i )
{
    QJsonValue v = args.at(i);
    if( v.isBool()   ) return v.toBool();
    if( v.isDouble() ) return v.toDouble() != 0.0;
    return false;
}

// Dispatch table. Each branch reads its arguments out of `args` (a JSON
// array), invokes the underlying SimulIDEBridge method, and writes the
// outcome into `out` (which becomes the "value" field of the response).
// Returns true on success, false if the action is unknown — the dispatcher
// wraps with the appropriate ok/error envelope.
static bool dispatchCall( const std::string& action,
                          const QJsonArray& args,
                          QJsonValue& out )
{
    SimulIDEBridge* b = SimulIDEBridge::instance();

    // ---- Circuit ----
    if( action == "setCircuit" )         { out = b->setCircuit( argStr(args,0) ); return true; }
    if( action == "getCircuit" )         { out = toJsonValue( b->getCircuit() );   return true; }

    // ---- Sketch ----
    if( action == "setSketch" )          { out = b->setSketch( argStr(args,0) );   return true; }
    if( action == "openProjectFromUrl" ) { out = b->openProjectFromUrl( argStr(args,0) ); return true; }
    if( action == "getSketch" )          { out = toJsonValue( b->getSketch() );    return true; }
    if( action == "getProjectZip" )      { out = toJsonValue( b->getProjectZip() ); return true; }

    // ---- Build + flash ----
    if( action == "compileAndFlash" )    { b->compileAndFlash(); out = QJsonValue();        return true; }

    // ---- Simulation lifecycle ----
    if( action == "startSimulation" )    { b->startSimulation(); out = QJsonValue();        return true; }
    if( action == "stopSimulation" )     { b->stopSimulation();  out = QJsonValue();        return true; }
    if( action == "pauseSimulation" )    { b->pauseSimulation(); out = QJsonValue();        return true; }
    if( action == "getSimulationState" ) { out = toJsonValue( b->getSimulationState() );    return true; }
    // runFor( amount, unit? ) — unit defaults to "ms" when the parent omits it.
    if( action == "runFor" )             { out = b->runFor( argNum(args,0), argStr(args,1) ); return true; }
    if( action == "cancelRun" )          { b->cancelRun();      out = QJsonValue();          return true; }
    if( action == "getRunStatus" )       { out = toJsonValue( b->getRunStatus() );           return true; }

    // ---- View ----
    if( action == "zoom" )               { out = b->zoom( argStr(args,0) );                return true; }
    if( action == "setTheme" )           { out = b->setTheme( argStr(args,0) );            return true; }
    if( action == "getCircuitImage" )    { out = toJsonValue( b->getCircuitImage( argStr(args,0) ) ); return true; }

    // ---- Displays (LCD / GLCD / OLED / TFT / LED modules) ----
    // scale is optional: argNum returns 0 for a missing arg and the bridge
    // treats 0 as "use the default".
    if( action == "listDisplays" )       { out = toJsonValue( b->listDisplays() ); return true; }
    if( action == "getDisplayImage" )    { out = toJsonValue( b->getDisplayImage( argStr(args,0), argNum(args,1) ) ); return true; }
    if( action == "getAllDisplayImages" ){ out = toJsonValue( b->getAllDisplayImages( argNum(args,0) ) ); return true; }
    if( action == "readDisplay" )        { out = toJsonValue( b->readDisplay( argStr(args,0) ) ); return true; }
    if( action == "readAllDisplays" )    { out = toJsonValue( b->readAllDisplays() ); return true; }
    if( action == "setGlyphMap" )        { out = b->setGlyphMap( argStr(args,0) ); return true; }
    if( action == "getGlyphMap" )        { out = toJsonValue( b->getGlyphMap() ); return true; }

    // ---- Serial ----
    if( action == "listSerials" )        { out = toJsonValue( b->listSerials() ); return true; }
    if( action == "readSerial" )         { out = toJsonValue( b->readSerial( argStr(args,0) ) ); return true; }
    if( action == "writeSerial" )        { out = b->writeSerial( argStr(args,0), argStr(args,1) ); return true; }
    if( action == "clearSerial" )        { out = b->clearSerial( argStr(args,0) ); return true; }

    // ---- Components ----
    if( action == "listComponents" )     { out = toJsonValue( b->listComponents() ); return true; }

    // ---- Component probe (live V / I per part and per pin) ----
    if( action == "readComponent" )      { out = toJsonValue( b->readComponent( argStr(args,0) ) ); return true; }
    if( action == "readAllComponents" )  { out = toJsonValue( b->readAllComponents() ); return true; }
    if( action == "readPin" )            { out = toJsonValue( b->readPin( argStr(args,0) ) ); return true; }

    // ---- Meters ----
    // Methods that already return JSON-encoded std::string are wrapped as
    // JsonValue strings (not pre-parsed into arrays/objects). This preserves
    // the original embind contract — JS receives a string and the parent
    // page is responsible for JSON.parse-ing it. Pre-parsing here would
    // change the contract and break parents like test.html which still
    // call JSON.parse(bridge.listMeters() || '[]').
    if( action == "listMeters" )         { out = toJsonValue( b->listMeters()    ); return true; }
    if( action == "readMeter" )          { out = toJsonValue( b->readMeter( argStr(args,0) ) ); return true; }
    if( action == "readMeterLive" )      { out = toJsonValue( b->readMeterLive( argStr(args,0) ) ); return true; }
    if( action == "readAllMeters" )      { out = toJsonValue( b->readAllMeters() ); return true; }

    // ---- Nodes ----
    if( action == "listNodes" )          { out = toJsonValue( b->listNodes()    ); return true; }
    if( action == "getNodeVoltage" )     { out = b->getNodeVoltage( argStr(args,0) );      return true; }
    if( action == "readAllNodes" )       { out = toJsonValue( b->readAllNodes() ); return true; }

    // ---- SPICE (ngspice backend) ----
    if( action == "getSpiceNetlist" )    { out = toJsonValue( b->getSpiceNetlist( argStr(args,0) ) ); return true; }
    if( action == "runSpiceAnalysis" )   { out = toJsonValue( b->runSpiceAnalysis( argStr(args,0), argStr(args,1) ) ); return true; }
    if( action == "getSpiceSources" )    { out = toJsonValue( b->getSpiceSources() ); return true; }
    if( action == "getSpiceModels" )     { out = toJsonValue( b->getSpiceModels() ); return true; }
    if( action == "runSpiceCoSim" )      { out = toJsonValue( b->runSpiceCoSim( argStr(args,0) ) ); return true; }
    if( action == "setSpiceModels" )     { out = b->setSpiceModels( argStr(args,0) ); return true; }
    if( action == "runSpiceOp" )         { out = toJsonValue( b->runSpiceOp( argBool(args,0) ) ); return true; }
    if( action == "clearSpiceAnnotation" ){ b->clearSpiceAnnotation(); out = true; return true; }
    if( action == "hasSpiceAnnotation" ) { out = b->hasSpiceAnnotation(); return true; }
    if( action == "plotSpiceAnalysis" )  { out = toJsonValue( b->plotSpiceAnalysis( argStr(args,0), argStr(args,1) ) ); return true; }

    // ---- Controllables ----
    if( action == "listControllables" )  { out = toJsonValue( b->listControllables() ); return true; }
    if( action == "getProperties" )      { out = toJsonValue( b->getProperties( argStr(args,0) ) ); return true; }
    if( action == "setProperty" )        { out = b->setProperty( argStr(args,0), argStr(args,1) );    return true; }
    if( action == "pressButton" )        { out = b->pressButton( argStr(args,0), argBool(args,1) );   return true; }

    return false;
}

extern "C" {

EMSCRIPTEN_KEEPALIVE char* simulide_call( const char* actionPtr, const char* argsJsonPtr )
{
    // Always return a valid envelope. If a bridge method throws a C++
    // exception, the JS shim must still get a malloc'd JSON pointer so it
    // can free it and surface a clean error — otherwise the actionPtr/
    // argsPtr it allocated leak and the parent sees a wasm trap with no
    // diagnostic. The two catch arms cover std::exception and everything
    // else (including Qt's QException which doesn't derive from std::).
    QJsonObject envelope;
    try {
        std::string action  = actionPtr ? actionPtr : "";
        QByteArray  argsRaw = QByteArray::fromStdString( argsJsonPtr ? argsJsonPtr : "[]" );
        QJsonArray  args    = QJsonDocument::fromJson( argsRaw ).array();

        QJsonValue value;
        if( dispatchCall( action, args, value ) ){
            envelope["ok"]    = true;
            envelope["value"] = value;
        } else {
            envelope["ok"]    = false;
            envelope["error"] = QString("unknown action: ")
                              + QString::fromStdString( action );
        }
    }
    catch( const std::exception& e ){
        envelope = QJsonObject();
        envelope["ok"]    = false;
        envelope["error"] = QString("internal exception: ") + e.what();
    }
    catch( ... ){
        envelope = QJsonObject();
        envelope["ok"]    = false;
        envelope["error"] = QStringLiteral("internal exception: unknown");
    }

    return dupStr(
        QJsonDocument( envelope ).toJson( QJsonDocument::Compact ).toStdString() );
}

} // extern "C"

#endif // __EMSCRIPTEN__
