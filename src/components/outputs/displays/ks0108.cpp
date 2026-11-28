/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <QPainter>
#include <math.h>

#include "ks0108.h"
#include "itemlibrary.h"
#include "connector.h"
#include "simulator.h"

#include "boolprop.h"

#define tr(str) simulideTr("Ks0108",str)

Component* Ks0108::construct( QString type, QString id )
{ return new Ks0108( type, id ); }

LibraryItem* Ks0108::libraryItem()
{
    return new LibraryItem(
        "KS0108",
        "Displays",
        "ks0108.png",
        "Ks0108",
        Ks0108::construct );
}

Ks0108::Ks0108( QString type, QString id )
      : Component( type, id )
      , eElement( (id+"-eElement") )
      , m_pinRst( 270, QPoint(-56, 56), id+"-PinRst" , 0, this )
      , m_pinCs2( 270, QPoint(-48, 56), id+"-PinCs2" , 0, this )
      , m_pinCs1( 270, QPoint(-40, 56), id+"-PinCs1" , 0, this )
      , m_pinEn ( 270, QPoint( 32, 56), id+"-PinEn"  , 0, this )
      , m_pinRW ( 270, QPoint( 40, 56), id+"-PinRW"  , 0, this )
      , m_pinDC ( 270, QPoint( 48, 56), id+"-PinDC"  , 0, this )
{
    m_area = QRectF( -74, -52, 148, 100 );
    m_graphical = true;
    m_csActLow = false;
    
    m_pinRst.setLabelText( "RST" );
    m_pinCs1.setLabelText( "CS1" );
    m_pinCs2.setLabelText( "CS2" );
    m_pinDC.setLabelText(  "RS" );
    m_pinRW.setLabelText(  "RW" );
    m_pinEn.setLabelText(  "En" );
    
    m_dataPin.resize( 8 );
    m_pin.resize( 14 );
    
    int pinY = 56;
    for( int i=0; i<8; i++ )
    {
        QString pinId = id+"-dataPin"+QString::number(i);
        m_dataPin[i] = new IoPin( 270, QPoint(-32+(7-i)*8, pinY), pinId , 0, this, input );
        m_dataPin[i]->setLabelText( "D"+QString::number(i) );
        m_dataPin[i]->setOutHighV( 5 );
        m_pin[i] = m_dataPin[i];
    }
    m_pin[8]  = &m_pinRst;
    m_pin[9]  = &m_pinCs2;
    m_pin[10] = &m_pinCs1;
    m_pin[11] = &m_pinEn;
    m_pin[12] = &m_pinRW;
    m_pin[13] = &m_pinDC;

    Simulator::self()->addToUpdateList( this );
    
    setLabelPos( -32,-68, 0);
    setShowId( false );
    
    Ks0108::initialize();

    addPropGroup( { tr("Main"), {
        new BoolProp<Ks0108>("CS_Active_Low", tr("CS Active Low"), ""
                            , this, &Ks0108::csActLow, &Ks0108::setCsActLow )
    }, groupNoCopy} );
}
Ks0108::~Ks0108()
{
}

void Ks0108::initialize()
{
    clearDDRAM();
    reset() ;
    updateStep();
}

void Ks0108::stamp()
{
    m_pinEn.changeCallBack( this ); // Register for Scl changes callback
    m_pinRst.changeCallBack( this ); // Register for Rst changes callback
}

void Ks0108::updateStep()
{
    // Repaint only when the visible state changed (paint re-renders the
    // whole panel), not unconditionally every GUI tick.
    if( m_dispDirty )
    {
        m_dispDirty = false;
        update();
    }
}

