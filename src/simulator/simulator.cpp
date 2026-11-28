/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <limits>
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#include <qtconcurrentrun.h>
#endif
#include <QHash>
#include <QSet>
#include <QWindow>
#include <QCoreApplication>
#include <math.h>
#include "simulator.h"
#ifdef ENABLE_RAF_LOOP
#include <emscripten/html5.h>
#endif
#include "editorwindow.h"
#include "circuit.h"
#include "wasmui.h"
#include "updatable.h"
#include "outpaneltext.h"
#include "mainwindow.h"
#include "infowidget.h"
#include "circuitwidget.h"
#include "circmatrix.h"
#include "e-element.h"
#include "socket.h"
#include "node.h"
#include "connector.h"

#include "qemudevice.h"
#ifdef __EMSCRIPTEN__
#include <QTimer>
#include "jsbridge.h"
#endif

Simulator* Simulator::m_pSelf = nullptr;

// ---------------------------------------------------------------------------
// Timed run (runFor) tuning
// ---------------------------------------------------------------------------
// One timer tick advances the circuit by m_psPF = m_psPerSec/m_fps, so a window
// of `ps` spans ps*fps/m_psPerSec ticks. At the interactive default (20 fps,
// 100% speed) that is one 50 ms chunk — a 10 ms window would be a single frame
// truncated to 10 ms, with no intermediate GUI/meter refresh and no event
// pumping inside the window. Raising fps for the duration of the run splits it
// into at least RUNFOR_MIN_FRAMES chunks.
//
// The bounds are what the browser can actually honour: below ~2 ms the Qt-WASM
// timer + the per-frame pumping in timerEvent cost more than the frame itself,
// and 20 fps is the interactive floor (a longer window needs no speed-up).
static const uint64_t RUNFOR_MIN_FRAMES = 5;
static const uint64_t RUNFOR_MIN_FPS    = 20;    // 50 ms tick
static const uint64_t RUNFOR_MAX_FPS    = 500;   // 2 ms tick

Simulator::Simulator( QObject* parent )
         : QObject( parent )
{
    m_pSelf = this;

    m_matrix = new CircMatrix();
    addToElementList( &m_analogClock );
    addToUpdateList( &m_analogClock );

    m_fps = 20;
    m_timerId   = 0;
#ifdef ENABLE_RAF_LOOP
    m_rafRunning = false;
#endif
    m_timerTick_ms = 1000/m_fps;
    m_psPerSec  = 1e12;
    m_stepSize  = 1e6;
    m_stepsPS   = 1e6;
    m_maxNlstp  = 100000;
    m_slopeSteps = 0;

    m_runForState = RUNFOR_OFF;
    m_runForPs  = 0;
    m_runToTime = 0;
    m_userFps   = m_fps;

#ifdef __EMSCRIPTEN__
    m_idleTimerId = this->startTimer( 2*m_timerTick_ms, Qt::CoarseTimer );
#endif

    m_errors[0] = "";
    //m_errors[1] = "Could not solve Matrix";
    m_errors[2] = "Add Event: NULL free event";
    m_errors[3] = "LAST_SIM_EVENT reached";

    m_warnings[1] = "NonLinear Not Converging";
    m_warnings[2] = "Probably Circuit Error";  // Warning if matrix diagonal element = 0.
    m_warnings[100] = "AVR crashed !!!";

    resetSim();
    CircuitWidget::self()->setMsg( "", 1 );

    m_RefTimer.start();
}
Simulator::~Simulator()
{
#ifndef __EMSCRIPTEN__
    m_CircuitFuture.waitForFinished();
    m_animFuture.waitForFinished();
#endif
    delete m_matrix;
}

inline void Simulator::solveMatrix()
{
    while( m_changedNode ){
        m_changedNode->stampMatrix();
        m_changedNode = m_changedNode->nextCH;
    }
    // m_matrix sets the eNode voltages. A false return means a node group is
    // singular (no usable pivot) — typically a sub-network with no DC path to
    // the reference. Surfacing it matters: the old code discarded the return
    // value, so those circuits silently showed 0 V with no indication at all.
    if( !m_matrix->solveMatrix() ) m_warning = 2; // "Probably Circuit Error"
}

