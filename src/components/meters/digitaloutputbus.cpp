/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>

#include "digitaloutputbus.h"
#include "connector.h"
#include "connectorline.h"
#include "circuit.h"
#include "simulator.h"
#include "itemlibrary.h"
#include "iopin.h"

#include "doubleprop.h"
#include "intprop.h"

#define tr(str) simulideTr("DigitalOutputBus",str)

// Cell geometry — kept *identical* to DigitalInputBus (same CELL_W,
// RECT_SIZE, RECT_TOP, LABEL_HEIGHT, PIN_Y, m_area layout). This makes
// the two components visually mirror images of each other so a user can
// place an input bus and an output bus at the same schematic y and have
// every bit line up exactly: corresponding pins share the same local
// x/y, so wires routed between them stay straight instead of needing
// stair-steps. The output bus is just rotated 180° (or flipped) by the
// user to face its pins toward the source.
static const int CELL_W       = 20;
static const int RECT_SIZE    = 16;
static const int RECT_TOP     = -8;
static const int LABEL_HEIGHT = 8;
static const int PIN_Y        = 16;                       // 8px below rect bottom
static const int LABEL_TOP    = RECT_TOP - LABEL_HEIGHT;  // y=-16, just above rects

Component* DigitalOutputBus::construct( QString type, QString id )
{ return new DigitalOutputBus( type, id ); }

LibraryItem* DigitalOutputBus::libraryItem()
{
    return new LibraryItem(
        tr("Digital Output Bus"),
        "Meters",
        "digital-output-bus.svg",
        "DigitalOutputBus",
        DigitalOutputBus::construct );
}

DigitalOutputBus::DigitalOutputBus( QString type, QString id )
                : Component( type, id )
                , eElement( id )
{
    m_graphical = true;
    m_voltTrig  = 2.5;
    m_bits      = 0;

    setLabelPos(-16,-24 );
    setValLabelPos( 0, 24, 0 );

    setBits( 4 );

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new IntProp <DigitalOutputBus>("Bits", tr("Bits"), "_bits"
                                      , this, &DigitalOutputBus::bits, &DigitalOutputBus::setBits, propNoCopy, "uint" ),

        new DoubProp<DigitalOutputBus>("Threshold", tr("Threshold"), "V"
                                      , this, &DigitalOutputBus::threshold, &DigitalOutputBus::setThreshold ),
    }, 0 } );
}

DigitalOutputBus::~DigitalOutputBus(){ clearCells(); }

int DigitalOutputBus::cellCenterX( int i ) const
{
    return -((m_bits - 1) * CELL_W) / 2 + i * CELL_W;
}

void DigitalOutputBus::clearCells()
{
    for( IoPin* p : m_inPins ){
        if( p ) deletePin( p );
    }
    m_inPins.clear();
    m_state.clear();
    m_pin.clear();
}

void DigitalOutputBus::rebuildCells()
{
    clearCells();

    m_inPins.resize( m_bits, nullptr );
    m_state.resize( m_bits, false );

    for( int i = 0; i < m_bits; ++i ){
        int bitIdx = m_bits - 1 - i;
        int cx = cellCenterX( i );

        // Pin angle 270 + PIN_Y=+16 matches DigitalInputBus exactly, so
        // an input bus and an output bus placed at the same schematic y
        // have identical pin attachment points (just mirrored by role).
        // `input` mode (not undef_mode) so each pin renders the inward
        // direction arrow with Circuit logic-animation, matching how
        // DigitalInputBus's `source` pins show outward arrows.
        // Leave Pin's default bounding rect alone — shrinking it to 2x2
        // (as Probe does) makes Qt cull the 8-unit stub and the pin reads
        // as detached from the cell rect.
        IoPin* pin = new IoPin( 270, QPoint( cx, PIN_Y ),
                                m_id + "-in" + QString::number( bitIdx ),
                                0, this, input );
        pin->setImpedance( 1e9 );
        m_inPins[i] = pin;
        m_pin.push_back( pin );
    }

    int width = m_bits * CELL_W;
    // Same m_area as DigitalInputBus: body extends up by LABEL_HEIGHT to
    // include the MSB/LSB strip above the rects.
    m_area = QRect( -width / 2, RECT_TOP - LABEL_HEIGHT,
                    width, RECT_SIZE + LABEL_HEIGHT );

    Circuit::self()->update();
}

void DigitalOutputBus::setBits( int n )
{
    if( n < 1 )  n = 1;
    if( n > 16 ) n = 16;
    if( n == m_bits ) return;
    m_bits = n;
    rebuildCells();
}

void DigitalOutputBus::stamp(){}

double DigitalOutputBus::readPinVoltage( IoPin* pin ) const
{
    if( !pin ) return 0.0;
    if( pin->isConnected() ) return pin->getVoltage();

    QList<QGraphicsItem*> list = pin->collidingItems();
    for( QGraphicsItem* it : list ){
        if( it->type() == UserType+3 ){
            return qgraphicsitem_cast<Pin*>( it )->getVoltage();
        }
        if( it->type() == UserType+2 ){
            return qgraphicsitem_cast<ConnectorLine*>( it )->connector()->getVoltage();
        }
    }
    return 0.0;
}

// MSB-first to match DigitalInputBus::state() and the visual layout
// (cell i=0 is the MSB on the left).
QString DigitalOutputBus::state()
{
    QString s;
    for( int i = 0; i < m_bits; ++i ) s.append( m_state[i] ? '1' : '0' );
    return s;
}

int DigitalOutputBus::stateInt()
{
    int v = 0;
    for( int i = 0; i < m_bits; ++i ) v = (v << 1) | (m_state[i] ? 1 : 0);
    return v;
}

void DigitalOutputBus::updateStep()
{
    bool running = Simulator::self()->isRunning();
    bool changed = false;
    for( int i = 0; i < m_bits; ++i ){
        double v = running ? readPinVoltage( m_inPins[i] ) : 0.0;
        bool s = v > m_voltTrig;
        if( s != m_state[i] ){ m_state[i] = s; changed = true; }
    }
    if( changed ) update();
}

void DigitalOutputBus::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    if( m_hidden ) return;

    Component::paint( p, o, w );

    if( m_bits > 1 ){
        QFont smallFont = p->font();
        smallFont.setPixelSize( 6 );
        smallFont.setBold( false );
        p->setFont( smallFont );
        p->setPen( QColor( 120, 120, 120 ) );

        QRectF msbRect( cellCenterX( 0 ) - CELL_W/2.0,
                        LABEL_TOP, CELL_W, LABEL_HEIGHT );
        QRectF lsbRect( cellCenterX( m_bits - 1 ) - CELL_W/2.0,
                        LABEL_TOP, CELL_W, LABEL_HEIGHT );
        p->drawText( msbRect, Qt::AlignCenter, "MSB" );
        p->drawText( lsbRect, Qt::AlignCenter, "LSB" );
    }

    QFont font = p->font();
    font.setPixelSize( 12 );
    font.setBold( true );
    p->setFont( font );

    for( int i = 0; i < m_bits; ++i ){
        int cx = cellCenterX( i );
        bool on = m_state[i];

        QColor fill = on ? QColor( 255, 166,   0 )
                         : QColor( 230, 230, 255 );
        p->setBrush( fill );
        p->setPen( Qt::black );

        QRectF rect( cx - RECT_SIZE/2.0, RECT_TOP, RECT_SIZE, RECT_SIZE );
        p->drawRoundedRect( rect, 2, 2 );
        p->drawText( rect, Qt::AlignCenter, on ? "1" : "0" );
    }

    Component::paintSelected( p );
}
