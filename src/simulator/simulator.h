/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

//#define DEBUG_EVENTS

// Feature flag (WASM only): drive the sim from requestAnimationFrame instead of a
// QTimer. TRIED AND REJECTED — kept disabled and parked here for reference only.
// Findings (do not re-attempt without new information):
//   - rAF did NOT remove the need for the requestUpdate()/sendPostedEvents() pumping
//     in Simulator::timerEvent: app.exec() is ASYNCIFY-suspended, so neither a timer
//     wake nor an rAF wake is a full event-loop iteration — the fix is the pumping,
//     not the driver. (Those two calls are active on ALL WASM, flag or not.)
//   - rAF is browser-owned and background-throttled: the sim slows/pauses in a
//     hidden/inactive tab (observed real speed swinging 30<->70% with tab focus).
//   - rAF runs at the display rate (60/120/144 Hz), forcing a variable-timestep +
//     gate just to normalize back to ~20 Hz — net LOWER, less-stable real speed
//     than the plain QTimer.
// The QTimer + those two calls is the fix. The only pumping-free AND background-
// stable alternative is a worker-driven sim loop (bigger rearchitecture).
// #ifdef __EMSCRIPTEN__
// #define ENABLE_RAF_LOOP
// #endif

#include "e-node.h"
#include "e-element.h"
#include "analogclock.h"

enum simState_t{
    SIM_STOPPED=0,
    SIM_ERROR,
    SIM_STARTING,
    SIM_PAUSED,
    SIM_WAITING,
    SIM_RUNNING,
    SIM_DEBUG,
};

#include <QObject>
#include <QTimerEvent>
#include <QMap>
#include <QElapsedTimer>
#include <vector>
#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
#include <QFuture>
#endif

class BaseProcessor;
class Updatable;
class eElement;
class Socket;
class eNode;
class CircMatrix;
class QemuDevice;
class Pin;
class Node;

class Simulator : public QObject
{
        friend class eNode;

//     Q_OBJECT
    public:
        Simulator( QObject* parent=0 );
        ~Simulator();

 static Simulator* self() { return m_pSelf; }

        void addEventAt( uint64_t time, eElement* el );
        inline void addEvent( uint64_t time, eElement* el ){ addEventAt( time+m_circTime, el ); }
        void cancelEvents( eElement* el );

        void startSim( bool paused=false );
        void pauseSim();
        void resumeSim();
        void stopSim();

        // ---- Timed run (parent-driven stepping, see jsbridge runFor) ----
        //
        // Arm the simulator to advance the circuit by exactly `ps` picoseconds of
        // SIMULATED time and then pause. The window boundary is honoured to the
        // picosecond: runCircuit() clamps its per-frame end to the target, so the
        // sim never overshoots regardless of frame rate. Arming also picks a frame
        // rate for the window (see fpsForWindow) and remembers the interactive fps
        // to restore on completion / cancel.
        //
        // Caller is responsible for getting the sim into a running state (the
        // bridge does it via CircuitWidget so the toolbar and "stateChange" event
        // stay in sync); arming a stopped sim is fine, the target resolves on the
        // first frame after startSim().
        void     runFor( uint64_t ps );
        void     cancelRunFor();
        bool     runForArmed(){ return m_runForState != RUNFOR_OFF; }
        uint64_t runForWindow(){ return m_runForPs; }   // ps requested by the last runFor
        uint64_t runForTarget(){ return m_runToTime; }  // absolute circTime to stop at

        void setWarning( int warning ) { m_warning = warning; }
        
        uint64_t fps() { return m_fps; }
        void setFps( uint64_t fps );
        uint64_t psPerFrame() { return m_psPF; }
        uint64_t simPsPF() { return m_simPsPF; }

        uint64_t psPerSec() { return m_psPerSec; } // Speed picosecond/second
        void setPsPerSec( uint64_t psPs );

        uint64_t stepSize() { return m_stepSize; }
        void setStepSize( uint64_t stepSize ) { m_stepSize = stepSize; }

        uint64_t stepsPerSec() { return m_stepsPS; }
        void setStepsPerSec( uint64_t sps );

