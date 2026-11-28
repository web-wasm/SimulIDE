/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/
// Based on:
//
// C++ Implementation: pcd8544
//
// Description: This component emulates a graphic LCD module based on the
//              PCD8544 controller.
//
// Author: Roland Elek <elek.roland@gmail.com>, (C) 2010
//
// See copyright.txt file at root folder

#include <QDebug>
#include <QPainter>

#include "itemlibrary.h"
#include "connector.h"
#include "simulator.h"
#include "pcd8544.h"

Component* Pcd8544::construct( QString type, QString id )
{ return new Pcd8544( type, id ); }

LibraryItem* Pcd8544::libraryItem()
{
    return new LibraryItem(
        "Pcd8544",
        "Displays",
        "pcd8544.svg",
        "Pcd8544",
        Pcd8544::construct );
}

Pcd8544::Pcd8544( QString type, QString id )
       : Component( type, id )
       , eElement(  id+"-eElement"  )
       , m_pRst( 270, QPoint(-32, 40), id+"-PinRst", 0, this )
       , m_pCs ( 270, QPoint(-16, 40), id+"-PinCs" , 0, this )
       , m_pDc ( 270, QPoint(  0, 40), id+"-PinDc" , 0, this )
       , m_pSi ( 270, QPoint( 16, 40), id+"-PinSi" , 0, this )
       , m_pScl( 270, QPoint( 32, 40), id+"-PinScl", 0, this )
{
    m_graphical = true;

    m_area = QRectF( -52, -52, 104, 84 );

    m_pin.resize( 5 );
    m_pin[0] = &m_pRst;
    m_pin[1] = &m_pCs;
    m_pin[2] = &m_pDc;
    m_pin[3] = &m_pSi;
    m_pin[4] = &m_pScl;
    
    m_pRst.setLabelText("RST");
    m_pCs.setLabelText( "CS" );
    m_pDc.setLabelText( "D/C");
    m_pSi.setLabelText( "DIN");
    m_pScl.setLabelText("CLK");

    Simulator::self()->addToUpdateList( this );
    
    setLabelPos( -32,-66, 0);
    setShowId( false );
    
   Pcd8544::initialize();
}
Pcd8544::~Pcd8544(){}

void Pcd8544::stamp()
{
    m_pScl.changeCallBack( this ); // Register for Scl changes callback
    m_pRst.changeCallBack( this ); // Register for Rst changes callback
    m_pCs.changeCallBack( this ); // Register for Cs changes callback
}

void Pcd8544::initialize()
{
    clearDDRAM();
    reset() ;
    Pcd8544::updateStep();
}

void Pcd8544::updateStep()
{
    // Repaint only when the visible state changed (paint re-renders the
    // whole panel), not unconditionally every GUI tick.
    if( m_dispDirty )
    {
        m_dispDirty = false;
        update();
    }
}

