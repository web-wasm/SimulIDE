/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "component.h"
#include "e-element.h"

class IoPin;
class LibraryItem;

// Single-bit digital input source: a clickable indicator rect showing
// the current state (0/1) and driving one output pin. Click to toggle,
// drag to move. No separate button widget — the rect is the toggle.
class DigitalInput : public Component, public eElement
{
    public:
        DigitalInput( QString type, QString id );
        ~DigitalInput();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void stamp() override;
        void updateStep() override;

        bool out() { return m_state; }
        void setOut( bool out );

        double volt() { return m_voltage; }
        void setVolt( double v );

    protected:
        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;
        void mousePressEvent( QGraphicsSceneMouseEvent* event ) override;
        void mouseMoveEvent( QGraphicsSceneMouseEvent* event ) override;
        void mouseReleaseEvent( QGraphicsSceneMouseEvent* event ) override;
        void hoverEnterEvent( QGraphicsSceneHoverEvent* event ) override;
        void hoverMoveEvent ( QGraphicsSceneHoverEvent* event ) override;
        void hoverLeaveEvent( QGraphicsSceneHoverEvent* event ) override;

        double m_voltage;
        bool   m_state;
        bool   m_changed;
        IoPin* m_outpin;

        bool m_pressInRect = false;
        bool m_dragStarted = false;
        bool m_hovered     = false;
};
