/***************************************************************************
 *   Co-simulated transient: ngspice owns the analog, Engine A owns the
 *   digital/MCU, synchronised through ngSpice_Init_Sync.
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 5, and tests/analog_engine_plan/phase5/README.md
 *   for the probe that established the mechanism.
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QString>
#include <QStringList>
#include <QHash>

#include "spiceengine.h"
#include "spicenetlister.h"

// Runs ngspice's transient analysis while the host event engine advances in
// lockstep. The contract, in one paragraph:
//
//   ngspice asks for the next timestep (GetSyncData). We clamp it so the step
//   can never cross the next scheduled digital event, then let ngspice
//   integrate. Within that step the digital drive is CONSTANT, which is what
//   makes ngspice's timepoint retries harmless — GetVSRCData is a pure function
//   of time there, so re-asking gives the same answer. When the step reaches the
//   event boundary we run the host engine's events, the pin levels change, and
//   the next step begins.
//
// The retry is not hypothetical: the probe saw `redostep` fire. Advancing the
// host inside a step would be unrecoverable, because an MCU core cannot be
// rolled back.
class SpiceCoSim
{
    public:
        struct Result
        {
            bool    ok = false;
            QString error;
            QString log;
            QString netlist;
            QStringList warnings;

            int     steps    = 0;   // GetSyncData calls
            int     redos    = 0;   // timepoints ngspice retried
            int     clamps   = 0;   // steps we shortened to hit an event
            int     events   = 0;   // host events run during the transient
            double  endTime  = 0;   // simulated seconds actually reached
            double  startTime = 0;  // circuit time the run began at (seconds)

            QList<SpiceEngine::Vector> vectors;

            // The netlist this run was built from, kept so the result window can
            // label the schematic: a co-simulated transient plots one curve per
            // net exactly like `tran` does, and needs the same net and ref maps
            // to place them. `netlist`/`warnings` above are copies of its fields,
            // kept because they are part of the JSON the bridge publishes.
            SpiceNetlister::Result deck;
        };

        // `tranCmd` is a bare ngspice transient command, e.g. "tran 10u 20m".
        // BLOCKING for the whole simulated duration.
        static Result run( const QString& tranCmd );

        static bool available();

        // True while a co-simulated run is in progress, so re-entrant callers
        // (a UI action, another analysis) can refuse rather than corrupt it.
        static bool running();
};
