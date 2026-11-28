/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <math.h>

#include "connector.h"
#include "connectorline.h"
#include "circuitwidget.h"
#include "simulator.h"
#include "circuit.h"
#include "pin.h"
#include "node.h"
#include "e-node.h"
#include "currentwidget.h"
#include "utils.h"

#include "stringprop.h"

// Predefined palette offered in the wire's "Change Color" menu. Chosen to stay
// off white/black (canvas background) and off the reserved orange/yellow.
static const QStringList s_wireColors = {
    "#2563EB", // Blue
    "#16A34A", // Green
    "#0A626F", // Teal
    "#0891B2", // Cyan
    "#65A30D", // Lime
    "#2DD4BF", // Aquamarine
    "#9333EA", // Magenta
    "#0D9488", // Sea green
    "#4F46E5", // Indigo
    "#0369A1", // Steel blue
    "#15803D"  // Forest green
};

const QStringList& Connector::wirePalette() { return s_wireColors; }

// Flow dots sit one grid cell apart, and m_step is the phase within that cell, so
// it runs 0..8. This is the most the phase may advance in one animation frame.
// It has to stay clearly under half a spacing (4) or the motion aliases: at
// exactly half the dots alternate between two positions and look frozen, past it
// they appear to run backwards — which is what made a bigger resistor change
// nothing, or even seem to speed the flow up.
static const double s_maxStep = 3;

QSet<Connector*> Connector::s_hoverNet;

// Picks a fresh color for each newly created wire by cycling through the curated
// palette above (the same colors offered in the "Change Color" menu). A static
// index advances on every call, so consecutive wires get crisply-distinct,
// hand-picked colors and only repeat after the whole palette is used. The palette
// deliberately avoids white/black (canvas) and the reserved orange/yellow, so auto
// colors never clash with the energized-signal orange or selection-flow yellow.
static QColor nextWireColor()
{
    static int index = -1;
    index = ( index + 1 ) % s_wireColors.size();
    return QColor( s_wireColors.at( index ) );
}

Connector::Connector( QString type, QString id, Pin* startpin, Pin* endpin )
         : CompBase( type, id )
{
    if( id.isEmpty() ) qDebug() << "ERROR! Connector::Connector empty Id";

    m_step = 0;
    m_current      = 0; // Avoid drawing flow dots from a stale/garbage value
    m_currentSpeed = 0; // before the first updateStep() runs.
    m_actLine   = 0;
    m_lastindex = 0;
    m_startPin  = startpin;
    m_endPin    = nullptr;  // Set below by closeCon(); until then getCurrent()/
                            // getVoltage() must not read an uninitialized pointer.

    // animate(), not a bare m_animate assignment: it also puts the connector in the
    // Simulator update list, and updateStep() is what advances m_current/m_step —
    // the values the current-flow dots are drawn from. Setting only the flag left
    // every newly drawn wire out of that list, so the flow animation ran solely on
    // wires that already existed when Circuit::setAnimateCurr() was last called
    // (i.e. on load), and never on a wire the user had just drawn.
    animate( Circuit::self()->animateCurr() );
    setIsBus( m_startPin->isBus() );

    // Unique computed color for each newly created wire
    m_color = nextWireColor();

    if( endpin ) closeCon( endpin );

    Circuit::self()->compMap()->insert( id, this );

    addPropGroup( {"Main", {
new StrProp<Connector>( "itemtype"  ,"","", this, &Connector::itemType,   &Connector::dummySetter ),
new StrProp<Connector>( "uid"       ,"","", this, &Connector::getUid,     &Connector::dummySetter ),
new StrProp<Connector>( "startpinid","","", this, &Connector::startPinId, &Connector::dummySetter ),
new StrProp<Connector>( "endpinid"  ,"","", this, &Connector::endPinId,   &Connector::dummySetter ),
new StrProp<Connector>( "pointList" ,"","", this, &Connector::pListStr,   &Connector::setPointListStr ),
new StrProp<Connector>( "color"     ,"Color","color", this, &Connector::colorStr, &Connector::setColorStr ),
    }, 0} );
}
Connector::~Connector()
{
    s_hoverNet.remove( this ); // Don't leave a dangling pointer in the hovered net
    Circuit::self()->compMap()->remove( m_id );
}