void Simulator::timerEvent( QTimerEvent* e )  //update at m_timerTick_ms rate
{
    if( e ) e->accept();

#ifdef __EMSCRIPTEN__
    if( e && e->timerId() == m_idleTimerId )
    {
        wasmFlushUi();
        return;
    }
#endif

    if( m_state == SIM_WAITING ) return;

    // Get Simulation times
    m_simPsPF = m_circTime-m_tStep;
    m_tStep   = m_circTime;

#ifdef DEBUG_EVENTS
    double simMilis = (double)m_simPsPF/1e9;
    uint64_t eventPerMili = 0;
    if( m_totEvents && simMilis ) eventPerMili = (double)m_totEvents/simMilis;
    double finds = 0;
    if( m_totEvents && m_findEvents ) finds = (double)m_findEvents/(double)m_totEvents;

    qDebug() << "Simulator::timerEvent" << m_totEvents<< eventPerMili << finds << m_maxfinds << m_maxEvents << m_events;
    m_maxEvents = 0;
    m_totEvents = 0;
    m_findEvents = 0;
    m_maxfinds = 0;
#endif

    uint64_t currentTime = m_RefTimer.nsecsElapsed();
    uint64_t deltaNs = currentTime - m_timerTime;
    if( deltaNs == 0 ) deltaNs = 1;
    double fps = 1e9/(double)deltaNs;
    m_realFPS = (m_realFPS*9+fps)/10;
    m_timerTime = currentTime;

#ifdef ENABLE_RAF_LOOP
    // rAF-driven: advance the sim by the ACTUAL wall time since the last frame,
    // not a fixed m_psPF — the requestAnimationFrame cadence varies with the
    // display (60/120/144 Hz, 30 when throttled), so a fixed step would run the
    // sim 3-7x too fast/slow. Clamp the delta to avoid the catch-up death-spiral
    // (a very late frame otherwise triggers an even-later bigger step). This makes
    // real speed track wall-clock accurately regardless of frame rate / jitter.
    uint64_t dtNs = deltaNs;
    if( dtNs > 100000000 ) dtNs = 100000000;   // clamp to 100 ms
    m_psPF = (uint64_t)( (double)m_psPerSec * (double)dtNs / 1e9 );
#endif

    if( m_error )
    {
        CircuitWidget::self()->powerCircOff();
        CircuitWidget::self()->setError( m_errors.value( m_error ) );
        return;
    }
    else if( m_warning > 0 )
    {
        if( m_warning == 200 )
        {
            qDebug() << "Warning: Simulator::addEvent Repeated event";
            m_warning = 0;
        }else{
            int type = (m_warning < 100)? 1:2;
            CircuitWidget::self()->setMsg( m_warnings.value( m_warning), type );
            m_warning = -10;
        }
    }
    else if( m_warning < 0 )
    { if( ++m_warning == 0 ) CircuitWidget::self()->setMsg( " "+tr("Running")+" ", 0 ); }

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
    if( !m_CircuitFuture.isFinished() ) // Stop remaining parallel thread
    {
        simState_t state = m_state;
        m_state = SIM_WAITING;
        m_CircuitFuture.waitForFinished();
        //while( m_state == SIM_WAITING ){;}
        m_state = state;
    }
    // Barrier on the current-flow compute worker BEFORE the updateStep loop below:
    // Connector::updateStep() reads pin->getCurrent() (cached into m_current, shown
    // in the wire tooltip and used for the flow-dots). animateCurrents() starts by
    // zeroing all pin currents (resetCurrent) then recomputes, so if it's still
    // running when updateStep reads, the connector caches 0 -> "current always 0"
    // while voltage (live from the eNode) stays correct.
    if( !m_animFuture.isFinished() ) m_animFuture.waitForFinished();
#endif
#if defined(__EMSCRIPTEN__)
    // The WASM event dispatcher, when woken by our high-frequency sim PreciseTimer,
    // delivers the timer event but does NOT run a full processEvents cycle, so the
    // posted-event queue is starved while the sim runs (only DOM events flush it —
    // that's why the GUI "unfreezes" on zoom). This starves not just repaints but
    // ALL queued delivery: Qt::QueuedConnection signals, deferred deletes
    // (deleteLater), and QGraphicsScene::changed. Pump the posted queue manually
    // each tick to restore normal event-loop semantics during simulation. Placed
    // after the worker barrier above so no posted handler races runCircuit (the
    // animateCurrents worker posts nothing — pure data by design).
    //
    // THIS IS THE FIX (not a stopgap). Under Qt-WASM + ASYNCIFY, app.exec() is
    // suspended and a timer wake is NOT a full event-loop iteration, so the two
    // event-loop duties get starved: posted-event delivery (here) and compositor
    // paint (requestUpdate() below). Pumping exactly those two, and nothing else,
    // is the correct minimal solution for a main-thread sim. Input is NOT pumped
    // (the browser delivers it via DOM), so processEvents() would be WRONG here:
    // it entangles input -> either re-entrant UI actions mid-sim or unresponsive
    // clicks. An rAF-driven loop was tried and REJECTED — it still needs this exact
    // pumping AND adds background-throttling + variable-timestep complexity (see the
    // ENABLE_RAF_LOOP note in simulator.h). The only pumping-free alternative is a
    // worker-driven sim loop, worth it only for background-stable execution.
    QCoreApplication::sendPostedEvents();
#endif
    if( m_debug && m_state == SIM_PAUSED ) CircuitWidget::self()->debugPaused();

    for( Updatable* el : m_updateList ) el->updateStep();
    EditorWindow::self()->outPane()->updateStep(); // OutPanel in Editor can be created before this simulator.

    // Calculate Simulation Load
    double timer_ns = m_timerTick_ms*1e6;
    uint64_t simLoop = 0;
    if( m_loopTime > m_refTime ) simLoop = m_loopTime-m_refTime;
    m_simLoad = (m_simLoad+100*simLoop/timer_ns)/2;

    // Timed run: resolve a freshly armed window, or stop on reaching one. Placed
    // AFTER the updateStep loop (so the meters/displays already reflect the last
    // step of the window when the parent is told the run finished) and BEFORE the
    // runCircuit launch below (so the pause takes effect without one extra frame).
    checkRunFor();

    if( m_state == SIM_RUNNING ) // Run Circuit
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
        runCircuit();  // WASM single-threaded: no worker available, run synchronously
#else
        m_CircuitFuture = QtConcurrent::run( [=](){ runCircuit(); } );
#endif

    if( Circuit::self()->animateLogic() ) // Moved here to be in parallel with runCircuit thread
    {
        if( (m_timerTime-m_updtTime) >= 2e8 ){ // Animate at 5 FPS
            //Circuit::self()->updateConnectors();
            for( eNode* node : m_eNodeList) node->updateConnectors();
            m_updtTime = m_timerTime;
        }
    }
    if( Circuit::self()->animateCurr()
     && (m_timerTime-m_updtCurrTime) >= 1e8 ) // Animate current at 10 FPS
    {
        // The current-flow values (reset + updateCurrents + 3-way junction
        // resolution) are computed in animateCurrents() on a SECOND worker, in
        // parallel with runCircuit — so that heavy compute is off the GUI thread
        // WITHOUT adding to runCircuit's block time (the main thread waits on
        // max(runCircuit, animateCurrents), not their sum). The barrier that makes
        // those values final is at the TOP of timerEvent, before updateStep reads
        // them (see the m_animFuture wait near the m_CircuitFuture barrier).
        //
        // Repaint only the wires (for the current-flow dots), NOT the whole scene.
        // GUI work stays on the main thread.
        //
        // This block IS the animation frame, so it is also where the flow-dot phase
        // advances (animateStep). Doing it in Connector::updateStep() instead tied
        // the phase to the simulation tick, which runs at a different and
        // user-adjustable rate, so the dots aliased and stopped tracking the current.
        for( Connector* con : *Circuit::self()->conList() )
        {
            con->animateStep();
            con->updateLines();
        }

        // Take the topology snapshot HERE, on the main thread: the previous
        // animateCurrents worker was joined at the top of this function and the
        // next one has not started, so nothing else is reading these vectors.
        // runCircuit may already be running on worker 1, which is fine — it
        // solves the existing matrix and never creates or destroys Pins/Nodes.
        snapshotAnimTopology();

        // Kick off the next recompute, parallel to runCircuit.
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
        animateCurrents();  // single-thread WASM: no worker, run synchronously
#else
        m_animFuture = QtConcurrent::run( [=](){ animateCurrents(); } );
#endif
        m_updtCurrTime = m_timerTime;
    }

    // Calculate Real Simulation Speed
    m_refTime  = m_RefTimer.nsecsElapsed();
    uint64_t deltaRefTime = m_refTime-m_lastRefT;
    if( deltaRefTime >= 1e9 )               // We want steps per 1 Sec = 1e9 ns
    {
        double guiLoad = 100*(double)m_guiTime/(double)deltaRefTime;
        m_guiTime = 0;

        m_realSpeed = (m_tStep-m_lastStep)*10.0/deltaRefTime;
        InfoWidget::self()->setRate( m_realSpeed, m_simLoad, guiLoad, m_realFPS+0.5 );
        m_lastStep = m_tStep;
        m_lastRefT = m_refTime;
    }
    InfoWidget::self()->setCircTime( m_tStep );

#if defined(__EMSCRIPTEN__)
    // The compositor-paint half of the exec-freeze fix (the posted-event half is
    // sendPostedEvents() above). Ask the Qt6 WASM compositor for a native animation
    // frame each tick: requestUpdate() rasterizes nothing itself — the compositor
    // flushes only the regions the displays marked dirty via update() in
    // updateStep(), so it's far cheaper than a synchronous full-viewport repaint()
    // and carries no ASYNCIFY re-entrancy. Needed on the main-thread sim model
    // regardless of driver: the rAF-loop experiment still required this exact call
    // (see the ENABLE_RAF_LOOP note in simulator.h).
    //
    // MUST be unconditional every frame: cannot gate on a deferred signal (tried
    // QGraphicsScene::changed -> freeze + MCU vanish returned, because that signal
    // only fires when control reaches the event loop, which the tight sim loop
    // never does). A *synchronous* dirty flag could gate it; a deferred one can't.
    if( QWindow* w = MainWindow::self()->windowHandle() ) w->requestUpdate();
    //if( CircuitView::self() ) CircuitView::self()->viewport()->repaint();
#endif

    m_guiTime += m_RefTimer.nsecsElapsed()-m_timerTime; // Time in this function
}

