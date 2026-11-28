/***************************************************************************
 *   SPICE netlist generation for the ngspice backend (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 1.
 ***( see copyright.txt file at root folder )*******************************/

#include <QtMath>
#include <QRegularExpression>

#include "spicenetlister.h"
#include "circuit.h"
#include "component.h"
#include "pin.h"
#include "iopin.h"
#include "e-node.h"
#include "simulator.h"
#include "e-diode.h"
#include "mech_contact.h"   // switch/relay contact position, read live

// Deliberately NOT a virtual spiceCard() spread over every component header:
// values are read generically through CompBase::getPropVal(), so the whole
// mapping lives here and Engine A is untouched. Adding a part = one else-if.

SpiceNetlister::SpiceNetlister(){}

SpiceNetlister::Result SpiceNetlister::build( const QString& title, const QString& analysis )
{
    SpiceNetlister nl;
    return nl.run( title, analysis );
}

SpiceNetlister::Result SpiceNetlister::buildCoSim( const QString& title, const QString& analysis )
{
    SpiceNetlister nl;
    nl.m_coSim = true;
    return nl.run( title, analysis );
}

// ---------------------------------------------------------------- helpers

QString SpiceNetlister::num( double v )
{
    // 'g' with 10 digits: no locale separators, no unit prefixes (SPICE would read
    // a trailing "M" as milli, "F" as femto — never emit SimulIDE's display strings).
    return QString::number( v, 'g', 10 );
}

// Booleans must NOT go through getPropVal(): BoolProp does not override
// ComProperty::getValue(), whose default is getValStr().toDouble() — and
// "true".toDouble() is 0, so every flag would read false.
bool SpiceNetlister::boolProp( Component* c, const QString& prop )
{
    return c->getPropStr( prop ) == "true";
}

QString SpiceNetlister::sanitize( const QString& id )
{
    QString s;
    for( const QChar& c : id ) s += c.isLetterOrNumber() ? c : QChar('_');
    return s;
}

QString SpiceNetlister::refName( const QChar& prefix, Component* c )
{
    const QString ref = prefix + sanitize( c->getUid() );

    // Recorded HERE because this is the one place every device ref is minted —
    // catching them anywhere else would mean remembering to do it in each of the
    // twenty-odd emit branches, and the one that got forgotten would silently
    // lose its annotation rather than fail to build.
    const QString key = ref.toLower();
    const QString had = m_result.refUid.value( key );

    // sanitize() maps every non-alphanumeric character to '_', so two components
    // renamed "Load 1" and "Load-1" collapse to the SAME ref. That is a broken
    // deck first and a misplaced label second — ngspice would silently keep one
    // of the two devices — so say so rather than let either failure be a mystery
    // on a large schematic.
    if( !had.isEmpty() && had != c->getUid() )
        warn( c->getUid()+" and "+had+" both become SPICE name \""+ref
             +"\": rename one, or the deck describes only one of them" );

    m_result.refUid.insert( key, c->getUid() );

    return ref;
}

// Records an independent source so the UI can offer it as a .dc sweep variable or
// a .tf input. Controlled sources (E/F/G/H) are deliberately NOT listed: ngspice
// only accepts an independent source there.
void SpiceNetlister::addSource( const QString& kind, const QString& ref, Component* c,
                                double value, double freq )
{
    Result::Source s;
    s.ref   = ref;
    s.uid   = c->getUid();
    s.type  = c->itemType();
    s.kind  = kind;
    s.value = value;
    s.freq  = freq;
    m_result.sources.append( s );
}

QString SpiceNetlister::modelRef( const QChar& prefix, const QString& body )
{
    if( m_modelName.contains( body ) ) return m_modelName.value( body );

    QString name = QString( prefix ) + "MOD" + QString::number( m_modelName.size()+1 );
    m_modelName.insert( body, name );
    m_models.append( ".model "+name+" "+body );
    return name;
}

// ---------------------------------------------------------------- nets

void SpiceNetlister::mapNets()
{
    // Every Ground symbol's net is the SPICE reference. Several Ground symbols on
    // separate eNodes are still ONE net: SimulIDE has no node 0 — each Ground ties
    // its net to a phantom eNode (IoPin::m_gndEnode, nodeNum -1) — so they are all
    // the same node electrically and must all map to "0".
    for( Component* c : *Circuit::self()->compList() )
    {
        if( c->itemType() != "Ground" ) continue;
        std::vector<Pin*> pins = c->getPins();
        if( pins.empty() || !pins[0] ) continue;
        if( eNode* e = pins[0]->getEnode() ) m_netOf.insert( e, "0" );
    }

    for( Component* c : *Circuit::self()->compList() )
        for( Pin* p : c->getPins() )
        {
            if( !p ) continue;
            eNode* e = p->getEnode();
            if( !e || m_netOf.contains( e ) ) continue;

            // A negative node number means the eNode is not in the solver's
            // list, which in practice means one thing: the phantom ground
            // (IoPin::m_gndEnode, number -1) that a pin gets when it is tied to
            // ground internally rather than through a Ground symbol — a grounded
            // IoPin, or an LED with its Grounded property set.
            //
            // Without this those pins were named "N-1" and treated as a net of
            // their own, so a part grounded that way was left floating in the
            // deck: at best ngspice reports a singular matrix, at worst it
            // solves a circuit that is not the one on screen.
            if( e->getNodeNumber() < 0 ){ m_netOf.insert( e, "0" ); continue; }

            QString name = "N" + QString::number( e->getNodeNumber() );
            m_netOf.insert( e, name );
            m_allNets.append( name );
        }

    // Reverse map for annotation: one entry per eNode, keyed by node number, with a
    // representative pin to hang a label off. Ground eNodes are included (they all
    // carry the name "0") so an .op annotation can show them as 0 V rather than
    // silently skipping them.
    QHash<eNode*, QString> firstPin;
    for( Component* c : *Circuit::self()->compList() )
        for( Pin* p : c->getPins() )
        {
            if( !p ) continue;
            eNode* e = p->getEnode();
            if( e && !firstPin.contains( e ) ) firstPin.insert( e, p->getId() );
        }

    for( auto it = m_netOf.constBegin(); it != m_netOf.constEnd(); ++it )
    {
        Result::Net n;
        n.name    = it.value();
        n.nodeNum = it.key()->getNodeNumber();
        n.pinId   = firstPin.value( it.key() );
        m_result.nets.append( n );
    }
}

