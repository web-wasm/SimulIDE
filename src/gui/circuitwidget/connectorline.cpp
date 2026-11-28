/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <math.h>
#include <QToolTip>
#include <QMenu>
#include <QWidget>
#include <QGridLayout>
#include <QToolButton>
#include <QWidgetAction>

#include "connectorline.h"
#include "connector.h"
#include "circuitview.h"
#include "circuitwidget.h"
#include "simulator.h"
#include "circuit.h"
#include "node.h"
#include "currentwidget.h"
#include "utils.h"
#include "theme.h"

#define tr(str) simulideTr("ConnectorLine",str)

// Extra pen width added around a selected wire to stroke its selection halo
// (see paint()). boundingRect() must stay in step with this: it carries half of
// it as margin on every edge, because Qt clips an item's painting to its bounds.
static const qreal s_selHaloW = 5.0;
 
ConnectorLine::ConnectorLine( int x1, int y1, int x2, int y2, Connector* connector )
             : QGraphicsItem()
{
    m_pConnector = connector;
    
    m_prevLine = nullptr;
    m_nextLine = nullptr;

    m_p1X = x1;
    m_p1Y = y1;
    m_p2X = x2;
    m_p2Y = y2;

    m_isBus  = false;
    m_moveP1 = false;
    m_moveP2 = false;
    m_moving = false;
    m_animateCurrent = false;

    m_length = 0;

    m_mousePos = QPoint( 1e6, 1e6 );

    this->setFlag( QGraphicsItem::ItemIsSelectable, true );
    setAcceptHoverEvents( true );

    setCursor( Qt::CrossCursor );
    setZValue( 100 );
    updatePos();
}
ConnectorLine::~ConnectorLine(){}

QRectF ConnectorLine::boundingRect() const
{
    int dy = m_p2Y-m_p1Y;
    int dx = m_p2X-m_p1X;
    int p =-1;
    int d = 2;

    QRectF r;
    if    ( dx != 0
         && dy != 0 ) r = QRectF( 0   , 0   , dx  , dy );
    else if( dx > 0 ) r = QRectF(-1   ,-6   , dx+d, 8 );
    else if( dx < 0 ) r = QRectF( dx+p,-6   ,-dx+d, 8 );
    else if( dy > 0 ) r = QRectF(-2   ,-1   , 4   , dy+d );
    else if( dy < 0 ) r = QRectF(-2   , dy+p, 4   ,-dy+d );
    else              return QRectF();

    // Carry the selection halo's half-width: paint() strokes it wider than the
    // wire, and Qt clips an item to its bounds, so without this the halo is cut
    // off along its length and leaves trails when the wire is repainted.
    // Unconditional rather than gated on isSelected(), because a rect that
    // changed with selection would need a prepareGeometryChange() on every
    // select/deselect — a few px of extra overdraw is the cheaper trade.
    // normalized() first: the diagonal branch can yield a negative width/height,
    // which adjusted() would otherwise grow the wrong way and shrink the bounds.
    const qreal m = s_selHaloW/2 + 1;
    return r.normalized().adjusted( -m, -m, m, m );
}

void ConnectorLine::sSetP1( QPoint point )
{
    prepareGeometryChange();
    m_p1X = point.x();
    m_p1Y = point.y();
    updatePos();
}

void ConnectorLine::sSetP2( QPoint point )
{
    prepareGeometryChange();
    m_p2X = point.x();
    m_p2Y = point.y();
    updatePos();
}

void ConnectorLine::moveSimple( QPointF delta )
{
    bool deltaH  = fabs( delta.x() )> 0;
    bool deltaV  = fabs( delta.y() )> 0;
    
    prepareGeometryChange();

    m_p1X = m_p1X + delta.x();
    m_p1Y = m_p1Y + delta.y();
    m_p2Y = m_p2Y + delta.y();
    m_p2X = m_p2X + delta.x();

    bool isHoriz = ( dy() == 0 ) && ( dx() != 0 );
    
    if( m_prevLine && !(m_prevLine->isSelected()) )
    {
        m_prevLine->moveLine( delta.toPoint() );
        
        if( (  isHoriz && deltaV )
          ||( !isHoriz && deltaH ))
            m_prevLine->sSetP2( QPoint( m_p1X, m_p1Y) );
            
        m_prevLine->updatePos();
        m_prevLine->updatePrev();
    }
    if( m_nextLine && !(m_nextLine->isSelected()) )
    {
        m_nextLine->moveLine( delta.toPoint() ); 
        
        if( (  isHoriz && deltaV )
          ||( !isHoriz && deltaH ))
            m_nextLine->sSetP1( QPoint( m_p2X, m_p2Y) );
            
        m_nextLine->updatePos();
        m_nextLine->updateNext();
    }
    updatePos();
}

