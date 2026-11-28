/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "component.h"
#include "pin.h"

// A wire junction. It starts with 3 Pins (the split-a-wire case that creates it)
// and grows: any wire dropped on it, or started from it, takes a free Pin and a
// new one is created when they are all taken. So a junction joins any number of
// wires, not just three.
class Node : public Component
{
    public:
        QRectF boundingRect() const override { return QRect(-4,-4, 8, 8 ); }

        Node( QString type, QString id );
        ~Node();

        int  pinCount() const { return (int)m_pin.size(); }

        // nodePin(), not another getPin() overload: getPin(0) would be ambiguous
        // between an index and the QString overload below (0 is also a null
        // pointer constant, and QString takes a const char*).
        Pin* nodePin( int index ) const
        { return ( index >= 0 && index < pinCount() ) ? m_pin[index] : nullptr; }

        // Pins are addressed by index in the saved circuit ("Node-42-3"), so this
        // creates the missing ones on demand: a junction saved with 5 wires is
        // reloaded as a 3-Pin Node and its Connectors ask for pins 3 and 4.
        Pin* getPin( QString pinName ) override;

        Pin* freePin();   // First unconnected Pin, creating one if all are taken

        virtual void registerEnode( eNode* enode, int n=-1 ) override;

        virtual void setHidden( bool hid, bool hidArea=false, bool hidLabel=false ) override;

        void pinMessage( int rem=1 ) override;
        bool checkRemove();

        bool hasCurrents();

        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget ) override;

    protected:
        void contextMenuEvent( QGraphicsSceneContextMenuEvent* ) override {;}

        void mousePressEvent( QGraphicsSceneMouseEvent* event ) override;
        void mouseReleaseEvent( QGraphicsSceneMouseEvent* event ) override;

    private:
        Pin* addPin();
        void joinConns( int co0, int c1);

        // Highest Pin index a saved circuit may ask for. Only a guard against a
        // corrupt file allocating pins without bound; real junctions use a handful.
        static constexpr int m_maxPins = 64;  // constexpr: also sized m_pin.reserve()

        bool m_isBus;
        bool m_wireOnRelease; // This press may become "start a wire here" on release
};
