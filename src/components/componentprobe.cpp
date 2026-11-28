/***************************************************************************
 *   Runtime per-component measurement (voltages / currents).              *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QHash>
#include <QVector>
#include <QStringList>
#include <QtMath>
#include <cmath>

#include "componentprobe.h"
#include "utils.h"

#include "component.h"
#include "pin.h"
#include "circuit.h"
#include "simulator.h"
#include "e-node.h"
#include "e-pin.h"
#include "e-element.h"
#include "comproperty.h"
#include "bjt.h"

namespace {

// ---------------------------------------------------------------------------
// Reading one pin
// ---------------------------------------------------------------------------

struct PinRead
{
    Pin*    pin     = nullptr;
    QString name;                  // terminal name: "collector", "lPin", "Gate"...
    double  voltage = 0;
    double  current = 0;
    bool    known   = false;       // is `current` a value we are willing to report?
    bool    kcl     = false;       // derived from Kirchhoff rather than the solver
    bool    connected = false;
};

// Terminal name = the pin id with the owning component's uid stripped.
// Pin ids are built as uid+"-collector", uid+"-lPin", uid+"0Pin" (transformer),
// so strip the uid and then any single leading '-'. Falls back to the whole id
// for the few parts that build a pin id from something other than their uid.
QString terminalName( Component* c, Pin* pin )
{
    const QString id  = pin->pinId();
    const QString uid = c->getUid();

    if( !uid.isEmpty() && id.startsWith( uid ) ){
        QString tail = id.mid( uid.size() );
        if( tail.startsWith('-') ) tail = tail.mid(1);
        if( !tail.isEmpty() ) return tail;
    }
    return id;
}

// Current straight from the solver, or nothing.
//
// currentTrusted() is checked BEFORE hasCurrent()/getCurrent() on purpose: for an
// IoPin both of those are overridden to recompute-and-mutate (iopin.cpp:321,
// iopin.h:97) and would hand back a number that CURRENT_ANIMATION_PLAN.md F6 says
// we may not trust. Short-circuiting also keeps this read side-effect free, which
// the plain read below already is.
bool solverCurrent( Pin* pin, double& out )
{
    if( !pin ) return false;
    if( !pin->currentTrusted() ) return false;
    if( !pin->hasCurrent() )     return false;
    out = pin->getCurrent();
    return true;
}

// Kirchhoff at the pin's own node: if `target` is the ONLY circuit pin on its
// eNode whose current we don't have, it carries the negated sum of the others.
//
// Currents are positive INTO the node, so they sum to zero there. This is the same
// argument Node::hasCurrents() (components/node.cpp:98) applies to wire junctions,
// generalised to any node and made read-only: nothing is written back into any Pin,
// so Connector, Node and the hover tooltip see exactly what they saw before.
//
// Distinct CIRCUIT pins, not ePins: a multi-terminal model registers several
// internal ePins on the same node that all attribute to one terminal (eBJT puts
// both m_CE and m_CB on the collector node, both pointing at COLL), and
// eNode::updateCurrents() has already summed those into that one Pin. Counting
// them separately here would count the terminal several times.
//
// Junction (Node) and Tunnel pins are EXCLUDED, and this is not a detail: they
// are the node, not a branch through it. They stamp nothing, so
// eNode::updateCurrents() never gives them a current — but the junction pass that
// runs straight after it (Node::hasCurrents, components/node.cpp:98) writes each
// Node pin the NEGATED current of the component pin across its wire. Every branch
// on the net would therefore appear twice with opposite signs, the sum would be
// identically zero whatever the currents are, and this function would confidently
// return a fabricated number. isAnnotationItem() is exactly the right predicate:
// those are the items that are wiring plumbing rather than parts.
bool kclCurrent( Pin* target, double& out )
{
    if( !target ) return false;
    eNode* node = target->getEnode();
    if( !node ) return false;

    QVector<ePin*> circPins;
    const QList<ePin*> epins = node->getEpins();
    for( ePin* e : epins ){
        if( !e ) continue;
        ePin* cp = e->circuitPin();
        if( !cp ) continue;                       // internal ePin, belongs to no terminal

        Pin* p = cp->getPin();                    // wiring plumbing is not a branch
        if( p && p->component()
              && ComponentProbe::isAnnotationItem( p->component()->itemType() ) ) continue;

        if( !circPins.contains( cp ) ) circPins.append( cp );
    }
    if( circPins.size() < 2 ) return false;       // nothing to balance against

    double sum = 0;
    int unknowns = 0;
    for( ePin* cp : circPins ){
        if( cp == static_cast<ePin*>( target ) ){ unknowns++; continue; }

        if( cp->currentTrusted() && cp->hasCurrent() ) sum += cp->getCurrent();
        else if( ++unknowns > 1 ) return false;    // more than one unknown: unsolvable
    }
    if( unknowns != 1 ) return false;             // only the target may be unknown

    out = -sum;
    return true;
}

PinRead readPin( Component* c, Pin* pin )
{
    PinRead r;
    r.pin = pin;
    if( !pin ) return r;

    r.name      = c ? terminalName( c, pin ) : pin->pinId();
    r.connected = pin->isConnected();
    r.voltage   = pin->getVoltage();

    double i = 0;
    if( solverCurrent( pin, i ) ){ r.current = i; r.known = true; }
    else if( kclCurrent( pin, i ) ){ r.current = i; r.known = true; r.kcl = true; }

    return r;
}

QJsonObject pinObject( const PinRead& r )
{
    QJsonObject o;
    if( !r.pin ) return o;

    o["pin"]       = r.name;
    o["pinId"]     = r.pin->pinId();
    o["label"]     = r.pin->getLabelText();
    eNode* n = r.pin->getEnode();
    o["node"]      = n ? n->itemId() : QString();
    o["connected"] = r.connected;
    o["voltage"]   = r.voltage;
    o["known"]     = r.known;
    if( r.known ){
        o["current"] = r.current;
        o["source"]  = r.kcl ? "kcl" : "solver";
    }
    else o["current"] = QJsonValue();   // null, never 0 — see the header

    return o;
}

// ---------------------------------------------------------------------------
// Derived measurements
// ---------------------------------------------------------------------------

typedef QHash<QString, PinRead> PinMap;

// Emit a value, or JSON null when it could not be determined.
void put( QJsonObject& o, const char* key, bool ok, double v )
{
    if( ok && std::isfinite( v ) ) o[key] = v;
    else                           o[key] = QJsonValue();
}

// Voltage between two terminals. Unknown only if a terminal is missing —
// voltages are always available on a pin that exists.
bool volt2( const PinMap& p, const char* a, const char* b, double& out )
{
    if( !p.contains(a) || !p.contains(b) ) return false;
    out = p[a].voltage - p[b].voltage;
    return true;
}

double voltAt( const PinMap& p, const char* a, bool& ok )
{
    ok = p.contains(a);
    return ok ? p[a].voltage : 0;
}

// Current flowing INTO terminal `a` — the conventional device-current direction.
// Pin currents are positive OUT of the component, hence the negation.
bool currIn( const PinMap& p, const char* a, double& out )
{
    if( !p.contains(a) || !p[a].known ) return false;
    out = -p[a].current;
    return true;
}

// Current through a two-terminal part, flowing a -> b. Either end determines it,
// so one unknown pin is survivable.
bool through( const PinMap& p, const char* a, const char* b, double& out )
{
    if( p.contains(a) && p[a].known ){ out = -p[a].current; return true; }
    if( p.contains(b) && p[b].known ){ out =  p[b].current; return true; }
    return false;
}

void putPower( QJsonObject& o, bool okV, double v, bool okI, double i )
{
    put( o, "P", okV && okI, v*i );
}

// A junction counts as forward-conducting above this bias, for the `region`
// LABEL only. There is no such threshold in eBJT — it integrates the exponential
// continuously — so this is a REPORTING convention, not a simulated quantity.
// 0.5 V is the conventional silicon knee. Every numeric field is solver output;
// this constant touches nothing but the string.
constexpr double bjtOnV = 0.5;

QJsonObject measureBJT( Component* c, const PinMap& p )
{
    QJsonObject m;

    double vbe=0, vbc=0, vce=0;
    bool okBE = volt2( p, "base", "emiter",    vbe );
    bool okBC = volt2( p, "base", "collector", vbc );
    bool okCE = volt2( p, "collector", "emiter", vce );
    put( m, "Vbe", okBE, vbe );
    put( m, "Vbc", okBC, vbc );
    put( m, "Vce", okCE, vce );

    double ic=0, ib=0, ie=0;
    bool okIc = currIn( p, "collector", ic );
    bool okIb = currIn( p, "base",      ib );
    bool okIe = currIn( p, "emiter",    ie );
    put( m, "Ic", okIc, ic );
    put( m, "Ib", okIb, ib );
    put( m, "Ie", okIe, ie );

    // Guarded rather than left to isfinite(): a base current below the solver's own
    // current tolerance is noise, and ic/ib on it reports a gain the model never had.
    const bool okBeta = okIc && okIb && std::fabs(ib) > eElement::curr_tol;
    put( m, "beta_eff", okBeta, okBeta ? ic/ib : 0 );
    putPower( m, okCE, vce, okIc, ic );

    // eBJT stores the PNP flag; itemType() has already identified the class, which
    // is the project's dispatch rule (RTTI is limited in WASM builds), so the cast
    // is the same one listComponents() makes for Chip.
    const double pnp = static_cast<BJT*>(c)->pnp() ? -1.0 : 1.0;
    if( okBE && okBC ){
        const bool beOn = pnp*vbe > bjtOnV;
        const bool bcOn = pnp*vbc > bjtOnV;
        if     (  beOn &&  bcOn ) m["region"] = "saturation";
        else if(  beOn && !bcOn ) m["region"] = "active";
        else if( !beOn &&  bcOn ) m["region"] = "reverse";
        else                      m["region"] = "cutoff";
    }
    else m["region"] = QJsonValue();

    return m;
}

QJsonObject measureFET( const PinMap& p )
{
    QJsonObject m;

    double vgs=0, vds=0, vgd=0;
    bool okGS = volt2( p, "Gate", "Sour", vgs );
    bool okDS = volt2( p, "Dren", "Sour", vds );
    bool okGD = volt2( p, "Gate", "Dren", vgd );
    put( m, "Vgs", okGS, vgs );
    put( m, "Vds", okDS, vds );
    put( m, "Vgd", okGD, vgd );

    double id=0, is=0, ig=0;
    bool okId = currIn( p, "Dren", id );
    bool okIs = currIn( p, "Sour", is );
    bool okIg = currIn( p, "Gate", ig );   // IoPin: usually null unless KCL recovers it
    put( m, "Id", okId, id );
    put( m, "Is", okIs, is );
    put( m, "Ig", okIg, ig );

    putPower( m, okDS, vds, okId, id );
    return m;
}

QJsonObject measureThyristor( const PinMap& p )
{
    QJsonObject m;

    double vak=0, vgk=0;
    bool okAK = volt2( p, "lPin", "rPin", vak );
    bool okGK = volt2( p, "gPin", "rPin", vgk );
    put( m, "Vak", okAK, vak );
    put( m, "Vgk", okGK, vgk );

    double ia=0, ig=0;
    bool okIa = through( p, "lPin", "rPin", ia );
    bool okIg = currIn( p, "gPin", ig );
    put( m, "Ia", okIa, ia );
    put( m, "Ig", okIg, ig );

    putPower( m, okAK, vak, okIa, ia );
    return m;
}

QJsonObject measureOpAmp( const PinMap& p )
{
    QJsonObject m;

    bool okP=false, okN=false, okO=false;
    double vp = voltAt( p, "inputNinv", okP );
    double vn = voltAt( p, "inputInv",  okN );
    double vo = voltAt( p, "output",    okO );
    put( m, "Vp",    okP, vp );
    put( m, "Vn",    okN, vn );
    put( m, "Vdiff", okP && okN, vp-vn );
    put( m, "Vout",  okO, vo );

    // All three are IoPins, so nothing here comes from the solver directly; these
    // are null unless Kirchhoff at the node recovers them. Reported anyway, because
    // "we could not measure it" is the answer, not 0.
    double iout=0, ip=0, in=0;
    put( m, "Iout", currIn( p, "output",    iout ), iout );
    put( m, "Ip",   currIn( p, "inputNinv", ip   ), ip   );
    put( m, "In",   currIn( p, "inputInv",  in   ), in   );

    return m;
}

QJsonObject measureVoltReg( const PinMap& p )
{
    QJsonObject m;

    double vin=0, vout=0;
    bool okIn  = volt2( p, "input",  "ref", vin  );
    bool okOut = volt2( p, "output", "ref", vout );
    put( m, "Vin",     okIn,  vin  );
    put( m, "Vout",    okOut, vout );
    put( m, "dropout", okIn && okOut, vin-vout );

    double iout=0, iin=0;
    bool okIout = currIn( p, "output", iout );
    put( m, "Iout", okIout, iout );
    put( m, "Iin",  currIn( p, "input", iin ), iin );

    // Load power, not dissipation: what leaves the regulator's output pin.
    putPower( m, okOut, vout, okIout, -iout );
    return m;
}

QJsonObject measurePot( const PinMap& p )
{
    QJsonObject m;

    double vab=0, vam=0, vmb=0;
    bool okAB = volt2( p, "PinA", "PinB", vab );
    bool okAM = volt2( p, "PinA", "PinM", vam );
    bool okMB = volt2( p, "PinM", "PinB", vmb );
    put( m, "Vab", okAB, vab );
    put( m, "Vam", okAM, vam );
    put( m, "Vmb", okMB, vmb );

    double ia=0, im=0, ib=0;
    put( m, "Ia", currIn( p, "PinA", ia ), ia );
    put( m, "Im", currIn( p, "PinM", im ), im );
    put( m, "Ib", currIn( p, "PinB", ib ), ib );

    return m;
}

// Polarised two-terminal: anode = pin 0 (lPin), cathode = pin 1 (rPin).
// Diode::Diode sets exactly that (components/active/diode.cpp:40-43, where the
// hover tips read "Anode"/"Cathode"), and Zener/Led inherit the layout.
QJsonObject measureJunction2( const QVector<PinRead>& pins )
{
    QJsonObject m;
    if( pins.size() < 2 ) return m;

    const double vf = pins[0].voltage - pins[1].voltage;
    m["Vf"] = vf;

    bool okI = false;
    double i = 0;
    if     ( pins[0].known ){ i = -pins[0].current; okI = true; }
    else if( pins[1].known ){ i =  pins[1].current; okI = true; }
    put( m, "If", okI, i );
    put( m, "P",  okI, vf*i );
    return m;
}

// Any two-terminal part, whatever its pins are called: one voltage across, one
// current through. Covers Resistor, Capacitor, Inductor, the variable passives,
// the resistive sensors, Battery, AcSource, Lamp, DcMotor, the meters, Diac...
QJsonObject measureGeneric2( const QVector<PinRead>& pins )
{
    QJsonObject m;
    if( pins.size() < 2 ) return m;

    const double v = pins[0].voltage - pins[1].voltage;
    m["V"] = v;

    bool okI = false;
    double i = 0;
    if     ( pins[0].known ){ i = -pins[0].current; okI = true; }
    else if( pins[1].known ){ i =  pins[1].current; okI = true; }
    put( m, "I", okI, i );
    put( m, "P", okI, v*i );
    return m;
}

QString simStateStr()
{
    if( !Simulator::self() ) return "stopped";
    switch( Simulator::self()->simState() ){
        case SIM_RUNNING:  return "running";
        case SIM_PAUSED:   return "paused";
        case SIM_DEBUG:    return "debug";
        case SIM_STARTING: return "starting";
        case SIM_WAITING:  return "waiting";
        case SIM_ERROR:    return "error";
        case SIM_STOPPED:
        default:           return "stopped";
    }
}

} // namespace

// ---------------------------------------------------------------------------

// The part's own value — Resistance, Capacitance, Inductance, Voltage...
//
// setShowProp() names the one drawn next to the symbol, but a user who hides the
// value label clears showProp(), so fall back to the first visible numeric property
// rather than reporting no value at all.
//
// Lifted here from jsbridge's listComponents() so both surfaces report the same
// number for the same part, and so a probe reading can identify a part by what it
// IS ("the 3 kΩ resistor") and not only by the id the loader happened to give it.
ComProperty* ComponentProbe::mainValueProp( Component* c )
{
    if( !c ) return nullptr;

    const QString shown = c->showProp();
    ComProperty* first = nullptr;

    for( propGroup& group : *c->properties() ){
        if( group.flags & groupHidden ) continue;
        for( ComProperty* p : group.propList ){
            if( !p || (p->flags() & propHidden) ) continue;

            const QString t = p->type();
            if( t != "double" && t != "int" ) continue;

            if( !shown.isEmpty() && p->name() == shown ) return p;
            if( !first ) first = p;
    }   }
    return first;
}

bool ComponentProbe::isAnnotationItem( const QString& type )
{
    return type == "Package"       || type == "SubPackage"
        || type == "Rectangle"     || type == "Ellipse"
        || type == "Line"          || type == "Image"
        || type == "TextComponent" || type == "Tunnel"
        || type == "Node";
}

QJsonObject ComponentProbe::probe( Component* c )
{
    QJsonObject obj;
    if( !c ) return obj;

    const QString type = c->itemType();

    obj["id"]       = c->getUid();
    obj["label"]    = c->idLabel();
    obj["type"]     = type;
    obj["simState"] = simStateStr();

    // The part's own value, in base SI units. Makes a reading self-describing
    // ("R = 3 kOhm, V = 3.75 V, I = 1.25 mA" rather than just the last two), and
    // lets a caller identify a part by WHAT IT IS rather than by the id the
    // loader happened to assign it — which is not stable across a paste.
    if( ComProperty* vp = mainValueProp( c ) ){
        obj["valueProp"] = vp->name();
        obj["value"]     = vp->getValue();
        obj["valueStr"]  = vp->getValStr();
        obj["valueUnit"] = vp->unit();
    }

    QVector<PinRead> reads;
    PinMap byName;
    QJsonArray pinArr;

    for( Pin* pin : c->getPins() ){
        if( !pin ) continue;
        PinRead r = readPin( c, pin );
        reads.append( r );
        // First wins: a part that reuses a terminal name across sub-devices
        // (LedBar's per-LED "pinP"/"pinN") gets no measurements anyway.
        if( !byName.contains( r.name ) ) byName.insert( r.name, r );
        pinArr.append( pinObject( r ) );
    }
    obj["pins"] = pinArr;

    // Terminal-aware measurements. Dispatch on itemType() — a string compare, not
    // dynamic_cast: RTTI is deliberately limited in WASM builds and itemType is the
    // project-wide identity check (same rule as readMeterValue / listComponents).
    QJsonObject m;
    bool haveM = true;

    if     ( type == "BJT" )                            m = measureBJT( c, byName );
    else if( type == "Mosfet" || type == "Jfet" )       m = measureFET( byName );
    else if( type == "SCR"    || type == "Triac" )      m = measureThyristor( byName );
    else if( type == "opAmp"  || type == "Comparator" ) m = measureOpAmp( byName );
    else if( type == "VoltReg" )                        m = measureVoltReg( byName );
    else if( type == "Potentiometer" )                  m = measurePot( byName );
    else if( type == "Diode" || type == "Zener" || type == "Led" )
                                                        m = measureJunction2( reads );
    else if( reads.size() == 2 )                        m = measureGeneric2( reads );
    else haveM = false;

    if( haveM && !m.isEmpty() ) obj["measurements"] = m;

    return obj;
}

QJsonArray ComponentProbe::probeAll()
{
    QJsonArray arr;
    if( !Circuit::self() ) return arr;

    for( Component* c : *Circuit::self()->compList() ){
        if( !c ) continue;
        if( isAnnotationItem( c->itemType() ) ) continue;
        arr.append( probe( c ) );
    }
    return arr;
}

// ---------------------------------------------------------------------------
// Human-readable rendering
// ---------------------------------------------------------------------------

QString ComponentProbe::formatValue( double v, const QString& unit )
{
    if( !std::isfinite( v ) ) return "--";

    QString sign = "";
    QString mult = " ";
    int decimals = 3;
    double value = std::fabs( v );

    // valToUnit works in pico-units and picks the prefix + decimals. Below one
    // picounit there is no prefix left to pick, and the meters read that as zero
    // too, so short-circuit rather than letting the macro walk off its scale.
    if( value < 1e-12 ) value = 0;
    else{
        value *= 1e12;
        if( v < 0 ) sign = "-";
        valToUnit( value, mult, decimals )
    }
    return sign+QString::number( value, 'f', decimals )+mult+unit;
}

namespace {

// Unit for a measurement key. The naming is regular by construction — V.. is a
// voltage, I.. a current — so this stays a rule rather than a table that would
// have to be extended every time a family is added.
QString unitForKey( const QString& k )
{
    if( k == "P" )         return "W";
    if( k == "dropout" )   return "V";
    if( k.startsWith('V') ) return "V";
    if( k.startsWith('I') ) return "A";
    return "";                                  // beta_eff and anything unitless
}

} // namespace

QString ComponentProbe::describe( Component* c )
{
    if( !c ) return QString();

    const QJsonObject o = probe( c );
    if( o.isEmpty() ) return QString();

    QStringList lines;

    const QString label = o["label"].toString();
    const QString id    = o["id"].toString();
    lines << QString("%1  (%2)").arg( label.isEmpty() ? id : label,
                                      o["type"].toString() );

    // Measurements first: they are what the user right-clicked to see. Keys are
    // emitted in insertion order... QJsonObject sorts them, so pull the ones that
    // matter in a fixed, readable order and append whatever else the family
    // produced. Voltages before currents before power reads the way a datasheet
    // does; alphabetical would put "Ic" before "Vce".
    if( o.contains("measurements") )
    {
        const QJsonObject m = o["measurements"].toObject();

        QStringList keys = m.keys();
        QStringList volts, amps, rest;
        for( const QString& k : keys ){
            const QString u = unitForKey( k );
            if     ( u == "V" ) volts << k;
            else if( u == "A" ) amps  << k;
            else                rest  << k;
        }
        const QStringList ordered = volts + amps + rest;

        lines << "";
        for( const QString& k : ordered )
        {
            const QJsonValue v = m[k];
            if( v.isNull() )        lines << QString("  %1 = --").arg( k );
            else if( v.isString() ) lines << QString("  %1 = %2").arg( k, v.toString() );
            else                    lines << QString("  %1 = %2").arg( k,
                                            formatValue( v.toDouble(), unitForKey(k) ) );
        }
    }

    // Then the raw pins. Reported for every part, including the ones with no
    // terminal map (MCU, Subcircuit), which is the whole reason they are here.
    const QJsonArray pins = o["pins"].toArray();
    if( !pins.isEmpty() )
    {
        lines << "";
        for( const QJsonValue& pv : pins )
        {
            const QJsonObject p = pv.toObject();
            const QJsonValue  i = p["current"];

            QString line = QString("  %1: %2")
                           .arg( p["pin"].toString(),
                                 formatValue( p["voltage"].toDouble(), "V" ) );

            if( i.isNull() ) line += ", -- A";
            else{
                line += ", "+formatValue( i.toDouble(), "A" );
                if( p["source"].toString() == "kcl" ) line += " (kcl)";
            }
            if( !p["connected"].toBool() ) line += "  [open]";
            lines << line;
        }
    }

    return lines.join( "\n" );
}

QJsonObject ComponentProbe::probePin( Pin* pin )
{
    QJsonObject obj;
    if( !pin ) return obj;

    Component* c = pin->component();
    PinRead r = readPin( c, pin );

    obj = pinObject( r );
    if( c ){
        obj["componentId"]    = c->getUid();
        obj["componentLabel"] = c->idLabel();
        obj["componentType"]  = c->itemType();
    }
    obj["simState"] = simStateStr();
    return obj;
}
