/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QGraphicsSceneMouseEvent>
#include <QDebug>

#include "node.h"
#include "connector.h"
#include "circuit.h"

#include "doubleprop.h"
#include "pointprop.h"
#include "pin.h"

Node::Node( QString type, QString id )
    : Component( type, id )
{
    setZValue( 101 );

    m_color = QColor( Qt::black );
    m_isBus = false;
    m_wireOnRelease = false;

    // Reserve the whole budget up front: Simulator::animateCurrents() walks m_pin
    // from a worker thread (hasCurrents), while addPin() runs on the GUI thread
    // when a wire is dropped here. A push_back that reallocates would pull the
    // buffer out from under that walk, so the vector must never grow its storage.
    m_pin.reserve( m_maxPins );

    for( int i=0; i<3; i++ ) addPin();   // 3 to start with; more are added on demand
    // A Node is just a wire junction: keep its id label hidden even though
    // components now default to showing the id label. Nodes drop the
    // "CompGraphic" group below (no "Show id" toggle), so this is the only
    // place that controls it and it applies to every creation path.
    setShowId( false );

    remPropGroup( "CompGraphic" );
    addPropGroup( { "CompGraphic", {
new PointProp <Component>( "Pos","","",this, &Component::position, &Component::setPosition )
    },0} );
}
Node::~Node(){}

Pin* Node::addPin()
{
    int index = pinCount();
    // Zero length: every Pin of a junction sits on the dot itself, so the angle
    // only decides which way the (invisible) stub points. Cycling it keeps the
    // first three identical to what a junction has always had.
    Pin* pin = new Pin( 90*(index%4), QPoint(0,0), m_id+"-"+QString::number( index ), index, this );
    pin->setLength( 0 );
    if( m_isBus ) pin->setIsBus( true );
    pin->setVisible( !m_hidden );

    m_pin.push_back( pin );
    return pin;
}

Pin* Node::freePin()
{
    for( Pin* pin : m_pin ) if( pin && !pin->connector() ) return pin;
    if( pinCount() >= m_maxPins ) return nullptr; // Keeps m_pin inside its reserve()
    return addPin();
}

Pin* Node::getPin( QString pinName )
{
    bool ok = false;
    int index = pinName.toInt( &ok );
    if( !ok || index < 0 || index >= m_maxPins ) return nullptr;

    while( pinCount() <= index ) addPin();
    return m_pin[index];
}

void Node::pinMessage( int rem ) // Called by pin
{
    if     ( rem == 1 ) checkRemove();
    else if( rem == 2 ) // Propagate Is Bus
    {
        for( Pin* pin : m_pin ) if( pin ) pin->setIsBus( true );
        m_isBus = true;
}   }

void Node::registerEnode( eNode* enode, int n )
{
    enode->addNodeComp( this );
    for( Pin* pin : m_pin )
        if( pin && pin->conPin() ) pin->registerPinsW( enode, n );
}

// Kirchhoff at the junction: once every connected wire but one has a known
// current, the last one carries what is left over. Works for any number of wires
// (spare, unconnected Pins are skipped).
bool Node::hasCurrents()
{
    int noCurrent = -1;
    int connected = 0;
    int currents  = 0;
    double current = 0; // must start at 0: accumulated below and assigned to the
                        // remaining pin (was uninitialized — garbage/NaN here kills
                        // the flow-dot animation on every junction-connected wire)
    for( int i=0; i<pinCount(); i++ )
    {
        Pin* conPin = m_pin[i]->conPin();
        if( !conPin ) continue;             // free Pin waiting for a wire
        connected++;

        if( conPin->hasCurrent() )
        {
            double curr = conPin->getCurrent();
            m_pin[i]->setHasCurrent( true );
            m_pin[i]->setCurrent( -curr );
            currents ++;
            current += curr;
        }
        else noCurrent = i;
    }
    if( noCurrent >= 0 && currents == connected-1 )
    {
        m_pin[noCurrent]->setHasCurrent( true );
        m_pin[noCurrent]->setCurrent( current );
        currents++;
    }
    return connected > 0 && currents == connected;
}

bool Node::checkRemove() // Only remove if there are less than 3 connectors
{
    QList<int> connected;

    for( int i=0; i<pinCount(); i++ )
    {
        Connector* co = m_pin[i]->connector();
        if( !co ) continue;

        Pin* coPin = m_pin[i]->conPin();
        if( coPin && coPin->component() == this ) // Connector betwen 2 Pins of this node
        {
            co->setStartPin( nullptr );
            co->setEndPin( nullptr );
            Circuit::self()->removeConnector( co );
            continue;
        }
        connected.append( i );
    }
    // 3 or more wires still meet here: the junction stays, spare Pins and all.
    if( connected.size() >= 3 ) return false;

    if     ( connected.size() == 2 ) joinConns( connected.at(0), connected.at(1) ); // Splice the 2 survivors
    else if( connected.size() == 1 ) m_pin[connected.at(0)]->removeConnector();

    Circuit::self()->removeNode( this );
    return true;
}

