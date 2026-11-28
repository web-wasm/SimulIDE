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

// Horizontal strip of N independent digital inputs.
// Each bit is a clickable rect showing 0/1, driving its own output pin.
// MSB is on the left. Click any cell to toggle that bit; drag anywhere
// on the body to move the component (no selection flash on plain click).
class DigitalInputBus : public Component, public eElement
{
    public:
        DigitalInputBus( QString type, QString id );
        ~DigitalInputBus();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void stamp() override;
        void updateStep() override;

        int  bits() { return m_bits; }
        void setBits( int n );

        double volt() { return m_voltage; }
        void setVolt( double v );

        QString state();                  // MSB-first "0"/"1" string, length == m_bits
        void    setState( QString s );

    protected:
        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;
        void mousePressEvent( QGraphicsSceneMouseEvent* event ) override;
        void mouseMoveEvent( QGraphicsSceneMouseEvent* event ) override;
        void mouseReleaseEvent( QGraphicsSceneMouseEvent* event ) override;
        void hoverEnterEvent( QGraphicsSceneHoverEvent* event ) override;
        void hoverMoveEvent ( QGraphicsSceneHoverEvent* event ) override;
        void hoverLeaveEvent( QGraphicsSceneHoverEvent* event ) override;

    private:
        void rebuildCells();
        void clearCells();
        int  cellCenterX( int i ) const;  // i=0 leftmost (MSB)
        int  cellAt( QPointF pos ) const; // -1 if pos isn't on any cell rect

        int    m_bits;
        double m_voltage;
        bool   m_changed;

        std::vector<IoPin*> m_outPins;
        std::vector<bool>   m_state;

        int  m_pressCell   = -1;
        bool m_dragStarted = false;
        int  m_hoveredCell = -1;
};
