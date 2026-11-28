/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsSceneHoverEvent>
#include <QApplication>

#include "digitalinputbus.h"
#include "circuit.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "iopin.h"

#include "doubleprop.h"
#include "intprop.h"
#include "stringprop.h"

#define tr(str) simulideTr("DigitalInputBus",str)

// Cell geometry (canvas units, same as the other components).
static const int CELL_W       = 20;   // horizontal pitch per bit
static const int RECT_SIZE    = 16;   // indicator rect (square)
static const int RECT_TOP     = -8;   // top edge of indicator rect (centered on y=0)
static const int LABEL_HEIGHT = 8;    // strip above the rects for MSB/LSB tags
// Pin attachment point: the *outer* tip where wires connect. Pin draws
// an 8px stub back toward the body, so PIN_Y must sit 8px below the body
// edge (y=8) for the stub to be visible outside the rect (cf. FixedVolt:
// rect ends at x=8, pin at x=16).
static const int PIN_Y     = 16;

Component* DigitalInputBus::construct( QString type, QString id )
{ return new DigitalInputBus( type, id ); }

LibraryItem* DigitalInputBus::libraryItem()
{
    return new LibraryItem(
        tr("Digital Input Bus"),
        "Sources",
        "digital-input-bus.svg",
        "DigitalInputBus",
        DigitalInputBus::construct );
}

DigitalInputBus::DigitalInputBus( QString type, QString id )
               : Component( type, id )
               , eElement( id )
{
    m_graphical = true;
    m_changed   = false;
    m_voltage   = 5.0;
    m_bits      = 0;

    // Set the cursor before creating any pin children so it isn't lost in
    // any side-effect of rebuildCells(). setAcceptHoverEvents is implicit
    // when a cursor is set, but make it explicit for clarity.
    setAcceptHoverEvents( true );
    setCursor( Qt::PointingHandCursor );

    setLabelPos(-16,-24 );
    setValLabelPos( 0, 24, 0 );

    setBits( 4 );

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new IntProp <DigitalInputBus>("Bits", tr("Bits"), "_bits"
                                     , this, &DigitalInputBus::bits, &DigitalInputBus::setBits, propNoCopy, "uint" ),

        new DoubProp<DigitalInputBus>("Voltage", tr("Voltage"), "V"
                                     , this, &DigitalInputBus::volt, &DigitalInputBus::setVolt ),
    }, 0} );

    addPropGroup( { "Hidden", {
        new StrProp<DigitalInputBus>( "State", "", ""
                                    , this, &DigitalInputBus::state, &DigitalInputBus::setState ),
    }, groupHidden} );
}

DigitalInputBus::~DigitalInputBus(){ clearCells(); }

int DigitalInputBus::cellCenterX( int i ) const
{
    return -((m_bits - 1) * CELL_W) / 2 + i * CELL_W;
}

int DigitalInputBus::cellAt( QPointF pos ) const
{
    for( int i = 0; i < m_bits; ++i ){
        QRectF r( cellCenterX( i ) - RECT_SIZE/2.0, RECT_TOP, RECT_SIZE, RECT_SIZE );
        if( r.contains( pos ) ) return i;
    }
    return -1;
}

void DigitalInputBus::clearCells()
{
    // Use Component::deletePin so the pin is also removed from
    // m_signalPin — otherwise moveSignal() (called on every drag) walks
    // a dangling pointer list and crashes once the user resizes the bus.
    for( IoPin* p : m_outPins ){
        if( p ) deletePin( p );
    }
    m_outPins.clear();
    m_state.clear();
    m_pin.clear();
}

void DigitalInputBus::rebuildCells()
{
    // Preserve current bit states across resize, indexed by logical bit
    // number (LSB = bit 0) so growing the bus keeps existing bits intact.
    std::vector<bool> prev( m_state.size(), false );
    for( size_t i = 0; i < m_state.size(); ++i ){
        int bitIdx = (int)m_state.size() - 1 - (int)i;   // visual order -> logical
        prev[bitIdx] = m_state[i];
    }

    clearCells();

    m_outPins.resize( m_bits, nullptr );
    m_state.resize( m_bits, false );

    for( int i = 0; i < m_bits; ++i ){
        int bitIdx = m_bits - 1 - i;    // i=0 leftmost = MSB
        int cx = cellCenterX( i );

        IoPin* pin = new IoPin( 270, QPoint( cx, PIN_Y ),
                                m_id + "-out" + QString::number( bitIdx ),
                                0, this, source );
        pin->setOutHighV( m_voltage );
        m_outPins[i] = pin;
        m_pin.push_back( pin );

        if( bitIdx < (int)prev.size() ) m_state[i] = prev[bitIdx];
    }

    int width = m_bits * CELL_W;
    // m_area grows upward by LABEL_HEIGHT so the MSB/LSB tags drawn above
    // the rects aren't clipped by Qt's boundingRect (= m_area + 2px).
    m_area = QRect( -width / 2, RECT_TOP - LABEL_HEIGHT,
                    width, RECT_SIZE + LABEL_HEIGHT );

    // Reaffirm the cursor — children added above can sometimes nudge the
    // item's cursor state on certain Qt builds.
    setCursor( Qt::PointingHandCursor );

    m_changed = true;
    Circuit::self()->update();
}

void DigitalInputBus::setBits( int n )
{
    if( n < 1 )  n = 1;
    if( n > 16 ) n = 16;
    if( n == m_bits ) return;
    m_bits = n;
    rebuildCells();
}

void DigitalInputBus::setVolt( double v )
{
    m_voltage = v;
    for( IoPin* p : m_outPins ) if( p ) p->setOutHighV( m_voltage );
    m_changed = true;
}