void Pcd8544::voltChanged()               // Called when Scl, Rst or Cs Pin changes
{
    if( m_pRst.getVoltage()<0.3 )            // Reset Pin is Low
    {
        reset();
        return;
    }
    if( m_pCs.getVoltage()>1.6 )            // Cs Pin High: Lcd not selected
    {
        m_cinBuf = 0;                    // Initialize serial buffer
        m_inBit  = 0;
        return;
    }
    if( m_pScl.getVoltage()<1.6 )           // This is an Scl Falling Edge
    {
        m_lastScl = false;
        return;
    }
    else if( m_lastScl ) return;         // Not a rising edge
    m_lastScl = true;

    m_cinBuf &= ~1; //Clear bit 0
    
    if( m_pSi.getVoltage()>1.6 ) m_cinBuf |= 1;
    
    if( m_inBit == 7 )
    {
        m_dispDirty = true; // a full byte arrived: data or command, both can change the panel
        if( m_pDc.getVoltage()>1.6 )                        // Write Data
        {
            //qDebug() << "Pcd8544::setVChanged"<< m_addrY<<m_addrX<< m_cinBuf;
            m_aDispRam[m_addrY][m_addrX] = m_cinBuf;
            incrementPointer();
        } 
        else{                                           // Write Command
            //qDebug() << "Pcd8544::setVChanged    Command:  "<< m_cinBuf;
            //if(m_cinBuf == 0) { //(NOP) } 
                
            if((m_cinBuf & 0xF8) == 0x20)               // Function set
            {
                m_bH  = ((m_cinBuf & 1) == 1);
                m_bV  = ((m_cinBuf & 2) == 2);
                m_bPD = ((m_cinBuf & 4) == 4);
            }else{
                if(m_bH) 
                {
                    //(Extended instruction set)
                    //None implemented yet - are they relevant at all?
                    //Visualization of e.g. contrast setting could be
                    //useful in some cases, meaningless in others.
                } 
                else                            // Basic instruction set 
                {
                    if((m_cinBuf & 0xFA) == 0x08)     // Display control
                    {
                        m_bD = ((m_cinBuf & 0x04) == 0x04);
                        m_bE =  (m_cinBuf & 0x01);
                    } 
                    else if((m_cinBuf & 0xF8) == 0x40)// Set Y RAM address
                    {
                        int addrY = m_cinBuf & 0x07;
                        if( addrY<6 ) m_addrY = addrY;
                    } 
                    else if((m_cinBuf & 0x80) == 0x80)// Set X RAM address
                    {
                        int addrX = m_cinBuf & 0x7F;
                        if( addrX<84 ) m_addrX = addrX;
        }   }   }   }
        m_inBit = 0;
    }else{
        m_cinBuf <<= 1;
        m_inBit++;
}   }

void Pcd8544::clearDDRAM()
{
    for(int row=0; row<6; row++)
        for( int col=0; col<84; col++ )
            m_aDispRam[row][col] = 0;
    m_dispDirty = true;
}

void Pcd8544::incrementPointer() 
{
    if( m_bV )
    {
        m_addrY++;
        if( m_addrY >= 6 ) { m_addrY = 0; m_addrX++; }
        if( m_addrX >= 84 )  m_addrX = 0;
    }else{
        m_addrX++;
        if( m_addrX >= 84 ) { m_addrX = 0; m_addrY++; }
        if( m_addrY >= 6  )   m_addrY = 0;
}   }

void Pcd8544::reset()
{
    m_dispDirty = true;
    m_cinBuf = 0;
    m_inBit  = 0;
    m_addrX  = 0;
    m_addrY  = 0;
    m_bPD = true;
    m_bV  = false;
    m_bH  = false;
    m_bE  = false;
    m_bD  = false;
}

QStringList Pcd8544::screenPixels()
{
    // 6 banks of 84 columns, bit 0 topmost. The display-control bits pick the
    // mode ahead of the RAM: blank, all-segments-on, normal or inverted — the
    // same four-way choice paint() makes.
    QStringList rows;
    for( int y=0; y<48; y++ ) rows.append( QString( 84, '0' ) );

    if( m_bPD )            return rows;                        // power-down
    if( !m_bD && !m_bE )   return rows;                        // blank
    if( !m_bD &&  m_bE ){                                      // all segments on
        for( int y=0; y<48; y++ ) rows[y] = QString( 84, '1' );
        return rows;
    }
    const bool inverted = ( m_bD && m_bE );

    for( int bank=0; bank<6; bank++ )
        for( int col=0; col<84; col++ )
        {
            unsigned char abyte = m_aDispRam[bank][col];
            if( inverted ) abyte = ~abyte;
            for( int bit=0; bit<8; bit++ )
            {
                if( abyte & 1 ) rows[bank*8+bit][col] = QChar('1');
                abyte >>= 1;
            }
        }
    return rows;
}