void Ks0108::voltChanged()                 // Called when En Pin changes 
{
    if( m_pinRst.getVoltage()<2.5 ) reset();            // Reset Pin is Low
    else                         m_reset = false;
    
    bool Write = ( m_pinRW.getVoltage()<2.5 );             // Read or Write
    if( m_Write != Write )               // Set Read or Write Impedances
    {
        m_Write = Write;
        for( int i=0; i<8; i++ ) 
        {
            if( Write ) m_dataPin[i]->setPinMode( input );
            else        m_dataPin[i]->setPinMode( output );
    }   }
    bool Scl = (m_pinEn.getVoltage()>2.5);
    
    if    ( Scl && !m_lastScl ){           // This is a clock Rising Edge
        m_lastScl = true;  
        if( Write ) return;                  // Only Read in Rising Edge
    }
    else if( !Scl && m_lastScl ){         // This is a clock Falling edge
        m_lastScl = false;  
        if( !Write ) return;               // Only Write in Falling Edge
    }else{
        m_lastScl = Scl;
        return;
    }
    m_input = 0;
    if( Write ){
        for( int pin=0; pin<8; pin++ )                     // Read input
        {
            if( m_dataPin[pin]->getVoltage()>2.5 )  m_input += pow( 2, pin );
    }   }
    m_Cs1 =  (m_pinCs1.getVoltage()>2.5);               // Half 1 selected?
    m_Cs2 =  (m_pinCs2.getVoltage()>2.5);               // Half 2 selected?
    if( !m_Cs1 & !m_Cs2 ) m_Cs2 = true;
    
    if( m_csActLow ) {
        m_Cs1 = !m_Cs1;
        m_Cs2 = !m_Cs2;
    }
    
    if( (m_pinDC.getVoltage()>2.5)               )                  // Data
    {
        if( m_reset ) return;            // Can't write data while Reset
        if( Write ) writeData( m_input );                  // Write Data
        else        ReadData();                             // Read Data
    }
    else{                                                     // Command
        if( Write ) proccessCommand( m_input );          // Write Command
        else        ReadStatus();                          // Read Status
}   }

void Ks0108::ReadData()
{
    int data = 0;
    if( m_Cs1 ) data = m_aDispRam[m_addrX1][m_addrY1];
    if( m_Cs2 ) data = m_aDispRam[m_addrX2][m_addrY2+64];

    for( int i=0; i<8; i++ )
    {
        m_dataPin[i]->scheduleState( (data & 1)==1, 0 );
        data >>= 1;
}   }

void Ks0108::ReadStatus()
{
    for( int i=0; i<8; i++ ) 
    {
        bool out = false;
        if     ( i == 4 ) out = m_reset;
        else if( i == 5 ) out = !m_dispOn;
        m_dataPin[i]->scheduleState( out, 0 );
}   }

void Ks0108::writeData( int data )
{
    if( m_Cs1 ) m_aDispRam[m_addrX1][m_addrY1]    = data;  // Write Half 1
    if( m_Cs2 ) m_aDispRam[m_addrX2][m_addrY2+64] = data;  // Write Half 2
    m_dispDirty = true;
    incrementPointer();
}

void Ks0108::proccessCommand( int command )
{
    //qDebug() << "Ks0108::proccessCommand: " << command;
    if( command<62 )  {                           return; }             // Not Valid
    m_dispDirty = true; // valid commands change on/off, addressing or start line
    if( command<64 )  { dispOn( command & 1 )   ; return; } //0011111.  // Display On/Off internal status &Ram not affected
    if( command<128 ) { setYaddr( command & 63 ); return; } //01......  // Set Y address
    if( command<184 ) {                           return; }             // Not Valid
    if( command<192 ) { setXaddr( command & 7 );  return; } //10111...  // Set X address     
    else              { startLin( command & 63 ); return; } //11......  // Set Display Start Line
}
void Ks0108::dispOn( int state ) { m_dispOn = (state > 0); }

void Ks0108::setYaddr( int addr )
{
    if( m_Cs1 ) m_addrY1  = addr ;
    if( m_Cs2 ) m_addrY2  = addr ;
}

void Ks0108::setXaddr( int addr )
{
    if( m_Cs1 ) m_addrX1  = addr ;
    if( m_Cs2 ) m_addrX2  = addr ;
}

void Ks0108::clearDDRAM()
{
    for(int row=0;row<8;row++)
        for( int col=0;col<128;col++ )
            m_aDispRam[row][col] = 0;
    m_dispDirty = true;
}

void Ks0108::incrementPointer() 
{
    if( m_Cs1 ){
        m_addrY1++;
        if( m_addrY1 > 63 )m_addrY1 = 0;
    }
    if( m_Cs2 ){
        m_addrY2++;
        if( m_addrY2 > 63 )m_addrY2 = 0;
}   }

void Ks0108::reset()
{
    m_dispDirty = true;
    m_addrX1  = 0;
    m_addrY1  = 0;
    m_addrX2  = 0;
    m_addrY2  = 0;
    m_startLin = 0;
    m_dispOn = false;
    m_reset  = true;
}