        void  setSlopeSteps( int steps ) { m_slopeSteps = steps; }
        int slopeSteps( ) { return m_slopeSteps; }

        void  setMaxNlSteps( uint32_t steps ) { m_maxNlstp = steps; }
        uint32_t maxNlSteps( ) { return m_maxNlstp; }
        
        bool isRunning() { return (m_state >= SIM_STARTING); }
        bool isPaused()  { return (m_state == SIM_PAUSED); }
        bool isPauseDebug() { return (m_state == SIM_PAUSED && m_debug == true); }

        uint64_t circTime() { return m_circTime; }

        //--- Co-simulation (planning/ANALOG_ENGINE_PLAN.md, Phase 5) ----------------
        // Join the simulation workers, exactly as timerEvent() does at the top
        // of a frame. MANDATORY before any main-thread code touches simulation
        // state while the sim is running: runCircuit() is dispatched to a worker
        // at the END of timerEvent and is only joined at the START of the next
        // one, so between frames the event queue and node voltages are being
        // mutated off-thread. Blocking this thread does NOT stop that worker —
        // it stops the NEXT one from being launched, which is a different thing.
        void joinWorkers();

        //--- Measurement (planning/COMPONENT_PROBE_PLAN.md, Phase 1) ----------------
        // Recompute every Pin's current synchronously and ungated, so a caller can
        // read voltages and currents at this instant instead of at whatever the
        // last animation frame left behind. Main thread only; see the long note at
        // the definition for why it cannot perturb the solution and why it must be
        // called once per measurement BATCH rather than once per part.
        void updateCurrentsNow();

        // Advance the event engine to an ABSOLUTE circuit time under an
        // external clock (ngspice's transient), instead of the frame timer's
        // fixed slice. Call joinWorkers() first: once ngspice is blocking this
        // thread the frame timer cannot fire, so no NEW runCircuit() is
        // dispatched, but one already in flight must be joined.
        void runToTime( uint64_t endRun );

        // When the next scheduled event fires, or UINT64_MAX if the queue is
        // empty.
        uint64_t nextEventTime() const;

        // Next event belonging to one of `only`, searched no further than
        // `horizon`. Co-simulation needs THIS, not the plain version: the event
        // queue is dominated by AnalogClock's periodic tick (1 us by default),
        // which never changes a pin's drive — clamping ngspice's timestep to it
        // destroys the solver's adaptive stepping for no benefit.
        uint64_t nextEventTime( const QSet<eElement*>& only, uint64_t horizon ) const;

        void timerEvent( QTimerEvent* e );

#ifdef ENABLE_RAF_LOOP
        // WASM: drive the sim from requestAnimationFrame instead of a QTimer.
        static bool rafCallback( double time, void* userData ); // EM_BOOL == bool
#endif

        double realSpeed() { return m_realSpeed; } // 0 to 10000 => 0 to 100%

        simState_t simState() { return m_state; }

        inline void notCorverged() { m_converged = false; }

        void addToEnodeList( eNode* nod );
        QList<eNode*>* getENodeList() { return &m_eNodeList; }

        void addToElementList( eElement* el );
        void remFromElementList( eElement* el );
        
        void addToUpdateList( Updatable* el );
        void remFromUpdateList( Updatable* el );

        void addToSocketList( Socket* el );
        void remFromSocketList( Socket* el );

        // Park both parallel workers. Call before destroying anything the
        // current-flow worker may hold a pointer to (Circuit::deleteRemoved).
        // No-op when the workers are already finished, and on single-thread WASM.
        void waitForWorkers();

        /// FIXME: make a list?
        /// QemuDevice* m_qemuDevice;

    private:
 static Simulator* m_pSelf;

        // Accelerate calls from eNode:
        inline void addToChangedNodes( eNode* nod ) { nod->nextCH = m_changedNode; m_changedNode = nod; }
        inline void addToChangedList( eElement* el ) { el->nextChanged = m_voltChanged; m_voltChanged = el; }
        inline void addToNoLinList( eElement* el ) { el->nextChanged = m_nonLinear;  m_nonLinear = el; }

