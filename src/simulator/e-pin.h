/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QString>

#include "e-node.h"

class eElement;
class Pin;

class ePin
{
    friend class eNode;

    public:
        ePin( QString id, int index );
        virtual ~ePin();

        bool isConnected() { return (m_enode!=nullptr); }

        virtual double getVoltage();

        eNode* getEnode() { return m_enode; }
        void   setEnode( eNode* enode );
        void   setEnodeComp( eNode* enode ); // The enode at other side of component

        void changeCallBack( eElement* el , bool cb=true );

        bool inverted() { return m_inverted; }
        virtual void setInverted( bool i ) { m_inverted = i; }

        inline void stampAdmitance( double a ) { if( m_enode ) m_enode->stampAdmitance( this, a ); }

        void addSingAdm( eNode* node, double admit );
        void stampSingAdm( double admit );

        void createCurrent();
        inline void stampCurrent( double c ) { if( m_enode ) { m_sourceCurrent = c; m_enode->stampCurrent( this, c ); } }
        
        QString getId()  { return m_id; }
        void setId( QString id );

        virtual Pin* getPin(){ return nullptr; }

        void setIndex( int i ) { m_index = i; }

        void setCircuitPin( ePin* p ) { m_circuitPin = p; }

        // The schematic Pin this ePin's current is attributed to — itself for a
        // real Pin (pin.cpp sets m_circuitPin = this), the owning terminal for an
        // internal model ePin (eBJT::setup points m_CB at COLL, etc.), and nullptr
        // for an internal ePin that belongs to no terminal (the diode's mid node,
        // eCoil's mutual-inductance pins). eNode::updateCurrents() accumulates onto
        // it; the probe layer walks it to find which Pins share an eNode.
        ePin* circuitPin() { return m_circuitPin; }

        // Whether m_current is a value the solver actually produced.
        //
        // False means "a number exists here but must not be reported": IoPin
        // overrides getCurrent()/hasCurrent() with a recompute that discards what
        // animateCurrents() wrote, and CURRENT_ANIMATION_PLAN.md F6 records that
        // correcting it was written and then REVERTED because the input-mode sign
        // was inferred rather than read. Until F6 is traced and measured, the probe
        // layer reports those pins as unknown (or derives them by KCL) instead of
        // publishing a number from that path.
        //
        // Read by ComponentProbe only. No existing consumer looks at it, so adding
        // it changes no behaviour. See planning/COMPONENT_PROBE_PLAN.md, P3.
        virtual bool currentTrusted() { return true; }

        virtual double getCurrent() { return m_current; }
        void setCurrent( double c ) { m_current = c; }

        virtual bool hasCurrent() { return m_hasCurrent; }
        void setHasCurrent( bool h ) { m_hasCurrent = h; }

        void resetCurrent() { m_hasCurrent = false; m_current = 0; }

    protected:
        eNode* m_enode;     // My eNode
        eNode* m_enodeComp; // eNode at other side of my component

        QString m_id;
        int m_index;

        bool m_inverted;
        bool m_hasCurrent;

         ePin* m_circuitPin;

        double m_current;
        double m_sourceCurrent;
};
