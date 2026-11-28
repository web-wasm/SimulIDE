/***************************************************************************
 *   Copyright (C) 2026 by Antigravity                                     *
 *                                                                         *
 ***************************************************************************/

#include "acsource.h"
#include "theme.h"
#include "simulator.h"
#include "circuitwidget.h"
#include "itemlibrary.h"
#include "pin.h"
#include "doubleprop.h"
#include <QtMath>
#include <QPainter>
#include <QPainterPath>

#define tr(str) simulideTr("AcSource",str)

Component* AcSource::construct( QString type, QString id )
{ return new AcSource( type, id ); }

LibraryItem* AcSource::libraryItem()
{
    return new LibraryItem(
        tr("AC Voltage Source"),
        "Sources",
        "acsource.svg",
        "AcSource",
        AcSource::construct );
}

AcSource::AcSource( QString type, QString id )
       : Comp2Pin( type, id )
       , eResistor( id )
{
    m_area = QRect( -10, -10, 20, 20 );

    m_volt  = 230.0;     // Default 230 V RMS AC
    m_freq  = 50.0;      // Default 50 Hz
    m_phase = 0.0;       // Default 0º phase
    m_admit = 10.0;      // Default 0.1 Ω internal source resistance
    m_instVolt = 0.0;
    m_connected = false;

    m_ePin[0] = m_pin[0];
    m_ePin[1] = m_pin[1];

    m_pin[0]->setColor( Qt::red );

    setLabelPos(-18,-22, 0 );
    setValLabelPos(-10, 10, 0 ); // x, y, rot

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new DoubProp<AcSource>("Voltage", tr("Voltage (RMS)"), "V"
                             , this, &AcSource::voltage, &AcSource::setVoltage ),

        new DoubProp<AcSource>("Frequency", tr("Frequency"), "Hz"
                             , this, &AcSource::frequency, &AcSource::setFrequency ),

        new DoubProp<AcSource>("Resistance", tr("Internal Resistance"), "Ω"
                             , this, &AcSource::resistance, &AcSource::setResistance ),
    }, 0} );
}

AcSource::~AcSource() {}

void AcSource::stamp()
{
    eResistor::stamp();

    m_connected = m_pin[0]->isConnected() && m_pin[1]->isConnected();

    if( m_connected ){
        m_pin[0]->createCurrent();
        m_pin[1]->createCurrent();
        m_pin[0]->stampCurrent( m_instVolt*m_admit );
        m_pin[1]->stampCurrent(-m_instVolt*m_admit );
    }
}

void AcSource::initialize()
{
    m_connected = m_pin[0]->isConnected() && m_pin[1]->isConnected();
    m_step = AnalogClock::self()->getStep();
    Simulator::self()->addEvent( m_step, this );
}

void AcSource::updateStep()
{
    if( !m_changed ) return;
    m_changed = false;

    if( !m_connected ) return;
    stampAdmit();
}

void AcSource::runEvent()
{
    // Update AC voltage value based on current simulation time
    double time = Simulator::self()->circTime();
    double angle = 2 * M_PI * m_freq * (time / 1e12) + m_phase * M_PI / 180.0;
    m_instVolt = m_volt * qSqrt(2) * qSin(angle);

    if( m_connected ) {
        m_pin[0]->stampCurrent( m_instVolt*m_admit );
        m_pin[1]->stampCurrent(-m_instVolt*m_admit );
    }

    m_step = AnalogClock::self()->getStep();
    Simulator::self()->addEvent( m_step, this );
}

void AcSource::setVoltage( double volt )
{
    if( volt < 0 ) volt = 0;
    m_volt = volt;
    m_changed = true;
}

void AcSource::setFrequency( double freq )
{
    if( freq < 0 ) freq = 0;
    m_freq = freq;
    m_changed = true;
}

void AcSource::setResistance( double resist )
{
    if( resist < 1e-6 ) resist = 1e-6;
    m_admit = 1.0 / resist;
    m_changed = true;
}

void AcSource::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    bool dark = Theme::isDark();

    // 1. Draw Outer Border (Theme-based casing)
    p->setPen( QPen( dark ? QColor(30, 30, 33) : QColor(180, 180, 185), 1.5 ) );

    // 2. Draw circular chassis for AC Source with gradient
    QLinearGradient caseGrad( QPointF(-10, -10), QPointF(10, 10) );
    if( dark ) {
        caseGrad.setColorAt( 0.0, QColor(48, 48, 51) );
        caseGrad.setColorAt( 1.0, QColor(25, 25, 27) );
    } else {
        caseGrad.setColorAt( 0.0, QColor(240, 240, 242) );
        caseGrad.setColorAt( 1.0, QColor(210, 210, 214) );
    }
    p->setBrush( caseGrad );
    p->drawEllipse( -10, -10, 20, 20 );

    // 3. Draw sine wave symbol inside
    QPainterPath sinePath;
    sinePath.moveTo( -6, 0 );
    for( int x = -6; x <= 6; ++x ) {
        double angle = (x + 6) * 2 * M_PI / 12.0;
        sinePath.lineTo( x, -4 * qSin(angle) );
    }

    // Glowing cyan-green for dark theme, premium high-contrast dark teal for light theme
    QColor sineColor = dark ? QColor("#00ffcc") : QColor("#0a626f");
    p->setPen( QPen( sineColor, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin ) );
    p->setBrush( Qt::NoBrush );
    p->drawPath( sinePath );

    p->restore();

    Component::paintSelected( p );
}