void Node::joinConns( int c0, int c1 )
{
    Pin* pin0 = m_pin[c0];
    Pin* pin1 = m_pin[c1];

    Connector* con0 = pin0->connector();
    Connector* con1 = pin1->connector();
    if( !con0 || !con1 ) return;

    if( pin1->conPin() != pin0 )
    {
        Connector* con = new Connector( "Connector", "Connector-"+Circuit::self()->newConnectorId(), pin0->conPin() );
        con->animate( con0->m_animate );
        Circuit::self()->conList()->append( con );

        QStringList list0 = con0->pointList();
        QStringList list1 = con1->pointList();
        QStringList plist;

        if( pin0 == con0->startPin() ){
            while( !list0.isEmpty() )
            {
                QString p2 = list0.takeLast();
                plist.append(list0.takeLast());
                plist.append(p2);
        }   }
        else while( !list0.isEmpty() ) plist.append( list0.takeFirst() );

        if( pin1 == con1->endPin() ){
            while( !list1.isEmpty() )
            {
                QString p2 = list1.takeLast();
                plist.append(list1.takeLast());
                plist.append(p2);
        }   }
        else while( !list1.isEmpty() ) plist.append( list1.takeFirst() );

        con->setPointList( plist );
        con->closeCon( pin1->conPin() );
        if( this->isSelected() ) con->setSelected( true );
    }
    con0->setStartPin( nullptr );
    con0->setEndPin( nullptr );
    Circuit::self()->removeConnector( con0 );

    con1->setStartPin( nullptr );
    con1->setEndPin( nullptr );
    Circuit::self()->removeConnector( con1 );
}

void Node::mousePressEvent( QGraphicsSceneMouseEvent* event )
{
    m_wireOnRelease = false;

    if( event->button() == Qt::LeftButton && Circuit::self()->is_constarted() )
    {
        // A wire is being drawn: land it here rather than selecting the junction.
        // Leaves m_wireOnRelease false, so the release that ends this wire does not
        // immediately start the next one.
        Connector* con = Circuit::self()->getNewConnector();

        if( !con || con->isBus() != m_isBus ) // Avoid connect Bus with no-Bus
        { event->ignore(); return; }

        // The wire being drawn already starts at this junction: closing it here
        // would join a Pin to itself. Swallow the click instead of ignoring it:
        // newconnector() does not reserve the start Pin (only closeCon() does), so
        // that Pin is still free and sits right under this Node (Pins stack behind
        // their parent), and an ignored press is handed straight to it — Pin::
        // mousePressEvent has no such guard and would close the wire on its own
        // start Pin, leaving a degenerate Connector with startPin == endPin.
        Pin* start = con->startPin();
        if( start && start->component() == this ){ event->accept(); return; }

        Pin* pin = freePin();
        if( !pin ){ event->ignore(); return; }   // Junction full (m_maxPins)

        event->accept();
        Circuit::self()->closeconnector( pin, true );
        return;
    }
    // Only a plain left click that moves nothing starts a wire (decided on
    // release), so the junction stays selectable with Ctrl+click and draggable by
    // pressing and dragging it.
    m_wireOnRelease = ( event->button() == Qt::LeftButton
                     && event->modifiers() == Qt::NoModifier );

    Component::mousePressEvent( event ); // Plain press: select / start dragging
}

void Node::mouseReleaseEvent( QGraphicsSceneMouseEvent* event )
{
    bool startWire = m_wireOnRelease && !m_moving; // m_moving: it was a drag
    m_wireOnRelease = false;                       // (cleared by Component below)

    Component::mouseReleaseEvent( event );

    if( !startWire ) return;
    if( event->button() != Qt::LeftButton ) return;
    if( Circuit::self()->is_constarted() ) return;

    // A click that moved nothing starts another wire here, the way clicking a Pin
    // does. freePin() creates a Pin if the junction is full, so a junction takes
    // any number of wires. Deselect first: the press selected the Node and a
    // selected junction would be dragged along by the wire being drawn.
    setSelected( false );

    Pin* pin = freePin();
    if( pin ) Circuit::self()->newconnector( pin, true );
}

void Node::setHidden( bool hid, bool , bool )
{
    m_hidden = hid;

    for( Pin* pin : m_pin ) if( pin ) pin->setVisible( !hid );
    this->setVisible( !hid );
}

void Node::paint( QPainter* p, const QStyleOptionGraphicsItem* option, QWidget* widget )
{
    if( m_hidden ) return;

    //p->setBrush( Qt::blue );
    //p->drawRect( boundingRect() );

    Component::paint( p, option, widget );

    // A junction must not break net highlighting: if any wire meeting here belongs
    // to the hovered net, draw the dot enlarged and in that net's own color, the
    // same emphasis the wires get, so the net reads as one continuous path.
    Connector* hovered = nullptr;
    for( int i=0; i<pinCount(); ++i )
    {
        Connector* co = m_pin[i]->connector();
        if( co && co->isHovered() ) { hovered = co; break; }
    }

    if( hovered )
    {
        p->setBrush( hovered->getColor() );
        p->setPen( QPen( hovered->getColor(), 0.6 ) );
        p->drawEllipse( QPointF(0,0), m_isBus ? 2.6 : 2.4, m_isBus ? 2.6 : 2.4 );
    }
    else if( m_isBus ) p->drawEllipse( QPointF(0,0), 1.8, 1.8  );
    else               p->drawEllipse( QPointF(0,0), 1.5, 1.5 );

    Component::paintSelected( p );
}
