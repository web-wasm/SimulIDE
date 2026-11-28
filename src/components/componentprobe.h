/***************************************************************************
 *   Runtime per-component measurement (voltages / currents).              *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QJsonObject>
#include <QJsonArray>
#include <QString>

class Component;
class Pin;
class ComProperty;

// ComponentProbe — "what is the voltage across and the current through this
// part, right now?", answered as JSON.
//
// See planning/COMPONENT_PROBE_PLAN.md for the full design. The short version:
//
//   * VOLTAGES are free. ePin::getVoltage() is the eNode voltage, always live.
//
//   * CURRENTS come from eNode::updateCurrents() (e-node.cpp), which attributes
//     each node's branch currents back to the Pins that stamped them, reading
//     only the admittance the solver used and the current it injected. Because
//     it sums the linearised conductance AND the companion current source, the
//     number for a diode / BJT / MOSFET is the TRUE device current at the
//     converged operating point, not G*V.
//
//   * SIGN CONVENTION, uniform everywhere below:
//         a pin current is POSITIVE when current flows OUT of the component
//         INTO its node.
//     So for a two-terminal part, I(pin0 -> pin1) = -I(pin0) = +I(pin1).
//     Connector::getCurrent() already relies on exactly this.
//
//     Device currents in `measurements` invert that to the conventional form:
//         Ic / Ib / Ie / Id / Is / Ig / Iout are POSITIVE flowing INTO the
//         named terminal.
//     Which makes Kirchhoff directly checkable: Ic + Ib + Ie == 0.
//
//   * Every caller MUST call Simulator::updateCurrentsNow() first, once per
//     measurement BATCH. Without it the currents are whatever the last 10 FPS
//     animation frame left behind, or all zero when current animation is off.
//
//   * A value that is not known is emitted as JSON null, NEVER as 0 and never
//     guessed. IoPin (MCU pins, logic pins, MOSFET/JFET gate, op-amp inputs and
//     output) is the main source of unknowns — see ePin::currentTrusted() and
//     CURRENT_ANIMATION_PLAN.md F6. Where Kirchhoff can recover such a pin from
//     its neighbours on the same node it is reported with "source":"kcl".
namespace ComponentProbe
{
    // One part:
    //   { id, label, type, simState,
    //     pins:[ { pin, pinId, label, node, connected,
    //              voltage, current, known, source } ],
    //     measurements:{ ... } }        // omitted for parts with no known terminal map
    //
    // `pin` is the terminal name (the pin id with the component's own uid
    // stripped): "collector", "base", "lPin", "Gate"...
    // `source` is "solver" or "kcl"; absent when `known` is false.
    QJsonObject probe( Component* c );

    // Every part on the schematic except annotations/wiring plumbing.
    // Does NOT refresh — the caller refreshes once for the whole sweep.
    QJsonArray probeAll();

    // A single pin, addressed by Pin* (the bridge resolves the id through
    // Circuit::getPin()). Same shape as one entry of `pins`, plus id/label/type
    // of the owning component and simState.
    QJsonObject probePin( Pin* pin );

    // Items that live in Circuit::compList() but are annotations or wiring
    // plumbing rather than parts the user placed to build the circuit.
    // Shared with jsbridge's listComponents() so the two can never drift.
    bool isAnnotationItem( const QString& type );

    // The part's primary numeric property — the one drawn next to the symbol
    // (Resistance, Capacitance, Inductance...). Shared with listComponents() so
    // the two report the same number for the same part. nullptr if it has none.
    ComProperty* mainValueProp( Component* c );

    // ---- Human-readable rendering (canvas UI) --------------------------
    //
    // describe() is the same data probe() returns, laid out for a tooltip:
    // the measurements block first, then one line per pin. Built ON TOP of
    // probe(), never alongside it, so the canvas and the bridge can never show
    // different numbers for the same part. Empty string for a null component.
    //
    // formatValue() uses utils.h's valToUnit — the SI-prefix convention the
    // on-canvas meters already display with — so a probe reading and a
    // Voltmeter reading of the same quantity are formatted identically.
    // An unknown quantity renders as "--", matching the JSON null.
    QString describe( Component* c );
    QString formatValue( double v, const QString& unit );
}
