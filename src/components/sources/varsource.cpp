/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QGraphicsProxyWidget>
#include <QDial>
#include <QPainter>
#include <QPolygonF>
#include <QtMath>

#include "varsource.h"
#include "theme.h"
#include "simulator.h"
#include "circuit.h"
#include "custombutton.h"

#include "boolprop.h"

/* Front panel layout, top to bottom:  LED display | knob | output switch
 *
 * The panel was 40 wide, which left the display only ~21 px of glass for the
 * digits. Anything from 10.00 up needs five or six characters and QPainter
 * clips text to the rect it is given, so the last digit was cut off behind the
 * unit. Everything here is sized off the widest reading the display can show.
 */

#define WIDTH  52
#define HEIGHT 84
#define DIAL_SIZE 34
#define BUTT_W 34
#define BUTT_H 13
#define GAP    6       // Breathing room between knob and switch (layout spacing)

// LED display module (bezel)
#define DISP_X (-22.0)
#define DISP_Y (-37.0)
#define DISP_W  44.0
#define DISP_H  16.0

// Knob + switch widget, under the display
#define PROXY_X (-WIDTH/2+2)
#define PROXY_Y (-17)
#define PROXY_H (DIAL_SIZE+GAP+BUTT_H)

VarSource::VarSource( QString type, QString id )
         : Component( type, id )
         , eElement( id )
{
    m_area = QRect( -WIDTH/2, -HEIGHT/2, WIDTH, HEIGHT );

    m_graphical = true;
    m_changed = false;
    m_minValue = 0.0;
    m_outValue = 5.0;

    m_voltw.setSize( DIAL_SIZE );          // Knob sits in a painted recess, keep a margin
    m_voltw.setFixedSize( WIDTH-4, PROXY_H );

    m_proxy = Circuit::self()->addWidget( &m_voltw );
    m_proxy->setParentItem( this );
    m_proxy->setPos( QPoint( PROXY_X, PROXY_Y ) );
    //m_proxy->setFlag(QGraphicsItem::ItemNegativeZStacksBehindParent, true );

    m_button = m_voltw.pushButton;
    m_button->setFixedSize( BUTT_W, BUTT_H );

    setVal( 0 );

    setValLabelPos(-8, 50 , 0 ); // x, y, rot
    setLabelPos(-26,-54, 0 );

    Simulator::self()->addToUpdateList( this );

    QObject::connect( m_button, &CustomButton::clicked, [=](){ onbuttonclicked(); } );
    QObject::connect( m_voltw.dial(), &QDial::valueChanged, [=](int v){ dialChanged(v); } );

    addPropGroup( { "Hidden1", {
        new BoolProp<VarSource>("Running","",""
                               , this, &VarSource::running, &VarSource::setRunning ),
    }, groupHidden} );
}
VarSource::~VarSource() { }

void VarSource::initialize(){ m_changed = true; }

void VarSource::updateButton()
{
    bool checked = m_button->isChecked();

    // Reading shown on the LED display, unit painted apart (smaller).
    // The decimals come off the magnitude, so the digits that matter are the
    // ones kept: truncating a fixed two decimals at five characters turned
    // 1000 V into "1000." and lost the tail of anything past 99.99.
    if( checked )
    {
        double mag = qFabs( m_outValue );
        int decimals = ( mag < 100 ) ? 2 : ( mag < 1000 ) ? 1 : 0;

        m_dispText = QString::number( m_outValue,'f', decimals ).left(6);
    }
    else m_dispText = "----";

    m_button->setText( checked ? "ON" : "OFF" );
    update();
}

void VarSource::onbuttonclicked()
{
    updateButton();
    m_changed = true;
}

void VarSource::dialChanged( int val )
{
    m_outValue = m_minValue+(m_maxValue-m_minValue)*double(val)/1000.0;
    updateButton();
    m_changed = true;
}

void VarSource::setVal( double val )
{
    if     ( val > m_maxValue ) m_maxValue = val;
    else if( val < m_minValue ) m_minValue = val;

    m_voltw.setValue( val*1000/(m_maxValue-m_minValue) );
    m_outValue = val;
    m_changed = true;
    updateButton();
    if( !Simulator::self()->isRunning() ) updateStep();
}

void VarSource::setMaxValue( double v )
{
    if( v < m_minValue ) v = m_minValue+1e-3;
    m_maxValue = v;
    if( m_outValue > v ) m_outValue = v;
    m_voltw.setValue( m_outValue*1000/(m_maxValue-m_minValue) );
    m_changed = true;
}

void VarSource::setMinValue( double v )
{
    if( v > m_maxValue ) v = m_maxValue-1e-3;
    m_minValue = v;
    if( m_outValue < v ) m_outValue = v;
    m_voltw.setValue( m_outValue*1000/(m_maxValue-m_minValue) );
    m_changed = true;
}

