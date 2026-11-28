/***************************************************************************
 *   Copyright (C) 2021 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QColor>

#include "pin.h"
#include "e-element.h"
#include "e-node.h"

enum pinMode_t{
    undef_mode=0,
    input,
    openCo,
    output,
    source
};

class eNode;
class asIScriptEngine;

class IoPin : public Pin, public eElement
{
        friend class Function;
    public:
        IoPin( int angle, const QPoint pos, QString id, int index, Component* parent, pinMode_t mode=source );
        ~IoPin();

        void initialize() override;
        void stamp() override;
        void updateStep() override;
        void runEvent() override;

        virtual void scheduleState( bool state, uint64_t time );

        // Read-only state, used by SpiceNetlister to turn a digital pin into an
        // analog boundary condition (a driven pin becomes V+Rout, a high-Z input
        // becomes Rin). No setters here — nothing outside IoPin drives these.
        pinMode_t pinMode()   { return m_pinMode; }
        double    outVolt()   { return m_outVolt; }
        double    inputImp()  { return m_inputImp; }
        double    outputImp() { return m_outputImp; }

        void setPinMode( pinMode_t mode );
        void setPinMode( uint mode ) { setPinMode( (pinMode_t) mode ); }

        void setInputHighV( double volt ) { m_inpHighV = volt; }
        void setInputLowV( double volt )  { m_inpLowV  = volt; }
        void setInputImp( double imp );
        void setInputAdmit( double a ) { m_admit = a; }

        double outHighV() { return m_outHighV; }
        void  setOutHighV( double v ) { m_outHighV = v; }

        double outLowV() { return m_outLowV; }
        void  setOutLowV( double v ) { m_outLowV = v; }

        virtual void setOutputImp( double imp );
        virtual void setOpenImp( double imp );
        virtual void setImpedance( double imp );

        virtual bool getInpState();
        virtual bool getOutState() { if( m_step ) return m_nextState; return m_outState; }
        virtual void setOutState( bool high );
        virtual void toggleOutState( uint64_t time=0 ) { scheduleState( !m_outState, time ); }

        double getVoltage() override;
        inline void setVoltage( double volt )
        {
            if( m_outVolt == volt ) return;
            m_outVolt = volt;
            ePin::stampCurrent( m_outVolt*m_admit );
        }
        inline void setOutStatFast( bool state )
        {
            m_outState = m_nextState = state;
            m_outVolt = state ? m_outHighV : m_outLowV;
            ePin::stampCurrent( m_outVolt*m_admit );
        }

        void setStateZ( bool z );
        virtual void setPullup( double p );

        void setInverted( bool invert ) override;

        virtual void controlPin( bool outCtrl , bool dirCtrl ){;}

        void skipStamp( bool s ) { m_skipStamp = s; }

        void setRiseTime( double time ) { m_timeRis = time; }
        void setFallTime( double time ) { m_timeFal = time; }

        double getCurrent() override;
        bool hasCurrent() override { return m_pinMode != source; }

        // An IoPin's current is NOT reportable as a measurement. getCurrent() above
        // discards what animateCurrents() computed and recomputes from m_pinMode,
        // falling through to 0 for `source` and undefined modes, while hasCurrent()
        // claims a current exists whether or not one was produced. Correcting that
        // is CURRENT_ANIMATION_PLAN.md F6 — written once and REVERTED, because
        // setPinMode() never assigns m_admit in the `input` branch, so the value and
        // its sign were inferred rather than read.
        //
        // Reporting nothing is the honest answer until F6 is traced and measured
        // against a real case. ComponentProbe recovers most of these by KCL at the
        // pin's own node instead, which touches no code in this class.
        // See planning/COMPONENT_PROBE_PLAN.md, P3.
        bool currentTrusted() override { return false; }

 static QStringList registerScript( asIScriptEngine* engine );

    protected:
        void contextMenuEvent( QGraphicsSceneContextMenuEvent* event ) override;
        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

        void setUserInverted( bool invert );

        inline void updtState()
        {
            double vddAdmit = m_vddAdmit + m_vddAdmEx;
            double gndAdmit = m_gndAdmit + m_gndAdmEx;
            double current  = m_outHighV*vddAdmit;
            m_admit = vddAdmit + gndAdmit;
            m_outVolt = current/m_admit;
            ePin::stampAdmitance( m_admit );
            ePin::stampCurrent( current );
        }
        inline void stampAll();
        inline void stampVolt( double v) { ePin::stampCurrent( v*m_admit ); }

        double m_inpHighV;  // currently in eClockedDevice
        double m_inpLowV;

        double m_outHighV;
        double m_outLowV;
        double m_outVolt;

        double m_vddAdmit;  // Out stage
        double m_gndAdmit;  // Out Stage
        double m_vddAdmEx;  // Extra Source (vref out or pullup)
        double m_gndAdmEx;  // Extra Source (vref out or pulldown)

        double m_inputImp;
        double m_outputImp;
        double m_openImp;
        double m_admit;

        bool m_inpState;
        bool m_outState;
        bool m_stateZ;
        bool m_nextState;
        bool m_skipStamp;

        int m_steps;
        uint64_t m_timeRis;  // Time for Output voltage to switch from 0% to 100%
        uint64_t m_timeFal;  // Time for Output voltage to switch from 100% to 0%

        pinMode_t m_pinMode;

        static eNode m_gndEnode;
};