void Connector::updateStep()
{
    if( Simulator::self()->isPaused() ) return;
    m_current = getCurrent();

    m_currentSpeed = CurrentWidget::self()->speed() * m_current;

    if     ( m_currentSpeed >  s_maxStep ) m_currentSpeed =  s_maxStep;
    else if( m_currentSpeed < -s_maxStep ) m_currentSpeed = -s_maxStep;

    for( ConnectorLine* line : m_conLineList ) line->updtLength();
}

// One frame of the current-flow animation: the dot phase advances by the speed
// the current sets, so the dots accelerate and slow with it, and reverse when the
// current does (m_currentSpeed carries its sign).
//
// Called once per animation frame by the Simulator, NOT from updateStep(): that
// runs once per simulation tick, which is a different, user-adjustable rate (sim
// speed changes m_fps). Advancing there moved the phase several times between two
// repaints, so the visible step was the sum modulo the dot spacing — aliased, and
// pinned to a full spacing (i.e. standing still) at any current over ~18 mA.
void Connector::animateStep()
{
    if( Simulator::self()->isPaused() ) return;

    m_step = fmod( m_step + m_currentSpeed, 8 );
    if( m_step < 0 ) m_step += 8;
}

void Connector::remNullLines()      // Remove lines with leght = 0 or aligned
{
    if( m_conLineList.length() < 2 ) { refreshPointList(); return; }

    for( ConnectorLine* line : m_conLineList )
    {
        if( line->isDiagonal() ) continue;
        
        int index = m_conLineList.indexOf( line );
        if( index < m_conLineList.length()-1 )      //
        {
            ConnectorLine* line2 = m_conLineList.at( index+1 );
            
            if( line2->isDiagonal() ) continue;

            if( line->dx() == line2->dx() || line->dy() == line2->dy() ) // Lines aligned or null line
            {
                line2->sSetP1( line->p1() );
                remConLine( line  );
    }   }   }
    if( m_conLineList.length() < 2 )
    {
        m_lastindex = 0;
        m_actLine   = 0;
    }
    refreshPointList();
}

void Connector::straighten()    // Force Manhattan routing: no diagonal segments
{
    // Replace every diagonal segment with an orthogonal L (horizontal then vertical)
    // so wires only ever bend at right angles. No-op on already-orthogonal wires, so
    // it's safe to call after loading/pasting and after any edit.
    for( int i=0; i<m_conLineList.size(); ++i )
    {
        ConnectorLine* line = m_conLineList.at(i);
        if( !line->isDiagonal() ) continue;

        QPoint a = line->p1();
        QPoint b = line->p2();
        QPoint corner( b.x(), a.y() );   // go horizontal first, then vertical

        // addConLine links the new segment to its neighbours and sets the diagonal
        // line's P2 to the corner, leaving: line = a->corner (H), newLine = corner->b (V).
        ConnectorLine* newLine = new ConnectorLine( corner.x(), corner.y(), b.x(), b.y(), this );
        if( line->isSelected() ) newLine->setSelected( true );
        addConLine( newLine, i+1 );
        ++i;                             // skip the freshly-added orthogonal segment
    }
    remNullLines();
}

void Connector::remConLine( ConnectorLine* line  )
{
    int index = m_conLineList.indexOf( line );

    connectLines( index-1, index+1 );
    if( line->scene() ) Circuit::self()->removeItem( line );
    m_conLineList.removeOne( line );
    if( m_actLine > 0 ) m_actLine -= 1;
}

void Connector::setPointListStr( QString pl )
{
    setPointList( pl.split(",") );
    //remNullLines();
}

