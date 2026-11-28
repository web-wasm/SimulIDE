/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "e-resistor.h"

class eLed : public eResistor
{
    public:
        eLed( QString id );
        ~eLed();

        void stamp() override;
        void initialize() override;
        void voltChanged() override;

        double threshold() { return m_threshold; }
        void  setThreshold( double threshold ) { m_threshold = threshold; m_changed = true; }

        double maxCurrent()             { return m_maxCurrent; }
        void  setMaxCurrent( double c ) { m_maxCurrent = c; m_changed = true; }

        void   setResistance( double resist ) override ;
        double resistance() override { return m_impedance; }

        double brightness() { return m_brightness; }
        double overCurrent() { return m_avgCurrent/m_maxCurrent; }

        // Digital "lit" read for the WASM bridge / validation: the LED is on
        // when it conducts above its threshold (m_current is set in
        // voltChanged and reset to 0 when reverse-biased / below threshold).
        // Read directly rather than via current(), which would re-run
        // updateVI() and disturb the brightness averaging.
        bool isOn() { return m_current > 1e-9; }

        void updateBright();

    protected:
        void updateVI() override;

        bool m_converged;

        uint64_t m_prevStep;
        uint32_t m_intensity;

        double m_maxCurrent;
        double m_avgCurrent;
        double m_totalCurrent;
        double m_lastCurrent;
        double m_lastPeriod;
        double m_brightness;

        double m_voltPN;
        double m_threshold;
        double m_impedance;
        double m_lastThCurrent;
};
