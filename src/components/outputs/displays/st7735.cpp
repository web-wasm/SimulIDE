/***************************************************************************
 *   Copyright (C) 2025 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include "st7735.h"
#include "itemlibrary.h"

#define tr(str) simulideTr("St7735",str)

Component* St7735::construct( QString type, QString id )
{ return new St7735( type, id ); }

LibraryItem* St7735::libraryItem()
{
    return new LibraryItem(
        "St7735" ,
        "Displays",
        "st7735.png",
        "St7735",
        St7735::construct );
}

St7735::St7735( QString type, QString id )
      : St77xx( type, id )
{
    m_maxWidth  = 132;
    m_maxHeight = 162;
    setDisplaySize( m_maxWidth, m_maxHeight );
    setScale( 1 );

    m_addrBytes = 2;
}
St7735::~St7735(){}

void St7735::paint( QPainter* p, const QStyleOptionGraphicsItem*, QWidget* )
{
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    // 1. Draw PCB Board
    QColor pcbColor(10, 75, 130); // Deep matte blue (matching sh1107)
    p->setBrush( pcbColor );
    p->setPen( QPen( QColor(6, 45, 80), 1.0 ) );
    p->drawRoundedRect( m_area, 3, 3 );

    // Draw white silkscreen border
    p->setBrush( Qt::NoBrush );
    p->setPen( QPen( QColor(230, 230, 235), 0.6, Qt::SolidLine ) );
    p->drawRoundedRect( m_area.adjusted( 2.0, 2.0, -2.0, -2.0 ), 2.5, 2.5 );

    // 2. Draw 4 Corner Mounting Holes
    QPointF mountingHoles[] = {
        QPointF( -m_scaledWidth/2, -m_scaledHeight/2 ),
        QPointF(  m_scaledWidth/2, -m_scaledHeight/2 ),
        QPointF( -m_scaledWidth/2,  m_scaledHeight/2 + 10 ),
        QPointF(  m_scaledWidth/2,  m_scaledHeight/2 + 10 )
    };
    for( const QPointF& pos : mountingHoles )
    {
        // Silver ring pad
        p->setPen( QPen( QColor(140, 140, 145), 0.5 ) );
        p->setBrush( QColor(210, 210, 215) );
        p->drawEllipse( pos, 3.5, 3.5 );

        // Inner hole
        p->setPen( Qt::NoPen );
        p->setBrush( QColor(35, 35, 40) );
        p->drawEllipse( pos, 1.8, 1.8 );
    }

    // 3. Draw Glass Screen Border/Bezel
    QRectF glassRect( -m_scaledWidth/2 - 3, -m_scaledHeight/2 - 3, m_scaledWidth + 6, m_scaledHeight + 6 );
    p->setPen( QPen( QColor(30, 30, 35), 0.8 ) );
    p->setBrush( QColor(18, 18, 22) );
    p->drawRect( glassRect );

    // 4. Draw Screen Active Area
    QRectF imgRect( -m_scaledWidth/2, -m_scaledHeight/2, m_scaledWidth, m_scaledHeight );

    if( !m_dispOn )
    {
        p->fillRect( imgRect, Qt::black );
    }
    else
    {
        printImage();
        p->drawImage( imgRect, m_image );
    }

    // Draw Glass Shiny Glare Effect
    QLinearGradient glareGrad(glassRect.topLeft(), glassRect.bottomRight());
    glareGrad.setColorAt(0.0, QColor(255, 255, 255, 20));
    glareGrad.setColorAt(0.12, QColor(255, 255, 255, 30));
    glareGrad.setColorAt(0.18, QColor(255, 255, 255, 0));
    glareGrad.setColorAt(1.0, QColor(255, 255, 255, 0));
    p->setPen( Qt::NoPen );
    p->setBrush( glareGrad );
    p->drawRect( glassRect );

    p->restore();

    Component::paintSelected( p );
}
