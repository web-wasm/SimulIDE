/***************************************************************************
 *   In-process ngspice driver (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 2.
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QString>
#include <QStringList>
#include <QList>
#include <QVector>

// Thin wrapper over libngspice's shared API (sharedspice.h). Compiled to a stub
// that reports "not available" unless SIM_HAS_LIBNGSPICE is defined, so the app
// builds and runs unchanged when the library is absent.
class SpiceEngine
{
    public:
        struct Vector
        {
            QString name;
            QString plot;         // owning plot ("op1", "ac1", "noise1", ...)
            bool    isComplex = false;
            QVector<double> re;   // real part, or the whole vector when real
            QVector<double> im;   // imaginary part; empty when !isComplex

            int size() const { return re.size(); }
        };

        struct Result
        {
            bool    ok = false;
            QString error;
            QString log;          // everything ngspice printed
            QList<Vector> vectors;
            QStringList   plots;  // plot names this run produced, in ngspice order

            const Vector* find( const QString& name ) const;
        };

        // True when libngspice was linked in.
        static bool available();

        // Runs `deck` to completion and returns the vectors of the resulting
        // plot. The deck must carry its own .control block, e.g.
        //     .control
        //     ac dec 100 1 1G
        //     .endc
        // and must NOT contain `exit` — that is a CLI command which shared mode
        // ignores, and relying on it would mean the run never reports completion.
        //
        // `wanted` selects vectors by name; empty means every vector in the
        // current plot.
        //
        // SYNCHRONOUS: ngSpice_Command("source ...") returns only once the whole
        // .control block has run, so this blocks the calling thread for the full
        // duration of the analysis.
        static Result run( const QString& deck, const QStringList& wanted=QStringList() );

        // Drops the current plot/circuit. Called automatically before each run.
        static void reset();
};
