/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QtMath>
#include <QFont>
#include <QPainter>

#include "meter.h"
#include "theme.h"
#include "simulator.h"
#include "iopin.h"
#include "label.h"
#include "utils.h"

#include "boolprop.h"

Meter::Meter( QString type, QString id )
     : Component( type, id )
     , eResistor( id )
     , m_display( this )
{
    // m_area = QRectF( -24, -24, 50, 32 ); // Commented: original narrower bounding area.
    m_area = QRectF( -32, -24, 66, 32 ); // Expanded to 66px width to fit display text on a single line.
    m_graphical = true;
    m_switchPins = false;
    m_dispValue = 0;   // Uninitialized here made the first reading compare against garbage

    // m_pin.resize( 3 ); // Commented: original resize that included the right-side output pin.
    m_pin.resize( 2 ); // Resized to 2 to remove the unnecessary right-side pin.
    m_ePin[0] = m_pin[0] = new Pin( 270, QPoint(-8, 16), id+"-lPin", 0, this);
    m_pin[0]->setColor( Qt::red );

    m_ePin[1] = m_pin[1] = new Pin( 270, QPoint(8, 16), id+"-rPin", 1, this);

    // Commented: The right-side output pin (IoPin) is unnecessary and has been removed.
    // m_pin[2] = m_outPin = new IoPin( 0, QPoint(32,-8), id+"-outnod", 0, this, source );
    // m_outPin->setOutHighV( 0 );
    // m_outPin->setOutState( true );
    m_outPin = nullptr;

    // m_idLabel->setPos(-12,-24); // Commented: original positions for narrower body.
    // setLabelPos(-24,-40, 0);
    m_idLabel->setPos(-16,-24); // Adjusted positions for the expanded 64px width body.
    setLabelPos(-32,-40, 0);

    QFont font("Roboto", 9, QFont::Bold );
    font.setPixelSize( 11.5 );
    m_display.setFont( font );
    m_display.setBrush( QColor(0, 220, 255) ); // Glowing cyan LCD text
    m_display.setPos( -16, -14.5 );
    m_display.setVisible( true );

    Simulator::self()->addToUpdateList( this );
}
Meter::~Meter(){}

bool Meter::propNotFound( QString prop, QString val )
{
    if( prop =="SwitchPins" )       // Old: TODELETE
    {
        if( val == "true" ) { m_Hflip = -1; setflip(); }
        return true;
    }
    return false;
}

void Meter::updateStep()
{
    QString sign = " ";
    QString mult = " ";
    int decimals = 3;
    double value = qFabs(m_dispValue);

    if( value < 1e-9 || value < m_dispFloor ) value = 0;
    else{
        value *= 1e12;
        if( m_dispValue < 0 ) sign = "-";
        valToUnit( value, mult, decimals )
    }
    QString text;
    if( value > 999 )
    {
        text = " ----";
        m_crashed = true;
    }
    // m_display.setText( sign+QString::number( value,'f', decimals ).left(5)+"\n"+mult+m_unit ); // Commented: original format split over two lines.
    else text = sign+QString::number( value,'f', decimals ).left(5)+mult+m_unit; // Display value and unit on a single line.

    if( text != m_lastDispText ) // Unchanged reading: skip text relayout + item repaint
    {
        m_lastDispText = text;
        m_display.setText( text );
        centerText();
    }

    // Commented: original direct calls to the removed right-side pin.
    // m_outPin->setOutHighV( m_dispValue );
    // m_outPin->setOutState( true );
    if( m_outPin )
    {
        m_outPin->setOutHighV( m_dispValue );
        m_outPin->setOutState( true );
    }
}

void Meter::setSwitchPins( bool s )
{
    if( s == m_switchPins ) return;
    m_switchPins = s;

    qreal x0 = s ? 8 :-8;
    qreal x1 = s ?-8 : 8;

    m_pin[0]->setX( x0 );
    m_pin[1]->setX( x1 );

    m_pin[0]->isMoved();
    m_pin[1]->isMoved();
}

