/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsSceneHoverEvent>
#include <QApplication>

#include "digitalinput.h"
#include "circuit.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "iopin.h"

#include "doubleprop.h"
#include "boolprop.h"

#define tr(str) simulideTr("DigitalInput",str)

Component* DigitalInput::construct( QString type, QString id )
{ return new DigitalInput( type, id ); }

LibraryItem* DigitalInput::libraryItem()
{
    return new LibraryItem(
        tr("Digital Input"),
        "Sources",
        "digital-input.svg",
        "DigitalInput",
        DigitalInput::construct );
}

DigitalInput::DigitalInput( QString type, QString id )
            : Component( type, id )
            , eElement( id )
{
    m_graphical = true;
    m_changed   = false;
    m_state     = false;
    m_voltage   = 5.0;

    m_pin.resize( 1 );
    m_pin[0] = m_outpin = new IoPin( 0, QPoint(16,0), id+"-outnod", 0, this, source );
    m_outpin->setOutHighV( m_voltage );

    setValLabelPos(-16, 8, 0 );
    setLabelPos(-64,-24 );

    m_area = QRect(-8,-8, 16, 16 );

    // Pointing-hand cursor signals "clickable" instead of the open-hand
    // drag cursor Component sets by default. Dragging still works
    // (mouseReleaseEvent distinguishes click from drag).
    setCursor( Qt::PointingHandCursor );
    // setCursor only implicitly enables hover cursor lookup; hoverEnter /
    // hoverLeave events need this flag set explicitly to be delivered.
    setAcceptHoverEvents( true );

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new DoubProp<DigitalInput>("Voltage", tr("Voltage"), "V"
                                  , this, &DigitalInput::volt, &DigitalInput::setVolt ),
    }, 0} );

    addPropGroup( { "Hidden", {
        new BoolProp<DigitalInput>( "Out", "",""
                                  , this, &DigitalInput::out, &DigitalInput::setOut ),
    }, groupHidden} );
}
DigitalInput::~DigitalInput(){}

void DigitalInput::stamp()
{
    if( !Simulator::self()->isPaused() ) m_changed = true;
}

void DigitalInput::updateStep()
{
    if( !m_changed ) return;
    m_changed = false;
    m_outpin->setOutState( m_state );
    update();
}

void DigitalInput::setOut( bool out )
{
    m_state = out;
    if( Simulator::self()->isRunning() ){
        m_changed = true;
    } else {
        m_outpin->setOutState( m_state );
        update();
    }
}

void DigitalInput::setVolt( double v )
{
    m_voltage = v;
    m_outpin->setOutHighV( m_voltage );
    m_changed = true;
}

void DigitalInput::mousePressEvent( QGraphicsSceneMouseEvent* event )
{
    // Only intercept plain left-clicks on the indicator rect. Anything
    // else (right-click, modifier-clicks for Ctrl multi-select, presses
    // outside the rect) follows the standard Component flow so selection
    // and the context menu keep working.
    const bool plainLeft = event->button() == Qt::LeftButton
                        && event->modifiers() == Qt::NoModifier;
    if( !plainLeft || !m_area.contains( event->pos().toPoint() ) ){
        Component::mousePressEvent( event );
        return;
    }
    m_pressInRect = true;
    m_dragStarted = false;
    event->accept();
}

void DigitalInput::mouseMoveEvent( QGraphicsSceneMouseEvent* event )
{
    if( !m_pressInRect ){
        Component::mouseMoveEvent( event );
        return;
    }
    if( !m_dragStarted ){
        const QPointF delta = event->scenePos()
                            - event->buttonDownScenePos( Qt::LeftButton );
        if( delta.manhattanLength() <= QApplication::startDragDistance() ) return;

        // Drag confirmed — select self (clearing other selections) so
        // Component::mouseMoveEvent has something to grab.
        QList<QGraphicsItem*> sel = scene() ? scene()->selectedItems() : QList<QGraphicsItem*>{};
        for( QGraphicsItem* item : sel ) if( item != this ) item->setSelected( false );
        setSelected( true );
        setCursor( Qt::ClosedHandCursor );
        m_dragStarted = true;
    }
    Component::mouseMoveEvent( event );
}

void DigitalInput::hoverEnterEvent( QGraphicsSceneHoverEvent* event )
{
    bool inRect = m_area.contains( event->pos().toPoint() );
    if( inRect != m_hovered ){ m_hovered = inRect; update(); }
    QGraphicsItem::hoverEnterEvent( event );
}

void DigitalInput::hoverMoveEvent( QGraphicsSceneHoverEvent* event )
{
    // Re-assert hover state on every move so the highlight stays in sync
    // even if Qt's internal enter/leave tracking drifts after our
    // intercepted mousePressEvent.
    bool inRect = m_area.contains( event->pos().toPoint() );
    if( inRect != m_hovered ){ m_hovered = inRect; update(); }
    QGraphicsItem::hoverMoveEvent( event );
}

void DigitalInput::hoverLeaveEvent( QGraphicsSceneHoverEvent* event )
{
    if( m_hovered ){ m_hovered = false; update(); }
    QGraphicsItem::hoverLeaveEvent( event );
}

void DigitalInput::mouseReleaseEvent( QGraphicsSceneMouseEvent* event )
{
    if( !m_pressInRect ){
        Component::mouseReleaseEvent( event );
        setCursor( Qt::PointingHandCursor );
        return;
    }
    if( m_dragStarted ){
        Component::mouseReleaseEvent( event );
        setCursor( Qt::PointingHandCursor );
    } else {
        if( event->button() == Qt::LeftButton
         && m_area.contains( event->pos().toPoint() ) ){
            setOut( !m_state );
        }
        event->accept();
    }
    m_pressInRect = false;
    m_dragStarted = false;
}

void DigitalInput::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    if( m_hidden ) return;

    Component::paint( p, o, w );

    // Brighten the fill and use a heavier blue border when hovered, so
    // the rect visibly reads as a button rather than a static indicator.
    QColor fill = m_state ? QColor( 255, 166,   0 )
                          : QColor( 230, 230, 255 );
    if( m_hovered ) fill = fill.lighter( 115 );
    p->setBrush( fill );
    // p->setPen( m_hovered ? QPen( QColor( 40, 110, 220 ), 1.5 )
    //                      : QPen( Qt::black, 1 ) );

    QRectF rect( -8, -8, 16, 16 );
    p->drawRoundedRect( rect, 2, 2 );

    QFont font = p->font();
    font.setPixelSize( 12 );
    font.setBold( true );
    p->setFont( font );
    p->setPen( Qt::black );
    p->drawText( rect, Qt::AlignCenter, m_state ? "1" : "0" );

    Component::paintSelected( p );
}
