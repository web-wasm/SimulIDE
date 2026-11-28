/***************************************************************************
 *   On-canvas annotation of a SPICE operating point (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 3.
 ***( see copyright.txt file at root folder )*******************************/

#include <QGraphicsSimpleTextItem>
#include <QGraphicsRectItem>
#include <QFont>
#include <QPen>
#include <QBrush>
#include <QMap>
#include <QPair>
#include <QTransform>

#include "spiceannotate.h"
#include "circuit.h"
#include "component.h"
#include "pin.h"
#include "e-node.h"
#include "e-pin.h"
#include "simulator.h"
#include "utils.h"

namespace {

// Items are tagged instead of being remembered in a static list: the scene owns
// them and may delete them (clearCircuit, scene destruction) without telling us,
// and a stale pointer list would then be a use-after-free on the next clear().
const int   ANNOT_KEY = 0x5A11;
const char* ANNOT_TAG = "spiceAnnot";

const double Z_ANNOT = 1000;   // above every component

// `anchor` is a SCENE position (a pin, a component). `offset` is in SCREEN
// pixels and is applied through the item's own transform, NOT by moving the
// anchor.
//
// The distinction is load-bearing and was got wrong first time: with
// ItemIgnoresTransformations the item's POSITION still scales with the view
// while its PAINTING does not. Baking the offset into the position therefore
// makes the gap between a label and the thing it labels grow as you zoom in and
// collapse as you zoom out — so on a large circuit, viewed zoomed out, every
// label lands on top of its pin and on top of its neighbours. An offset in the
// item's own transform is applied in the same unscaled space as the text, so it
// holds at every zoom level.
QGraphicsItem* addLabel( const QString& text, QPointF anchor, QPointF offset,
                         const QColor& color )
{
    Circuit* circuit = Circuit::self();
    if( !circuit ) return nullptr;

    QGraphicsSimpleTextItem* t = new QGraphicsSimpleTextItem( text );
    QFont f = t->font();
    f.setPointSizeF( 7 );
    f.setBold( true );
    t->setFont( f );
    t->setBrush( QBrush( color ) );

    // Constant on-screen size: a 7pt label is unreadable once the user zooms out,
    // and enormous once they zoom in.
    t->setFlag( QGraphicsItem::ItemIgnoresTransformations, true );

    QRectF r = t->boundingRect().adjusted( -2, -1, 2, 1 );
    QGraphicsRectItem* bg = new QGraphicsRectItem( r );
    bg->setBrush( QBrush( QColor( 255, 255, 255, 210 ) ) );
    bg->setPen( QPen( QColor( 0, 0, 0, 60 ) ) );
    bg->setFlag( QGraphicsItem::ItemIgnoresTransformations, true );

    for( QGraphicsItem* i : { (QGraphicsItem*)bg, (QGraphicsItem*)t } ){
        i->setData( ANNOT_KEY, ANNOT_TAG );
        i->setZValue( Z_ANNOT );
        i->setPos( anchor );
        i->setTransform( QTransform::fromTranslate( offset.x(), offset.y() ) );
        i->setAcceptedMouseButtons( Qt::NoButton );   // never steal a click
        circuit->addItem( i );
    }
    bg->setZValue( Z_ANNOT - 1 );
    return t;
}

// Labels are constant on-screen size, so two at the same anchor sit exactly on
// top of each other and the lower one is invisible — which reads as "that trace
// was not annotated". A component can easily carry two (its branch current and
// its internal node), so slots are handed out per anchor and stacked downwards.
//
// Keyed on the ANCHOR, so the stacking follows what a label is attached to
// rather than where it ended up. Bucketed to 4 scene units to also catch two
// pins that sit all but on top of each other.
typedef QMap<QPair<int,int>,int> SlotMap;

// Returns the SCREEN-pixel offset to use, given the label's base offset.
QPointF slot( SlotMap& used, QPointF anchor, QPointF base )
{
    const QPair<int,int> key( qRound( anchor.x()/4.0 ), qRound( anchor.y()/4.0 ) );
    const int n = used.value( key, 0 );
    used.insert( key, n+1 );
    return base + QPointF( 0, n*11 );   // one label height at 7pt
}

// Which eNode carries the label for each net name.
//
// Several Ground symbols are several eNodes but ONE net, "0", so exactly one of
// them must be chosen — and the choice has to be DETERMINISTIC. Result::nets is
// produced by walking a QHash keyed on eNode*, whose iteration order is
// unspecified, so "whichever came first" moves the "0" label to a different
// ground between two runs of the same analysis on the same circuit. Lowest node
// number wins instead, which is stable for as long as the circuit is.
QHash<QString,int> canonicalNode( const QList<SpiceNetlister::Result::Net>& nets )
{
    QHash<QString,int> pick;
    for( const SpiceNetlister::Result::Net& n : nets )
    {
        auto it = pick.find( n.name );
        if( it == pick.end() )    pick.insert( n.name, n.nodeNum );
        else if( n.nodeNum < *it ) *it = n.nodeNum;
    }
    return pick;
}

// The pin a net's label hangs off. Skips pins that are not in the scene: a net
// can exist only inside a subcircuit, and there is nothing on screen to point at.
//
// The TOP-LEFT-most pin, not simply the first one found. A net on a large
// schematic can run right across the sheet, and "wherever it happens to sit in
// the eNode's pin vector" puts the label somewhere the user cannot predict and
// may not even have on screen. Top-left is a rule you can learn: the label for a
// net is always at the top-left end of it, and it stays there as long as the
// circuit does.
Pin* anchorOf( eNode* n )
{
    if( !n ) return nullptr;

    Pin* best = nullptr;
    for( ePin* ep : n->getEpins() )
    {
        if( !ep ) continue;
        Pin* p = ep->getPin();
        if( !p || !p->scene() ) continue;
        if( !best ){ best = p; continue; }

        const QPointF a = p->scenePos(), b = best->scenePos();
        if( a.y() < b.y() || (a.y() == b.y() && a.x() < b.x()) ) best = p;
    }
    return best;
}

} // namespace