bool ConnectorLine::isDiagonal() { return ( fabs(m_p2X - m_p1X)>0 && fabs(m_p2Y - m_p1Y)>0 ); }

void ConnectorLine::move( QPointF delta )
{
    if( Circuit::self()->pasting() )
    {
        prepareGeometryChange();
        m_p1Y = m_p1Y + delta.y();
        m_p2Y = m_p2Y + delta.y();
        m_p1X = m_p1X + delta.x();
        m_p2X = m_p2X + delta.x();
        updatePos();

        return;
    }
    int myindex = m_pConnector->lineList()->indexOf( this );
    if( ( myindex == 0 ) || ( myindex == m_pConnector->lineList()->size()-1 ) )
        return;    //avoid moving first or last line

    moveLine( delta.toPoint() );
    updatePos();
    updateLines();
    m_pConnector->refreshPointList();
}

void ConnectorLine::moveLine( QPoint delta )
{
    prepareGeometryChange();

    if( dx() != 0 ){
       m_p1Y = m_p1Y + delta.y();
       m_p2Y = m_p2Y + delta.y();
    }
    if( dy() != 0 ){
       m_p1X = m_p1X + delta.x();
       m_p2X = m_p2X + delta.x();
    }
}

void ConnectorLine::updateNext()
{
    if( m_nextLine ){
        m_nextLine->sSetP1( QPoint( m_p2X, m_p2Y) );
        m_nextLine->updatePos();
    }
}

void ConnectorLine::remove()
{ 
    if( !isSelected() ){
        Circuit::self()->clearSelection();
        setSelected( true );
    }
    Circuit::self()->removeItems();
}

QVariant ConnectorLine::itemChange( GraphicsItemChange change, const QVariant& value )
{
    // The halo is a whole-wire effect (see paint), but Qt repaints only the one
    // item whose selection actually changed — so a rubber band grabbing the top
    // segment of a square wire would leave the other three painted without it
    // until something else happened to repaint them. Repaint every sibling.
    //
    // This only SCHEDULES paints; it deliberately does not alter selection
    // state. Propagating selection from here would fight
    // QGraphicsScene::setSelectionArea(), which selects the items under the band
    // and then deselects everything that was selected before it ran — it would
    // undo our propagation on the very next mouse-move of the drag.
    if( change == ItemSelectedHasChanged && m_pConnector )
        for( ConnectorLine* line : *m_pConnector->lineList() )
            if( line ) line->update();

    return QGraphicsItem::itemChange( change, value );
}

void ConnectorLine::setConnectorColor( QColor color )
{
    if( !color.isValid() ) return;
    if( color == m_pConnector->getColor() ) return;

    // Recolor the whole electrical net so every segment stays one color; save each
    // member's previous color so a single Undo restores the entire net at once.
    for( Connector* con : m_pConnector->netConnectors() )
    {
        Circuit::self()->saveCompChange( con->getUid(), "color", con->colorStr() );
        con->setColor( color );
    }
}

