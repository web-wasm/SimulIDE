/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "component.h"
#include "e-element.h"

class IoPin;
class LibraryItem;

// Single-bit digital output indicator: reads the voltage on its input
// pin and shows a 0/1 cell mirroring the DigitalInput visual style.
// Read-only — not clickable, doesn't drive the wire.
class DigitalOutput : public Component, public eElement
{
    public:
        DigitalOutput( QString type, QString id );
        ~DigitalOutput();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void stamp() override;
        void updateStep() override;

        double threshold() { return m_voltTrig; }
        void   setThreshold( double t ) { m_voltTrig = t; }

        // Read-only accessors for the WASM bridge (treats DigitalOutput
        // as a meter alongside Probe/Voltimeter etc.).
        bool   out()     { return m_state; }
        double voltage() { return m_voltIn; }

    protected:
        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        void setVolt( double volt );

        double m_voltIn;
        double m_voltTrig;
        bool   m_state;

        IoPin* m_inputPin;
};