void DigitalInputBus::stamp()
{
    if( !Simulator::self()->isPaused() ) m_changed = true;
}

void DigitalInputBus::updateStep()
{
    if( !m_changed ) return;
    m_changed = false;
    for( int i = 0; i < m_bits; ++i ){
        if( m_outPins[i] ) m_outPins[i]->setOutState( m_state[i] );
    }
    update();
}

// State string is MSB-first to match the visual layout (left -> right).
QString DigitalInputBus::state()
{
    QString s;
    for( int i = 0; i < m_bits; ++i ) s.append( m_state[i] ? '1' : '0' );
    return s;
}

void DigitalInputBus::setState( QString s )
{
    for( int i = 0; i < m_bits && i < s.size(); ++i )
        m_state[i] = (s.at( i ) == '1');
    m_changed = true;
}

void DigitalInputBus::mousePressEvent( QGraphicsSceneMouseEvent* event )
{
    const bool plainLeft = event->button() == Qt::LeftButton
                        && event->modifiers() == Qt::NoModifier;
    int cell = plainLeft ? cellAt( event->pos() ) : -1;
    if( cell < 0 ){
        Component::mousePressEvent( event );
        return;
    }
    m_pressCell   = cell;
    m_dragStarted = false;
    event->accept();
}

void DigitalInputBus::mouseMoveEvent( QGraphicsSceneMouseEvent* event )
{
    if( m_pressCell < 0 ){
        Component::mouseMoveEvent( event );
        return;
    }
    if( !m_dragStarted ){
        const QPointF delta = event->scenePos()
                            - event->buttonDownScenePos( Qt::LeftButton );
        if( delta.manhattanLength() <= QApplication::startDragDistance() ) return;

        QList<QGraphicsItem*> sel = scene() ? scene()->selectedItems() : QList<QGraphicsItem*>{};
        for( QGraphicsItem* item : sel ) if( item != this ) item->setSelected( false );
        setSelected( true );
        setCursor( Qt::ClosedHandCursor );
        m_dragStarted = true;
    }
    Component::mouseMoveEvent( event );
}

void DigitalInputBus::hoverEnterEvent( QGraphicsSceneHoverEvent* event )
{
    int c = cellAt( event->pos() );
    if( c != m_hoveredCell ){ m_hoveredCell = c; update(); }
    QGraphicsItem::hoverEnterEvent( event );
}

void DigitalInputBus::hoverMoveEvent( QGraphicsSceneHoverEvent* event )
{
    int c = cellAt( event->pos() );
    if( c != m_hoveredCell ){ m_hoveredCell = c; update(); }
    QGraphicsItem::hoverMoveEvent( event );
}

void DigitalInputBus::hoverLeaveEvent( QGraphicsSceneHoverEvent* event )
{
    if( m_hoveredCell != -1 ){ m_hoveredCell = -1; update(); }
    QGraphicsItem::hoverLeaveEvent( event );
}

void DigitalInputBus::mouseReleaseEvent( QGraphicsSceneMouseEvent* event )
{
    if( m_pressCell < 0 ){
        Component::mouseReleaseEvent( event );
        setCursor( Qt::PointingHandCursor );
        return;
    }
    if( m_dragStarted ){
        Component::mouseReleaseEvent( event );
        setCursor( Qt::PointingHandCursor );
    } else {
        // Only toggle if the release is still in the same cell as the press.
        if( event->button() == Qt::LeftButton
         && cellAt( event->pos() ) == m_pressCell ){
            m_state[m_pressCell] = !m_state[m_pressCell];
            if( Simulator::self()->isRunning() ){
                m_changed = true;
            } else if( m_outPins[m_pressCell] ){
                m_outPins[m_pressCell]->setOutState( m_state[m_pressCell] );
            }
            update();
        }
        event->accept();
    }
    m_pressCell   = -1;
    m_dragStarted = false;
}

void DigitalInputBus::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    if( m_hidden ) return;

    Component::paint( p, o, w );

    // MSB / LSB tags above the strip (only meaningful for >1 bit).
    if( m_bits > 1 ){
        QFont smallFont = p->font();
        smallFont.setPixelSize( 6 );
        smallFont.setBold( false );
        p->setFont( smallFont );
        p->setPen( QColor( 120, 120, 120 ) );

        QRectF msbRect( cellCenterX( 0 ) - CELL_W/2.0,
                        RECT_TOP - LABEL_HEIGHT, CELL_W, LABEL_HEIGHT );
        QRectF lsbRect( cellCenterX( m_bits - 1 ) - CELL_W/2.0,
                        RECT_TOP - LABEL_HEIGHT, CELL_W, LABEL_HEIGHT );
        p->drawText( msbRect, Qt::AlignCenter, "MSB" );
        p->drawText( lsbRect, Qt::AlignCenter, "LSB" );
    }

    QFont font = p->font();
    font.setPixelSize( 12 );
    font.setBold( true );
    p->setFont( font );

    for( int i = 0; i < m_bits; ++i ){
        int cx = cellCenterX( i );
        bool on  = m_state[i];
        bool hot = (i == m_hoveredCell);

        QColor fill = on ? QColor( 255, 166,   0 )
                         : QColor( 230, 230, 255 );
        if( hot ) fill = fill.lighter( 115 );
        p->setBrush( fill );
        // p->setPen( hot ? QPen( QColor( 40, 110, 220 ), 1.5 )
        //                : QPen( Qt::black, 1 ) );

        p->setPen( Qt::black );
        
        QRectF rect( cx - RECT_SIZE/2.0, RECT_TOP, RECT_SIZE, RECT_SIZE );
        p->drawRoundedRect( rect, 2, 2 );

        p->drawText( rect, Qt::AlignCenter, on ? "1" : "0" );
    }

    Component::paintSelected( p );
}