bool ConnectorLine::connectToWire( QPoint point1 )
{
    int index;
    int myindex = m_pConnector->lineList()->indexOf( this );

    if((( dy() == 0 && fabs( point1.x()-m_p2X ) < 8 ) // point near the p2 corner
         || ( dx() == 0 && fabs( point1.y()-m_p2Y ) < 8 ) )
        && ( myindex != m_pConnector->lineList()->size()-1 ) )
    {
        if( myindex == m_pConnector->lineList()->size()-1 ) return false;
        point1 = p2();
        index = myindex+1;
    }
    else if((( dy() == 0 && fabs( point1.x()-m_p1X ) < 8 ) // point near the p1 corner
              || ( dx() == 0 && fabs( point1.y()-m_p1Y ) < 8 ) )
             && ( myindex != 0 ) )
    {
        if( myindex == 0 ) return false;
        point1 = p1();
        index = myindex;
    }
    else{                                           // split this line in two
        if( dy() == 0 ) point1.setY( m_p1Y );
        else            point1.setX( m_p1X );
        index = myindex+1;
        ConnectorLine* line = new ConnectorLine( point1.x(), point1.y(), m_p2X, p2().y(), m_pConnector );
        m_pConnector->addConLine( line, index );
    }
    if( Simulator::self()->isRunning() )  CircuitWidget::self()->powerCircOff();

    if( !Circuit::self()->is_constarted() ) Circuit::self()->beginUndoStep(); // A new Connector started here

    QString type = "Node";
    QString id = type +"-"+ Circuit::self()->newSceneId();

    Node* node = new Node( type, id );     // Now add the Node
    node->setPos( point1.x(), point1.y());
    Circuit::self()->addNode( node );

    if( Circuit::self()->is_constarted() )   // A Connector wants to connect here (ends in a node)
    {
        m_pConnector->splitCon( index, node->nodePin(0), node->nodePin(2) );
        Circuit::self()->closeconnector( node->nodePin(1), true );
    }
    else{                                    // A new Connector created here (starts in a node)
        Pin* pin = node->nodePin(1);
        if( m_isBus ) pin->setIsBus( true );
        Circuit::self()->newconnector( pin, false );
        m_pConnector->splitCon( index, node->nodePin(0), node->nodePin(2) );
    }
    return true;
}

void ConnectorLine::mousePressEvent( QGraphicsSceneMouseEvent* event )
{
    if( event->button() == Qt::MiddleButton )                      // Move Line
    {
        event->accept();

        if     ( dy() == 0 ) CircuitView::self()->viewport()->setCursor( Qt::SplitVCursor );
        else if( dx() == 0 ) CircuitView::self()->viewport()->setCursor( Qt::SplitHCursor );
        else                 CircuitView::self()->viewport()->setCursor( Qt::SizeAllCursor );
    }
    else if( event->button() == Qt::LeftButton )
    {
        if( event->modifiers() == Qt::ControlModifier ) {
            m_pConnector->setSelected( !isSelected() );
            event->accept();
        }
        else if( event->modifiers() & Qt::ShiftModifier ) // Move Corner
        {
            QPoint evPoint = toGrid( event->scenePos() ).toPoint();
            
            if     ( evPoint==p1() ) m_moveP1 = true;
            else if( evPoint==p2() ) m_moveP2 = true;
            else{                                          // Move Line
                event->accept();

                if     ( dy() == 0 ) CircuitView::self()->viewport()->setCursor( Qt::SplitVCursor );
                else if( dx() == 0 ) CircuitView::self()->viewport()->setCursor( Qt::SplitHCursor );
                else                 CircuitView::self()->viewport()->setCursor( Qt::SizeAllCursor );
            }
        }
        else{                                         // Connecting a wire here
           if( Circuit::self()->is_constarted() )     // Wire started at Pin is connecting here
           {
               Connector* con = Circuit::self()->getNewConnector();
               if( con == this->connector() ) return;
               if( con->isBus() != m_isBus ) { event->ignore(); return; } // Avoid connect Bus with no-Bus

               QPoint point1 = toGrid( event->scenePos() ).toPoint();
               if( connectToWire( point1 ) ) event->accept();
               else                          event->ignore();
           }
           else{
               QGraphicsItem::mousePressEvent( event );
               // Net-wide selection: clicking any segment selects the whole
               // electrical net (every connector joined through junctions), so
               // move/delete acts on the entire wire network at once.
               if( isSelected() )
                   for( Connector* con : m_pConnector->netConnectors() ) con->setSelected( true );
           }
}   }   }