void Connector::setPointList( QStringList plist )
{
    remLines();
    m_pointList = plist;

    int index = 0;
    int p1x = plist.at(0).toInt();
    int p1y = plist.at(1).toInt();
    int p2x = plist.at(plist.size()-2).toInt();
    int p2y = plist.last().toInt();

    ConnectorLine* line1 = nullptr;

    for( int i=2; i<plist.size(); i+=2 )
    {
        p2x = plist.at(i).toInt();
        p2y = plist.at(i+1).toInt();

        ConnectorLine* line2 = new ConnectorLine( p1x, p1y, p2x, p2y, this );
        line2->setIsBus( m_isBus );
        line2->m_animateCurrent = m_animate;
        m_conLineList.insert( index, line2 );
        Circuit::self()->addItem( line2 );

        if( line1 )
        {
            line1->setNextLine( line2 );
            line2->setPrevLine( line1 );
        }
        index++;
        line1 = line2;
        p1x = p2x;
        p1y = p2y;
    }
    // Auto-straighten: a loaded/pasted point list may contain diagonal segments
    // (e.g. saved by older versions). Force them to orthogonal L-routes.
    straighten();
}

void Connector::refreshPointList()
{
    if( m_conLineList.isEmpty() ) return;

    QStringList list;
    list.append( QString::number( m_conLineList.at(0)->p1().x() ) );
    list.append( QString::number( m_conLineList.at(0)->p1().y() ) );

    for( int i=0; i<m_conLineList.size(); i++ )
    {
        list.append( QString::number( m_conLineList.at(i)->p2().x() ) );
        list.append( QString::number( m_conLineList.at(i)->p2().y() ) );
    }
    m_pointList = list;
}

void Connector::addConLine( ConnectorLine* line, int index )
{
    if( index > 0  && index < m_conLineList.size() ) disconnectLines( index-1, index );

    m_conLineList.insert( index, line );
    Circuit::self()->addItem( line );

    if( index > 0 )
    {
        connectLines( index-1, index );
        m_conLineList.at( index-1 )->sSetP2( line->p1() );
    }
    if( index < m_conLineList.size()-1 )
    {
        if( m_conLineList.size() < 2 ) return;

        connectLines( index, index+1 );
        m_conLineList.at( index+1 )->sSetP1( line->p2() );
    }
    line->setIsBus( m_isBus );
    line->m_animateCurrent = m_animate;
    if( Circuit::self()->is_constarted() ) line->setCursor( Qt::ArrowCursor );
}

ConnectorLine* Connector::addConLine( int x1, int y1, int x2, int y2, int index )
{
    ConnectorLine* line = new ConnectorLine( x1, y1, x2, y2, this );
    addConLine( line, index );
    return line;
}

void Connector::connectLines( int index1, int index2 )
{
    if( index1 < 0 || index2 < 0 || index2 > m_conLineList.length()-1 )
        return;

    ConnectorLine* line1 = m_conLineList.at( index1 );
    ConnectorLine* line2 = m_conLineList.at( index2 );

    line1->setNextLine( line2 );
    line2->setPrevLine( line1 );
}

void Connector::disconnectLines( int index1, int index2 )
{
    if( index1 < 0 || index2 < 0 || index2 > m_conLineList.length()-1 )
        return;

    m_conLineList.at( index1 )->setNextLine( nullptr );
    m_conLineList.at( index2 )->setPrevLine( nullptr );
}