QString SpiceAnnotator::eng( double value, const QString& unit )
{
    if( qFabs( value ) < 1e-15 ) return "0 "+unit;

    double v = value*1e12;        // valToUnit() starts its ladder at pico
    QString mult;
    int decimals = 1;
    valToUnit( v, mult, decimals );
    return QString::number( v, 'f', decimals )+mult+unit;
}

void SpiceAnnotator::clear()
{
    Circuit* circuit = Circuit::self();
    if( !circuit ) return;

    for( QGraphicsItem* i : circuit->items() )
        if( i && i->data( ANNOT_KEY ).toString() == ANNOT_TAG )
        {
            circuit->removeItem( i );
            delete i;
        }
}

bool SpiceAnnotator::visible()
{
    Circuit* circuit = Circuit::self();
    if( !circuit ) return false;
    for( QGraphicsItem* i : circuit->items() )
        if( i && i->data( ANNOT_KEY ).toString() == ANNOT_TAG ) return true;
    return false;
}

int SpiceAnnotator::showOp( const SpiceNetlister::Result& nl,
                            const SpiceEngine::Result& res,
                            QList<OpNode>* nodesOut, QList<OpCurrent>* currentsOut,
                            bool annotate )
{
    QHash<int,double>     nodeVolt;
    QHash<int,QString>    nodeName;
    QHash<QString,double> compCurr;
    QHash<QString,QString> compName;   // component uid -> its SPICE ref
    QStringList           seen;

    // One entry per SPICE net, not per eNode: every Ground symbol is its own
    // eNode but they are all node "0", so three Grounds would otherwise give
    // three identical "0 V" labels. Which one keeps the label is pinned by
    // canonicalNode() rather than left to QHash ordering — see there.
    const QHash<QString,int> canon = canonicalNode( nl.nets );

    for( const SpiceNetlister::Result::Net& n : nl.nets )
    {
        if( seen.contains( n.name ) ) continue;
        if( n.nodeNum != canon.value( n.name, n.nodeNum ) ) continue;

        double v = 0;
        bool found = (n.name == "0");     // ground carries no vector: it IS the reference
        if( !found ){
            if( const SpiceEngine::Vector* vec = res.find( n.name ) )
                if( vec->size() > 0 ){ v = vec->re[0]; found = true; }
        }
        if( !found ) continue;

        seen.append( n.name );
        nodeVolt.insert( n.nodeNum, v );
        // Lowercased to match what ngspice reports and what every result table
        // and plot legend therefore shows — the netlister emits "N1", ngspice's
        // parser hands it back as "n1", and the label must agree with the legend.
        nodeName.insert( n.nodeNum, n.name.toLower() );
        if( nodesOut ) *nodesOut << OpNode{ n.name, n.nodeNum, v };
    }

    // SPICE reports current flowing INTO a voltage source's positive terminal,
    // so a source delivering power reads negative. Negate it: the sign then
    // agrees with SimulIDE's own ammeters.
    for( const SpiceNetlister::Result::Source& s : nl.sources )
    {
        if( s.kind != "V" ) continue;     // an I source's current is its own value
        const SpiceEngine::Vector* vec = res.find( s.ref+"#branch" );
        if( !vec || vec->size() == 0 ) continue;

        const double a = -vec->re[0];
        compCurr.insert( s.uid, a );
        compName.insert( s.uid, s.ref.toLower() );
        if( currentsOut ) *currentsOut << OpCurrent{ s.ref, s.uid, a };
    }

    return annotate ? show( nodeVolt, compCurr, nodeName, compName ) : 0;
}