void Pcd8544::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    p->setRenderHint( QPainter::Antialiasing, true );

    // 1. Draw Blue PCB Board
    // Background color: #0f3d70 (dark solder-mask blue)
    QColor pcbColor("#0f3d70");
    p->setBrush( pcbColor );
    p->setPen( QPen( QColor("#08213d"), 1.2 ) );
    p->drawRoundedRect( m_area, 3, 3 );

    // Draw a decorative light blue border track inside PCB
    p->setBrush( Qt::NoBrush );
    p->setPen( QPen( QColor("#1e60a3"), 1.0 ) );
    p->drawRoundedRect( m_area.adjusted( 2.5, 2.5, -2.5, -2.5 ), 2, 2 );

    // Draw vertical trace lines leading from the pin connector (Y: 22 to 28)
    p->setPen( QPen( QColor("#184c82"), 0.8 ) );
    int pinsX[] = { -32, -16, 0, 16, 32 };
    for( int x : pinsX )
    {
        p->drawLine( x, 22, x, 28 );
    }

    // 2. Draw 4 Corner Mounting Holes (with metallic solder pads)
    QPointF mountingHoles[] = {
        QPointF(-47, -47),
        QPointF( 47, -47),
        QPointF(-47,  27),
        QPointF( 47,  27)
    };
    for( const QPointF& pos : mountingHoles )
    {
        // Metallic outer ring
        p->setPen( QPen( QColor("#7d7d7d"), 0.5 ) );
        p->setBrush( QColor("#b0b0b0") );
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
    p->drawRoundedRect( -48, -48, 96, 60, 6, 6 );

    // Draw metal clip/tab slots of the steel frame (four notches)
    p->setPen( Qt::NoPen );
    p->setBrush( QColor("#707478") );
    p->drawRect( -46, -32, 2.5, 5 );
    p->drawRect( -46, -10, 2.5, 5 );
    p->drawRect( 43.5, -32, 2.5, 5 );
    p->drawRect( 43.5, -10, 2.5, 5 );

    // Bezel inner depth border
    p->setPen( QPen( QColor("#a6aaae"), 0.8 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRect( -42.8, -42.8, 85.6, 49.6 );

    // 4. Draw Screen
    QRectF screenRect(-42, -42, 84, 48);
    
    // Define a uniform margin on all sides of the screen
    qreal margin = 4.0;
    QRectF activeRect = screenRect.adjusted(margin, margin, -margin, -margin);

    // Screen colors (soft pale blue-grey backlight)
    QColor screenOffBg("#a0acb8");
    QColor screenOnBg("#b9daf1");
    QColor pixelColor("#101d2c");

    if( m_bPD )          // Power-Down mode
    {
        p->fillRect( screenRect, screenOffBg );
        p->fillRect( activeRect, screenOffBg.darker(110) );
    }
    else if( !m_bD && !m_bE ) // Blank Display mode
    {
        p->fillRect( screenRect, screenOnBg );
        p->fillRect( activeRect, screenOnBg );
    }
    else if( !m_bD &&  m_bE ) // All segments on
    {
        p->fillRect( screenRect, screenOnBg );
        p->fillRect( activeRect, pixelColor );
    }
    else
    {
        p->fillRect( screenRect, screenOnBg );

        // Native 84x48 image + direct pixel writes (was a 3x-oversized QImage
        // with a QPainter::fillRect per lit pixel, rescaled to the same rect).
        // Identical output, far cheaper per repaint; drawImage does the scale.
        QImage img( 84, 48, QImage::Format_RGB32 );
        img.fill( screenOnBg );
        const QRgb fg = pixelColor.rgb();

        for( int row=0; row<6; row++ )
        {
            for( int col=0; col<84; col++ )
            {
                char abyte = m_aDispRam[row][col];
                if( m_bD && m_bE ) abyte = ~abyte; // Display Inverted

                for( int bit=0; bit<8; bit++ )
                {
                    if( abyte & 1 )              // row/bit/col are loop-bounded to the image
                        reinterpret_cast<QRgb*>( img.scanLine( row*8+bit ) )[col] = fg;
                    abyte >>= 1;
                }
            }
        }
        p->drawImage( activeRect, img );
    }

    // Outer shadow/border of screen inside cutout
    p->setPen( QPen( QColor("#1e2e3d"), 1.0 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRect( screenRect );

    Component::paintSelected( p );
}
