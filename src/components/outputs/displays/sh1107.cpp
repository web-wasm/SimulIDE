/***************************************************************************
 *   Copyright (C) 2025 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <QPainter>

#include "sh1107.h"
#include "itemlibrary.h"
#include "utils.h"

#include "doubleprop.h"
#include "intprop.h"
#include "boolprop.h"

#define tr(str) simulideTr("Sh1107",str)

Component* Sh1107::construct( QString type, QString id )
{ return new Sh1107( type, id ); }

LibraryItem* Sh1107::libraryItem()
{
    return new LibraryItem(
        "Sh1107",
        "Displays",
        "sh1107.svg",
        "Sh1107",
        Sh1107::construct );
}

Sh1107::Sh1107( QString type, QString id )
       : OledController( type, id )
{
    m_address = m_cCode = 0b00111100; // 0x3A - 60

    m_xOffset = true;

    setColorStr("White");

    setSize( 128, 128 );
    setLabelPos(-32,-92, 0);

    addPropGroup( { tr("Main"), {
        new IntProp <Sh1107>("Width", tr("Width"), "_px"
                             , this, &Sh1107::width, &Sh1107::setWidth, propNoCopy,"uint" ),

        new IntProp <Sh1107>("Height", tr("Height"), "_px"
                             ,this, &Sh1107::height, &Sh1107::setHeight, propNoCopy,"uint" ),

        new BoolProp<Sh1107>("Xoffset", tr("X Offset"), ""
                             ,this, &Sh1107::xoffset, &Sh1107::setXoffset, propNoCopy ),
    }, 0} );

    addPropGroup( { tr("I2C"), {
        new IntProp <Sh1107>("Control_Code", tr("I2C Address"), ""
                             , this, &Sh1107::cCode, &Sh1107::setCcode,0,"uint" ),

        new DoubProp<Sh1107>("Frequency",tr("I2C Frequency"), "_kHz"
                             , this, &Sh1107::freqKHz, &Sh1107::setFreqKHz ),
    }, 0} );
}
Sh1107::~Sh1107(){}

void Sh1107::proccessCommand()
{
    m_lastCommand = m_rxReg;
    m_readIndex = 0;
    m_readBytes = 0;

    if( m_rxReg < 0x18 )
    {
        if( m_rxReg < 0x10 )                              // Lower Colum Start Address for Page Addresing mode
            m_addrX = (m_addrX & 0xF0) | (m_rxReg & 0x0F);
        else                                              // Higher Colum Start Address for Page Addresing mode
            m_addrX = (m_addrX & 0x0F) | ((m_rxReg & 0x07) << 4);
    }
    else if( m_rxReg>=0x40 && m_rxReg<=0x7F )             // Display Start Line
    {
        m_ramOffset = m_rxReg & m_lineMask;
    }
    else if( m_rxReg>=0xB0 && m_rxReg<=0xBF )             // Page Start Address for Page Addresing mode
    {
        if( m_addrMode == PAGE_ADDR_MODE ) m_addrY = m_rxReg & m_rowMask;
    }
    else{
    switch( m_rxReg )
    {
        case 0x20: m_addrMode = PAGE_ADDR_MODE; break; // Memory Addressing Mode
        case 0x21: m_addrMode = COLU_ADDR_MODE; break; // Column Address (Start-End)
        case 0x81: m_readBytes = 1;    break; // Contrast Control
        case 0xA0: m_remap = false;    break; // Segment Re-map OFF
        case 0xA1: m_remap = true;     break; // Segment Re-map ON
        case 0xA4: m_dispFull = false; break; // Entire Display Off
        case 0xA5: m_dispFull = true;  break; // Entire Display ON
        case 0xA6: m_dispInv  = false; break; // Inverse Display OFF
        case 0xA7: m_dispInv  = true;  break; // Inverse Display ON
        case 0xA8: m_readBytes = 1;    break; // Multiplex Ratio
        case 0xAE: reset();            break; // Display OFF
        case 0xAF: m_dispOn = true;    break; // Display ON
        case 0xC0: m_scanInv = false;  break; // COM Output Scan Inverted OFF
        case 0xC8: m_scanInv = true;   break; // COM Output Scan Inverted ON
        case 0xD3: m_readBytes = 1;    break; // Display Offset
        case 0xD5: m_readBytes = 1;    break; // Display Clock Divide Ratio/Oscillator Frequency
        case 0xD9: m_readBytes = 1;    break; // Precharge
        case 0xDA: m_readBytes = 1;    break; // COM Pins Hardware Configuration
        case 0xDB: m_readBytes = 1;    break; // VCOM DETECT
        case 0xDC: m_readBytes = 1;    break; // Display Start Line
        default: qDebug() << "Sh1107::proccessCommand Not implemented" << m_rxReg;
        }
    }
}

void Sh1107::parameter()
{
    m_readIndex++;
    if( m_readIndex > m_readBytes ) return;
    if( m_readIndex == m_readBytes ) m_readBytes = 0;

    switch( m_lastCommand )
    {
        case  0xA8: // Multiplex Ratio
        {
            uint8_t muxRatio = m_rxReg & m_lineMask;
            if( muxRatio > 14 ) m_mr = muxRatio;
        }break;
        case 0xD3: m_dispOffset = m_rxReg & m_lineMask; break; // Display Offset Set vertical shift by COM from 0d~63d
        case 0xDC: m_ramOffset  = m_rxReg & m_lineMask; break; // Display Start Line
    }
}

void Sh1107::writeData()
{
    uint8_t addrX = m_addrX;
    if( m_xOffset ){
        if( addrX >= 96 ) addrX -= 96;
        else              addrX += m_maxWidth-96;
    }
    m_DDRAM[addrX][m_addrY] = m_rxReg;

    if( m_addrMode & VERT_ADDR_MODE )
    {
        m_addrY++;
        if( m_addrY > m_endY ) m_addrY = m_startY;
    }else{
        m_addrX++;
        if( m_addrX > m_endX ) m_addrX = m_startX;
    }
}

void Sh1107::paint( QPainter* p, const QStyleOptionGraphicsItem*, QWidget* )
{
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    // PCB geometry
    double pcbX = m_area.x();
    double pcbY = m_area.y();
    double pcbW = m_area.width();
    double pcbH = m_area.height();
    double pcbCenterX = pcbX + pcbW / 2.0;

    // 1. Draw PCB Board
    QColor pcbColor(10, 75, 130); // Deep matte blue
    p->setBrush( pcbColor );
    p->setPen( QPen( QColor(6, 45, 80), 1.0 ) );
    p->drawRoundedRect( m_area, 4, 4 );

    // Draw white silkscreen border
    p->setBrush( Qt::NoBrush );
    p->setPen( QPen( QColor(230, 230, 235), 0.6, Qt::SolidLine ) );
    p->drawRoundedRect( QRectF(pcbX + 2, pcbY + 2, pcbW - 4, pcbH - 4), 3, 3 );

    // 2. Draw 4 Corner Mounting Holes
    double holeInset = 6.0;
    QPointF mountingHoles[] = {
        QPointF( pcbX + holeInset, pcbY + holeInset ),
        QPointF( pcbX + pcbW - holeInset, pcbY + holeInset ),
        QPointF( pcbX + holeInset, pcbY + pcbH - holeInset ),
        QPointF( pcbX + pcbW - holeInset, pcbY + pcbH - holeInset )
    };
    for( const QPointF& pos : mountingHoles )
    {
        // Silver ring pad
        p->setPen( QPen( QColor(140, 140, 145), 0.5 ) );
        p->setBrush( QColor(210, 210, 215) );
        p->drawEllipse( pos, 3.2, 3.2 );

        // Inner hole
        p->setPen( Qt::NoPen );
        p->setBrush( QColor(35, 35, 40) );
        p->drawEllipse( pos, 1.6, 1.6 );
    }



    // 6. Draw Glass Screen Border/Bezel
    QRectF glassRect( pcbX + 4.5, pcbY + 4.5, pcbW - 9, pcbH - 21 );
    p->setPen( QPen( QColor(30, 30, 35), 0.8 ) );
    p->setBrush( QColor(18, 18, 22) );
    p->drawRect( glassRect );

    // Screen active area
    QRectF activeRect(-64, -m_height/2-10, m_width, m_height);

    if( !m_dispOn )
    {
        p->fillRect( activeRect, Qt::black );
    }
    else if( m_dispFull )
    {
        p->fillRect( activeRect, m_foreground );
    }
    else
    {
        QImage img( m_width*3, m_height*3, QImage::Format_RGB32 );
        QPainter painter;
        painter.begin( &img );
        painter.fillRect( 0, 0, m_width*3, m_height*3, Qt::black );

        for( int col=0; col<m_width; col++ ){
            for( int row=0; row<m_rows; row++ )
            {
                int ramY = row*8;
                if( m_ramOffset ){
                    ramY += m_ramOffset;
                    if( ramY >= m_height ) ramY -= m_height;
                }
                if( ramY > m_mr ) continue;

                uint8_t rowByte = ramY/8;
                uint8_t byte0 = m_DDRAM[col][rowByte];
                if( m_dispInv ) byte0 = ~byte0;          // Display Inverted

                uint8_t startBit = ramY%8;
                uint8_t byte1 = 0;
                if( startBit ){                          // bits spread 2 bytes
                    rowByte++;
                    byte1 = m_DDRAM[col][rowByte];
                    if( m_dispInv ) byte1 = ~byte1;      // Display Inverted
                }
                int dy = row*8;
                if( m_dispOffset ){
                    dy += m_dispOffset;
                    if( dy >= m_height ) dy -= m_height;
                }

                for( int bit=startBit; bit<startBit+8; bit++ )
                {
                    uint8_t pixel;
                    if( bit < 8 ) pixel = byte0 & 1<<bit;
                    else          pixel = byte1 & 1<<(bit-startBit);

                    if( pixel ){
                        int screenY = m_scanInv ? m_height-1-dy : dy;
                        int screenX = m_remap   ? m_width-1-col : col;
                        if( m_rotate ){
                            screenY = m_height-1-screenY;
                            screenX = m_width-1-screenX;
                        }
                        painter.fillRect( screenX*3, screenY*3, 3, 3, m_foreground );
                    }
                    dy++;
                    if( dy >= m_height ) dy -= m_height;
                }
            }
        }
        painter.end();
        p->drawImage( activeRect, img );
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