//void Simulator::runCircuit()
//{
//    solveCircuit(); // Solve any pending changes
//    if( m_state < SIM_RUNNING ) return;
//
//    eElement* event;
//    uint64_t endRun = m_circTime + m_psPF; // Run upto next Timer event
//    uint64_t nextTime;
//
//    while( m_firstEvent )                       // Simulator event loop
//    {
//        if( m_firstEvent->eventTime > endRun ) break;  // All events for this Timer Tick are done
//
//        nextTime = m_circTime;
//        while( m_circTime == nextTime )         // Run all event with same timeStamp
//        {
//            m_circTime = m_firstEvent->eventTime;
//            event = m_firstEvent;
//            m_firstEvent = event->nextEvent;
//
//            event->nextEvent = nullptr;         // free Event
//            event->eventTime = 0;
//            event->runEvent();                  // Run event callback
//#ifdef DEBUG_EVENTS
//            m_events--;
//#endif
//            if( !m_firstEvent ) break;
//            if( m_state < SIM_RUNNING ) break;  // Needed for QemuDevice
//
//            nextTime = m_firstEvent->eventTime;
//        }
//        solveCircuit();
//        if( m_state < SIM_RUNNING ) break;
//    }
//    m_loopTime = m_RefTimer.nsecsElapsed();
//
//    if     ( m_state >  SIM_WAITING ) m_circTime = endRun;
//    //else if( m_state == SIM_WAITING ) m_state = SIM_PAUSED;
//}

