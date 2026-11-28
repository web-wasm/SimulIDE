/***************************************************************************
 *   Copyright (C) 2025 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include "pcf8833.h"
#include "itemlibrary.h"
#include "simulator.h"

#define tr(str) simulideTr("PCF8833",str)

Component* PCF8833::construct( QString type, QString id )
{ return new PCF8833( type, id ); }

LibraryItem* PCF8833::libraryItem()
{
    return new LibraryItem(
        "Pcf8833" ,
        "Displays",
        "pcf8833.svg",
        "Pcf8833",
        PCF8833::construct );
}

PCF8833::PCF8833( QString type, QString id )
       : TftController( type, id )
       , Spi3Pins( id, this )
{
    m_graphical = true;

    m_maxWidth  = 132;
    m_maxHeight = 132;
    setDisplaySize( m_maxWidth, m_maxHeight );

    m_area = QRectF(-m_width/2-6,-m_height/2-6, m_width+12, m_height+12+8);

    m_pin.resize( 4 );
    m_pin[0] = &m_pinCS;
    m_pin[1] = &m_pinDI;
    m_pin[2] = &m_pinCK;
    m_pin[3] = &m_pinRS;

    m_clkPin = &m_pinCK;

    Simulator::self()->addToUpdateList( this );

    setLabelPos(-m_width/2+16,-m_height/2-20, 0);
    setShowId( false );
}
PCF8833::~PCF8833(){}

void PCF8833::initialize()
{
    clearDDRAM();
    displayReset();
    updateStep();
}


void PCF8833::displayReset()
{
    TftController::displayReset();
    Spi3Pins::reset();
    //m_dataBytes = 2; //16bit mode
}

void PCF8833::endTransaction()
{
    Spi3Pins::endTransaction();
    m_rxReg = m_buffer;
    if( m_isData ) dataReceived();
    else           commandReceived();
}

void PCF8833::setPixelMode()
{
    switch( m_rxReg & 0b111 )
    {
    case 2: m_dataBytes = 1; break; // 3/3/3
    case 3: m_dataBytes = 2; break; // 5/6/5
    case 5: m_dataBytes = 3; break; // 4/4/4
    }
}

void PCF8833::writeRam()
{
    m_dataIndex++;
    if( m_dataIndex > m_dataBytes ) m_dataIndex = 1;

    uint32_t buffer = m_rxReg;
    switch( m_dataBytes )
    {
        case 1:  // RRRGGGBB 3/3/3
        {
            m_data = buffer & 0b11<<(0+6);
            buffer >>= 2;
            m_data |= (buffer & 0b111)<<(8+5);
            buffer >>= 3;
            m_data |= (buffer & 0b111)<<(16+5);
            TftController::writeRam();
        }break;
        case 2:  // RRRRRGGG GGGBBBBB 5/6/5
        {
            switch( m_dataIndex ) {
            case 1:{
                m_data = (buffer & 0b111)<<(8+3+2);  // GGG---
                buffer >>= 3;
                m_data |= (buffer & 0b11111)<<(16+3);// RRRRR
            }break;
            case 2:{
                m_data |= (buffer & 0b11111)<<(0+3); // BBBBB
                buffer >>= 5;
                m_data = (buffer & 0b111)<<(8+2);    // ---GGG
                TftController::writeRam();
            }break;
            }
        }break;
        case 3:  // RRRRGGGG BBBB-RRRR GGGGBBBB 4/4/4
        {
            switch( m_dataIndex ) {
                case 1:{
                    m_colorData = (buffer & 0b1111)<<(8+4);   // GGGG
                    buffer >>= 4;
                    m_colorData |= (buffer & 0b1111)<<(16+4); // RRRR
                }break;
                case 2:{
                    m_data = m_colorData;
                    m_colorData = (buffer & 0b1111)<<(16+4);  // RRRR Next Pixel
                    buffer >>= 4;
                    m_data |= (buffer & 0b1111)<<(0+4);   // BBBB This Pixel
                    TftController::writeRam();            // First Pixel
                }break;
                case 3:{
                    m_data = m_colorData;
                    m_data |= (buffer & 0b1111)<<(0+4);   // BBBB
                    buffer >>= 4;
                    m_data |= (buffer & 0b1111)<<(8+4);   // GGGG
                    TftController::writeRam();            // Second Pixel
                }break;
            }
        }break;
    }
}

void PCF8833::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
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
        QPointF( -66, -66 ),
        QPointF(  66, -66 ),
        QPointF( -66,  74 ),
        QPointF(  66,  74 )
    };
    for( const QPointF& pos : mountingHoles )
    {
        // Metallic outer ring
        p->setPen( QPen( QColor("#8f9499"), 0.5 ) );
        p->setBrush( QColor("#ccd0d4") );
        p->drawEllipse( pos, 3.5, 3.5 );

        // Inner hole
        p->setPen( Qt::NoPen );
        p->setBrush( QColor("#1f1f1f") );
        p->drawEllipse( pos, 1.8, 1.8 );
    }

    // 3. Draw Silver Metal Bezel Frame
    // Color: #ccd0d4 (brushed metal grey)
    p->setPen( QPen( QColor("#8f9499"), 1.2 ) );
    p->setBrush( QColor("#ccd0d4") );
    p->drawRoundedRect( -68, -68, 136, 136, 6, 6 );

    // Draw bezel clips/tab notches (four tabs)
    p->setPen( Qt::NoPen );
    p->setBrush( QColor("#707478") );
    p->drawRect( -67.5, -40, 2.5, 6 );
    p->drawRect( -67.5, 40, 2.5, 6 );
    p->drawRect( 65.0, -40, 2.5, 6 );
    p->drawRect( 65.0, 40, 2.5, 6 );

    // Bezel inner depth border
    p->setPen( QPen( QColor("#a6aaae"), 0.8 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRect( -66.8, -66.8, 133.6, 133.6 );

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
        p->drawImage( activeRect, m_image );
    }

    // Outer shadow/border of screen inside cutout
    p->setPen( QPen( QColor("#0d0d0d"), 1.0 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRect( screenRect );

    Component::paintSelected( p );
}
