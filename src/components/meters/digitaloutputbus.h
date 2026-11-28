/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <vector>

#include "component.h"
#include "e-element.h"

class IoPin;
class LibraryItem;

// Horizontal strip of N independent digital output indicators.
// Each bit reads the voltage on its own input pin and shows 0/1.
// MSB is on the left. Read-only — pins are high-impedance, no toggling.
class DigitalOutputBus : public Component, public eElement
{
    public:
        DigitalOutputBus( QString type, QString id );
        ~DigitalOutputBus();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void stamp() override;
        void updateStep() override;

        int  bits() { return m_bits; }
        void setBits( int n );

        double threshold() { return m_voltTrig; }
        void   setThreshold( double t ) { m_voltTrig = t; }

        // Read-only accessors for the WASM bridge. state() mirrors
        // DigitalInputBus::state() — MSB-first "0"/"1" string of length
        // m_bits. stateInt() decodes the same MSB-first ordering into a
        // plain integer for parents that prefer numeric values.
        QString state();
        int     stateInt();

    protected:
        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        void rebuildCells();
        void clearCells();
        int  cellCenterX( int i ) const;   // i=0 leftmost (MSB)
        double readPinVoltage( IoPin* pin ) const;

        int    m_bits;
        double m_voltTrig;

        std::vector<IoPin*> m_inPins;
        std::vector<bool>   m_state;
};