void Connector::updateConRoute( Pin* pin, QPointF thisPoint )
{
    if( m_conLineList.isEmpty() ) return;
    if( !m_conLineList.first()->isVisible() ) return;
    if( Circuit::self()->pasting() )  { remNullLines(); return; }

    int length = m_conLineList.length();
    ConnectorLine* line;
    ConnectorLine* preline = nullptr;

    // diagonal routing removed: wires are always orthogonal (H/V only)
    if( pin == m_startPin )
    {
        line = m_conLineList.first();
        line->sSetP1( thisPoint.toPoint() );
        m_lastindex = 0;

        if( length > 1 ){
            preline = m_conLineList.at(1);
            m_actLine = 1;
        }
        else m_actLine = 0;
        // No diagonal early-return: fall through to the orthogonalizing logic below
        // so a moved component re-routes its wire with right-angle corners.
    }else{
        line = m_conLineList.last();

        // Free mouse routing snaps to the grid; closing onto (or following) a
        // real pin uses the pin's exact scene position so the wire end lands
        // dead-centre on the pin. This mirrors the start pin, which is never
        // grid-snapped (see the m_startPin branch above) and so always connects
        // perfectly — fixing the slight up/down offset when ending on a pin.
        QPoint endPoint = pin ? thisPoint.toPoint() : toGrid( thisPoint ).toPoint();
        line->sSetP2( endPoint );

        m_lastindex = length-1;

        if( length > 1 ){
            preline = m_conLineList.at( m_lastindex-1 );
            if( pin != nullptr ) m_actLine = m_lastindex-1;
        }
        // No diagonal/free-line escape: every drag falls through to the orthogonal
        // corner logic below, so wires only ever bend at right angles.
    }
    if( (line->dx() == 0) && (line->dy() == 0) && (length > 1) ) // Null Line
    {
        if( line->scene() ) Circuit::self()->removeItem( line );
        m_conLineList.removeOne( line );

        if( m_actLine > 0 )  m_actLine -= 1;
    }
    else if( line->dx() != 0 && line->dy() != 0 )
    {
        QPoint point;

        if( m_lastindex == m_actLine )          // Add new corner
        {
            point = line->p2();

            if( fabs(line->dx()) > fabs(line->dy()) ) point.setY( line->p1().y() );
            else                                      point.setX( line->p1().x() );

            ConnectorLine* newLine = addConLine( point.x(), point.y(), line->p2().x(), line->p2().y(), m_lastindex + 1 );

            if( line->isSelected() ) newLine->setSelected( true );
            line->setP2( point );
        }
        else if( m_lastindex < m_actLine )        // Update first corner
        {
            point = line->p2();

            if( preline->dx() == 0 ) point.setY( line->p1().y() );
            else                     point.setX( line->p1().x() );

            line->setP2( point );

            if( line->dx() == preline->dx() || line->dy() == preline->dy() ) // Lines aligned or null line
            {
                if( line->isSelected() || preline->isSelected() )
                {
                    preline->sSetP1( line->p1() );
                    remConLine( line  );
        }   }   }
        else{                                      // Update last corner
            point = line->p1();

            if( preline->dx() == 0 ) point.setY( line->p2().y() );
            else                     point.setX( line->p2().x() );

            line->setP1( point );

            if( line->dx() == preline->dx() || line->dy() == preline->dy() ) // Lines aligned or null line
            {
                if( line->isSelected() || preline->isSelected() )
                {
                    preline->sSetP2( line->p2() );
                    remConLine( line  );
    }   }   }   }
    remNullLines();
}

void Connector::remLines()
{
    while( !m_conLineList.isEmpty() )
    {
        ConnectorLine* line = m_conLineList.takeLast();
        if( line->scene() ) Circuit::self()->removeItem( line );
        delete line;
}   }

void Connector::move( QPointF delta )
{
    if( !Circuit::self()->pasting() ) return;

    for( ConnectorLine* line : m_conLineList ) line->move( delta );
    m_startPin->isMoved();
    m_endPin->isMoved();
}

void Connector::isMoved()
{
    if( m_startPin ) m_startPin->isMoved();
    if( m_endPin   ) m_endPin->isMoved();
}

void Connector::setSelected(  bool selected )
{
    for( ConnectorLine* line : m_conLineList ) {
        line->setSelected( selected );
        line->setZValue( selected ? 101 : 100 );
    }
}

bool Connector::isSelected()
{
    for( ConnectorLine* line : m_conLineList ) if( line->isSelected() ) return true;
    return false;
}

