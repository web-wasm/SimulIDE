/***************************************************************************
 *   SPICE netlist generation for the ngspice backend (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 1.
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QString>
#include <QStringList>
#include <QMap>
#include <QHash>
#include <QList>

class Component;
class Pin;
class eNode;

class SpiceNetlister
{
    public:
        struct Result
        {
            // An independent source in the emitted deck. `.dc` and `.tf` name a
            // source as their sweep/input variable, and the user cannot know that
            // "Battery-1" becomes "VBattery_1" — so the UI needs this list to
            // build those commands.
            struct Source
            {
                QString ref;    // SPICE card name, e.g. "VBattery_1"
                QString uid;    // component uid, e.g. "Battery-1"
                QString type;   // itemType
                QString kind;   // "V" or "I"
                double  value = 0;   // present DC value, a sensible sweep centre
                double  freq  = 0;   // stimulus frequency, 0 for a DC source.
                                     // `fourier` needs the fundamental, and only
                                     // the source knows it.
            };

            // One entry per eNode, so a SPICE result can be mapped back onto the
            // schematic. Several nets legitimately share the name "0".
            struct Net
            {
                QString name;        // "0" or "N7"
                int     nodeNum = -1;
                QString pinId;       // representative pin, for on-canvas annotation
            };

            QString     netlist;   // complete deck, "" when !ok()
            QStringList warnings;  // non-fatal: skipped parts, floating nets tied, ...
            QString     error;     // fatal; empty when ok
            QStringList skipped;   // component types with no SPICE mapping yet
            QList<Source> sources; // sweepable independent sources
            QList<Net>    nets;    // eNode -> net name mapping

            // Every emitted device ref, LOWERCASED (which is how ngspice reports
            // it back), mapped to the uid of the component that produced it.
            //
            // Needed because two kinds of result vector are NOT nets and so have
            // no pin to point at: a branch current ("<ref>#branch", which SPICE
            // creates for every voltage source and inductor) and an internal node
            // the netlister invented ("<ref>_int", the midpoint of a source and
            // its own series resistance). Both belong to a COMPONENT, and this is
            // the only way back to it.
            QHash<QString,QString> refUid;

            // Co-simulation (Phase 5): the digital pins emitted as `external`
            // sources, so the driver can answer GetVSRCData for each. Keyed by
            // the LOWERCASED ref, because that is what ngspice hands back
            // (vsrcload.c passes here->VSRCname, and the parser lowercases it).
            struct ExtSource
            {
                QString ref;       // lowercased, e.g. "vmcu_1_13"
                QString uid;       // owning component
                int     pinIndex = -1;
            };
            QList<ExtSource> extSources;

            bool ok() const { return error.isEmpty(); }
        };

        // Builds a deck from the LIVE eNode graph, so the simulation must have been
        // started at least once (Simulator::createNodes() + element stamp()) — that
        // is what binds every Pin to an eNode. `analysis` is appended verbatim before
        // .end (e.g. ".ac dec 100 1 1G"); empty gives a topology-only deck.
        static Result build( const QString& title, const QString& analysis=QString() );

        // As build(), but digital pins are emitted as ngspice `external`
        // sources driven live by the host, instead of frozen V+R pairs.
        static Result buildCoSim( const QString& title, const QString& analysis );

    private:
        SpiceNetlister();

        Result run( const QString& title, const QString& analysis );

        bool m_coSim = false;   // emit `external` sources for digital pins

        void   mapNets();
        QString net( Pin* pin );
        bool    pinsConnected( Component* c, int count );

        // Reads Circuit::spiceModels() and indexes what it defines, so a
        // component naming a model can be resolved and a typo can be reported
        // instead of reaching ngspice as "unknown model".
        void   loadModelLibrary();
        // Emits an X card when `c` names a .subckt, or returns the model name to
        // use when it names a .model. Empty return = no override, generate ours.
        // Resolves a component's SpiceModel property. It accepts EITHER a name
        // from the circuit library OR a card pasted straight in — see the
        // implementation for the three accepted forms. `prefix` is the device
        // letter (D/Q/M/J) used to name an inline model; a null prefix means the
        // caller cannot emit one, so inline values are left for the device branch.
        QString userModel( Component* c, bool* isSubckt=nullptr, QChar prefix=QChar() );
        bool   emitSubckt( Component* c, const QString& name );

        void   emitComponent( Component* c );
        void   emitTransformer( Component* c );

        // Switch / Push / Relay contacts. One resistor per throw, at the
        // position the schematic is in — see the implementation for why a
        // frozen position is the only honest mapping.
        void   emitMechContact( Component* c );

        // SCR / Triac / Diac. Latching devices with no SPICE primitive, mapped
        // the same frozen way and warned about identically.
        void   emitThyristor( Component* c );
        bool   emitDigitalBoundary( Component* c );
        void   card( const QString& c ) { m_cards.append( c ); }

        // Records a conducting path between two nets for the DC-path check.
        // Capacitors and current sources must NOT call this.
        void   link( const QString& a, const QString& b );
        QString findRoot( const QString& n );
        void   addDcPathTies();

        QString modelRef( const QChar& prefix, const QString& body );
        QString refName( const QChar& prefix, Component* c );
        void    addSource( const QString& kind, const QString& ref, Component* c,
                           double value, double freq=0 );
        void   warn( const QString& w ) { m_result.warnings.append( w ); }

 static QString num( double v );
 static QString sanitize( const QString& id );
 static bool    boolProp( Component* c, const QString& prop );

        Result m_result;
        QStringList m_cards;
        QStringList m_models;

        QHash<eNode*, QString> m_netOf;      // eNode -> net name ("0" for ground)
        QMap<QString, QString> m_modelName;  // model body -> allocated name
        QMap<QString, QString> m_dsu;        // net -> parent, for the DC-path union-find
        QStringList m_allNets;
        QString     m_library;        // user .model/.subckt text, verbatim
        QStringList m_libModels;      // names defined by .model in it
        QStringList m_libSubckts;     // names defined by .subckt in it
        // Resolution cache: userModel() is consulted twice for a D/Q/M/J (once by
        // the subckt pre-check, once by the device branch), and without this a
        // mistyped name would warn twice for one component.
        QHash<QString, QPair<QString,bool>> m_resolved;
        QStringList m_inlineNames;    // inline .model names already emitted
};
