/***************************************************************************
 *   On-canvas annotation of a SPICE operating point (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 3.
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QString>
#include <QStringList>
#include <QHash>
#include <QList>
#include <QColor>

#include "spicenetlister.h"
#include "spiceengine.h"

// Draws the results of an `.op` run onto the schematic: a node voltage next to
// one pin of every net, and a branch current next to every source that reports
// one. Purely a view layer — it adds top-level items to the Circuit scene and
// touches nothing in either engine.
//
// The items are found again by a data tag rather than by a stored pointer list,
// so there is nothing to dangle when the scene deletes them underneath us.
class SpiceAnnotator
{
    public:
        // `nodeVolt` is keyed by eNode number (NOT by SPICE net name — several
        // eNodes share the name "0"). `compCurr` is keyed by component uid.
        // `nodeName`/`compName` are optional and keyed the same way as the values
        // beside them; with them a label reads "n1  646.0 mV" instead of a bare
        // number, so what is on the canvas can be tied to a name in a result
        // table. Replaces any previous annotation. Returns the labels drawn.
        static int show( const QHash<int,double>& nodeVolt,
                         const QHash<QString,double>& compCurr,
                         const QHash<int,QString>& nodeName = QHash<int,QString>(),
                         const QHash<QString,QString>& compName
                                   = QHash<QString,QString>() );

        // Names on the schematic for a plotted result — no values. This is what
        // an `ac`/`tran`/`noise` needs: those draw a curve per vector, and a
        // legend entry like "n2" is meaningless unless the canvas says which node
        // n2 is. `colors` maps a LOWERCASED vector name (ngspice lowercases
        // everything) to the colour its trace was drawn in, so a label matches
        // its curve at a glance.
        //
        // Places all three kinds of vector a result can contain, because any one
        // left out reads to the user as the annotation being broken:
        //   net voltage  -> the net's first on-screen pin, in its trace colour,
        //                   or grey when that net has no trace
        //   <ref>#branch -> the component that carries the current
        //   <ref>_int    -> the component whose internal node it is
        //
        // `unplaced`, when given, collects the vector names that could not be put
        // anywhere, so a caller can say so instead of leaving the user hunting.
        // Replaces any previous annotation.
        static int showTraces( const SpiceNetlister::Result& nl,
                               const QHash<QString,QColor>& colors
                                    = QHash<QString,QColor>(),
                               QStringList* unplaced = nullptr );

        // Maps a finished `op` result back onto the schematic and draws it.
        // Shared by the bridge and the Analysis panel so the two can never
        // disagree about signs or which nets get a label.
        struct OpNode    { QString net; int node = -1; double volts = 0; };
        struct OpCurrent { QString ref, uid; double amps = 0; };

        static int showOp( const SpiceNetlister::Result& nl,
                           const SpiceEngine::Result& res,
                           QList<OpNode>* nodesOut = nullptr,
                           QList<OpCurrent>* currentsOut = nullptr,
                           bool annotate = true );

        static void clear();
        static bool visible();

        // Formats a value the way the rest of the app does (SI prefix + unit).
        static QString eng( double value, const QString& unit );
};
