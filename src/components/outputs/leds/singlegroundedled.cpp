/***************************************************************************
 *   Copyright (C) 2026 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>

#include "singlegroundedled.h"
#include "pin.h"
#include "itemlibrary.h"

#define tr(str) simulideTr("SingleGroundedLed",str)

Component* SingleGroundedLed::construct( QString type, QString id )
{ return new SingleGroundedLed( type, id ); }

LibraryItem* SingleGroundedLed::libraryItem()
{
    return new LibraryItem(
        tr("Grounded Led"),
        "Leds",
        "digital-led.svg",
        "GroundedLed",
        SingleGroundedLed::construct);
}

SingleGroundedLed::SingleGroundedLed( QString type, QString id )
                 : LedBase( type, id )
{
    m_area = QRectF(-20, -9, 32, 18 );

    m_pin.resize( 2 );
    m_pin[0] = new Pin( 180, QPoint(-20, 0 ), m_id+"-aPin", 0, this );
    m_pin[1] = new Pin(   0, QPoint( 16, 0 ), m_id+"-kPin", 1, this );
    m_pin[0]->setLength( 1.0 );
    m_pin[0]->setTipText( tr("Anode") );   // Shown when hovering the Pin
    m_pin[1]->setTipText( tr("Cathode") );


    setEpin( 0, m_pin[0] );
    setEpin( 1, m_pin[1] );

    m_grounded = true;
    m_pin[1]->setEnabled( false );
    m_pin[1]->setVisible( false );

    // Keep default in vertical shape
    rotateCCW();
}
SingleGroundedLed::~SingleGroundedLed(){}

void SingleGroundedLed::drawBackground( QPainter* p )
{
    drawModernLeads( p, false );
    drawModernBaseFlange( p, m_color );
    drawInternalLeadframe( p, m_color, m_intensity > 0 );
    drawGlassDepthEffect( p, m_color );
    drawEpoxyDome( p, m_color, m_intensity > 0, m_intensity );
    drawSpecularHighlights( p );
}

void SingleGroundedLed::drawForeground( QPainter* /*p*/ )
{
}

