/***************************************************************************
 *   Co-simulated transient (Phase 5). See tests/analog_engine_plan/phase5/README.md.
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>

#include "spicecosim.h"
#include "spicenetlister.h"
#include "circuit.h"
#include "component.h"
#include "iopin.h"
#include "simulator.h"
#include "e-element.h"

bool SpiceCoSim::available(){ return SpiceEngine::available(); }

#ifndef SIM_HAS_LIBNGSPICE

bool SpiceCoSim::running(){ return false; }

SpiceCoSim::Result SpiceCoSim::run( const QString& )
{
    Result r;
    r.error = "This build has no SPICE engine: libngspice was not linked in.";
    return r;
}

#else

#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <limits>
#include <sharedspice.h>

namespace {

// Circuit time is picoseconds; ngspice works in seconds.
constexpr double PS_PER_S = 1e12;

// Never clamp a step below this. The probe measured ngspice choosing deltas as
// small as 1.5e-19 s; if an event sits a hair ahead of `now`, clamping to the
// exact gap can drive the step to zero and the run never terminates. Below this
// the event is treated as "now" and the host is advanced instead.
constexpr double MIN_STEP_S = 1e-15;

struct CoSimState
{
    bool     active = false;
    bool     failed = false;
    QString  failure;

    // Lowercased source ref -> the IoPin that drives it. Lowercased because
    // ngspice hands back here->VSRCname, which the parser has already lowered.
    QHash<QString, IoPin*> providers;
    // The elements that can CHANGE a provider's level (a Clock schedules its own
    // toggle). Only their events are worth clamping to.
    QSet<eElement*> drivers;

    uint64_t startPs   = 0;      // circuit time when the run began
    uint64_t hostPs    = 0;      // where the host engine has been advanced to
    double   lastSync  = 0;
    int      steps = 0, redos = 0, clamps = 0, events = 0;
    double   endTime = 0;
};

CoSimState g_cs;
QString*   g_log = nullptr;

extern "C" {

int cs_send_char( char* msg, int, void* )
{
    if( msg && g_log ){ g_log->append( QString::fromUtf8( msg ) ); g_log->append('\n'); }
    return 0;
}
int cs_send_stat( char*, int, void* ){ return 0; }
int cs_bg_running( NG_BOOL, int, void* ){ return 0; }

int cs_controlled_exit( int status, NG_BOOL, NG_BOOL, int, void* )
{
    g_cs.failed  = true;
    g_cs.failure = QString("ngspice aborted the run (status %1).").arg( status );
    return 0;
}

// Value of one external source at `time`. MUST be a pure function of time
// within a step: ngspice retries timepoints (`redostep`), and a value that
// depended on host state advanced mid-step would differ between attempts.
// It is pure because the host is only ever advanced at a step BOUNDARY.
int cs_get_vsrc( double* value, double time, char* name, int, void* )
{
    *value = 0;
    if( !name ) return 0;

    IoPin* pin = g_cs.providers.value( QString::fromUtf8( name ).toLower(), nullptr );
    if( pin ) *value = pin->outVolt();

    if( time > g_cs.endTime ) g_cs.endTime = time;
    return 0;
}

// The heart of it: decide how far ngspice may step.
int cs_get_sync( double actualTime, double* delta, double, int redostep, int, int, void* )
{
    ++g_cs.steps;
    if( redostep ){ ++g_cs.redos; return 0; }   // a retry re-uses the old drive:
                                                // do NOT advance the host here

    Simulator* sim = Simulator::self();
    if( !sim || !delta ) return 0;

    // Advance the host engine up to where ngspice has actually got to. This is
    // the only place the host moves, and it happens between steps, never inside
    // one — which is what makes a retry safe.
    const uint64_t nowPs = g_cs.startPs + (uint64_t)(actualTime*PS_PER_S);
    if( nowPs > g_cs.hostPs ){
        const uint64_t before = sim->circTime();
        sim->runToTime( nowPs );
        if( sim->circTime() != before ) ++g_cs.events;
        g_cs.hostPs = nowPs;
    }

    // Clamp so the step cannot cross the next digital edge. Without this,
    // ngspice would integrate straight through a pin change and only learn
    // about it afterwards.
    //
    // Only DRIVER events count. The queue is dominated by AnalogClock's 1 us
    // tick, and clamping to that pinned ngspice to 1 us steps — measured: 5044
    // clamps on a 5 ms run whose clock had ~10 edges. It destroyed the adaptive
    // stepping and bought nothing, because an analog tick never moves a pin.
    const uint64_t horizon = nowPs + (uint64_t)((*delta)*PS_PER_S) + 1;
    const uint64_t nextPs  = sim->nextEventTime( g_cs.drivers, horizon );
    if( nextPs != std::numeric_limits<uint64_t>::max() && nextPs > nowPs )
    {
        const double allowed = double(nextPs - nowPs)/PS_PER_S;
        if( allowed > MIN_STEP_S && *delta > allowed ){
            *delta = allowed;
            ++g_cs.clamps;
        }
    }
    g_cs.lastSync = actualTime;
    return 0;
}

} // extern "C"

void fakeProcMeminfo()
{
    ::mkdir( "/proc", 0777 );
    FILE* m = fopen( "/proc/meminfo", "w" );
    if( !m ) return;
    fputs( "MemTotal:       2097152 kB\n"
           "MemFree:        1572864 kB\n"
           "MemAvailable:   1572864 kB\n"
           "Buffers:              0 kB\n"
           "Cached:               0 kB\n"
           "SwapTotal:            0 kB\n"
           "SwapFree:             0 kB\n", m );
    fclose( m );
}

bool command( const QString& c )
{
    QByteArray b = c.toUtf8();
    return ngSpice_Command( b.data() ) == 0;
}

bool copyVector( const QString& name, SpiceEngine::Vector& out )
{
    QByteArray n = name.toUtf8();
    pvector_info vi = ngGet_Vec_Info( n.data() );
    if( !vi || vi->v_length <= 0 ) return false;

    out.name      = vi->v_name ? QString::fromUtf8( vi->v_name ) : name;
    out.isComplex = (vi->v_compdata != nullptr);
    const int len = vi->v_length;
    out.re.resize( len );

    if( out.isComplex ){
        out.im.resize( len );
        for( int i=0; i<len; ++i ){
            out.re[i] = vi->v_compdata[i].cx_real;
            out.im[i] = vi->v_compdata[i].cx_imag;
        }
    }
    else if( vi->v_realdata ) for( int i=0; i<len; ++i ) out.re[i] = vi->v_realdata[i];
    else return false;
    return true;
}

} // namespace

bool SpiceCoSim::running(){ return g_cs.active; }

SpiceCoSim::Result SpiceCoSim::run( const QString& tranCmd )
{
    Result r;

    if( g_cs.active ){ r.error = "A co-simulated run is already in progress."; return r; }

    Simulator* sim = Simulator::self();
    if( !sim || sim->simState() < SIM_STARTING ){
        r.error = "Start the circuit first — co-simulation advances the running "
                  "event engine, so it needs a live net graph.";
        return r;
    }

    // A timed run (jsbridge runFor) owns m_runToTime, and runToTime() below does
    // not honour it — co-simulation would step straight past the window and the
    // run would report a longer span than was asked for. Refuse rather than
    // silently corrupt someone's measurement.
    if( sim->runForArmed() ){
        r.error = "A timed run (runFor) is in progress. Let it finish, or cancel "
                  "it, before starting a co-simulated transient.";
        return r;
    }

    const QString cmd = tranCmd.trimmed();
    if( !cmd.startsWith("tran", Qt::CaseInsensitive) ){
        r.error = "Co-simulation runs a transient analysis; the command must "
                  "start with \"tran\".";
        return r;
    }

    // Deck with digital pins as `external` sources.
    SpiceNetlister::Result nl = SpiceNetlister::buildCoSim(
        "SimulIDE co-simulation", QString(".control\n%1\n.endc").arg( cmd ) );

    if( !nl.ok() ){ r.error = nl.error; return r; }
    r.netlist  = nl.netlist;
    r.warnings = nl.warnings;
    r.deck     = nl;

    if( nl.extSources.isEmpty() ){
        r.error = "Nothing to co-simulate: this circuit has no driven digital "
                  "pins. Use the ordinary Transient analysis instead — it will "
                  "give the same answer without the synchronisation cost.";
        return r;
    }

    // ---- wire providers -----------------------------------------------------
    g_cs = CoSimState();
    for( const SpiceNetlister::Result::ExtSource& es : nl.extSources )
    {
        Component* c = Circuit::self() ? Circuit::self()->getCompById( es.uid ) : nullptr;
        if( !c ) continue;
        std::vector<Pin*> pins = c->getPins();
        if( es.pinIndex < 0 || es.pinIndex >= (int)pins.size() ) continue;
        if( IoPin* io = dynamic_cast<IoPin*>( pins[ es.pinIndex ] ) ){
            g_cs.providers.insert( es.ref, io );
            // A Clock is `FixedVolt : public Component, public eElement`, so the
            // component itself is the element that schedules its toggle.
            if( eElement* el = dynamic_cast<eElement*>( c ) ) g_cs.drivers.insert( el );
        }
    }
    if( g_cs.providers.isEmpty() ){
        r.error = "Could not bind any digital pin to its SPICE source.";
        return r;
    }

    // ---- run ----------------------------------------------------------------
    static bool initialised = false;
    if( !initialised ){
        fakeProcMeminfo();
        ngSpice_nospinit();
        if( ngSpice_Init( cs_send_char, cs_send_stat, cs_controlled_exit,
                          nullptr, nullptr, cs_bg_running, nullptr ) != 0 ){
            r.error = "ngSpice_Init() failed.";
            return r;
        }
        initialised = true;
    }
    else{ command("destroy all"); command("reset"); }

    int ident = 0;
    if( ngSpice_Init_Sync( cs_get_vsrc, nullptr, cs_get_sync, &ident, nullptr ) != 0 ){
        r.error = "ngSpice_Init_Sync() failed — this libngspice has no "
                  "synchronisation support.";
        return r;
    }

    // MUST come before circTime() is sampled and before the first runToTime().
    // runCircuit() is dispatched to a worker at the end of each frame and joined
    // only at the start of the next, so at this point — a UI click, mid-frame —
    // it is very likely still mutating the event queue and the node voltages.
    // Blocking this thread in ngspice stops the NEXT frame from being launched;
    // it does nothing about the one already in flight. Without this join, the
    // opening timesteps race the worker over m_firstEvent.
    sim->joinWorkers();

    g_log        = &r.log;
    g_cs.active  = true;
    g_cs.startPs = sim->circTime();
    g_cs.hostPs  = g_cs.startPs;

    const char* path = "/tmp/simulide_cosim.cir";
    FILE* f = fopen( path, "w" );
    if( !f ){ g_cs.active = false; g_log = nullptr;
              r.error = "Could not write the deck to MEMFS."; return r; }
    QByteArray d = r.netlist.toUtf8();
    fwrite( d.constData(), 1, d.size(), f );
    fclose( f );

    const bool sourced = command( QString("source ")+path );

    g_cs.active = false;

    r.steps   = g_cs.steps;
    r.redos   = g_cs.redos;
    r.clamps  = g_cs.clamps;
    r.events  = g_cs.events;
    r.endTime   = g_cs.endTime;
    r.startTime = double(g_cs.startPs)/PS_PER_S;

    if( g_cs.failed ){ r.error = g_cs.failure; g_log = nullptr; return r; }
    if( !sourced ){ r.error = "ngspice rejected the deck (see log)."; g_log = nullptr; return r; }

    if( g_cs.steps == 0 ){
        r.error = "The synchronisation callbacks were never called, so this was "
                  "not a co-simulated run. Check that the deck carries `external` "
                  "sources and that libngspice was built --with-ngshared.";
        g_log = nullptr;
        return r;
    }

    // ---- harvest ------------------------------------------------------------
    if( char* plot = ngSpice_CurPlot() )
    {
        const QString p = QString::fromUtf8( plot );
        if( char** all = ngSpice_AllVecs( plot ) )
            for( int i=0; all[i]; ++i ){
                SpiceEngine::Vector v;
                v.plot = p;
                if( copyVector( QString::fromUtf8( all[i] ), v ) ) r.vectors.append( v );
            }
    }

    r.ok = !r.vectors.isEmpty();
    if( !r.ok ) r.error = "The transient produced no readable vectors.";

    g_log = nullptr;
    return r;
}

#endif // SIM_HAS_LIBNGSPICE