void Simulator::runCircuit()
{
    solveCircuit();                        // Solve any pending changes
    if( m_state < SIM_RUNNING ) return;

    eElement* event;
    uint64_t endRun = m_circTime + m_psPF; // Run upto next Timer event
    uint64_t nextTime;

    // Timed run: never step past the requested window. This is what makes
    // runFor exact to the picosecond — the frame rate only decides how many
    // chunks the window is split into, the LAST chunk is truncated here, so a
    // window smaller than one frame (a few us) lands just as precisely as a
    // multi-frame one. Events scheduled exactly at the target still run (the
    // loop below breaks on nextTime > endRun), so the boundary is inclusive and
    // the next window starts cleanly after them.
    if( m_runForState == RUNFOR_ACTIVE
     && m_runToTime > m_circTime && m_runToTime < endRun ) endRun = m_runToTime;

    while( true )          // Simulator event loop
    {
        //if( QemuDevice::self() )
        //{
        //    if( m_firstEvent ) nextTime = m_firstEvent->eventTime;
        //    else               nextTime = m_circTime + 1000000000;

        //    QemuDevice::self()->runToTime( nextTime ); // This will add events
        //}
        if( !m_firstEvent ) break;


        nextTime = m_firstEvent->eventTime;
        if( nextTime > endRun ) break;           // All events for this Timer Tick are done

        m_circTime = nextTime;
        while( m_circTime == nextTime )          // Run all event with same timeStamp
        {
            event = m_firstEvent;
            m_firstEvent = event->nextEvent;

            event->nextEvent = nullptr;          // free Event
            event->eventTime = 0;
            event->runEvent();                   // Run event callback
#ifdef DEBUG_EVENTS
            m_events--;
#endif
            if( !m_firstEvent ) break;

            nextTime = m_firstEvent->eventTime;
        }
        solveCircuit();
        if( m_state < SIM_RUNNING ) break;
    }
    m_loopTime = m_RefTimer.nsecsElapsed();

    if     ( m_state >  SIM_WAITING ) m_circTime = endRun;
    //else if( m_state == SIM_WAITING ) m_state = SIM_PAUSED;
    //qDebug() << "\n---------------------------------------------\n";
}

uint64_t Simulator::nextEventTime() const
{
    return m_firstEvent ? m_firstEvent->eventTime
                        : std::numeric_limits<uint64_t>::max();
}

uint64_t Simulator::nextEventTime( const QSet<eElement*>& only, uint64_t horizon ) const
{
    // The queue is time-ordered, so stop as soon as we pass the horizon —
    // this runs per ngspice timestep and must not walk a long queue each time.
    for( eElement* e = m_firstEvent; e && e->eventTime <= horizon; e = e->nextEvent )
        if( only.contains( e ) ) return e->eventTime;

    return std::numeric_limits<uint64_t>::max();
}

void Simulator::joinWorkers()
{
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
    // Same barrier as timerEvent(), kept identical on purpose: SIM_WAITING is
    // what makes runCircuit()'s loop bail out promptly instead of finishing a
    // whole frame's worth of events.
    if( !m_CircuitFuture.isFinished() )
    {
        simState_t state = m_state;
        m_state = SIM_WAITING;
        m_CircuitFuture.waitForFinished();
        m_state = state;
    }
    if( !m_animFuture.isFinished() ) m_animFuture.waitForFinished();
#endif
}

// Recompute every Pin's current SYNCHRONOUSLY, now. Main thread only.
// See planning/COMPONENT_PROBE_PLAN.md, Phase 1.
//
// This is the measurement entry point: ComponentProbe and the WASM bridge's
// readComponent/readAllComponents/readPin call it before reading, so a value read
// immediately after driving an input reflects the change. It is the same problem
// readMeterLive() solves for meters, at the level of pin currents.
//
// It is byte-for-byte the sequence timerEvent() already runs at the 10 FPS
// animation gate — barrier, snapshot, compute — with two differences that are the
// entire point:
//   - it is NOT gated on Circuit::animateCurr(). Currents are data, not decoration;
//     a measurement API must not depend on a rendering preference.
//   - it runs inline instead of on a worker, so the values are final when it
//     returns rather than at the next frame's barrier.
//
// It cannot perturb the electrical solution: animateCurrents() writes only
// Pin::m_current / Pin::m_hasCurrent, touches no matrix stamp, no m_totalAdmit /
// m_totalCurr and no event queue, and of live state reads only node voltages.
//
// MUST be called before every read rather than relied on from a previous frame:
// eNode::updateCurrents() accumulates with +=, and the matching resetCurrent()
// sweep is inside animateCurrents(). Reading stale pins is wrong by one frame;
// skipping the reset would double-count.
//
// Cost is one animation frame, O(pins + nodes) plus the junction passes, and
// joinWorkers() blocks on an in-flight runCircuit. Refresh once per measurement
// BATCH, not once per part — that is why readAllComponents() sweeps under a single
// call.
void Simulator::updateCurrentsNow()
{
    if( !Circuit::self() ) return;

    joinWorkers();           // both workers parked: nothing else touches the pins
    snapshotAnimTopology();  // main thread, workers parked (F7's rule)
    animateCurrents();
}

// Co-simulation twin of runCircuit(): same event loop, but the end of the slice
// comes from the caller rather than from the frame timer / runFor window.
//
// Deliberately does NOT touch m_loopTime or m_runForState — those belong to the
// interactive loop, and a co-simulated run must not look like a frame to the
// speed meter or cancel a pending runFor.
void Simulator::runToTime( uint64_t endRun )
{
    solveCircuit();                         // Solve any pending changes
    if( m_state < SIM_RUNNING ) return;
    if( endRun <= m_circTime ) return;      // never run backwards

    eElement* event;
    uint64_t nextTime;

    while( true )
    {
        if( !m_firstEvent ) break;

        nextTime = m_firstEvent->eventTime;
        if( nextTime > endRun ) break;      // belongs to a later slice

        m_circTime = nextTime;
        while( m_circTime == nextTime )     // run all events with this timestamp
        {
            event = m_firstEvent;
            m_firstEvent = event->nextEvent;

            event->nextEvent = nullptr;
            event->eventTime = 0;
            event->runEvent();
#ifdef DEBUG_EVENTS
            m_events--;
#endif
            if( !m_firstEvent ) break;
            nextTime = m_firstEvent->eventTime;
        }
        solveCircuit();
        if( m_state < SIM_RUNNING ) break;
    }
    if( m_state > SIM_WAITING ) m_circTime = endRun;
}

