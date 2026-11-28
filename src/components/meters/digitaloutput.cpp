/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>

#include "digitaloutput.h"
#include "connector.h"
#include "connectorline.h"
#include "circuit.h"
#include "simulator.h"
#include "itemlibrary.h"
#include "iopin.h"

#include "doubleprop.h"

#define tr(str) simulideTr("DigitalOutput",str)

Component* DigitalOutput::construct( QString type, QString id )
{ return new DigitalOutput( type, id ); }

LibraryItem* DigitalOutput::libraryItem()
{
    return new LibraryItem(
        tr("Digital Output"),
        "Meters",
        "digital-output.svg",
        "DigitalOutput",
        DigitalOutput::construct );
}

DigitalOutput::DigitalOutput( QString type, QString id )
             : Component( type, id )
             , eElement( id )
{
    m_graphical = true;
    m_voltIn    = 0;
    m_voltTrig  = 2.5;
    m_state     = false;

    m_pin.resize( 1 );
    // Use `input` mode (not undef_mode) so the pin renders the inward
    // direction arrow when Circuit logic-animation is on, mirroring how
    // DigitalInput's `source` pin shows an outward arrow.
    // Keep Pin's default bounding rect — shrinking it to 2x2 (as Probe
    // does) causes Qt to skip invalidating the stub/arrow area on drag,
    // leaving smeared ghost pixels along the drag path.
    m_pin[0] = m_inputPin = new IoPin( 180, QPoint(-16,0), id+"-inpin", 0, this, input );
    m_inputPin->setImpedance( 1e9 );

    setLabelPos(-16,-24 );
    setValLabelPos(-16, 8, 0 );

    m_area = QRect(-8,-8, 16, 16 );

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new DoubProp<DigitalOutput>("Threshold", tr("Threshold"), "V"
                                   , this, &DigitalOutput::threshold, &DigitalOutput::setThreshold ),
    }, 0 } );
}
DigitalOutput::~DigitalOutput(){}

void DigitalOutput::stamp(){}

void DigitalOutput::updateStep()
{
    if( !Simulator::self()->isRunning() ){ setVolt( 0.0 ); return; }

    if( m_inputPin->isConnected() ){
        setVolt( m_inputPin->getVoltage() );
        return;
    }
    // Read voltage from connector or pin behind the input pin (matches
    // Probe so the indicator works on free-floating placements too).
    QList<QGraphicsItem*> list = m_inputPin->collidingItems();
    if( list.isEmpty() ){ setVolt( 0.0 ); return; }

    for( QGraphicsItem* it : list ){
        if( it->type() == UserType+3 ){
            Pin* pin = qgraphicsitem_cast<Pin*>( it );
            setVolt( pin->getVoltage() );
            return;
        }
        if( it->type() == UserType+2 ){
            ConnectorLine* line = qgraphicsitem_cast<ConnectorLine*>( it );
            setVolt( line->connector()->getVoltage() );
            return;
        }
    }
}

void DigitalOutput::setVolt( double volt )
{
    m_voltIn = volt;
    bool s = volt > m_voltTrig;
    if( s == m_state ) return;
    m_state = s;
    update();
}

void DigitalOutput::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    if( m_hidden ) return;

    Component::paint( p, o, w );

    QColor fill = m_state ? QColor( 255, 166,   0 )
                          : QColor( 230, 230, 255 );
    p->setBrush( fill );
    p->setPen( Qt::black );

    QRectF rect( -8, -8, 16, 16 );
    p->drawRoundedRect( rect, 2, 2 );

    QFont font = p->font();
    font.setPixelSize( 12 );
    font.setBold( true );
    p->setFont( font );
    p->drawText( rect, Qt::AlignCenter, m_state ? "1" : "0" );

    Component::paintSelected( p );
}