        void createNodes();
        void resetSim();
        void runCircuit();
        void checkRunFor();                       // timed-run gate, main thread only
        uint64_t fpsForWindow( uint64_t ps );     // frame rate to cover a runFor window
        void animateCurrents();          // current-flow compute, run on a 2nd worker in parallel with runCircuit
        void snapshotAnimTopology();     // main thread only: fill m_animPins/m_animNodes for that worker
        inline void solveCircuit();
        inline void solveMatrix();

        inline void clearEventList();

        //inline void stopTimer();
        //inline void initTimer();
        eElement* m_firstEvent;

#ifdef DEBUG_EVENTS
        uint64_t m_events;
        uint64_t m_maxEvents;
        uint64_t m_totEvents;
        uint64_t m_findEvents;
        uint64_t m_maxfinds;
#endif

#if !defined(__EMSCRIPTEN__) || defined(__EMSCRIPTEN_PTHREADS__)
        QFuture<void> m_CircuitFuture;
        QFuture<void> m_animFuture;   // current-flow compute worker (parallel to m_CircuitFuture)
#endif
        // Worker-owned snapshot of the topology animateCurrents() walks. Filled by
        // snapshotAnimTopology() on the main thread while both workers are parked,
        // so the worker never iterates Circuit::m_pinMap / m_nodeList live — the
        // user can draw or delete a wire in the window between the launch at the
        // end of one frame and the barrier at the top of the next, which mutates
        // both. See planning/CURRENT_ANIMATION_PLAN.md, F7.
        std::vector<Pin*>  m_animPins;
        std::vector<Node*> m_animNodes;
        std::vector<Node*> m_animPending;  // scratch for the junction-resolve passes

        CircMatrix* m_matrix;

        QMap<int, QString> m_errors;
        QMap<int, QString> m_warnings;

        QList<eNode*> m_eNodeList;

        eNode*    m_changedNode;
        eElement* m_voltChanged;
        eElement* m_nonLinear;

        QList<eElement*> m_elementList;
        QList<Updatable*> m_updateList;
        QList<Socket*> m_socketList;

        volatile simState_t m_state;
        simState_t m_oldState;

        bool m_debug;
        bool m_converged;
        bool m_pauseCirc;

        // Timed run. PENDING means "target not resolved yet": runFor() can be
        // called while the sim is stopped (startSim resets m_circTime) or from
        // outside a frame, so the absolute stop time is computed in checkRunFor()
        // where m_circTime is stable — after the worker barrier, before the next
        // runCircuit is launched.
        enum runFor_t { RUNFOR_OFF=0, RUNFOR_PENDING, RUNFOR_ACTIVE };
        runFor_t m_runForState;
        uint64_t m_runForPs;   // window requested by the last runFor (ps)
        uint64_t m_runToTime;  // absolute circTime to stop at (valid when ACTIVE)
        uint64_t m_userFps;    // interactive fps, restored when the run ends

        int m_error;
        int m_warning;
        int m_timerId;
#ifdef ENABLE_RAF_LOOP
        bool m_rafRunning; // requestAnimationFrame sim-loop active
#endif
#ifdef __EMSCRIPTEN__
        int m_idleTimerId;
#endif
        int m_timerTick_ms;
        int m_slopeSteps;

        double m_realFPS;
        uint64_t m_fps;
        uint32_t m_NLstep;
        uint32_t m_maxNlstp;

        uint64_t m_psPerSec;
        uint64_t m_stepSize;  ///
        uint64_t m_stepsPS;   ///
        uint64_t m_psPF;
        uint64_t m_simPsPF;
        double   m_realSpeed;

        uint64_t m_timerTime;
        uint64_t m_circTime;
        uint64_t m_tStep;
        uint64_t m_lastStep;
        uint64_t m_refTime;
        uint64_t m_lastRefT;
        uint64_t m_loopTime;
        uint64_t m_guiTime;
        uint64_t m_updtTime;
        uint64_t m_updtCurrTime;
        double   m_simLoad;

        QElapsedTimer m_RefTimer;
        AnalogClock m_analogClock;
};