void ConnectorLine::mouseDoubleClickEvent( QGraphicsSceneMouseEvent* event )
{
    if( event->button() == Qt::LeftButton )
    {
        QPoint point1 = toGrid( event->scenePos() ).toPoint();
        if( connectToWire( point1 ) ) event->accept();
        else                          event->ignore();
    }
    else
    {
        QGraphicsItem::mouseDoubleClickEvent( event );
    }
}

void ConnectorLine::mouseMoveEvent( QGraphicsSceneMouseEvent* event )
{
    event->accept();

    QPoint delta = toGrid( event->scenePos() ).toPoint() - toGrid(event->lastScenePos()).toPoint();

    if( !m_moving && !Circuit::self()->is_constarted() )
    {
        Circuit::self()->saveCompChange( m_pConnector->getUid(), "pointList", m_pConnector->pListStr() );
        m_moving = true;
    }

    if( event->modifiers() & Qt::ShiftModifier           // Move Corner
        && (m_moveP1 || m_moveP2))
    {
        if     ( m_moveP1 ) setP1( p1()+delta );
        else if( m_moveP2 ) setP2( p2()+delta );
    }else{
        int myindex = m_pConnector->lineList()->indexOf( this );

        if( myindex == 0 )
            m_pConnector->addConLine( p1().x(), p1().y(), p1().x(), p1().y(), myindex );

        else if( myindex == m_pConnector->lineList()->size()-1 )
            m_pConnector->addConLine( p2().x(), p2().y(), p2().x(), p2().y(), myindex + 1 );

        moveLine( delta );
    }
    updatePos();
    updateLines();
}

void ConnectorLine::mouseReleaseEvent( QGraphicsSceneMouseEvent* event )
{
    event->accept();
    m_moveP1 = false;
    m_moveP2 = false;
    // straighten() (not just remNullLines) so any diagonal introduced by dragging a
    // corner/line snaps back to orthogonal: wires only ever bend at right angles.
    m_pConnector->straighten();
    m_pConnector->refreshPointList();
    m_moving = false;
}

void ConnectorLine::contextMenuEvent( QGraphicsSceneContextMenuEvent* event )
{
    if( Circuit::self()->is_constarted() ) return;

    if( m_pConnector->endPin() )
    {
       event->accept();
       QMenu menu;

       QMenu* colorMenu = menu.addMenu( tr("Change Color") );

       // Palette swatches laid out as a 3-column grid (rows fill top-to-bottom)
       // instead of a tall vertical list. QMenu can't grid its actions, so embed
       // a QWidgetAction whose widget hosts a QGridLayout of clickable color
       // buttons. One click applies that color to the whole wire; hex kept as a
       // tooltip for reference.
       QWidget* grid = new QWidget( colorMenu );
       QGridLayout* gridLay = new QGridLayout( grid );
       gridLay->setContentsMargins( 6, 6, 6, 6 );
       gridLay->setSpacing( 6 );

       const int columns = 3;
       const QStringList& palette = Connector::wirePalette();
       for( int i = 0; i < palette.size(); ++i )
       {
           const QString colorName = palette.at( i );

           QToolButton* swatch = new QToolButton( grid );
           swatch->setFixedSize( 28, 28 );
           swatch->setAutoRaise( true );
           swatch->setToolTip( colorName );
           swatch->setStyleSheet( QString(
               "QToolButton{ background:%1; border:1px solid #cccccc; border-radius:4px; }"
               "QToolButton:hover{ border:2px solid #333333; }" ).arg( colorName ) );

           QObject::connect( swatch, &QToolButton::clicked, [=, &menu](){
               setConnectorColor( QColor( colorName ) );
               menu.close();   // dismiss the whole popup chain after picking
           });
           gridLay->addWidget( swatch, i / columns, i % columns );
       }

       QWidgetAction* gridAction = new QWidgetAction( colorMenu );
       gridAction->setDefaultWidget( grid );
       colorMenu->addAction( gridAction );

         colorMenu->addSeparator();
       QAction* removeAction = menu.addAction( tr("Remove") );
       QObject::connect( removeAction, &QAction::triggered, [=](){ remove(); } );

       menu.exec(event->screenPos());
}   }

