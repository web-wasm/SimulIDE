/***************************************************************************
 *   Copyright (C) 2018 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QPainterPath>

#include "elcapacitor.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "e-pin.h"

#define tr(str) simulideTr("elCapacitor",str)

Component* elCapacitor::construct( QString type, QString id )
{ return new elCapacitor( type, id ); }

LibraryItem* elCapacitor::libraryItem()
{
    return new LibraryItem(
        tr("Electrolytic Capacitor"),
        "Reactive",
        "electrolytic-capacitor.svg",
        "elCapacitor",
        elCapacitor::construct);
}

elCapacitor::elCapacitor( QString type, QString id )
           : CapacitorBase( type, id )
{
    Simulator::self()->addToUpdateList( this );
}
elCapacitor::~elCapacitor(){}

void elCapacitor::updateStep()
{
    double volt = m_ePin[0]->getVoltage() - m_ePin[1]->getVoltage();
    bool crashed = ( volt < -1e-6 );
    if( crashed || (crashed != m_crashed) )
    {
        m_crashed = crashed;
        update();
}   }

void elCapacitor::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    QPen pen = p->pen();
    pen.setWidth(3);
    p->setPen(pen);
    
    // Commented: original box-type electrolytic capacitor drawing.
    // p->drawLine( 3,-7, 3, 7 );
    // p->drawLine(-3,-7, 3,-7 );
    // p->drawLine(-3, 7, 3, 7 );
    // p->drawLine(-3,-3,-3, 3 );

    p->drawLine( -3, -6, -3, 6 ); // Straight left plate (positive)
    p->drawLine( -4, 0, -3, 0 );   // Connect left lead to left plate

    QPainterPath path;
    path.moveTo( 7, -6 );
    path.quadTo( -1, 0, 7, 6 ); // Curved right plate (negative) bulging left
    p->drawPath( path );
    p->drawLine( 3, 0, 6, 0 );  // Connect right plate to right lead

    QPen signPen = p->pen();
    signPen.setWidth(1.5);
    p->setPen(signPen);
    p->drawLine( -9, -5, -5, -5 ); // Plus sign horizontal
    p->drawLine( -7, -7, -7, -3 ); // Plus sign vertical

    Component::paintSelected( p );
}