int SpiceAnnotator::showTraces( const SpiceNetlister::Result& nl,
                                const QHash<QString,QColor>& colors,
                                QStringList* unplaced )
{
    clear();

    Circuit* circuit = Circuit::self();
    if( !circuit || !Simulator::self() ) return 0;

    SlotMap used;
    int     drawn = 0;

    // ---- 1. nets: a label at the net's first on-screen pin -------------------
    // One label per NET, not per eNode: every Ground symbol is its own eNode but
    // they are all net "0", so a schematic with three Grounds would otherwise get
    // three "0" labels and gain nothing from two of them.
    const QHash<QString,int> canon = canonicalNode( nl.nets );

    QHash<int,QString> nodeName;
    for( auto it = canon.constBegin(); it != canon.constEnd(); ++it )
        nodeName.insert( it.value(), it.key().toLower() );

    QStringList placed;

    for( eNode* n : *Simulator::self()->getENodeList() )
    {
        if( !n ) continue;
        const int num = n->getNodeNumber();
        if( !nodeName.contains( num ) ) continue;

        Pin* anchor = anchorOf( n );
        if( !anchor ) continue;   // net exists only inside a subcircuit

        const QString name = nodeName.value( num );

        // The label wears its trace's colour, so "which node is the purple
        // curve?" is answered by looking, not by cross-referencing. Nets with no
        // trace (ground, or one the user unchecked) fall back to neutral grey —
        // deliberately not a trace colour, so it cannot be mistaken for one.
        const QPointF at = anchor->scenePos();
        if( addLabel( name, at, slot( used, at, QPointF( 6, -16 ) ),
                      colors.value( name, QColor( 90, 90, 90 ) ) ) ) ++drawn;
        placed << name;
    }

    // ---- 2. traces that are NOT nets, hung off the component that owns them --
    // Two kinds, and without this both are legend entries with nothing on the
    // canvas to match — which is indistinguishable from a bug:
    //
    //   <ref>#branch  a CURRENT. SPICE's formulation adds a branch-current
    //                 unknown for every voltage source and every inductor, so
    //                 these appear in a transient whether or not they were asked
    //                 for. A current belongs to a device, not to a node.
    //   <ref>_int     an internal node the NETLISTER invented: SimulIDE models a
    //                 source and its own series resistance as one part, SPICE
    //                 cannot, so a midpoint node is created between them. It is a
    //                 real node in the deck but there is no pin at it — it lives
    //                 inside the component's symbol.
    for( auto it = colors.constBegin(); it != colors.constEnd(); ++it )
    {
        const QString trace = it.key();
        if( placed.contains( trace ) ) continue;

        QString ref;
        if     ( trace.endsWith("#branch") ) ref = trace.left( trace.size()-7 );
        else if( trace.endsWith("_int") )    ref = trace.left( trace.size()-4 );
        else{ if( unplaced ) *unplaced << trace; continue; }

        Component* c = circuit->getCompById( nl.refUid.value( ref ) );
        if( !c || !c->scene() ){ if( unplaced ) *unplaced << trace; continue; }

        const QPointF at = c->scenePos();
        if( addLabel( trace, at, slot( used, at, QPointF( 6, 20 ) ),
                      it.value() ) ) ++drawn;
        placed << trace;
    }

    return drawn;
}

int SpiceAnnotator::show( const QHash<int,double>& nodeVolt,
                          const QHash<QString,double>& compCurr,
                          const QHash<int,QString>& nodeName,
                          const QHash<QString,QString>& compName )
{
    clear();

    Circuit* circuit = Circuit::self();
    if( !circuit || !Simulator::self() ) return 0;

    SlotMap used;
    int     drawn = 0;

    // ---- node voltages: one label per eNode, hung off its first real Pin ------
    for( eNode* n : *Simulator::self()->getENodeList() )
    {
        if( !n ) continue;
        const int num = n->getNodeNumber();
        if( !nodeVolt.contains( num ) ) continue;

        Pin* anchor = anchorOf( n );
        if( !anchor ) continue;

        // Name first when we have one: the value alone cannot be matched against
        // a result table, and "n1" is the only handle the user has on this net.
        const QString name  = nodeName.value( num );
        const QString value = eng( nodeVolt.value( num ), "V" );

        const QPointF at = anchor->scenePos();
        if( addLabel( name.isEmpty() ? value : name+"  "+value,
                      at, slot( used, at, QPointF( 6, -16 ) ),
                      QColor( 20, 90, 200 ) ) ) ++drawn;
    }

    // ---- branch currents: one label per source that reported one -------------
    for( auto it = compCurr.constBegin(); it != compCurr.constEnd(); ++it )
    {
        Component* c = circuit->getCompById( it.key() );
        if( !c || !c->scene() ) continue;

        // Named the same way a plotted current is, so the two views of the same
        // quantity agree: ngspice calls it "<ref>#branch" everywhere else.
        const QString name  = compName.value( it.key() );
        const QString value = eng( it.value(), "A" );

        const QPointF at = c->scenePos();
        if( addLabel( name.isEmpty() ? value : name+"#branch  "+value,
                      at, slot( used, at, QPointF( 6, 20 ) ),
                      QColor( 200, 40, 40 ) ) ) ++drawn;
    }

    return drawn;
}