QList<Connector*> Connector::netConnectors()
{
    // Breadth-first walk of the wire net: connectors are edges, a Node junction
    // joins all of its pins (there may be any number), so crossing a Node hops to
    // its other connectors. Non-Node endpoints (component terminals) are net leaves
    // and stop the traversal.
    QList<Connector*> net;
    QSet<Connector*> visited;

    QList<Connector*> queue;
    queue.append( this );
    visited.insert( this );

    while( !queue.isEmpty() )
    {
        Connector* con = queue.takeFirst();
        net.append( con );

        Pin* ends[2] = { con->startPin(), con->endPin() };
        for( Pin* pin : ends )
        {
            if( !pin ) continue;
            Node* node = dynamic_cast<Node*>( pin->component() );
            if( !node ) continue;              // leaf: component terminal, not a junction

            for( int i=0; i<node->pinCount(); ++i )
            {
                Pin* nodePin = node->nodePin(i);
                if( !nodePin ) continue;
                Connector* neighbor = nodePin->connector();
                if( neighbor && !visited.contains( neighbor ) )
                {
                    visited.insert( neighbor );
                    queue.append( neighbor );
    }   }   }   }
    return net;
}

void Connector::repaintNet( const QSet<Connector*>& cons )
{
    for( Connector* con : cons )
    {
        con->updateLines();   // repaint the connector's own segments

        // Also repaint the junction Nodes the net passes through, so the junction
        // dot highlights/un-highlights together with the wires (updateLines alone
        // only touches ConnectorLine items, not the Node component).
        Pin* ends[2] = { con->startPin(), con->endPin() };
        for( Pin* pin : ends )
            if( pin && dynamic_cast<Node*>( pin->component() ) ) pin->component()->update();
    }
}

void Connector::setHovered( bool hovered )
{
    if( hovered )
    {
        if( s_hoverNet.contains( this ) ) return;   // this net is already the hovered one

        QSet<Connector*> prev = s_hoverNet;
        s_hoverNet = QSet<Connector*>();
        for( Connector* con : netConnectors() ) s_hoverNet.insert( con );

        repaintNet( prev );          // un-highlight the wire net we left
        repaintNet( s_hoverNet );    // highlight the whole net under the cursor
    }
    else{
        if( !s_hoverNet.contains( this ) ) return;  // another net already took over: nothing to clear
        QSet<Connector*> prev = s_hoverNet;
        s_hoverNet = QSet<Connector*>();
        repaintNet( prev );          // un-highlight the whole net
    }
}

void Connector::setVisib(  bool vis )
{ for( ConnectorLine* line : m_conLineList ) line->setVisible( vis ); }

void Connector::remove()
{
    if( Simulator::self()->isRunning() )  CircuitWidget::self()->powerCircOff();

    // Leave the update list the moment the wire is removed, not when it is finally
    // freed. removeConnector() only parks the connector in m_removedComps; the
    // ~Updatable de-registration does not run until the deferred deleteRemoved(),
    // so without this a removed wire keeps being stepped — and splitCon()/joinConns()
    // null its pins before removing it. Pairs with the registration in closeCon().
    // See planning/CURRENT_ANIMATION_PLAN.md, F1/F2.
    Simulator::self()->remFromUpdateList( this );

    if( m_startPin ) m_startPin->connectorRemoved();
    if( m_endPin )   m_endPin->connectorRemoved();
    remLines();
}

void Connector::closeCon( Pin* endpin )
{
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();

    m_endPin = endpin;
    m_startPin->setConnector( this );
    m_endPin->setConnector( this );
    m_startPin->setConPin( m_endPin );
    m_endPin->setConPin( m_startPin );
    m_endPin->setIsBus( m_isBus );
    m_startPin->setIsBus( m_isBus ); // StartPin will set conPin isBus

    updateConRoute( m_endPin, m_endPin->scenePos() );

    // Enter Simulator::m_updateList now that the wire is complete. This is the ONLY
    // thing that makes updateStep() run, and updateStep() is the only writer of
    // m_current/m_step — the two values the flow dots are drawn from. The
    // constructor deliberately only sets the m_animate flag (so segments added
    // before the wire closes inherit it); registering there would step a connector
    // whose m_endPin is still null.
    //
    // Before this, registration happened only in Circuit::setAnimateCurr(), i.e.
    // on load / paste / undo and from the settings dialog — so wires restored from
    // a file animated and wires the user drew never did, which is what made the
    // feature look intermittent. splitCon() closes both halves through here too,
    // so dropping a wire onto a wire is covered.
    // See planning/CURRENT_ANIMATION_PLAN.md, F1.
    animate( m_animate );

    for( ConnectorLine* line : m_conLineList ) line->setCursor( Qt::CrossCursor );

    // Inherit the net's color: now that this wire is closed it may have joined an
    // existing net (through a Node junction). Adopt that net's color so the whole
    // electrical net renders as one continuous color instead of per-segment colors.
    for( Connector* con : netConnectors() )
    {
        if( con == this ) continue;
        m_color = con->getColor();
        updateLines();
        break;
    }
}

