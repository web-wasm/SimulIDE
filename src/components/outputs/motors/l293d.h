/***************************************************************************
 *   Copyright (C) 2026 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "component.h"
#include "e-element.h"

class LibraryItem;
class eResistor;
class IoPin;
class Pin;

// L293D: quadruple half-H driver (2 full H-bridges).
//
// Each output is modelled as a Thevenin source (IoPin in output mode) whose
// rails follow the motor supply pin: high = VCC2-dropHigh, low = GND+dropLow,
// in series with the output impedance. When its enable is low the half bridge
// goes high impedance, so the usual EN/IN combinations come out right:
//
//   EN=0            -> both outputs Z (motor coasts)
//   EN=1, IN1!=IN2  -> motor driven, direction given by which output is high
//   EN=1, IN1==IN2  -> both outputs at the same rail (motor brakes)
//
// The output current is sourced by the pin itself, not drawn through the VCC2
// pin: VCC2 is sensed only (high impedance), same as Lm555 does with its Vcc.

class L293d : public Component, public eElement
{
    public:
        L293d( QString type, QString id );
        ~L293d();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void initialize() override;
        void stamp() override;
        void voltChanged() override;
        void runEvent() override;

        double inpHighV() { return m_inpHighV; }
        void setInpHighV( double v );

        double inpLowV() { return m_inpLowV; }
        void setInpLowV( double v );

        double dropHigh() { return m_dropHigh; }
        void setDropHigh( double v );

        double dropLow() { return m_dropLow; }
        void setDropLow( double v );

        double outImp() { return m_outImp; }
        void setOutImp( double imp );

        double minSupplyV() { return m_minSupplyV; }
        void setMinSupplyV( double v ) { m_minSupplyV = v; }

        double propDelay() { return m_propDelay*1e-12; }
        void setPropDelay( double pd );

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    protected:
        void updtThresholds();

        IoPin* m_inPin[4];    // IN1 IN2 IN3 IN4
        IoPin* m_enPin[2];    // EN12 (channels 1,2), EN34 (channels 3,4)
        IoPin* m_outPin[4];   // OUT1 OUT2 OUT3 OUT4

        Pin* m_gndPin[4];     // Pins 4,5,12,13: common inside the package
        Pin* m_vcc1;          // Pin 16: logic supply
        Pin* m_vcc2;          // Pin 8: motor supply

        eResistor* m_gndRes[3]; // Tie the 4 Gnd pins together

        bool m_enState[2];
        bool m_inState[4];

        double m_gndVolt;
        double m_outHighV;
        double m_outLowV;

        double m_inpHighV;    // Input thresholds, referred to Gnd
        double m_inpLowV;
        double m_dropHigh;    // High side transistor drop
        double m_dropLow;     // Low side transistor drop
        double m_outImp;
        double m_minSupplyV;  // Below this VCC1 the outputs stay in Z

        uint64_t m_propDelay; // picoseconds
};