// Main thread only, called with both workers parked. Copies the pin and node sets
// the current-flow worker walks into vectors it owns for the whole frame.
//
// The old code iterated Circuit::m_pinMap and Circuit::m_nodeList directly from the
// worker, on the claim that topology is stable during a sim step. It isn't: the
// worker is launched at the END of timerEvent and joined at the TOP of the next
// one, and the main thread returns to the event loop in between — drawing a wire
// creates Pins and Nodes, deleting a component removes them. Iterating a QMap or
// COW-copying a QList while another thread mutates it is the same failure mode as
// the undo-stack UAF fixed in Circuit::restoreState: it surfaces on MT-WASM as an
// "unaligned access" atomic-refcount trap, not an honest segfault.
//
// The snapshot removes the container race. Pointer lifetime is handled separately
// by waitForWorkers(), called from Circuit::deleteRemoved().
// See planning/CURRENT_ANIMATION_PLAN.md, F7.
void Simulator::snapshotAnimTopology()
{
    Circuit* circuit = Circuit::self();
    if( !circuit ) return;

    m_animPins.clear();                       // clear() keeps capacity, so these
    m_animNodes.clear();                      // settle into zero allocations/frame
    m_animPins.reserve( circuit->m_pinMap.size() );
    m_animNodes.reserve( circuit->m_nodeList.size() );

    for( Pin* pin : circuit->m_pinMap ) if( pin ) m_animPins.push_back( pin );
    for( Node* node : circuit->m_nodeList ) if( node ) m_animNodes.push_back( node );
}

// Current-flow compute for the wire animation. Pure data (no GUI): runs on a
// second worker, parallel to runCircuit. Walks only the snapshot taken by
// snapshotAnimTopology(); of the live state it touches just node voltages, which
// runCircuit may be mid-write — a benign visual tear. updateLines() (the GUI half)
// stays on the main thread.
void Simulator::animateCurrents()
{
    // Reset every pin's current. Iterate the snapshot directly instead of
    // copying all keys into a QStringList and re-hashing each one back to a
    // Pin* — that rebuilt a list and did O(n) string lookups every frame.
    for( Pin* pin : m_animPins ) pin->resetCurrent();

    for( eNode* node : m_eNodeList) node->updateCurrents();

    // Propagate currents through 3-way junction nodes. hasCurrents() can
    // resolve a node only once two of its neighbours are resolved, so we
    // repeat until no further node resolves (chained propagation).
    //  - Order is irrelevant, so a resolved node is swap-removed (replace
    //    with last + pop_back, both O(1)) — erase() shifted the tail
    //    and made each pass O(n²) on node-heavy circuits.
    //  - Stop as soon as a full pass resolves nothing new ('resolved').
    m_animPending = m_animNodes;
    int counter = 0;
    bool resolved = true;
    while( !m_animPending.empty() && resolved && counter++ < 100 )
    {
        resolved = false;
        for( int i = (int)m_animPending.size()-1; i >= 0; --i )
        {
            if( m_animPending[i]->hasCurrents() )
            {
                m_animPending[i] = m_animPending.back();
                m_animPending.pop_back();
                resolved = true;
            }
        }
    }
}

void Simulator::solveCircuit()
{
    while( m_changedNode || m_nonLinear || !m_converged ) // Also Proccess changes gererated in voltChanged()
    {
        if( m_changedNode ) solveMatrix();

        if( m_converged ) m_converged = m_nonLinear==nullptr;
        while( !m_converged )              // Non Linear Components
        {
            m_converged = true;
            while( m_nonLinear ){
                m_nonLinear->added = false;
                m_nonLinear->voltChanged();
                m_nonLinear = m_nonLinear->nextChanged;
            }
            if( m_maxNlstp && (m_NLstep++ >= m_maxNlstp) ) { m_warning = 1; return; } // Max iterations reached
            if( m_state < SIM_RUNNING ){ m_converged = false; break; }    // Loop broken without converging
            if( m_changedNode ) solveMatrix();
        }
        if( !m_converged ) return; // Don't run linear until nonliear converged (Loop broken)

        m_NLstep = 0;
        while( m_voltChanged )
        {
            m_voltChanged->added = false;
            m_voltChanged->voltChanged();
            m_voltChanged = m_voltChanged->nextChanged;
        }
        if( m_state < SIM_RUNNING ) break;    // Loop broken without converging
    }
}

void Simulator::resetSim()
{
    m_state    = SIM_STOPPED;
    m_simLoad  = 0;
    m_guiTime  = 0;
    m_error    = 0;
    m_warning  = 0;
    m_lastStep = 0;
    m_tStep    = 0;
    m_lastRefT = 0;
    m_circTime = 1;
    m_updtTime = 0;
    m_NLstep   = 0;
    m_updtCurrTime = 0;
    ///m_pauseCirc = false;
    m_simPsPF = 1;

    InfoWidget::self()->setCircTime( 0 );
    clearEventList();
    m_changedNode = nullptr;
    m_voltChanged = nullptr;
    m_nonLinear = nullptr;

#ifdef DEBUG_EVENTS
    m_events = 0;
    m_maxEvents = 0;
    m_totEvents = 0;
    m_findEvents = 0;
    m_maxfinds = 0;
#endif
}

