/***************************************************************************
 *   In-process ngspice driver (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 2.
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>

#include "spiceengine.h"

const SpiceEngine::Vector* SpiceEngine::Result::find( const QString& name ) const
{
    for( const Vector& v : vectors )
        if( v.name.compare( name, Qt::CaseInsensitive ) == 0 ) return &v;
    return nullptr;
}

#ifndef SIM_HAS_LIBNGSPICE

// ---------------------------------------------------------------- stub build

bool SpiceEngine::available(){ return false; }
void SpiceEngine::reset(){}

SpiceEngine::Result SpiceEngine::run( const QString&, const QStringList& )
{
    Result r;
    r.error = "This build has no SPICE engine: libngspice was not linked in. "
              "Build it with scripts/build-ngspice-wasm.sh and re-run qmake.";
    return r;
}

#else

// ---------------------------------------------------------------- real build

#include <cstdio>
#include <cstring>
#include <sys/stat.h>
#include <sharedspice.h>

namespace {

// libngspice is a process-wide singleton: ngSpice_Init() may only be called
// once, and every callback carries the userData given at init time.
bool     g_initialized = false;
QString* g_log         = nullptr;   // set for the duration of a run()
bool     g_exited      = false;
int      g_exitStatus  = 0;

extern "C" {

int sim_send_char( char* msg, int, void* )
{
    if( msg && g_log ){ g_log->append( QString::fromUtf8( msg ) ); g_log->append('\n'); }
    return 0;
}

int sim_send_stat( char*, int, void* ){ return 0; }

// ngspice calls this on a fatal error, and on "quit". In shared mode we must
// NOT let it tear the process down — record it and let run() report the failure.
int sim_controlled_exit( int status, NG_BOOL, NG_BOOL, int, void* )
{
    g_exited     = true;
    g_exitStatus = status;
    return 0;
}

int sim_bg_running( NG_BOOL, int, void* ){ return 0; }

} // extern "C"

// Copies one vector out of ngspice's internal storage. The pointer returned by
// ngGet_Vec_Info aliases live ngspice memory and must not be freed or retained.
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
    else if( vi->v_realdata ){
        for( int i=0; i<len; ++i ) out.re[i] = vi->v_realdata[i];
    }
    else return false;

    return true;
}

bool command( const QString& cmd )
{
    QByteArray c = cmd.toUtf8();
    return ngSpice_Command( c.data() ) == 0;
}

// ngspice sizes its output buffer from /proc/meminfo, which MEMFS does not
// provide. Without this it computes "memory available (0 Bytes)", refuses to
// allocate, and reports
//   Error: ngspice.dll cannot recover and awaits to be reset or detached
// on the very first analysis. Verified end-to-end: writing this file is what
// takes the diode deck from that error to a correct operating point.
void fakeProcMeminfo()
{
    ::mkdir( "/proc", 0777 );                 // fails harmlessly if it exists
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

} // namespace

bool SpiceEngine::available(){ return true; }

void SpiceEngine::reset()
{
    if( !g_initialized ) return;
    // `reset` restores the circuit to its pre-analysis state but LEAVES the plots
    // behind. Since harvesting now enumerates every plot, stale ones from earlier
    // runs would be returned as results — so drop them explicitly.
    command("destroy all");
    command("reset");
}

SpiceEngine::Result SpiceEngine::run( const QString& deck, const QStringList& wanted )
{
    Result r;

    if( !g_initialized )
    {
        fakeProcMeminfo();
        ngSpice_nospinit();   // no spinit in MEMFS; silences a startup warning

        if( ngSpice_Init( sim_send_char, sim_send_stat, sim_controlled_exit,
                          nullptr, nullptr, sim_bg_running, nullptr ) != 0 )
        {
            r.error = "ngSpice_Init() failed.";
            return r;
        }
        g_initialized = true;
    }
    else reset();   // clear the previous circuit AND its plots

    // Route ngspice's output into this Result for the duration of the run.
    g_log        = &r.log;
    g_exited     = false;
    g_exitStatus = 0;

    // ngspice reads the deck from a file; MEMFS is a normal filesystem here.
    const char* path = "/tmp/simulide_spice.cir";
    FILE* f = fopen( path, "w" );
    if( !f ){ g_log = nullptr; r.error = "Could not write the deck to MEMFS."; return r; }
    QByteArray d = deck.toUtf8();
    fwrite( d.constData(), 1, d.size(), f );
    fclose( f );

    // Synchronous: returns only after the deck's .control block has fully run.
    const bool sourced = command( QString("source ")+path );

    if( g_exited && g_exitStatus != 0 )
        r.error = QString("ngspice exited with status %1.").arg( g_exitStatus );
    else if( !sourced )
        r.error = "ngspice rejected the deck (see log).";

    if( !r.error.isEmpty() ){ g_log = nullptr; return r; }

    // Harvest results. An analysis that produced no plot means the deck had no
    // .control block, or the analysis card was missing/invalid.
    char* curPlot = ngSpice_CurPlot();
    if( !curPlot )
    {
        r.error = "ngspice produced no plot — does the deck contain a .control "
                  "block with an analysis command?";
        g_log = nullptr;
        return r;
    }
    const QString current = QString::fromUtf8( curPlot );

    // One analysis can produce several plots — `noise` makes noise1 (spectral
    // density vs frequency) and noise2 (the integrated totals), and CurPlot only
    // names the last of them. So enumerate instead of trusting the current plot.
    // "const" is ngspice's built-in constants plot and is never a result.
    if( char** allPlots = ngSpice_AllPlots() )
        for( int i=0; allPlots[i]; ++i ){
            QString p = QString::fromUtf8( allPlots[i] );
            if( p != "const" ) r.plots << p;
        }
    if( r.plots.isEmpty() ) r.plots << current;

    if( !wanted.isEmpty() )
    {
        // Explicit names resolve in the current plot unless already qualified.
        for( const QString& n : wanted )
        {
            Vector v;
            v.plot = n.contains('.') ? n.section('.',0,0) : current;
            if( copyVector( n, v ) ) r.vectors.append( v );
            else qDebug() << "SpiceEngine: vector not found:" << n;
        }
    }
    else for( const QString& p : r.plots )
    {
        QByteArray pn = p.toUtf8();
        char** all = ngSpice_AllVecs( pn.data() );
        if( !all ) continue;

        // Qualify the name ("noise1.frequency") only when there is more than one
        // plot to disambiguate: `frequency` exists in BOTH noise plots and a bare
        // name would silently resolve to the current one twice. With a single plot
        // this stays on the bare-name path that op/ac/dc/tran were validated on.
        const bool qualify = (r.plots.size() > 1);

        for( int i=0; all[i]; ++i )
        {
            const QString bare = QString::fromUtf8( all[i] );
            const QString ask  = qualify ? p+"."+bare : bare;
            Vector v;
            v.plot = p;
            if( copyVector( ask, v ) ){ v.name = bare; r.vectors.append( v ); }
            else qDebug() << "SpiceEngine: vector not found:" << ask;
        }
    }

    r.ok  = !r.vectors.isEmpty();
    if( !r.ok ) r.error = "The analysis produced no readable vectors.";

    g_log = nullptr;
    return r;
}

#endif // SIM_HAS_LIBNGSPICE
