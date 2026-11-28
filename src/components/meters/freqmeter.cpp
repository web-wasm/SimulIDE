/***************************************************************************
 *   Copyright (C) 2019 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QFont>

#include "freqmeter.h"
#include "theme.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "pin.h"
#include "label.h"

#include "doubleprop.h"

#define tr(str) simulideTr("FreqMeter",str)

Component* FreqMeter::construct( QString type, QString id )
{ return new FreqMeter( type, id ); }

LibraryItem* FreqMeter::libraryItem()
{
    return new LibraryItem(
        tr("Frequency Meter"),
        "Meters",
        "frequence-meter.svg",
        "FreqMeter,Frequencimeter",
        FreqMeter::construct);
}

FreqMeter::FreqMeter( QString type, QString id )
         : Component( type, id )
         , eElement( id )
         , m_display( this )
{
    m_area = QRectF( -32, -10, 85, 20 );
    m_color = Qt::black;
    m_graphical = true;

    m_ePin.resize( 1 );
    m_pin.resize( 1 );
    m_ePin[0] = m_pin[0] = new Pin( 180, QPoint(-40, 0), id+"-lPin", 0, this);
    
    m_idLabel->setPos(-12,-24);
    setLabelPos(-32,-24, 0);

    QFont font("Roboto", 8, QFont::Bold );
    font.setPixelSize( 10.5 );
    m_display.setFont( font );
    m_display.setBrush( QColor(0, 220, 255) ); // Glowing cyan LCD text
    m_display.setPos( -30, -5.0 );
    m_display.setVisible( true );

    m_filter   = 0.1;

    Simulator::self()->addToUpdateList( this );

    FreqMeter::initialize();

    addPropGroup( { tr("Main"), {
new DoubProp<FreqMeter>("Filter", tr("Filter"), "V"
                       , this, &FreqMeter::filter, &FreqMeter::setFilter ),
    },0 } );
}
FreqMeter::~FreqMeter(){}

void FreqMeter::initialize()
{
    m_rising  = false;
    m_falling = false;

    m_lastData = 0;
    m_freq     = 0;
    m_numMax   = 0;
    m_lastMax  = 0;
    m_totalP   = 0;
    m_period   = 0;
    
    m_display.setText( "0 Hz" );
    centerText();
}

void FreqMeter::stamp()          // Called at Simulation Start
{
    m_ePin[0]->changeCallBack( this );
}

void FreqMeter::updateStep()
{
    double freq = m_freq;
    if( m_period > 0 )  // We have a wave
    {
        uint64_t simTime = Simulator::self()->circTime();
        uint64_t psPF  = Simulator::self()->psPerFrame();
        uint64_t lost = m_period*2;
        if( lost < psPF*2 ) lost = psPF*2;

        if( simTime-m_lastMax > lost ) // Wave lost
        {
            freq = 0;
            m_period = 0;
            m_totalP = 0;
            m_numMax = 0;
        }
        else if( m_numMax > 1 )
        {
            freq = 1e12/((double)m_totalP/(double)(m_numMax-1));
            m_totalP = 0;
            m_numMax = 0;
    }   }
    if( m_freq != freq )
    {
        m_freq = freq;

        int Fdecs = 1;
        QString unit = "  Hz";

        if( freq > 999 )
        {
            freq /= 1e3; unit = " kHz";
            if( freq > 999 ) {
                freq /= 1e3; unit = " MHz";
                if( freq > 999 ) {
                    freq /= 1e3; unit = " GHz";
        }   }   }
        if     ( freq < 10 )   Fdecs = 4;
        else if( freq < 100 )  Fdecs = 3;
        else if( freq < 1000 ) Fdecs = 2;
        m_display.setText(QString::number( freq, 'f', Fdecs )+unit );
        centerText();
}   }

void FreqMeter::voltChanged()
{
    uint64_t simTime = Simulator::self()->circTime();
    double data = m_ePin[0]->getVoltage();
    double delta = data-m_lastData;
    
    if( delta > m_filter )                         // Rising
    {
        if( m_falling && !m_rising ) m_falling = false; // Min Found

        m_rising = true;
        m_lastData = data;
    }
    else if( delta < -m_filter )                  // Falling
    {
        if( m_rising && !m_falling )                        // Max Found
        {
            if( m_numMax > 0 )
            {
                m_period = simTime-m_lastMax;
                m_totalP += m_period;
            }
            m_lastMax = simTime;
            m_numMax++;
            m_rising = false;
        }
        m_falling = true;
        m_lastData = data;
}   }

void FreqMeter::setflip()
{
    Component::setflip();
    // int xlabelpos = (m_Hflip == 1) ? -30 : 51; // Commented: original static horizontal flip coordinates.
    // int ylabelpos = -6*m_Vflip;
    // m_display.setPos( xlabelpos, ylabelpos );
    centerText();

    m_display.setTransform( QTransform::fromScale( m_Hflip, m_Vflip ) );
}

void FreqMeter::centerText()
{
    qreal w = m_display.boundingRect().width();
    qreal xlabelpos = 10.5 - (w / 2.0) * m_Hflip; // Center text around body center X=10.5
    qreal ylabelpos = -5.0 * m_Vflip;
    m_display.setPos( xlabelpos, ylabelpos );
}

void FreqMeter::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    bool dark = Theme::isDark();
    m_display.setBrush( dark ? QColor(0, 220, 255) : QColor(30, 35, 32) );

    // 1. Draw Outer Bezel Frame (Theme-based casing)
    p->setPen( QPen( dark ? QColor(30, 30, 33) : QColor(180, 180, 185), 1.0 ) );
    QLinearGradient caseGrad( QPointF(-32.0, -10.0), QPointF(53.0, 10.0) );
    if( dark ) {
        caseGrad.setColorAt( 0.0, QColor(48, 48, 51) );
        caseGrad.setColorAt( 1.0, QColor(25, 25, 27) );
    } else {
        caseGrad.setColorAt( 0.0, QColor(240, 240, 242) );
        caseGrad.setColorAt( 1.0, QColor(210, 210, 214) );
    }
    p->setBrush( caseGrad );
    p->drawRoundedRect( QRectF(-32.0, -10.0, 85.0, 20.0), 2.5, 2.5 );

    // Accent inner groove
    p->setPen( QPen( dark ? QColor(60, 62, 65) : QColor(220, 222, 225), 0.8 ) );
    p->setBrush( Qt::NoBrush );
    p->drawRoundedRect( QRectF(-30.0, -8.0, 81.0, 16.0), 1.5, 1.5 );

    // 2. Draw Digital Screen Area (Slate black / classic green LCD)
    p->setPen( QPen( dark ? QColor(15, 16, 18) : QColor(160, 165, 170), 1.0 ) );
    p->setBrush( dark ? QColor(10, 16, 18) : QColor(218, 224, 214) );
    p->drawRoundedRect( QRectF(-26.0, -6.0, 73.0, 12.0), 1.5, 1.5 );

    // Screen sheen reflection (diagonal glassy line)
    QLinearGradient sheen( QPointF(-26.0, -6.0), QPointF(47.0, 6.0) );
    sheen.setColorAt( 0.0, QColor(255, 255, 255, dark ? 20 : 12) );
    sheen.setColorAt( 0.4, QColor(255, 255, 255, dark ? 5 : 2) );
    sheen.setColorAt( 1.0, QColor(255, 255, 255, 0) );
    p->setPen( Qt::NoPen );
    p->setBrush( sheen );
    p->drawRoundedRect( QRectF(-26.0, -6.0, 73.0, 12.0), 1.5, 1.5 );

    p->restore();
    Component::paintSelected( p );
}