void Simulator::createNodes()
{
    //qDebug() <<"\ncreateNodes...\n";
    for( eNode* enode : m_eNodeList )
    {
        enode->clear();
        delete enode;
    }
    m_eNodeList.clear();

    int i = 0;
    QSet<QString> pinSet; // seen pins — hashed lookup, list contains() was O(n²) over all pins
    QStringList pinNames = Circuit::self()->m_pinMap.keys();
    pinNames.sort();
    for( QString pinName : pinNames )
    {
        Pin* pin = Circuit::self()->m_pinMap.value( pinName );
        if( !pin ) continue;
        if( pinSet.contains( pinName ) ) continue;
        if( !pin->conPin() ) continue;
        if( pin->isBus() ) continue;
        if( pinName.startsWith("Node") ) continue;

        eNode* node = new eNode( "eNodeSim-"+QString::number(i) );
        i++;
        //qDebug() <<"--------------createNode "<<i<<node->itemId();
        pin->registerPinsW( node );
        pin->registerEnode( node );
        for( ePin* nodePin : node->getEpins() )
        {
            QString pinId = nodePin->getId();//qDebug() <<pinId<<"\t\t\t"<<nodePin->getEnode()->itemId();
            if( pinId.startsWith("Node") ) continue;
            pinSet.insert( pinId );
        }
    }
    /// qDebug() <<"  Created      "<< i << "\teNodes"<<pinSet.size()<<"Pins";
}

void Simulator::startSim( bool paused )
{
    resetSim();
    setPsPerSec( m_psPerSec );
    m_debug = paused;
    m_state = SIM_STARTING;

    qDebug() <<"\nStarting Circuit Simulation...\n";

    for( Socket* sock : m_socketList ) sock->connectPins( true );

    createNodes();

    qDebug() <<"  Initializing "<< m_elementList.size() << "\teElements";
    for( eElement* el : m_elementList )    // Initialize all Elements
    {                                      // This can create new eNodes
        //qDebug() << "initializing  "<< el->getId();
        el->eventTime = 0;
        el->initialize();
        el->added = false;
    }

    qDebug() <<"  Initializing "<< m_eNodeList.size()<< "\teNodes";
    for( int i=0; i<m_eNodeList.size(); i++ )         // Initialize eNodes
    {
        eNode* enode = m_eNodeList.at(i);
        enode->setNodeNumber( i );
        enode->initialize();
        //qDebug() << "initializing  "<< enode->itemId();
    }
    for( eElement* el : m_elementList ) el->stamp();

    m_matrix->createMatrix( m_eNodeList );

    /// qDebug() << "\nCircuit Matrix looks good";

    /*double sps100 = 100*(double)m_psPerSec/1e12; // Speed %

    qDebug()  << "\nSpeed:" <<         sps100      << "%"
              << "\nSpeed:" << (double)m_psPerSec  << "\tps per Sec"
              << "\nFPS:  " <<         m_fps       << "\tFrames per Sec"
              << "\nFrame:" << (double)m_psPF      << "\tps per Frame"
              << "\nNonLi:" << (double)m_maxNlstp  << "\tMax Iterations"
              << "\nReact:" << (double)m_reactStep << "\tps Reactive step";*/

    qDebug() << "    Simulation Running... \n";

    if( paused ) // We are debugging
    {
        m_oldState = SIM_RUNNING;
        m_state    = SIM_PAUSED;
    }
    else m_state = SIM_RUNNING;

    m_refTime  = m_RefTimer.nsecsElapsed();
    m_loopTime = m_refTime;
    m_timerTime = m_loopTime;
    m_realFPS = m_fps;
#ifdef ENABLE_RAF_LOOP
    // Drive the sim from requestAnimationFrame (native browser frame loop) instead
    // of a QTimer: each step runs inside a browser frame, so the event loop and
    // compositor cooperate, and pacing uses the real per-frame delta (see the
    // variable-timestep block in timerEvent). Register the loop once (it stays
    // alive and is gated by run state in rafCallback).
    if( !m_rafRunning ){
        m_rafRunning = true; // "registered", not "stepping" — see rafCallback
        emscripten_request_animation_frame_loop( &Simulator::rafCallback, this );
    }
#else
#ifdef __EMSCRIPTEN__
    if( m_idleTimerId != 0 ){
        this->killTimer( m_idleTimerId );
        m_idleTimerId = 0;
    }
#endif
    if( m_timerId != 0 ) this->killTimer( m_timerId );               // Stop Timer
    m_timerId = this->startTimer( m_timerTick_ms, Qt::PreciseTimer ); // Init Timer
    timerEvent( nullptr );
#endif
}

#ifdef ENABLE_RAF_LOOP
bool Simulator::rafCallback( double /*time*/, void* userData ) // EM_BOOL == bool
{
    // Registered once for the app lifetime and never unregistered — that avoids
    // the re-registration race you'd get toggling the loop on every start/stop
    // (emscripten can't cancel an rAF loop except by returning EM_FALSE, so a
    // quick stop→start could leave two loops running → double-stepping). Instead
    // we keep one loop and gate the actual sim step on the run state; when stopped
    // this is a trivial no-op per frame.
    Simulator* sim = static_cast<Simulator*>( userData );
    // rAF fires at the display rate (~60-144 Hz). Stepping the sim every frame
    // (a) triples+ the per-frame GUI/overhead vs the intended ~20 Hz and (b) with
    // the variable timestep grows the per-step chunk toward the clamp -> a slow
    // equilibrium (~65% real speed). So gate the step to m_timerTick_ms: the sim
    // advances ~20 chunks/sec, each covering the ACTUAL elapsed time (accurate),
    // while the browser still gets its frames. Gate on m_timerTime, which
    // timerEvent stamps to "now" on every step (no extra state needed).
    if( sim && sim->m_state >= SIM_STARTING
     && ( sim->m_RefTimer.nsecsElapsed() - sim->m_timerTime ) >= sim->m_timerTick_ms*1000000ULL )
        sim->timerEvent( nullptr );
    return true;                                                   // EM_TRUE: keep alive
}
#endif

