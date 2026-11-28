/***************************************************************************
 *   Copyright (C) 2017 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QtMath>

#include "servo.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "circuit.h"
#include "iopin.h"
#include "e-node.h"

#include "doubleprop.h"

#define tr(str) simulideTr("Servo",str)

Component* Servo::construct( QString type, QString id )
{ return new Servo( type, id ); }

LibraryItem* Servo::libraryItem()
{
    return new LibraryItem(
        tr("Servo Motor"),
        "Motors",
        "servo-motor.svg",
        "Servo",
        Servo::construct );
}

Servo::Servo( QString type, QString id )
     : LogicComponent( type, id )
{
    m_graphical = true;
    m_width  = 10;
    m_height = 6;
    m_pos = 90;
    m_speed = 0.2;
    m_minPulse = 1000;
    m_maxPulse = 2000;
    
    init({         // Inputs:
            "IL01 V+",
            "IL03 Gnd",
            "IL05 Sig"
        });

    for( int i=0; i<3;i++ ) m_inpPin[i]->setLabelColor( QColor( 255, 255, 255 ) );

    m_clkPin = m_inpPin[2];         // Input Clock

    setLabelPos(-16,-40, 0);
    setShowId( false );
    initialize();
    m_area = QRect( -40, -40, 96, 80 );

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new DoubProp<Servo>("Speed", tr("Speed "), "_s/60º"
                           , this, &Servo::speed, &Servo::setSpeed ),

        new DoubProp<Servo>("MinPulse", tr("Min. Pulse Width"), "_µs"
                           , this, &Servo::minPulse, &Servo::setMinPulse ),

        new DoubProp<Servo>("MaxPulse", tr("Max. Pulse Width"), "_µs"
                           , this, &Servo::maxPulse, &Servo::setMaxPulse )
    },0} );
    addPropGroup( { tr("Electric"), IoComponent::inputProps(),0 } );
}
Servo::~Servo(){}

void Servo::stamp()
{
    m_targetPos = 90;
    m_pulseStart = 0;
    m_lastUpdate = Simulator::self()->circTime()/1e6;

    if( m_inpPin[0]->isConnected()
     && m_inpPin[1]->isConnected()
     && m_inpPin[2]->isConnected() )
    {
        m_inpPin[0]->changeCallBack( this, true );
        m_inpPin[1]->changeCallBack( this, true );
    }
    LogicComponent::stamp();
}

void Servo::updateStep()
{
    uint64_t step = Simulator::self()->circTime()/1e6;

    if( m_targetPos != m_pos )
    {
        double updateTime = (step - m_lastUpdate)/1e6;
        double maxMove    = updateTime/m_speed*60; // Maximum to move since last update
        double deltaPos   = m_targetPos - m_pos;
        double absDeltaPos = qFabs( deltaPos );

        if( absDeltaPos > maxMove ) deltaPos = absDeltaPos/deltaPos*maxMove; // keep sign of deltaPos
        m_pos += deltaPos;
        // No Circuit::self()->update() here: that full-scene repaint ran every
        // tick while the servo crawls to its target (slow because MCU sim is at
        // ~3% real speed), saturating the main thread for seconds -> the
        // input-change "stall". update() below repaints just the servo, and the
        // widened boundingRect() covers the arm's full rotation sweep.
    }
    m_lastUpdate = step;
    update();
}

void Servo::voltChanged()
{
    updateClock();

    uint64_t time_us = Simulator::self()->circTime()/1e6;
    
    if(!(m_inpPin[0]->getInpState()-m_inpPin[1]->getInpState()))// not power
    {
        m_targetPos = 90;
        m_pulseStart = 0;
    }
    else if( m_clkState == Clock_Rising )
    {
        m_pulseStart = time_us;
    }
    else if( m_clkState == Clock_Falling )
    {
        if( m_pulseStart == 0 ) return;
        
        double steps = time_us - m_pulseStart;
        m_targetPos = (steps-m_minPulse)*180/(m_maxPulse-m_minPulse); // Map 1mS-2mS to 0-180ª

        if     ( m_targetPos>180 ) m_targetPos = 180;
        else if( m_targetPos<0 )   m_targetPos = 0;
        
        m_pulseStart = 0;
}   }

void Servo::setMinPulse( double w )
{
    if( w >= m_maxPulse ) return;
    m_minPulse = w;
}

void Servo::setMaxPulse( double w )
{
    if( w <= m_minPulse ) return;
    m_maxPulse = w;
}

QPainterPath Servo::shape() const
{
    QPainterPath path;
    
    QVector<QPointF> points;
    points << QPointF(-40,-24 )
           << QPointF(-40, 24 )
           << QPointF(  6, 24 )
           << QPointF(  6, 40 )
           << QPointF( 33, 40 )
           << QPointF( 57, 16 )
           << QPointF( 57,-16 )
           << QPointF( 33,-40 )
           << QPointF(  6,-40 )
           << QPointF(  6,-24 )
           << QPointF(-40,-24 );
        
    path.addPolygon( QPolygonF(points) );
    path.closeSubpath();
    return path;
}

void Servo::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    if( m_hidden ) return;

    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    // 2. Draw Blue Mounting Flanges
    QRectF leftFlange( -40, -24, 12, 48 );
    QRectF rightFlange( 28, -24, 12, 48 );
    p->setPen( QPen( QColor(12, 75, 140), 0.8 ) );
    p->setBrush( QColor(20, 100, 180) );
    p->drawRoundedRect( leftFlange, 2.0, 2.0 );
    p->drawRoundedRect( rightFlange, 2.0, 2.0 );

    // Flange holes and cutout
    p->setPen( Qt::NoPen );
    p->setBrush( QColor(12, 70, 130) );
    p->drawEllipse( QPointF(-34, 0), 3.5, 3.5 );
    p->drawEllipse( QPointF(34, 0), 3.5, 3.5 );
    p->drawEllipse( QPointF(-40, 0), 5.0, 5.0 ); // Left ear circular cutout

    // 3. Draw Main Blue Body Case
    QRectF caseRect( -28, -24, 56, 48 );
    QLinearGradient caseGrad( caseRect.topLeft(), caseRect.bottomRight() );
    caseGrad.setColorAt( 0.0, QColor(24, 115, 204) );
    caseGrad.setColorAt( 1.0, QColor(18, 90, 165) );
    p->setPen( QPen( QColor(12, 75, 140), 1.0 ) );
    p->setBrush( caseGrad );
    p->drawRoundedRect( caseRect, 3.0, 3.0 );

    // Draw internal gear silhouettes
    p->setPen( QPen( QColor(255, 255, 255, 30), 0.8, Qt::DashLine ) );
    p->setBrush( Qt::NoBrush );
    p->drawEllipse( QPointF(-6, 0), 14, 14 );
    p->drawEllipse( QPointF(16, 0), 10, 10 );

    // 4. Draw Shaft Housing circular bump
    p->setPen( QPen( QColor(12, 75, 140), 1.2 ) );
    p->setBrush( caseGrad );
    p->drawEllipse( QPointF(16, 0), 15.0, 15.0 );

    // 5. Draw Rotating White Servo Horn
    p->save();
    p->translate( 16, 0 );
    p->rotate( m_pos - 90 );

    QPainterPath hornPath;
    hornPath.moveTo( -28, -3 );
    hornPath.lineTo( -6, -6 );
    hornPath.lineTo( -3, -16 );
    hornPath.arcTo( -3, -19, 6, 6, 180, -180 );
    hornPath.lineTo( 3, -6 );
    hornPath.lineTo( 28, -3 );
    hornPath.arcTo( 25, -3, 6, 6, 90, -180 );
    hornPath.lineTo( 6, 3 );
    hornPath.lineTo( 3, 16 );
    hornPath.arcTo( -3, 13, 6, 6, 0, -180 );
    hornPath.lineTo( -3, 6 );
    hornPath.lineTo( -28, 3 );
    hornPath.arcTo( -31, -3, 6, 6, 270, -180 );
    hornPath.closeSubpath();

    p->setPen( QPen( QColor(170, 170, 175), 0.8 ) );
    p->setBrush( QColor(242, 242, 240) );
    p->drawPath( hornPath );

    // Horn holes
    p->setPen( Qt::NoPen );
    p->setBrush( QColor(120, 120, 125) );
    for( double hX : {-10.0, -14.0, -18.0, -22.0, -26.0, 10.0, 14.0, 18.0, 22.0, 26.0} )
        p->drawEllipse( QPointF(hX, 0), 0.9, 0.9 );
    for( double hY : {-8.0, -12.0, -15.0, 8.0, 12.0, 15.0} )
        p->drawEllipse( QPointF(0, hY), 0.9, 0.9 );

    // Central metal screw
    p->setPen( QPen( QColor(140, 140, 145), 0.8 ) );
    p->setBrush( QColor(210, 210, 215) );
    p->drawEllipse( QPointF(0, 0), 5.0, 5.0 );

    p->setPen( QPen( QColor(160, 160, 165), 0.5 ) );
    p->setBrush( Qt::NoBrush );
    p->drawEllipse( QPointF(0, 0), 3.2, 3.2 );

    p->setPen( QPen( QColor(130, 130, 135), 1.0 ) );
    p->drawLine( -2.5, 0, 2.5, 0 );
    p->drawLine( 0, -2.5, 0, 2.5 );

    p->restore();

    p->restore();

    Component::paintSelected( p );
}