void Meter::setflip()
{
    Component::setflip();

    // int xlabelpos = -22*m_Hflip; // Commented: original coordinate multiplier for narrower body.
    // int xlabelpos = -30*m_Hflip; // Commented: static alignment position.
    // int ylabelpos = -22*m_Vflip;
    // if( m_Vflip < 0 ) ylabelpos -= 16;
    // m_display.setPos( xlabelpos, ylabelpos );
    centerText();

    m_display.setTransform( QTransform::fromScale( m_Hflip, m_Vflip ) );
}

void Meter::centerText()
{
    qreal w = m_display.boundingRect().width();
    int xlabelpos = -w/2 * m_Hflip;
    int ylabelpos = -13.0 * m_Vflip;
    if( m_Vflip < 0 ) ylabelpos -= 10.0;
    m_display.setPos( xlabelpos, ylabelpos );
}

void Meter::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    bool dark = Theme::isDark();
    m_display.setBrush( dark ? QColor(0, 220, 255) : QColor(30, 35, 32) );

    // 1. Draw Outer Bezel Frame (Theme-based casing)
    p->setPen( QPen( dark ? QColor(30, 30, 33) : QColor(180, 180, 185), 1.0 ) );
    QLinearGradient caseGrad( QPointF(-32.0, -24.0), QPointF(32.0, 8.0) );
    if( dark ) {
        caseGrad.setColorAt( 0.0, QColor(48, 48, 51) );
        caseGrad.setColorAt( 1.0, QColor(25, 25, 27) );
    } else {
        caseGrad.setColorAt( 0.0, QColor(240, 240, 242) );
        caseGrad.setColorAt( 1.0, QColor(210, 210, 214) );
    }
    p->setBrush( caseGrad );
    p->drawRoundedRect( QRectF(-32.0, -24.0, 64.0, 32.0), 3.0, 3.0 );

    // Accent inner groove
    p->setPen( QPen( dark ? QColor(60, 62, 65) : QColor(220, 222, 225), 0.8 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRoundedRect( QRectF(-30.0, -22.0, 60.0, 28.0), 2.0, 2.0 );

    // 2. Draw Digital Screen Area (Slate black / classic green LCD)
    p->setPen( QPen( dark ? QColor(15, 16, 18) : QColor(160, 165, 170), 1.0 ) );
    p->setBrush( dark ? QColor(10, 16, 18) : QColor(218, 224, 214) );
    p->drawRoundedRect( QRectF(-26.0, -18.0, 52.0, 20.0), 1.5, 1.5 );

    // Screen sheen reflection (diagonal glassy line)
    QLinearGradient sheen( QPointF(-26.0, -18.0), QPointF(26.0, 2.0) );
    sheen.setColorAt( 0.0, QColor(255, 255, 255, dark ? 25 : 15) );
    sheen.setColorAt( 0.4, QColor(255, 255, 255, dark ? 5 : 2) );
    sheen.setColorAt( 1.0, QColor(255, 255, 255, 0) );
    p->setPen( Qt::NoPen );
    p->setBrush( sheen );
    p->drawRoundedRect( QRectF(-26.0, -18.0, 52.0, 20.0), 1.5, 1.5 );

    // 3. Mode annunciator in the top-left of the screen, above the value
    QString mode = annunciator();
    if( !mode.isEmpty() )
    {
        p->setPen( dark ? QColor(0, 150, 175) : QColor(90, 100, 95) );
        QFont modeFont( "Roboto" );
        modeFont.setPixelSize( 5.0 );
        modeFont.setBold( true );
        p->setFont( modeFont );
        p->drawText( QRectF(-24.0, -17.5, 12.0, 6.0), Qt::AlignLeft|Qt::AlignVCenter, mode );
    }

    // 4. Draw small terminal labels (+ and -) at the bottom near the pins
    p->setPen( dark ? QColor(120, 125, 130) : QColor(60, 65, 70) );
    QFont labelFont( "Roboto" );
    labelFont.setPixelSize( 4.5 );
    labelFont.setBold( true );
    p->setFont( labelFont );
    p->drawText( QRectF(-12.0, 3.5, 8.0, 6.0), Qt::AlignCenter, "+" );
    p->drawText( QRectF(4.0, 3.5, 8.0, 6.0), Qt::AlignCenter, "-" );

    p->restore();
    Component::paintSelected( p );
}