void Simulator::stopSim()
{
    cancelRunFor();   // drop any armed window and restore the interactive fps

    // WASM: the rAF loop stays registered; setting m_state = SIM_STOPPED below
    // makes rafCallback stop stepping (no unregister -> no re-registration race).
    if( m_timerId != 0 ){                   // Stop Timer
        this->killTimer( m_timerId );
        m_timerId = 0;
    }
    m_state = SIM_STOPPED;
#ifdef __EMSCRIPTEN__
    if( m_idleTimerId == 0 )
        m_idleTimerId = this->startTimer( 2*m_timerTick_ms, Qt::CoarseTimer );
#endif
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
    if( !m_CircuitFuture.isFinished() ) m_CircuitFuture.waitForFinished();
    if( !m_animFuture.isFinished() ) m_animFuture.waitForFinished();
#endif

    qDebug() << "\n    Simulation Stopped ";
    qDebug() << "\n-------------------------------------------------\n ";

    for( eNode* node  : m_eNodeList  )  node->setVolt( 0 );
    for( eElement* el : m_elementList ) el->initialize();
    for( Updatable* el : m_updateList ) el->updateStep();

    clearEventList();
    m_changedNode = nullptr;
}

void Simulator::pauseSim() // Only pause simulation, don't update UI
{
    if( m_state <= SIM_PAUSED ) return;
    m_oldState = m_state;
    m_state = SIM_PAUSED;
}

void Simulator::resumeSim()
{
    if( m_state != SIM_PAUSED ) return;
    m_state = m_oldState;
}

void Simulator::setFps( uint64_t fps )
{
    if( fps < 1 ) fps = 1;
    m_fps = fps;
    setPsPerSec( m_psPerSec );   // recomputes m_psPF and m_timerTick_ms

    // Re-arm the running timers at the new tick. The sim timer used to be created
    // once in startSim(), so a live fps change only took effect on the next start;
    // runFor() changes fps mid-run, so it has to apply now. Killing and restarting
    // our own timer from inside its timerEvent is allowed by Qt.
    if( m_timerId != 0 ){
        this->killTimer( m_timerId );
        m_timerId = this->startTimer( m_timerTick_ms, Qt::PreciseTimer );
    }
#ifdef __EMSCRIPTEN__
    if( m_idleTimerId != 0 ){
        this->killTimer( m_idleTimerId );
        m_idleTimerId = this->startTimer( 2*m_timerTick_ms, Qt::CoarseTimer );
    }
#endif
}

// Frame rate to run a `ps`-long window with: ceil( minFrames*psPerSec / ps ),
// clamped to the browser-honourable band. Derived from psPerSec (not a hardcoded
// 1e12) so it stays correct when the user has changed simulation speed.
//
// At 100% speed: 10 ms -> 500 fps (5 x 2 ms), 50 ms -> 100 fps, >= 250 ms -> 20 fps.
// Windows shorter than one 2 ms frame (i.e. microseconds) simply run as a single
// truncated frame — still exact, just no intermediate refresh, and one timer tick
// (~2 ms of wall clock) is then the floor on how fast a runFor call can return.
uint64_t Simulator::fpsForWindow( uint64_t ps )
{
    if( ps == 0 ) return RUNFOR_MAX_FPS;
    uint64_t fps = ( RUNFOR_MIN_FRAMES*m_psPerSec + ps-1 ) / ps;   // ceil
    if( fps < RUNFOR_MIN_FPS ) fps = RUNFOR_MIN_FPS;
    if( fps > RUNFOR_MAX_FPS ) fps = RUNFOR_MAX_FPS;
    return fps;
}

void Simulator::runFor( uint64_t ps )
{
    if( ps == 0 ) return;
    // Remember the interactive frame rate once per session: re-arming while a
    // window is still active must not record the elevated fps as "the user's".
    if( m_runForState == RUNFOR_OFF ) m_userFps = m_fps;

    m_runForPs    = ps;
    m_runForState = RUNFOR_PENDING;   // target resolved in checkRunFor()
    setFps( fpsForWindow( ps ) );
}

void Simulator::cancelRunFor()
{
    if( m_runForState == RUNFOR_OFF ) return;
    m_runForState = RUNFOR_OFF;
    m_runToTime   = 0;
    setFps( m_userFps );
}