QString SpiceNetlister::net( Pin* pin )
{
    if( !pin ) return QString();
    eNode* e = pin->getEnode();
    if( !e ) return QString();
    return m_netOf.value( e );
}

bool SpiceNetlister::pinsConnected( Component* c, int count )
{
    std::vector<Pin*> pins = c->getPins();
    if( (int)pins.size() < count ) return false;
    for( int i=0; i<count; ++i )
        if( !pins[i] || net( pins[i] ).isEmpty() ) return false;
    return true;
}

// ------------------------------------------------- DC path to ground (union-find)

QString SpiceNetlister::findRoot( const QString& n )
{
    QString r = n;
    while( m_dsu.value( r, r ) != r ) r = m_dsu.value( r, r );
    return r;
}

void SpiceNetlister::link( const QString& a, const QString& b )
{
    if( a.isEmpty() || b.isEmpty() ) return;
    QString ra = findRoot( a );
    QString rb = findRoot( b );
    if( ra == rb ) return;
    // Keep "0" as the root so the membership test below is a comparison against it.
    if( rb == "0" ) m_dsu.insert( ra, rb );
    else            m_dsu.insert( rb, ra );
}

void SpiceNetlister::addDcPathTies()
{
    // ngspice errors out on a node with no DC path to ground. Engine A never cared
    // (its reference is implicit), so schematics that simulate happily here can be
    // illegal SPICE — a node between two capacitors is the common case. Tie those
    // with a 1 TOhm leak, which is what SPICE's own GMIN does anyway.
    for( const QString& n : m_allNets )
    {
        if( findRoot( n ) == "0" ) continue;
        card( "Rleak_"+n+" "+n+" 0 1e12" );
        link( n, "0" );
        warn( "net "+n+" has no DC path to ground — tied with Rleak_"+n+" (1 TOhm)" );
    }
}


// ------------------------------------------------- user model library (Phase 4)

// Indexes what the circuit's model library defines. Line-based on purpose: a
// real SPICE parser is not needed to know that ".model X D(...)" defines X, and
// anything we fail to recognise is still passed through verbatim, so a card we
// do not understand reaches ngspice unharmed instead of being dropped.
void SpiceNetlister::loadModelLibrary()
{
    if( !Circuit::self() ) return;
    m_library = Circuit::self()->spiceModels();
    if( m_library.trimmed().isEmpty() ){ m_library.clear(); return; }

    for( QString line : m_library.split('\n') )
    {
        line = line.trimmed();
        if( line.startsWith('*') || line.isEmpty() ) continue;

        const QStringList tok = line.split( QRegularExpression("[\\s(]+"), Qt::SkipEmptyParts );
        if( tok.size() < 2 ) continue;

        const QString kw = tok[0].toLower();
        if     ( kw == ".model"  ) m_libModels  << tok[1];
        else if( kw == ".subckt" ) m_libSubckts << tok[1];
    }
}

// The model this component asks for, if any. Reports a typo here rather than
// letting ngspice fail the whole run with "unknown model".
QString SpiceNetlister::userModel( Component* c, bool* isSubckt, QChar prefix )
{
    if( isSubckt ) *isSubckt = false;
    const QString name = c->spiceModel().trimmed();
    if( name.isEmpty() ) return QString();

    // ---- a card pasted straight into the property -------------------------
    // Naming a model in the library first is a three-step detour for the common
    // case of "I have this one card from a datasheet". A '(' is the giveaway: a
    // library NAME never contains one, a model BODY always does. Accepted:
    //
    //     D(IS=2.52n RS=0.568 N=1.752)          bare body
    //     .model MY4148 D(IS=2.52n RS=0.568)    full card, as copied from a datasheet
    //
    // A `.subckt` is inherently multi-line and belongs in the library, which is
    // why it is not accepted here.
    // Keyword OR '(': a bare body is recognised by its parenthesis, but ".model"
    // / ".subckt" must be caught even without one, or a malformed paste falls
    // through to a library lookup and reports the misleading "not defined".
    if( name.contains('(')
     || name.startsWith(".model",  Qt::CaseInsensitive)
     || name.startsWith(".subckt", Qt::CaseInsensitive) )
    {
        if( prefix.isNull() ) return QString();   // caller cannot emit one; the
                                                  // device branch will handle it

        if( name.startsWith(".subckt", Qt::CaseInsensitive) ){
            warn( c->getUid()+": a .subckt cannot be pasted into the component "
                  "property (it spans several lines) — put it in the circuit's "
                  "SPICE model library and name it here instead" );
            return QString();
        }

        if( name.startsWith(".model", Qt::CaseInsensitive) )
        {
            QString rest = name.mid( 6 ).trimmed();          // after ".model"
            const int sp = rest.indexOf( QRegularExpression("[\\s(]") );
            if( sp <= 0 ){
                warn( c->getUid()+": could not read a model name out of \""+name+"\"" );
                return QString();
            }
            const QString mName = sanitize( rest.left( sp ) );
            const QString body  = rest.mid( sp ).trimmed();

            // Two components carrying the same pasted card must not emit the
            // .model line twice — ngspice rejects a duplicate definition.
            if( !m_inlineNames.contains( mName ) ){
                m_inlineNames << mName;
                m_models.append( ".model "+mName+" "+body );
            }
            return mName;
        }
        if( !name[0].isLetter() ){
            warn( c->getUid()+": \""+name+"\" is not a usable model — a body must "
                  "start with the device letter, e.g. D(IS=2.52n RS=0.568)" );
            return QString();
        }
        return modelRef( prefix, name );   // bare body; modelRef dedupes by body
    }

    if( m_resolved.contains( c->getUid() ) ){
        const QPair<QString,bool>& r = m_resolved.value( c->getUid() );
        if( isSubckt ) *isSubckt = r.second;
        return r.first;
    }

    for( const QString& s : m_libSubckts )
        if( !s.compare( name, Qt::CaseInsensitive ) ){
            if( isSubckt ) *isSubckt = true;
            m_resolved.insert( c->getUid(), { s, true } );
            return s;
        }

    for( const QString& m : m_libModels )
        if( !m.compare( name, Qt::CaseInsensitive ) ){
            m_resolved.insert( c->getUid(), { m, false } );
            return m;
        }

    m_resolved.insert( c->getUid(), { QString(), false } );   // warn once, not per lookup
    warn( c->getUid()+": SPICE model \""+name+"\" is not defined in the circuit's "
          "model library — using the built-in model instead" );
    return QString();
}