QStringList Ks0108::screenPixels()
{
    // 8 pages of 128 columns, each byte holding 8 vertically-stacked pixels
    // with bit 0 topmost — the same walk paint() does to build its QImage.
    QStringList rows;
    for( int y=0; y<64; y++ ) rows.append( QString( 128, '0' ) );

    if( !m_dispOn ) return rows;   // blanked: RAM keeps its contents, glass is dark

    for( int page=0; page<8; page++ )
        for( int col=0; col<128; col++ )
        {
            unsigned char abyte = m_aDispRam[page][col];
            for( int bit=0; bit<8; bit++ )
            {
                if( abyte & 1 ) rows[page*8+bit][col] = QChar('1');
                abyte >>= 1;
            }
        }
    return rows;
}

void Ks0108::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    p->setRenderHint( QPainter::Antialiasing, true );

    // 1. Draw Green PCB Board
    // Background color: #0b5e28 (dark solder-mask green)
    QColor pcbColor("#0b5e28");
    p->setBrush( pcbColor );
    p->setPen( QPen( QColor("#053315"), 1.2 ) );
    p->drawRoundedRect( m_area, 3, 3 );

    // Draw a decorative light green border track inside PCB
    p->setBrush( Qt::NoBrush );
    p->setPen( QPen( QColor("#168a3f"), 1.0 ) );
    p->drawRoundedRect( m_area.adjusted( 2.5, 2.5, -2.5, -2.5 ), 2, 2 );

    // Draw vertical trace lines leading from the pin solder pads (Y: 34 to 38)
    p->setPen( QPen( QColor("#117a37"), 0.8 ) );
    int pinsX[] = { -56, -48, -40, -32, -24, -16, -8, 0, 8, 16, 24, 32, 40, 48 };
    for( int x : pinsX )
    {
        p->drawLine( x, 34, x, 38 );
    }

    // 2. Draw 4 Corner Mounting Holes (with metallic solder pads)
    QPointF mountingHoles[] = {
        QPointF(-69, -47),
        QPointF( 69, -47),
        QPointF(-69,  43),
        QPointF( 69,  43)
    };
    for( const QPointF& pos : mountingHoles )
    {
        // Metallic outer ring
        p->setPen( QPen( QColor("#7d7d7d"), 0.5 ) );
        p->setBrush( QColor("#b0b0b0") );
        p->drawEllipse( pos, 4.0, 4.0 );

        // Inner hole
        p->setPen( Qt::NoPen );
        p->setBrush( QColor("#1f1f1f") );
        p->drawEllipse( pos, 2.0, 2.0 );
    }


    // 4. Draw Black Bezel Frame
    // Color: #1f1f1f (matte black metal frame)
    p->setPen( QPen( QColor("#0d0d0d"), 1.2 ) );
    p->setBrush( QColor("#1f1f1f") );
    p->drawRoundedRect( -70, -48, 140, 76, 5, 5 );

    // Draw some structural notches/indentations in the bezel (like the real metal casing)
    // Left notches
    p->setPen( Qt::NoPen );
    p->setBrush( QColor("#0d0d0d") );
    p->drawRect( -68, -22, 2, 5 );
    p->drawRect( -68, 2, 2, 5 );
    // Right notches
    p->drawRect( 66, -22, 2, 5 );
    p->drawRect( 66, 2, 2, 5 );

    // Bezel inner bezel/depth border
    p->setPen( QPen( QColor("#333333"), 0.8 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRect( -64.8, -42.8, 129.6, 65.6 );

    // 5. Draw Screen
    QRectF screenRect(-64, -42, 128, 64);
    
    // Define a uniform margin on all sides of the screen
    qreal margin = 5.0;
    QRectF activeRect = screenRect.adjusted(margin, margin, -margin, -margin);

    if( !m_dispOn )
    {
        // Display Off - uniform dull LCD olive green: #708c40
        p->fillRect( screenRect, QColor("#708c40") );
    }
    else
    {
        // Display On - uniform bright yellow-green backlight: #93c93e
        QColor screenBg("#93c93e");
        QColor pixelColor("#0f2105"); // dark LCD pixel green-black

        p->fillRect( screenRect, screenBg );

        // Native 128x64 image + direct pixel writes (was a 3x-oversized QImage
        // with a QPainter::fillRect per lit pixel, rescaled to the same rect).
        // Identical output, far cheaper per repaint; drawImage does the scale.
        QImage img( 128, 64, QImage::Format_RGB32 );
        img.fill( screenBg );
        const QRgb fg = pixelColor.rgb();

        for( int row=0; row<8; row++ )
        {
            for( int col=0; col<128; col++ )
            {
                char abyte = m_aDispRam[row][col];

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
    p->setPen( QPen( QColor("#122105"), 1.0 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRect( screenRect );

    Component::paintSelected( p );
}