void Simulator::checkRunFor()
{
    if( m_runForState == RUNFOR_OFF ) return;

    if( m_state < SIM_STARTING ){ cancelRunFor(); return; } // sim stopped under us

    if( m_runForState == RUNFOR_PENDING )
    {
        // m_circTime is stable at this point in the frame (the worker barrier
        // ran, the next runCircuit has not been launched), and startSim() has
        // already reset it — so this is the earliest correct place to turn the
        // relative window into an absolute stop time.
        m_runToTime   = m_circTime + m_runForPs;
        m_runForState = RUNFOR_ACTIVE;
        return;
    }
    if( m_circTime < m_runToTime ) return;   // window not covered yet

    m_runForState = RUNFOR_OFF;
    setFps( m_userFps );                     // back to the interactive frame rate

    // Pause through CircuitWidget, not pauseSim(), so the toolbar/status badge
    // and the existing "stateChange" -> "paused" event stay consistent with a
    // manual pause. Guarded on the state because pauseCirc() TOGGLES: if the
    // user happened to pause manually in the same frame the window completed,
    // calling it unguarded would resume the sim instead of leaving it stopped.
    if( m_state > SIM_PAUSED ) CircuitWidget::self()->pauseCirc();

#ifdef __EMSCRIPTEN__
    // Deferred by one event-loop tick ON PURPOSE. The parent's handler typically
    // calls straight back into the bridge — usually another runFor. Emitting
    // synchronously would let that re-arm land mid-frame: control returns here,
    // then the "if( m_state == SIM_RUNNING ) runCircuit()" below sees the resumed
    // state with the new window still PENDING, so that frame runs unclamped and
    // overshoots the next window by a full frame. Posting it means the re-arm is
    // resolved by checkRunFor() at the top of a clean frame instead. The sim timer
    // keeps firing while paused, so delivery is prompt.
    //
    // Snapshot by value rather than capturing `this`: by the time the lambda runs
    // the parent may already have armed the next window over these members.
    const uint64_t reached = m_circTime;    // == m_runToTime, clamped in runCircuit
    const uint64_t window  = m_runForPs;
    QTimer::singleShot( 0, [reached, window](){
        SimulIDEBridge::instance()->emitRunComplete( reached, window );
    });
#endif
}

void Simulator::setStepsPerSec( uint64_t sps )
{
    if( sps < 1 ) sps = 1;

    m_stepsPS = sps;           // Steps per second
    setPsPerSec( m_stepsPS*m_stepSize );
}

void Simulator::setPsPerSec( uint64_t psPs )
{
    if( psPs < 1 ) psPs = 1;

    m_psPerSec = psPs;    // picosecond/second
    m_psPF = psPs/m_fps;  // picosecond/frame

    uint64_t fps = m_fps;
    if( m_psPF == 0 ) // We must lower fps to get at least 1 ps per frame
    {
        m_psPF = 1;
        fps = psPs;
    }
    m_timerTick_ms = 1000/fps;  // in ms
    if( m_timerTick_ms < 1 ) m_timerTick_ms = 1;   // fps > 1000 would ask for a 0 ms timer

    InfoWidget::self()->setTargetSpeed( 100*m_psPerSec/1e12 );
}

void Simulator::clearEventList()
{
    m_firstEvent = nullptr;
}

void Simulator::addEventAt( uint64_t time, eElement* el )
{
    if( m_state < SIM_STARTING ) return;

    if( el->eventTime ){
        m_warning = 200; //
        //qDebug() << "Warning: Simulator::addEvent Repeated event"<<el->getId()<<el->eventTime<<time + m_circTime;
        return;
    }

    eElement* last  = nullptr;
    eElement* event = m_firstEvent;

#ifdef DEBUG_EVENTS
    uint64_t finds = 0;
#endif

    while( event )
    {
#ifdef DEBUG_EVENTS
        finds++;
#endif
        if( time <= event->eventTime ) break; // Insert event here
        last  = event;
        event = event->nextEvent;
    }
    el->eventTime = time;

#ifdef DEBUG_EVENTS
    if( finds > m_maxfinds ) m_maxfinds = finds;
    m_events++;
    m_totEvents++;
    m_findEvents += finds;
    if( m_events > m_maxEvents ) m_maxEvents = m_events;
#endif

    if( last ) last->nextEvent = el;
    else       m_firstEvent = el; // List was empty or insert First

    el->nextEvent = event;
}

void Simulator::cancelEvents( eElement* el )
{
    if( el->eventTime == 0 ) return;
    eElement* event = m_firstEvent;
    eElement* last  = nullptr;
    eElement* next  = nullptr;
    el->eventTime = 0;

    while( event ){
        next = event->nextEvent;
        if( el == event )
        {
            if( last ) last->nextEvent = next;
            else       m_firstEvent = next;
            event->nextEvent = nullptr;
#ifdef DEBUG_EVENTS
            m_events--;
#endif
        }
        else last = event;
        event = next;
}   }

void Simulator::addToEnodeList( eNode* nod )
{ if( !m_eNodeList.contains(nod) ) m_eNodeList.append( nod ); }

void Simulator::addToElementList( eElement* el )
{ if( !m_elementList.contains(el) ) m_elementList.append(el); }

void Simulator::remFromElementList( eElement* el )
{ m_elementList.removeOne(el); }

void Simulator::addToUpdateList( Updatable* el )
{ if( !m_updateList.contains(el) ) m_updateList.append(el); }

void Simulator::remFromUpdateList( Updatable* el )
{ m_updateList.removeOne(el); }

// Park both parallel workers. The snapshot in snapshotAnimTopology() makes the
// worker's *containers* safe, but the Pin*/Node* it holds are still raw pointers
// into the circuit, so anything that actually frees those objects has to join
// first. See planning/CURRENT_ANIMATION_PLAN.md, F7.
void Simulator::waitForWorkers()
{
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
    if( !m_CircuitFuture.isFinished() ) m_CircuitFuture.waitForFinished();
    if( !m_animFuture.isFinished() )    m_animFuture.waitForFinished();
#endif
    m_animPins.clear();     // drop the snapshot: the caller is about to free
    m_animNodes.clear();    // objects it points at
    m_animPending.clear();
}

void Simulator::addToSocketList( Socket* el )
{ if( !m_socketList.contains(el) ) m_socketList.append(el); }

void Simulator::remFromSocketList( Socket* el )
{ m_socketList.removeOne(el); }

// #ifndef __EMSCRIPTEN__
// #include "moc_simulator.cpp"
// #endif