// A .subckt replaces the whole device: X<ref> <nodes...> <name>. Node order is
// the component's pin order, which is the one thing we cannot verify — a subckt
// header declares its own order and nothing connects the two.
bool SpiceNetlister::emitSubckt( Component* c, const QString& name )
{
    QStringList nodes;
    for( Pin* p : c->getPins() )
    {
        if( !p ) continue;
        const QString n = net( p );
        if( n.isEmpty() ) continue;      // unconnected pin: skip, warn below
        nodes << n;
    }
    if( nodes.size() < 2 ){
        warn( c->getUid()+": too few connected pins for subcircuit "+name+", skipped" );
        return false;
    }
    card( "X"+sanitize( c->getUid() )+" "+nodes.join(" ")+" "+name );

    // Everything a subckt touches is assumed conducting: we cannot see inside it,
    // and claiming otherwise would make addDcPathTies() tie nets that are fine.
    for( int i=1; i<nodes.size(); ++i ) link( nodes[0], nodes[i] );

    warn( c->getUid()+": replaced by subcircuit "+name+" — pins are passed in the "
          "component's own order ("+nodes.join(" ")+"); check it matches the "
          ".subckt line" );
    return true;
}

// ---------------------------------------------------------------- components

void SpiceNetlister::emitComponent( Component* c )
{
    const QString type = c->itemType();

    // Nets, not devices.
    if( type == "Ground" || type == "Node" || type == "Tunnel" ) return;

    // A .subckt replaces the whole device, whatever it is — that is the point of
    // importing one. Checked before the type switch so it also covers parts we
    // have no built-in mapping for (they would otherwise land in skipped[]).
    {
        bool isSubckt = false;
        const QString m = userModel( c, &isSubckt );
        if( isSubckt && emitSubckt( c, m ) ) return;
    }

    // ---- passive two-terminal -------------------------------------------------
    if( type == "Resistor" || type == "VarResistor" )
    {
        if( !pinsConnected( c, 2 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString a = net( c->getPins()[0] ), b = net( c->getPins()[1] );
        card( refName('R',c)+" "+a+" "+b+" "+num( c->getPropVal("Resistance") ) );
        link( a, b );
    }
    else if( type == "Capacitor" || type == "elCapacitor" || type == "VarCapacitor" )
    {
        if( !pinsConnected( c, 2 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString a = net( c->getPins()[0] ), b = net( c->getPins()[1] );
        // No link(): a capacitor is an open circuit at DC, which is exactly what
        // the DC-path check must model.
        card( refName('C',c)+" "+a+" "+b+" "+num( c->getPropVal("Capacitance") ) );
    }
    else if( type == "Inductor" || type == "VarInductor" )
    {
        if( !pinsConnected( c, 2 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString a = net( c->getPins()[0] ), b = net( c->getPins()[1] );
        card( refName('L',c)+" "+a+" "+b+" "+num( c->getPropVal("Inductance") ) );
        link( a, b );
    }
    else if( type == "Potentiometer" )
    {
        // Pins A(0) M(1) B(2). "Value_Ohm" is the wiper position in ohms from A.
        if( !pinsConnected( c, 3 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString a = net( c->getPins()[0] ), m = net( c->getPins()[1] ), b = net( c->getPins()[2] );
        double total = c->getPropVal("Resistance");
        double ra    = c->getPropVal("Value_Ohm");
        if( ra < 1e-6 )       ra = 1e-6;
        if( ra > total-1e-6 ) ra = total-1e-6;
        card( refName('R',c)+"a "+a+" "+m+" "+num( ra ) );
        card( refName('R',c)+"b "+m+" "+b+" "+num( total-ra ) );
        link( a, m ); link( m, b );
    }
    // ---- meters (they load the circuit, so they belong in the deck) ------------
    else if( type == "Voltimeter" || type == "Amperimeter" || type == "Probe" )
    {
        if( !pinsConnected( c, 2 ) ) return;   // an unconnected meter is not an error
        QString a = net( c->getPins()[0] ), b = net( c->getPins()[1] );
        bool found = false;
        double r = c->getPropVal("Resistance", &found);
        if( !found || r <= 0 ) r = (type == "Amperimeter") ? 1e-6 : 1e9;
        card( refName('R',c)+" "+a+" "+b+" "+num( r ) );
        link( a, b );
    }
    // ---- sources --------------------------------------------------------------
    else if( type == "Battery" )
    {
        if( !pinsConnected( c, 2 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString a = net( c->getPins()[0] ), b = net( c->getPins()[1] );  // pin0 = +
        double rint = c->getPropVal("Resistance");
        QString v = refName('V',c);
        if( rint > 1e-9 ){                       // SPICE V has no series resistance
            QString mid = v+"_int";
            card( v+" "+a+" "+mid+" DC "+num( c->getPropVal("Voltage") ) );
            card( "R"+v+"_int "+mid+" "+b+" "+num( rint ) );
        }
        else card( v+" "+a+" "+b+" DC "+num( c->getPropVal("Voltage") ) );
        addSource( "V", v, c, c->getPropVal("Voltage") );
        link( a, b );
    }
    else if( type == "AcSource" )
    {
        if( !pinsConnected( c, 2 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString a = net( c->getPins()[0] ), b = net( c->getPins()[1] );
        // SimulIDE's "Voltage" is RMS; SPICE SIN() and AC take amplitude (peak).
        double vpk  = c->getPropVal("Voltage")*M_SQRT2;
        double freq = c->getPropVal("Frequency");
        double rint = c->getPropVal("Resistance");
        QString v = refName('V',c);
        QString hot = (rint > 1e-9) ? v+"_int" : b;
        card( v+" "+a+" "+hot+" DC 0 AC "+num( vpk )
             +" SIN(0 "+num( vpk )+" "+num( freq )+")" );
        if( rint > 1e-9 ) card( "R"+v+"_int "+hot+" "+b+" "+num( rint ) );
        addSource( "V", v, c, 0, freq );   // DC value is 0: the stimulus is AC/SIN
        link( a, b );
    }
    else if( type == "Rail" || type == "FixedVoltage" || type == "VoltageSource" )
    {
        // Single-pin sources: referenced to ground by definition.
        if( !pinsConnected( c, 1 ) ) return;
        QString a = net( c->getPins()[0] );
        bool found = false;
        double v = c->getPropVal("Voltage", &found);
        if( !found ) v = c->getPropVal("Value_Volt");
        card( refName('V',c)+" "+a+" 0 DC "+num( v ) );
        addSource( "V", refName('V',c), c, v );
        link( a, "0" );
    }
    else if( type == "CurrentSource" )
    {
        if( !pinsConnected( c, 1 ) ) return;
        // No link(): an ideal current source is not a DC path.
        double i = c->getPropVal("Value_Amp");
        card( refName('I',c)+" "+net( c->getPins()[0] )+" 0 DC "+num( i ) );
        addSource( "I", refName('I',c), c, i );
    }
    // ---- active ---------------------------------------------------------------
    else if( type == "Diode" || type == "Zener" )
    {
        if( !pinsConnected( c, 2 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString a = net( c->getPins()[0] ), k = net( c->getPins()[1] ); // pin0 = anode
        // getPropVal() is BASE units: SatCurrent's "nA" is a display unit only
        // (NumProp::getStr divides by the multiplier), so this is already amps.
        QString body = "D(IS="+num( c->getPropVal("SatCurrent") )
                      +" N="+num( c->getPropVal("EmCoef") )
                      +" RS="+num( c->getPropVal("Resistance") );
        double bv = c->getPropVal("BrkDownV");
        if( bv > 0 ) body += " BV="+num( bv );
        body += ")";

        QString modelName = userModel( c, nullptr, 'D' );   // explicit override wins

        // Otherwise: if the selected PART ships a SPICE card (diodes.model's
        // spice= attribute), use it. That is the whole point of shipping cards —
        // a user should get the real 1N4148 by picking it from the dropdown, not
        // by pasting a model card by hand.
        if( modelName.isEmpty() ){
            const QString partCard = eDiode::spiceCard( c->getPropStr("Model") );
            if( !partCard.isEmpty() ) modelName = modelRef( 'D', partCard );
        }
        if( modelName.isEmpty() ) modelName = modelRef( 'D', body );

        card( refName('D',c)+" "+a+" "+k+" "+modelName );
        link( a, k );
    }
    else if( type == "BJT" )
    {
        if( !pinsConnected( c, 3 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString col = net( c->getPins()[0] ), emi = net( c->getPins()[1] ), bas = net( c->getPins()[2] );
        bool pnp = boolProp( c, "PNP" );
        // eBJT is Ebers-Moll with IS derived from the threshold and a fixed reverse
        // beta of 0.5 (m_rgain); BF comes straight from "Gain".
        QString body = QString( pnp ? "PNP(" : "NPN(" )
                      +"BF="+num( c->getPropVal("Gain") )
                      +" BR=0.5"
                      +" IS="+num( 0.025865/(qExp( c->getPropVal("Vcrit")/0.025865 )*M_SQRT2) )
                      +")";
        const QString um = userModel( c, nullptr, 'Q' );
        card( refName('Q',c)+" "+col+" "+bas+" "+emi+" "+(um.isEmpty() ? modelRef('Q', body) : um) );
        link( col, emi ); link( bas, emi );
    }
    else if( type == "Mosfet" )
    {
        if( !pinsConnected( c, 3 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString drn = net( c->getPins()[0] ), src = net( c->getPins()[1] ), gat = net( c->getPins()[2] );
        bool pch = boolProp( c, "P_Channel" );
        double vto = c->getPropVal("Threshold");
        double rds = c->getPropVal("RDSon");
        if( boolProp( c, "Depletion" ) ) vto = -vto;
        if( pch ) vto = -vto;
        // eMosfet is a shaped switch, not a physical model: it has no KP. Derive one
        // that reproduces its on-resistance, so the DC behaviour roughly matches.
        // Treat as approximate — see D4 in planning/ANALOG_ENGINE_PLAN.md.
        double kp = (rds > 0) ? 1.0/(rds*5.0) : 1e-3;
        QString body = QString( pch ? "PMOS(" : "NMOS(" )
                      +"VTO="+num( vto )+" KP="+num( kp )+" LAMBDA=0.01)";
        const QString um = userModel( c, nullptr, 'M' );
        card( refName('M',c)+" "+drn+" "+gat+" "+src+" "+src+" "+(um.isEmpty() ? modelRef('M', body) : um) );
        link( drn, src );
    }
    else if( type == "Jfet" )
    {
        if( !pinsConnected( c, 3 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString drn = net( c->getPins()[0] ), src = net( c->getPins()[1] ), gat = net( c->getPins()[2] );
        double vp   = c->getPropVal("Vp");
        double idss = c->getPropVal("Idss");
        double beta = (vp != 0) ? idss/(vp*vp) : 1e-4;
        QString body = QString( vp < 0 ? "NJF(" : "PJF(" )
                      +"VTO="+num( vp )+" BETA="+num( beta )+" LAMBDA=0.01)";
        const QString um = userModel( c, nullptr, 'J' );
        card( refName('J',c)+" "+drn+" "+gat+" "+src+" "+(um.isEmpty() ? modelRef('J', body) : um) );
        link( drn, src );
    }
    // ---- op-amp ---------------------------------------------------------------
    else if( type == "opAmp" )
    {
        // Linear macromodel: VCVS + output resistance. EXACT for .ac (which is a
        // small-signal analysis about the operating point anyway) but it does NOT
        // clip at the supply rails, so a saturated .op/.tran will read high. The
        // SimulIDE model has no GBW/slew/offset to carry over either — see D4.
        if( !pinsConnected( c, 3 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString ip = net( c->getPins()[0] );   // non-inverting
        QString in = net( c->getPins()[1] );   // inverting
        QString o  = net( c->getPins()[2] );
        double imp = c->getPropVal("Out_Imped");
        if( imp < 1e-9 ) imp = 1e-9;
        QString e = refName('E',c);
        card( e+" "+e+"_o 0 "+ip+" "+in+" "+num( c->getPropVal("Gain") ) );
        card( "R"+e+"_o "+e+"_o "+o+" "+num( imp ) );
        link( o, "0" );
        warn( c->getUid()+": op-amp emitted as a linear VCVS — no rail clipping" );
    }
    // ---- mechanical contacts --------------------------------------------------
    else if( type == "Switch" || type == "Push" || type == "RelaySPST" )
    {
        emitMechContact( c );
    }
    // ---- thyristors -----------------------------------------------------------
    else if( type == "SCR" || type == "Triac" || type == "Diac" )
    {
        emitThyristor( c );
    }
    // ---- LED ------------------------------------------------------------------
    // SimulIDE's LED is NOT an eDiode — eLed derives from eResistor and is
    // piecewise linear: open below Threshold, then `Resistance` in series with a
    // Threshold-volt offset. A plain resistor would therefore be wrong in both
    // regions, and the shipped `led` model card describes a different part than
    // whatever Threshold the user has set.
    //
    // So the card is DERIVED from this LED's own properties, the way Phase 6
    // derives a diode's: pick IS so the exponential reaches exactly Threshold at
    // MaxCurrent, and carry Resistance as RS. The two engines then agree at the
    // design point and both roll off sensibly either side of it. The remaining
    // difference is the knee — Engine A's is a hard corner, SPICE's is smooth —
    // which is a difference in favour of SPICE and not worth warning about.
    else if( type == "Led" || type == "GroundedLed" || type == "LedSmd" )
    {
        if( !pinsConnected( c, 2 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        QString a = net( c->getPins()[0] ), k = net( c->getPins()[1] );

        // All three are SI at the getter: the property's "mA" is a DISPLAY unit
        // only (eLed's m_maxCurrent defaults to 0.03, i.e. 30 mA in amperes),
        // and DoubProp::getValue() returns the getter untouched. Dividing by
        // 1000 here would be a silent 1000x error in IS.
        double vf = c->getPropVal("Threshold");           // volts
        double im = c->getPropVal("MaxCurrent");          // AMPERES
        double rs = c->getPropVal("Resistance");
        if( vf <= 0 ) vf = 2.0;
        if( im <= 0 ) im = 0.02;
        if( rs <  0 ) rs = 0;

        // I = IS*exp(V/(N*Vt)) has two free parameters and one constraint, so one
        // of them is ours to choose. Fix IS and derive N — NOT the other way
        // round, which is the obvious approach and is wrong:
        //
        //   ngspice CLAMPS IS to a floor of 1e-28. Fixing N=2 and solving for IS
        //   gives 2.7e-29 for a 3.2 V blue LED — under the floor, so ngspice
        //   quietly substitutes its own value and the LED conducts 67 mV early.
        //   No warning, no error, just a wrong forward voltage on exactly the
        //   parts (blue, white, UV) where it is most visible.
        //
        // IS is therefore pinned three decades clear of that floor and N follows.
        // The knee comes out sharper as a bonus, which is CLOSER to Engine A's
        // hard corner, not further from it.
        const double Vt = 0.025865;                       // kT/q at 300 K
        const double is = 1e-25;
        double n = vf/( Vt*qLn( im/is ) );
        if( n < 0.1 ) n = 0.1;                            // absurd Threshold guard

        QString d = refName('D',c);
        card( d+" "+a+" "+k+" "+d+"_MOD" );
        card( ".model "+d+"_MOD D(IS="+num( is )+" N="+num( n )+" RS="+num( rs )+")" );
        link( a, k );
    }
    // ---- three-terminal linear regulator ---------------------------------------
    else if( type == "VoltReg" )
    {
        if( !pinsConnected( c, 3 ) ) { warn( c->getUid()+": pin not connected, skipped" ); return; }
        std::vector<Pin*> p = c->getPins();
        QString in = net( p[0] ), out = net( p[1] ), gnd = net( p[2] );

        const double vref = c->getPropVal("Voltage");

        // Output held vref above the ground/adjust pin, exactly as Engine A's
        // servo does, plus an F source so the INPUT rail actually supplies the
        // output current instead of the regulator conjuring it. Without that
        // second card the input side sees no load at all and any series
        // resistance ahead of the regulator reads a bogus drop.
        QString v = refName('V',c);
        // Gain -1, not +1. SPICE measures a voltage source's current INTO its
        // positive terminal, so a source that is delivering reads negative; with
        // +1 the mirror pushed current INTO the input rail and the measured 9 V
        // supply came out at 9.5 V instead of 8.5 V. Verified in
        // tests/analog_engine_plan/phase1b/check_mappings.sh, which is how the sign was caught.
        card( v+" "+v+"_o "+gnd+" DC "+num( vref ) );
        card( "R"+v+"_o "+v+"_o "+out+" 0.01" );
        card( "F"+v+" "+in+" "+gnd+" "+v+" -1" );
        link( in, out );
        link( out, gnd );

        // Dropout is the one everybody hits: Engine A limits the pass element so
        // the output follows the input down, SPICE's source does not, so a deck
        // with too little headroom will report a regulated output that the real
        // part could never produce.
        warn( c->getUid()+": regulator emitted as an ideal source — no dropout, "
              "no current limit, no quiescent current" );
    }
    // ---- transformer ----------------------------------------------------------
    else if( type == "Transformer" )
    {
        emitTransformer( c );
    }
    // ---- controlled source ----------------------------------------------------
    else if( type == "Csource" )
    {
        const bool ctrl = boolProp( c, "Control_Pins" );
        const bool isI  = boolProp( c, "CurrSource" );
        const bool ctrlI= boolProp( c, "CurrControl" );

        if( !pinsConnected( c, 4 ) && ctrl ){ warn( c->getUid()+": pin not connected, skipped" ); return; }
        std::vector<Pin*> p = c->getPins();
        if( p.size() < 4 ){ warn( c->getUid()+": unexpected pin count, skipped" ); return; }
        QString s1 = net( p[2] ), s2 = net( p[3] );
        if( s1.isEmpty() || s2.isEmpty() ){ warn( c->getUid()+": output not connected, skipped" ); return; }

        if( !ctrl )                                  // fixed source, no control pins
        {
            if( isI ){ double i = c->getPropVal("Current");
                       card( refName('I',c)+" "+s1+" "+s2+" DC "+num( i ) );
                       addSource( "I", refName('I',c), c, i ); }
            else     { double v = c->getPropVal("Voltage");
                       card( refName('V',c)+" "+s1+" "+s2+" DC "+num( v ) );
                       addSource( "V", refName('V',c), c, v );
                       link( s1, s2 ); }
            return;
        }
        QString cp = net( p[0] ), cm = net( p[1] );
        QString g  = num( c->getPropVal("Gain") );

        if( ctrlI ){
            // Current-controlled: SPICE senses current through a voltage source,
            // so insert a 0 V sense element in the control branch.
            QString sns = refName('V',c)+"_sns";
            card( sns+" "+cp+" "+cm+" DC 0" );
            link( cp, cm );
            card( (isI ? refName('F',c) : refName('H',c))+" "+s1+" "+s2+" "+sns+" "+g );
        }else{
            card( (isI ? refName('G',c) : refName('E',c))+" "+s1+" "+s2+" "+cp+" "+cm+" "+g );
        }
        if( !isI ) link( s1, s2 );
    }
    // ---- everything else ------------------------------------------------------
    else if( !emitDigitalBoundary( c ) )
    {
        if( !type.isEmpty() && !m_result.skipped.contains( type ) )
            m_result.skipped.append( type );
    }
}

// Coupled inductors. Pin ids encode the winding topology:
//   <compId>-P<section><coil>Pin   (primary)   <compId>-S<section><coil>Pin
// where coil c of a section spans pin c to pin c+1, so a winding definition of
// "1" gives 2 pins / 1 coil and "1,1" gives 3 pins / 2 coils. Inductance follows
// eCoil: L = BaseInd * relation^2. Every coil is mutually coupled (see
// Transformer::stamp()), so a K card is emitted for each pair.
// Switch / Push / Relay contacts.
//
// A mechanical contact has no SPICE primitive worth using — ngspice's `S`/`W`
// switches are controlled by a voltage or a current, and nothing in the deck
// controls THESE: they are moved by the user clicking, or by a relay coil whose
// current Engine A is tracking. So the contacts are emitted frozen in the
// position the schematic is in when the analysis runs, which is exactly the
// treatment the digital boundary already gets, and warned about the same way.
//
// Resistances are taken from Engine A rather than invented: MechContact::
// setSwitch() sets admittance 1e3 on the conducting throw, i.e. 1 mOhm.
void SpiceNetlister::emitMechContact( Component* c )
{
    MechContact* mc = dynamic_cast<MechContact*>( c );
    if( !mc ){ warn( c->getUid()+": not a mechanical contact, skipped" ); return; }

    const int poles  = mc->poles();
    const int throws = mc->throws();
    const bool closed = mc->closed();

    std::vector<Pin*> pins = c->getPins();
    const QString ref = refName( 'R', c );

    // A relay's first two pins are its coil, which is a real inductor and must
    // be emitted: it is the load the driving circuit actually sees, and leaving
    // it out changes that circuit's answer even though the contacts are frozen.
    int first = 0;
    if( c->itemType() == "RelaySPST" )
    {
        first = 2;
        if( pins.size() > 1 && pins[0] && pins[1] )
        {
            QString a = net( pins[0] ), b = net( pins[1] );
            if( !a.isEmpty() && !b.isEmpty() )
            {
                double l = c->getPropVal("Inductance");   // henries, despite the "mH" caption
                double r = c->getPropVal("Rcoil");
                if( l <= 0 ) l = 0.1;
                if( r <= 0 ) r = 100;
                card( "L"+ref+"_coil "+a+" "+ref+"_c "+num( l ) );
                card( "R"+ref+"_coil "+ref+"_c "+b+" "+num( r ) );
                link( a, b );
            }
        }
    }

    int emitted = 0;
    for( int i=0; i<poles; ++i )
    {
        // Layout straight from MechContact::SetupSwitches(): pole pin, then one
        // pin per throw, repeated per pole. Also used verbatim by its stamp().
        const int poleIx = first + i*(1+throws);
        if( poleIx >= (int)pins.size() || !pins[poleIx] ) continue;

        const QString common = net( pins[poleIx] );
        if( common.isEmpty() ) continue;

        for( int j=0; j<throws; ++j )
        {
            const int throwIx = poleIx+1+j;
            if( throwIx >= (int)pins.size() || !pins[throwIx] ) continue;

            const QString t = net( pins[throwIx] );
            if( t.isEmpty() ) continue;

            // Throw 0 conducts when closed; throw 1 (double-throw) is the
            // complement — setSwitch() again, not a guess.
            const bool on = (j == 0) ? closed : !closed;

            // The open throw is emitted as a very large resistor rather than
            // left out. Omitting it would leave whatever hangs off that contact
            // with no DC path, and ngspice would refuse the whole circuit over a
            // branch that is simply switched off.
            card( QString("%1_%2%3 %4 %5 %6").arg( ref ).arg( i ).arg( j )
                  .arg( common, t, num( on ? 1e-3 : 1e12 ) ) );
            link( common, t );
            ++emitted;
        }
    }

    if( !emitted ) warn( c->getUid()+": no contact wired, skipped" );
    else warn( c->getUid()+QString(": contacts frozen %1 — a SPICE run cannot "
               "operate a switch, so re-run after changing it")
               .arg( closed ? "closed" : "open" ) );
}

// SCR / Triac / Diac.
//
// Latching devices, and the latch is the whole point of them: they conduct
// because of what happened EARLIER in the waveform, which a `.op` or an `.ac`
// has no notion of. Engine A models each as a resistor whose value it flips on
// gate current or breakover, so the honest mapping is that same resistor at its
// present value, frozen, and a warning that says so.
//
// The numbers are lifted from the components rather than chosen here: SCR uses
// 0.0105 / 10e5 ohms, Triac 0.01 / 10e5, Diac its own Res_On / Res_Off.
void SpiceNetlister::emitThyristor( Component* c )
{
    const QString type = c->itemType();
    std::vector<Pin*> pins = c->getPins();
    if( pins.size() < 2 || !pins[0] || !pins[1] ){
        warn( c->getUid()+": unexpected pin count, skipped" ); return; }

    QString a = net( pins[0] ), b = net( pins[1] );
    if( a.isEmpty() || b.isEmpty() ){
        warn( c->getUid()+": pin not connected, skipped" ); return; }

    bool found = false;
    double on  = c->getPropVal("ResOn",  &found );
    if( !found || on  <= 0 ) on  = (type == "Triac") ? 0.01 : 0.0105;
    double off = c->getPropVal("ResOff", &found );
    if( !found || off <= 0 ) off = 10e5;

    // There is no public "am I latched" flag on these, and adding one would not
    // help: it is only meaningful mid-transient. Blocking is the state they are
    // in at t=0 and after any reset, so that is what the deck describes.
    const QString ref = refName( 'R', c );
    card( ref+" "+a+" "+b+" "+num( off ) );
    link( a, b );

    // The gate leg, so the trigger circuit sees the load it really has.
    if( pins.size() > 2 && pins[2] )
    {
        const QString g = net( pins[2] );
        if( !g.isEmpty() )
        {
            double rg = c->getPropVal("GateRes", &found );
            if( !found || rg <= 0 ) rg = 1;
            card( ref+"_g "+g+" "+b+" "+num( rg ) );
            link( g, b );
        }
    }

    warn( c->getUid()+": "+type+" emitted BLOCKING ("+num( off )+" ohm, on-state "
          +num( on )+") — SPICE cannot latch it, so a conducting result needs a "
          "co-simulated transient or Engine A" );
}

void SpiceNetlister::emitTransformer( Component* c )
{
    QHash<QString, Pin*> byId;                   // suffix after the component id
    const QString prefix = c->getUid()+"-";
    for( Pin* p : c->getPins() )
        if( p ) byId.insert( p->getId().mid( prefix.size() ), p );

    const double baseInd = c->getPropVal("BaseInd");
    double k = c->getPropVal("CoupCoeff");
    if( k > 0.9999 ) k = 0.9999;                 // SPICE rejects k >= 1
    if( k < 0.0001 ) k = 0.0001;

    QStringList coilRefs;
    bool missing = false;

    for( int w=0; w<2; ++w )
    {
        const QChar wc = w ? 'S' : 'P';
        const QString def = c->getPropStr( w ? "Secondary" : "Primary" ).remove(' ');
        const QStringList sections = def.split(':', Qt::SkipEmptyParts);

        for( int s=0; s<sections.size(); ++s )
        {
            const QStringList coils = sections[s].split(',', Qt::SkipEmptyParts);
            for( int i=0; i<coils.size(); ++i )
            {
                QString idA = QString("%1%2%3Pin").arg(wc).arg(s).arg(i);
                QString idB = QString("%1%2%3Pin").arg(wc).arg(s).arg(i+1);
                Pin* a = byId.value( idA );
                Pin* b = byId.value( idB );
                if( !a || !b ){ missing = true; continue; }

                QString na = net(a), nb = net(b);
                if( na.isEmpty() || nb.isEmpty() ) continue;   // winding not wired

                const double rel = coils[i].toDouble();
                QString ref = QString("%1_%2%3_%4").arg( refName('L',c) ).arg(wc).arg(s).arg(i);
                card( ref+" "+na+" "+nb+" "+num( baseInd*rel*rel ) );
                link( na, nb );
                coilRefs << ref;
            }
        }
    }

    if( missing ) warn( c->getUid()+": some winding pins were not found — check Primary/Secondary" );
    if( coilRefs.isEmpty() ){ warn( c->getUid()+": no wired windings, skipped" ); return; }

    int n = 0;
    for( int i=0; i<coilRefs.size(); ++i )
        for( int j=i+1; j<coilRefs.size(); ++j )
            card( QString("K%1_%2 %3 %4 %5").arg( sanitize( c->getUid() ) )
                  .arg( n++ ).arg( coilRefs[i], coilRefs[j], num( k ) ) );
}

// Turns a digital/MCU part into an analog boundary condition so mixed circuits
// can still be analysed: a driven pin becomes a voltage source behind its output
// impedance, a high-Z input becomes its input resistance. The digital state is
// FROZEN at whatever Engine A last computed — correct for .op/.ac, and the reason
// those analyses work at all on a schematic containing a microcontroller.
// Returns false if the component has no IoPins (so it lands in skipped[]).
bool SpiceNetlister::emitDigitalBoundary( Component* c )
{
    bool any = false;
    int idx = 0;

    for( Pin* p : c->getPins() )
    {
        if( !p ) { ++idx; continue; }
        IoPin* io = dynamic_cast<IoPin*>( p );
        if( !io ){ ++idx; continue; }

        QString n = net( p );
        if( n.isEmpty() || n == "0" ){ ++idx; continue; }

        QString ref = sanitize( c->getUid() )+"_"+QString::number( idx );
        const pinMode_t mode = io->pinMode();

        if( mode == source || mode == output )
        {
            double imp = io->outputImp();
            if( imp < 1e-9 ) imp = 1e-9;

            // Co-sim: the level is supplied per timepoint through GetVSRCData
            // instead of being frozen here. NO DC term — vsrcload.c ADDS
            // VSRCdcValue to the callback's value, so a DC of 0 is fine but a
            // non-zero one would offset every reading.
            if( m_coSim ){
                card( "V"+ref+" "+ref+"_d 0 external" );
                Result::ExtSource es;
                es.ref      = ("V"+ref).toLower();   // ngspice lowercases names
                es.uid      = c->getUid();
                es.pinIndex = idx;
                m_result.extSources.append( es );
            }
            else card( "V"+ref+" "+ref+"_d 0 DC "+num( io->outVolt() ) );

            card( "R"+ref+" "+ref+"_d "+n+" "+num( imp ) );
            link( n, "0" );
            any = true;
        }
        else if( mode == input )
        {
            double imp = io->inputImp();
            if( imp < 1 ) imp = 1e9;
            card( "R"+ref+" "+n+" 0 "+num( imp ) );
            link( n, "0" );
            any = true;
        }
        else if( mode == openCo )
        {
            // Only pulls down. Driving high is an open circuit, so emit nothing.
            if( !io->getOutState() ){
                double imp = io->outputImp();
                if( imp < 1e-9 ) imp = 1e-9;
                card( "R"+ref+" "+n+" 0 "+num( imp ) );
                link( n, "0" );
                any = true;
            }
        }
        ++idx;
    }

    if( any ) warn( c->getUid()+" ("+c->itemType()+"): digital pins "
                    +(m_coSim ? "driven live by the host engine (co-simulation)"
                              : "frozen at their present state and emitted as sources/loads") );
    return any;
}

// ---------------------------------------------------------------- driver

SpiceNetlister::Result SpiceNetlister::run( const QString& title, const QString& analysis )
{
    if( Simulator::self()->simState() < SIM_STARTING )
    {
        m_result.error = "The simulation must be started at least once before a "
                         "netlist can be generated (the net graph is built by "
                         "Simulator::createNodes()).";
        return m_result;
    }

    loadModelLibrary();
    mapNets();

    if( !m_netOf.values().contains("0") )
    {
        m_result.error = "No Ground in the circuit. SPICE requires a node 0 — "
                         "add a Ground symbol to the reference net.";
        return m_result;
    }

    for( Component* c : *Circuit::self()->compList() ) emitComponent( c );

    if( m_cards.isEmpty() )
    {
        m_result.error = "Nothing to netlist: no supported analog components found.";
        return m_result;
    }

    addDcPathTies();

    QStringList deck;
    deck << "* "+title;                       // SPICE always treats line 1 as the title
    deck << m_cards;
    if( !m_models.isEmpty() ) deck << m_models;

    // The user's library goes in VERBATIM and last: whatever we failed to index
    // (.include, .lib, a .subckt body, a continuation line) still reaches ngspice
    // exactly as written. We are a courier for this text, not its parser.
    if( !m_library.isEmpty() ) deck << m_library.trimmed();
    if( !analysis.isEmpty() ) deck << analysis;
    deck << ".end";

    m_result.netlist = deck.join("\n")+"\n";
    return m_result;
}
