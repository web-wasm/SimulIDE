/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <vector>
#include <QString>

class ePin;

class eElement
{
    public:
        eElement( QString id );
        virtual ~eElement();

        virtual void initialize(){;}
        virtual void stamp(){;}

        virtual void runEvent(){;}
        virtual void voltChanged(){;}

        virtual void setNumEpins( int n );

        virtual ePin* getEpin( int num );
        virtual void setEpin( int num, ePin* pin );

        QString getId(){ return m_elmId; }

        void pauseEvents();
        void resumeEvents();

        static constexpr double cero_doub = 1e-9;
        static constexpr double low_imp   = 1e-9;
        static constexpr double high_imp  = 1e9;

        // Newton-Raphson convergence tolerances. A step counts as converged when
        //     |new-old| < rel_tol*max(|new|,|old|) + <absolute floor>
        // which is SPICE's criterion. The models used fixed ABSOLUTE tests that
        // did not scale with the operating point:
        //   diode/BJT  10 mV  -> at Vt=25.9 mV that is exp(0.01/0.0259) = 1.47,
        //                        a 47% junction-current error at the point the
        //                        solution is declared converged;
        //   JFET        1 A   -> converges on the first iteration, always.
        //
        // rel_tol/volt_tol match ngspice's RELTOL/VNTOL. curr_tol is deliberately
        // 1e-6 rather than ngspice's ABSTOL of 1e-12: these models carry no charge
        // storage and only crude limiting, so a picoamp floor would buy iterations
        // rather than accuracy. Tune here — these are the only definitions.
        static constexpr double rel_tol  = 1e-3;  // relative, voltages and currents
        static constexpr double volt_tol = 1e-6;  // volts   : absolute floor
        static constexpr double curr_tol = 1e-6;  // amperes : absolute floor

        // Simulator engine
        eElement* nextChanged;
        bool added;

        eElement* nextEvent;
        uint64_t eventTime;

    protected:
        uint64_t m_pendingTime;

        std::vector<ePin*> m_ePin;

        QString m_elmId;

        bool m_changed = false;
        double m_step;
};