void VarSource::setflip()
{
    Component::setflip();
    m_proxy->setPos( QPoint( PROXY_X*m_Hflip, PROXY_Y*m_Vflip ) );
    m_proxy->setTransform( QTransform::fromScale( m_Hflip, m_Vflip ) );
}

bool VarSource::running() { return m_button->isChecked(); }
void VarSource::setRunning( bool r ) { m_button->setChecked( r ); }

void VarSource::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    bool dark = Theme::isDark();
    QRectF body( m_area );

    // ---- Instrument case: vertical gradient + bevel ----
    QLinearGradient caseGrad( body.topLeft(), body.bottomLeft() );
    if( dark ){
        caseGrad.setColorAt( 0.00, QColor( 62, 63, 68 ) );
        caseGrad.setColorAt( 0.06, QColor( 52, 53, 57 ) );
        caseGrad.setColorAt( 0.55, QColor( 40, 41, 44 ) );
        caseGrad.setColorAt( 1.00, QColor( 28, 29, 32 ) );
    }else{
        caseGrad.setColorAt( 0.00, QColor( 253, 253, 254 ) );
        caseGrad.setColorAt( 0.06, QColor( 243, 244, 246 ) );
        caseGrad.setColorAt( 0.55, QColor( 230, 231, 234 ) );
        caseGrad.setColorAt( 1.00, QColor( 208, 210, 215 ) );
    }
    p->setPen( QPen( dark ? QColor(16, 16, 18) : QColor(163, 166, 172), 1.0 ) );
    p->setBrush( caseGrad );
    p->drawRoundedRect( body, 4.0, 4.0 );

    // Top highlight edge, gives the panel some thickness
    p->setBrush( Qt::NoBrush );
    p->setPen( QPen( QColor( 255, 255, 255, dark ? 26 : 190 ), 1.0 ) );
    p->drawLine( QPointF( body.left()+3.5, body.top()+1.2 )
               , QPointF( body.right()-3.5, body.top()+1.2 ) );

    paintDisplay( p );
    paintKnobWell( p );

    // ---- Panel screws ----
    paintScrew( p, QPointF( body.left()+4.5, body.top()+2.8 ), dark );
    paintScrew( p, QPointF( body.right()-4.5, body.top()+2.8 ), dark );
    paintScrew( p, QPointF( body.left()+4.5, body.bottom()-2.8 ), dark );
    paintScrew( p, QPointF( body.right()-4.5, body.bottom()-2.8 ), dark );

    // ---- Output terminal marking, next to the pin ----
    QFont mark("Roboto");
    mark.setPixelSize( 6 );
    mark.setBold( true );
    p->setFont( mark );
    p->setPen( dark ? QColor(190, 80, 70) : QColor(190, 45, 35) );
    p->drawText( QRectF( body.right()-6.0, 16.0*m_Vflip-3.5, 6.0, 7.0 )
               , Qt::AlignCenter, "+" );

    p->restore();
    Component::paintSelected( p );
}

void VarSource::paintScrew( QPainter* p, QPointF c, bool dark )
{
    QRadialGradient g( c+QPointF(-0.5,-0.5), 2.4 );
    if( dark ){
        g.setColorAt( 0.0, QColor(128, 130, 134) );
        g.setColorAt( 1.0, QColor( 58,  59,  62) );
    }else{
        g.setColorAt( 0.0, QColor(238, 239, 242) );
        g.setColorAt( 1.0, QColor(158, 160, 165) );
    }
    p->setPen( QPen( dark ? QColor(22, 22, 24) : QColor(150, 152, 157), 0.6 ) );
    p->setBrush( g );
    p->drawEllipse( c, 1.5, 1.5 );

    p->setPen( QPen( dark ? QColor(28, 28, 30) : QColor(130, 132, 137), 0.7 ) ); // Slot
    p->drawLine( c+QPointF(-0.9,-0.5), c+QPointF( 0.9, 0.5) );
}

void VarSource::paintKnobWell( QPainter* p )
{
    // Recess the knob sits in: it is 2 px wider than the widget, so only the
    // rim shows around the knob itself.
    QPointF c( 0, (PROXY_Y+DIAL_SIZE/2.0)*m_Vflip );
    double  r = DIAL_SIZE/2.0+2.0;

    bool dark = Theme::isDark();
    QRadialGradient well( c+QPointF(0,-1.0), r );
    if( dark ){
        well.setColorAt( 0.0, QColor(20, 20, 22) );
        well.setColorAt( 1.0, QColor(52, 53, 57) );
    }else{
        well.setColorAt( 0.0, QColor(178, 180, 186) );
        well.setColorAt( 1.0, QColor(240, 241, 244) );
    }
    p->setPen( QPen( dark ? QColor(18, 18, 20) : QColor(170, 172, 178), 0.8 ) );
    p->setBrush( well );
    p->drawEllipse( c, r, r );

    p->setBrush( Qt::NoBrush ); // Light catching the lower rim
    p->setPen( QPen( QColor(255, 255, 255, dark ? 22 : 170), 0.8 ) );
    p->drawArc( QRectF( c.x()-r+0.6, c.y()-r+0.6, 2*r-1.2, 2*r-1.2 ), 200*16, 140*16 );
}

