/***************************************************************************
 *   Copyright (C) 2025 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "analogclock.h"
#include "simulator.h"
#include "e-reactive.h"
#include "circuitwidget.h"

AnalogClock* AnalogClock::m_pSelf = nullptr;

AnalogClock::AnalogClock()
           : eElement("AnalogClock")
{
    m_pSelf = this;
    m_clkElement = nullptr;
    m_running = false;
    m_divider = 1;
    m_period = m_step = 1e6;
}
AnalogClock::~AnalogClock(){}

void AnalogClock::stamp()
{
    setDivider( 1 );
    m_running = ( m_clkElement != nullptr );
    if( m_running ) Simulator::self()->addEvent( m_period, this );
}

void AnalogClock::updateStep()
{
    if( !m_changed ) return;
    m_changed = false;
    CircuitWidget::self()->updtAppDialog();
}

void AnalogClock::runEvent()
{
    eElement* clkElement = m_clkElement;
    while( clkElement )
    {
        clkElement->runEvent();
        clkElement = clkElement->nextEvent;
    }
    // Keep ticking only while there are elements to drive. When the list empties
    // (e.g. the last running wave source is toggled Off) stop, so we don't burn
    // a clock event every step for nothing. addClkElement() restarts us.
    if( m_clkElement ) Simulator::self()->addEvent( m_step, this );
    else               m_running = false;
}

void AnalogClock::addClkElement( eElement* e )
{
    // Don't insert twice: nextEvent is the single link for this list, so a
    // double-add would point e at itself/an earlier node -> a cycle, and
    // runEvent() would then walk it forever / into freed memory.
    bool present = false;
    for( eElement* el = m_clkElement; el; el = el->nextEvent )
        if( el == e ) { present = true; break; }

    if( !present ){
        e->nextEvent = m_clkElement;
        m_clkElement = e;
    }

    // If the clock isn't currently ticking, start it. This matters when the
    // simulation was started with no running analog source (so stamp() never
    // scheduled the first event): a source toggled On mid-run would otherwise
    // stay silent. Only kick off once actually running (not during the startup
    // initialize phase -- stamp() handles that) and never while already
    // ticking, to avoid scheduling a duplicate event.
    if( !m_running && Simulator::self()->simState() >= SIM_RUNNING )
    {
        m_running = true;
        Simulator::self()->addEvent( m_step, this );
    }
}

void AnalogClock::remClkElement( eElement* e )
{
    eElement* clkElement = m_clkElement;
    eElement* lastElement = nullptr;
    eElement* nextElement = nullptr;

    while( clkElement )
    {
        if( clkElement == e )
        {
            nextElement = clkElement->nextEvent;
            if( lastElement ) lastElement->nextEvent = nextElement;
            else              m_clkElement = nextElement;
            clkElement->nextEvent = nullptr;
            return;
        }
        lastElement = clkElement;
        clkElement = clkElement->nextEvent;
    }
}

void AnalogClock::setPeriod( uint64_t p )
{
    m_period = p;
    m_step = m_period/m_divider;
}

void AnalogClock::setDivider( uint64_t d )
{
    m_divider = d;
    m_step = m_period/m_divider;
    m_changed = true;
}