void Connector::splitCon( int index, Pin* pin0, Pin* pin2 )
{
    if( !m_endPin ) return;

    QString id = "Connector-"+Circuit::self()->newConnectorId();
    Connector* con0 = new Connector( "Connector", id, m_startPin );
    con0->setColor( m_color );
    Circuit::self()->conList()->append( con0 );

    id = "Connector-"+Circuit::self()->newConnectorId();
    Connector* con1 = new Connector( "Connector", id, pin2 );
    con1->setColor( m_color );
    Circuit::self()->conList()->append( con1 );

    disconnectLines( index-1, index );
    Connector* con = con0;
    int newindex = 0;
    int size = m_conLineList.size();
    for( int i=0; i<size; ++i )
    {
        if( i == index ){ con = con1; newindex = 0; }
        ConnectorLine* line = m_conLineList.takeFirst();
        con->lineList()->insert( newindex, line );
        line->setConnector( con );
        if( newindex > 1 ) con->incActLine();
        newindex++;
    }
    con1->closeCon( m_endPin );    // Close con1 first please
    con0->closeCon( pin0 );        // con0

    m_startPin = nullptr;
    m_endPin   = nullptr;
    Circuit::self()->removeConnector( this );
}

void Connector::updateLines()
{
    for( ConnectorLine* line : m_conLineList ) line->update();

    /*eNode* enode = startPin()->getEnode();
    if( enode && enode->voltchanged() )
    {
        enode->setVoltChanged( false );
        for( ConnectorLine* line : m_conLineList ) line->update();
    }*/
}

void Connector::setIsBus( bool bus )
{
    for( ConnectorLine* line : m_conLineList ) line->setIsBus( bus );
    m_isBus = bus;
}

void Connector::animate( bool an )
{
    m_animate = an;

    for( ConnectorLine* line : m_conLineList ) line->m_animateCurrent = an;

    if( an ) Simulator::self()->addToUpdateList( this );
    else     Simulator::self()->remFromUpdateList( this );
}

QString Connector::startPinId() { return m_startPin->pinId(); }
QString Connector::endPinId()   { return m_endPin->pinId(); }

double Connector::getVoltage() { return m_startPin ? m_startPin->getVoltage() : 0; }

// Both pins must be null-checked: a connector is stepped and painted while it is
// still being drawn (m_endPin is only set by closeCon), and removeConnector() nulls
// BOTH pins on a wire that lives on in m_removedComps until the deferred
// deleteRemoved(). Before the update-list registration moved to closeCon() this was
// unreachable by luck — hand-drawn connectors were never in m_updateList at all —
// so the deref went unnoticed. See planning/CURRENT_ANIMATION_PLAN.md, F1/F2.
double Connector::getCurrent()
{
    // Null pins are normal here: a connector is in the update list from the moment
    // it is created, so it is read while the user is still dragging it out (no end
    // pin yet), and splitCon()/Node::checkRemove() clear both pins before removal.
    if( !m_startPin ) return 0;

    double current = ((Pin*)m_startPin)->getCurrent();
    if( current == 0 )
    {
        if( !m_endPin ) return 0;
        current = -((Pin*)m_endPin)->getCurrent();
    }
    if( fabs( current ) < 1e-6 ) current = 0;
    return current;
}

void Connector::setColor( QColor color )
{
    m_color = color;
    updateLines();
}

QString Connector::colorStr()
{
    return m_color.name();
}

void Connector::setColorStr( QString colorStr )
{
    setColor( QColor( colorStr ) );
}