void VarSource::paintDisplay( QPainter* p )
{
    // Red LED panel meter: black glass, red digits. Same look in both themes,
    // it is the hardware itself, not part of the app chrome.
    double y = ( m_Vflip > 0 ) ? DISP_Y : -DISP_Y-DISP_H; // Keep it out of the knob
    QRectF bezel( DISP_X, y, DISP_W, DISP_H );
    QRectF glass = bezel.adjusted( 1.6, 1.6, -1.6, -1.6 );

    // Component::setflip mirrors the whole item, which would print the reading
    // backwards on a flipped source. Undo the mirror about the module's own
    // centre: the bezel keeps the place on the panel the y above put it in, and
    // the digits stay the right way round.
    p->save();
    if( m_Hflip < 0 || m_Vflip < 0 )
    {
        QPointF c = bezel.center();
        p->translate( c );
        p->scale( m_Hflip, m_Vflip );
        p->translate( -c );
    }

    QLinearGradient bezGrad( bezel.topLeft(), bezel.bottomLeft() ); // Molded black bezel
    bezGrad.setColorAt( 0.0, QColor(44, 44, 47) );
    bezGrad.setColorAt( 0.5, QColor(24, 24, 26) );
    bezGrad.setColorAt( 1.0, QColor(12, 12, 14) );
    p->setPen( QPen( QColor(6, 6, 8), 1.0 ) );
    p->setBrush( bezGrad );
    p->drawRoundedRect( bezel, 2.5, 2.5 );

    p->setPen( QPen( QColor(255, 255, 255, 24), 0.8 ) );
    p->setBrush( Qt::NoBrush );
    p->drawLine( bezel.topLeft()+QPointF(2.0,0.8), bezel.topRight()+QPointF(-2.0,0.8) );

    p->setPen( QPen( QColor(0, 0, 0), 0.8 ) );                     // Glass
    p->setBrush( QColor(9, 7, 7) );
    p->drawRoundedRect( glass, 1.2, 1.2 );

    QLinearGradient inner( glass.topLeft(), QPointF( glass.left(), glass.top()+5 ) );
    inner.setColorAt( 0.0, QColor(0, 0, 0, 150) );                 // Inner shadow
    inner.setColorAt( 1.0, QColor(0, 0, 0, 0) );
    p->setPen( Qt::NoPen );
    p->setBrush( inner );
    p->drawRoundedRect( glass, 1.2, 1.2 );

    QFont font("Roboto");
    font.setPixelSize( 10 );
    font.setBold( true );
    font.setLetterSpacing( QFont::PercentageSpacing, 94 );
    p->setFont( font );

    QRectF digits = glass.adjusted( 2.0, 0.0, -7.0, 0.0 ); // Right side reserved for the unit

    QString ghost = m_dispText;                    // Unlit segments, as in a real
    for( QChar& c : ghost )                        // LED display. Same metrics as
        if( c.isDigit() ) c = '8';                 // the reading, so it lines up.
    p->setPen( QColor( 255, 40, 25, 26 ) );
    p->drawText( digits, Qt::AlignCenter, ghost );

    p->setPen( QColor( 255, 40, 25, 45 ) );        // Halo of the lit segments
    for( double d : { -0.7, 0.7 } ){
        p->drawText( digits.translated( d, 0 ), Qt::AlignCenter, m_dispText );
        p->drawText( digits.translated( 0, d ), Qt::AlignCenter, m_dispText );
    }
    p->setPen( QColor( 255, 62, 44 ) );             // Lit segments
    p->drawText( digits, Qt::AlignCenter, m_dispText );

    QFont unitFont("Roboto");                       // Small unit, as in panel meters
    unitFont.setPixelSize( 5.5 );
    unitFont.setBold( true );
    p->setFont( unitFont );
    p->setPen( QColor( 235, 60, 40 ) );
    p->drawText( QRectF( glass.right()-6.0, glass.bottom()-6.5, 5.5, 6.0 )
               , Qt::AlignCenter, m_unit );

    // Glass reflection: a band across the upper left corner only
    QPolygonF sheen;
    sheen << glass.topLeft() << glass.topLeft()+QPointF( glass.width()*0.55, 0 )
          << glass.bottomLeft()+QPointF( glass.width()*0.16, 0 ) << glass.bottomLeft();
    QLinearGradient shGrad( glass.topLeft(), glass.bottomLeft() );
    shGrad.setColorAt( 0.0, QColor(255, 255, 255, 20) );
    shGrad.setColorAt( 1.0, QColor(255, 255, 255, 4) );
    p->setPen( Qt::NoPen );
    p->setBrush( shGrad );
    p->setClipRect( glass );
    p->drawPolygon( sheen );
    p->setClipping( false );

    p->restore();
}
