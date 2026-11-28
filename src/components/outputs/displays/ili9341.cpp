/***************************************************************************
 *   Copyright (C) 2019 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <QPainter>
#include "ili9341.h"
#include "itemlibrary.h"

#define tr(str) simulideTr("Ili9341",str)

Component* Ili9341::construct( QString type, QString id )
{ return new Ili9341( type, id ); }

LibraryItem* Ili9341::libraryItem()
{
    return new LibraryItem(
        "Ili9341" ,
        "Displays",
        "lli9341.svg",
        "Ili9341",
        Ili9341::construct );
}

Ili9341::Ili9341( QString type, QString id )
       : St77xx( type, id )
{
    m_bgrInverted = true;

    m_pinRS.setId( id+"-PinRst");  // Compatibility with older versions
    m_pinDI.setId( id+"-PinMosi"); // Compatibility with older versions
    m_pinCK.setId( id+"-PinSck");  // Compatibility with older versions

    m_maxWidth  = 240;
    m_maxHeight = 320;
    setDisplaySize( m_maxWidth, m_maxHeight );
    setScale( 1 );

    Ili9341::initialize();
}
Ili9341::~Ili9341(){}

void Ili9341::writeRam()
{
    m_data = (m_data<<8) | m_rxReg;
    m_dataIndex++;

    if( m_dataIndex >= m_dataBytes )       // 16/18 bits ready
    {
        m_dataIndex = 0;

        uint r,g,b;
        if( m_dataBytes == 2 ) // 16 bits format: RRRRRGGGGGGBBBBB
        {
            r = (m_data & 0b1111100000000000)<<8;
            g = (m_data & 0b0000011111100000)<<5;
            b = (m_data & 0b0000000000011111)<<3;
        }
        else // 18 bits format: RRRRRR00GGGGGG00BBBBBB00
        {
            r = (m_data & 0b111111000000000000000000);
            g = (m_data & 0b000000001111110000000000);
            b = (m_data & 0b000000000000000011111100);
        }
        m_data = r+g+b;
        TftController::writeRam();
        m_data = 0;
    }
}

void Ili9341::setPixelMode()
{
    int mode = m_rxReg & 1<<4;
    m_dataBytes = mode ? 2 : 3;
}

void Ili9341::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    p->setRenderHint( QPainter::Antialiasing, true );

    // 1. Draw Red PCB Board
    // Color: #a81b1b (SparkFun Red)
    QColor pcbColor("#a81b1b");
    p->setBrush( pcbColor );
    p->setPen( QPen( QColor("#6b0e0e"), 1.2 ) );
    p->drawRoundedRect( m_area, 3, 3 );

    // Draw a decorative light red border track inside PCB
    p->setBrush( Qt::NoBrush );
    p->setPen( QPen( QColor("#d13838"), 1.0 ) );
    p->drawRoundedRect( m_area.adjusted( 2.5, 2.5, -2.5, -2.5 ), 2, 2 );

    // 2. Draw 4 Corner Mounting Holes (with metallic silver rings)
    QPointF mountingHoles[] = {
        QPointF( -m_scaledWidth/2, -m_scaledHeight/2 ),
        QPointF(  m_scaledWidth/2, -m_scaledHeight/2 ),
        QPointF( -m_scaledWidth/2,  m_scaledHeight/2 + 10 ),
        QPointF(  m_scaledWidth/2,  m_scaledHeight/2 + 10 )
    };
    for( const QPointF& pos : mountingHoles )
    {
        // Metallic outer ring
        p->setPen( QPen( QColor("#8f9499"), 0.5 ) );
        p->setBrush( QColor("#ccd0d4") );
        p->drawEllipse( pos, 4.0, 4.0 );

        // Inner hole
        p->setPen( Qt::NoPen );
        p->setBrush( QColor("#1f1f1f") );
        p->drawEllipse( pos, 2.0, 2.0 );
    }

    // 3. Draw Silver Metal Bezel Frame
    // Color: #ccd0d4 (brushed metal grey)
    p->setPen( QPen( QColor("#8f9499"), 1.2 ) );
    p->setBrush( QColor("#ccd0d4") );
    p->drawRoundedRect( -m_scaledWidth/2 - 2, -m_scaledHeight/2 - 2, m_scaledWidth + 4, m_scaledHeight + 4, 6, 6 );

    // Draw bezel clips/tab notches (four tabs)
    p->setPen( Qt::NoPen );
    p->setBrush( QColor("#707478") );
    p->drawRect( -m_scaledWidth/2 - 1.5, -m_scaledHeight/4, 2.5, 8 );
    p->drawRect( -m_scaledWidth/2 - 1.5,  m_scaledHeight/4, 2.5, 8 );
    p->drawRect(  m_scaledWidth/2 - 1.0, -m_scaledHeight/4, 2.5, 8 );
    p->drawRect(  m_scaledWidth/2 - 1.0,  m_scaledHeight/4, 2.5, 8 );

    // Bezel inner depth border
    p->setPen( QPen( QColor("#a6aaae"), 0.8 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRect( -m_scaledWidth/2 - 0.8, -m_scaledHeight/2 - 0.8, m_scaledWidth + 1.6, m_scaledHeight + 1.6 );

    // 4. Draw Screen
    QRectF screenRect(-m_scaledWidth/2, -m_scaledHeight/2, m_scaledWidth, m_scaledHeight);
    
    // Define a 4px uniform margin on all sides of the screen
    qreal margin = 4.0;
    QRectF activeRect = screenRect.adjusted(margin, margin, -margin, -margin);

    if( !m_dispOn )
    {
        // Display Off - dark slate grey
        p->fillRect( screenRect, QColor("#1a1a1a") );
    }
    else
    {
        // Display On - black margin border and active image
        p->fillRect( screenRect, Qt::black );
        printImage();

        // This ILI9341 model's DDRAM column order is horizontally mirrored vs a
        // real panel's default scan, so with MADCTL=0 (no setRotation) text and
        // graphics come out X-flipped. Mirror the blit (zero-copy, via a painter
        // transform) to match hardware. Only ILI9341 is affected — the shared
        // TftController addressing is left untouched so ST7789/ST7735 stay correct.
        p->save();
        p->translate( activeRect.left() + activeRect.right(), 0 );
        p->scale( -1, 1 );
        p->drawImage( activeRect, m_image );
        p->restore();
    }

    // Outer shadow/border of screen inside cutout
    p->setPen( QPen( QColor("#0d0d0d"), 1.0 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRect( screenRect );

    Component::paintSelected( p );
}