void ConnectorLine::hoverEnterEvent( QGraphicsSceneHoverEvent* event )
{
    m_pConnector->setHovered( true ); // Highlight the whole wire while hovered
    QGraphicsItem::hoverEnterEvent( event );
}

void ConnectorLine::hoverMoveEvent( QGraphicsSceneHoverEvent* event )
{
    m_mousePos = event->screenPos();
    QGraphicsItem::hoverMoveEvent( event );
    // use p.x() and p.y() to set the tooltip accordingly, for example:
    //if (p.y() < height()/2)
    //    setTooltip("Upper Half");
    //else
    //    setToolTip("Bottom Half");
    //qDebug() << "WireLine::hoverMoveEvent";
}

void ConnectorLine::hoverLeaveEvent( QGraphicsSceneHoverEvent* event )
{
    m_pConnector->setHovered( false );
    m_mousePos = QPoint( 1e6, 1e6 );
    QToolTip::hideText();
    QGraphicsItem::hoverLeaveEvent( event );
}

void ConnectorLine::updtLength()
{
    double termX = m_p2X-m_p1X;
    double termY = m_p2Y-m_p1Y;
    m_length = std::fabs( std::sqrt( termX*termX + termY*termY) ) / 8;
    //update(); // Diagonal wires don't update
}

QPainterPath ConnectorLine::shape() const
{
    int dy = m_p2Y-m_p1Y;
    int dx = m_p2X-m_p1X;
    int q = 0;
    int i = 0;

    if( this->cursor().shape() == Qt::ArrowCursor ) // New Connector
    {
        if     ( dx > 0 ) q = -3;
        else if( dx < 0 ) q =  3;
        if     ( dy > 0 ) i = -3;
        else if( dy < 0 ) i =  3;
    }

    QPainterPath path;
    QVector<QPointF> points;
    
    if( fabs(m_p2X - m_p1X) > fabs(m_p2Y - m_p1Y) )
    {
        points << mapFromScene( QPointF( m_p1X  , m_p1Y-2 ) )
               << mapFromScene( QPointF( m_p1X  , m_p1Y+2 ) )
               << mapFromScene( QPointF( m_p2X+q, m_p2Y+2 ) )
               << mapFromScene( QPointF( m_p2X+q, m_p2Y-2 ) );
    }else{
        points << mapFromScene( QPointF( m_p1X-2, m_p1Y   ) )
               << mapFromScene( QPointF( m_p1X+2, m_p1Y   ) )
               << mapFromScene( QPointF( m_p2X+2, m_p2Y+i ) )
               << mapFromScene( QPointF( m_p2X-2, m_p2Y+i ) );
    }
    path.addPolygon( QPolygonF(points) );
    path.closeSubpath();
    return path;
}

