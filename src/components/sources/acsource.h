/***************************************************************************
 *   Copyright (C) 2026 by Antigravity                                     *
 *                                                                         *
 ***************************************************************************/

#pragma once

#include "comp2pin.h"
#include "e-resistor.h"

class LibraryItem;

class AcSource : public Comp2Pin, public eResistor
{
    public:
        AcSource( QString type, QString id );
        ~AcSource();

        static Component* construct( QString type, QString id );
        static LibraryItem* libraryItem();

        double voltage() { return m_volt; }
        void setVoltage( double volt );

        double frequency() { return m_freq; }
        void setFrequency( double freq );

        double resistance() { return 1.0 / m_admit; }
        void setResistance( double resist );

        void stamp() override;
        void initialize() override;
        void updateStep() override;
        void runEvent() override;

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        double m_volt;      // RMS Voltage
        double m_freq;      // Frequency (Hz)
        double m_phase;     // Phase (0)
        double m_instVolt;  // Instantaneous output voltage value
        uint64_t m_step;    // Simulation step in ps
        bool m_connected;
};
