/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "e-resistor.h"
#include "component.h"

class IoPin;

class Meter : public Component, public eResistor
{
    public:
        Meter( QString type, QString id );
        ~Meter();

        bool propNotFound( QString prop, QString val ) override;

        bool swithchPins() { return m_switchPins; }
        void setSwitchPins( bool s );

        double  getReading() { return m_dispValue; }
        QString getUnit()    { return m_unit; }

        // Live reading, computed from the pins at the moment of the call.
        //
        // getReading() returns m_dispValue, which subclasses only refresh from
        // updateStep() — and updateStep() is driven by Simulator::timerEvent at
        // the GUI frame rate (m_fps, 20 by default: one refresh per 50 ms, and
        // longer whenever the sim falls behind). That is right for the
        // on-canvas display it was written for, but it makes getReading()
        // unusable for an automated testbench: read within a frame of changing
        // an input and you get the value from *before* the change.
        //
        // liveValue() bypasses that cache. The default returns the displayed
        // value, so meter types whose reading is inherently accumulated over
        // time (FreqMeter) keep their existing behaviour.
        virtual double liveValue() { return m_dispValue; }

        void initialize() override { m_crashed = false; m_lastDispText.clear(); }
        void updateStep() override;

        // Small tag drawn in the corner of the LCD, as a real meter's mode
        // annunciator. Empty means no tag.
        virtual QString annunciator() { return ""; }

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    protected:
        void setflip() override;
        void centerText();

        QString m_unit;
        QString m_lastDispText; // last rendered text — skip relayout/repaint when unchanged
        double m_dispValue;

        // Anything smaller than this reads zero rather than being auto-ranged
        // down into sub-units: the resolution of the range the meter is on.
        // 0 disables the floor.
        double m_dispFloor = 0;

        bool m_switchPins;

        IoPin* m_outPin;
        QGraphicsSimpleTextItem m_display;
};