void ConnectorLine::paint( QPainter* p, const QStyleOptionGraphicsItem*, QWidget* )
{
    //pen.setColor( Qt::darkGray);
    //p->setPen( pen );

    double dX = dx();
    double dY = dy();

    // Highlight follows hover (not selection): the whole wire is drawn in its own
    // color and slightly thicker while the cursor is over any of its segments.
    // m_pConnector tracks hover for all lines together so the whole net lights up.
    bool hovered = m_pConnector->isHovered();

    QPainterPath path;
    path.moveTo( 0, 0 );
    path.lineTo( dX, dY );

    // While simulating, an energized wire (logic-high voltage) is drawn in the
    // reserved orange to signal an active signal; otherwise it keeps its custom
    // color. This is voltage-based (like SimulIDE's logic animation) so it works
    // for high-impedance logic inputs, which carry ~no current. The repaint on
    // voltage change is driven by eNode::updateConnectors(), gated on the same
    // animateLogic() flag.
    bool energized = Simulator::self()->isRunning()
                  && Circuit::self()->animateLogic()
                  && m_pConnector->getVoltage() > 2.5;

    const bool running = Simulator::self()->isRunning();

    QColor color;
    if( m_isBus )        color = Qt::darkGreen;
    else if( hovered )   color = m_pConnector->getColor(); // Hovered: always the wire's own color
    else if( energized ) color = QColor( "#D97706" );      // Orange: active/high signal
    else if( running )   color = Qt::darkGray;             // Idle wire while simulating: dark gray
    else                 color = m_pConnector->getColor(); // Stopped: original custom color

    QPen pen( color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );

    if( m_isBus ) pen.setWidth( 3 );
    else if( m_animateCurrent ) pen.setWidthF( 2.8 );

    // Net-wide hover emphasis: thicken every segment of the hovered net so the
    // whole electrical path stands out as one object.
    if( hovered && !m_isBus ) pen.setWidthF( pen.widthF() + 1.0 );

    // Selection overlay: a translucent brand-teal halo stroked beneath the wire.
    // Components mark selection by filling their body (Component::paintSelected);
    // a wire has no body, so the 1-D equivalent is a wider stroke along its own
    // path — filling boundingRect() would smear a box across the canvas instead.
    // Keyed on the CONNECTOR's selection, not this line's: a rubber band selects
    // only the individual segments it happens to touch, so dragging top-to-bottom
    // across a square wire left the left/right segments un-haloed even though
    // Delete would remove the whole wire (Circuit::removeItems works per
    // Connector). Asking the connector keeps the overlay honest about what is
    // actually selected, and makes it one continuous object however it was
    // selected — click, ctrl-click, rubber band or Select All.
    // Teal is deliberately distinct from the hover highlight and energized
    // (orange), so the three states can never be mistaken for each other, and it
    // is stroked BEFORE the conductor so the wire's own colour stays crisp.
    if( m_pConnector && m_pConnector->isSelected() )
    {
        QColor halo = Theme::isDark() ? QColor("#0E9BB0") : QColor("#0A626F");
        halo.setAlpha( 90 );
        QPen haloPen( halo, pen.widthF() + s_selHaloW,
                      Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );
        p->setPen( haloPen );
        p->drawPath( path );
    }

    p->setPen( pen );
    p->drawPath( path );

    if( m_isBus ) return;

    // --- Animated current flow ---
    // Dots are driven by the real current and nothing else: they run while the
    // simulation is running and this wire carries current, whether or not the
    // cursor is over it. Hover is a static highlight (own color, thicker pen) —
    // it never animates, so a stopped circuit is completely still.
    // Direction needs no separate sign: m_step accumulates m_currentSpeed, which
    // already carries the sign of the current, so the dots self-direct
    // source -> load regardless of the order the wire was drawn in.
    bool   drawDots = false;
    double step     = 0;
    QColor dotColor;

    if( m_animateCurrent && running )
    {
        double current = fabs( m_pConnector->m_current );
        if( current > 0 ) {
            drawDots = true;
            double speed = fabs( m_pConnector->m_currentSpeed );
            double bspeed = CurrentWidget::self()->speed() * current;
            if( bspeed > 8 ) bspeed = 8;
            dotColor = QColor( 79+44*speed, 79+44*speed, 30*bspeed );
            step = m_pConnector->m_step;
        }
    }

    if( drawDots )
    {
        updtLength();   // ensure length is current: a wire moved while stopped keeps
                        // a stale length until the next updateStep().

        p->setBrush( dotColor );
        pen.setWidthF( 0.6 );
        pen.setBrush( dotColor );
        p->setPen( pen );

        step /= 8.0;

        for( double i=0; i<m_length; i++ )
        {
            double delta = i+step;
            if( delta > m_length ) break;

            double percent = ( m_length > 0 ) ? delta / m_length : 0;
            if( percent > 1.0 ) percent = 1.0;
            QPointF pt = path.pointAtPercent( percent );
            p->drawEllipse( pt, 1.6, 1.6 );
        }
    }

    if( m_mousePos.x() < 1e6 && Simulator::self()->isRunning() )
    {
        // Read the live current (getCurrent) rather than the cached m_current:
        // m_current is only refreshed in Connector::updateStep(), which runs
        // solely while "animate current" is enabled. Using it made the tooltip
        // read 0 A whenever current animation was off.
        QToolTip::showText( m_mousePos, "current = "+QString::number( fabs( m_pConnector->getCurrent() ) )+" A\n"
                                       +"voltage = "+QString::number( m_pConnector->getVoltage() )+" V");
    }
}

