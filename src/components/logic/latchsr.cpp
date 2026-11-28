/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "latchsr.h"
#include "itemlibrary.h"
#include "iopin.h"

#include "stringprop.h"

#define tr(str) simulideTr("LatchSR",str)

Component* LatchSR::construct( QString type, QString id )
{ return new LatchSR( type, id ); }

LibraryItem* LatchSR::libraryItem()
{
    return new LibraryItem(
        tr( "Latch SR" ),
        "Memory",
        "2to2.png",
        "LatchSR",
        LatchSR::construct );
}

LatchSR::LatchSR( QString type, QString id )
       : LogicComponent( type, id )
{
    m_width  = 3;
    m_height = 4;

    init({         // Inputs:
            "IL01S",
            "IL03R",
            "IL02",    // Enable
                   // Outputs:
            "OR01Q",
            "OR03!Q",
        });

    m_clkPin = m_inpPin[2];
    m_clkPin->setLabelColor( QColor( 0, 0, 0 ) );

    setTriggerStr("Enable");

    addPropGroup( { tr("Main"), {
        new StrProp <LatchSR>("Trigger", tr("Trigger Type"), LogicComponent::m_triggerList
                             , this, &LatchSR::triggerStr, &LatchSR::setTriggerStr, propNoCopy,"enum" ),
    }, groupNoCopy } );

    appendPropGroup( tr("Main"), IoComponent::familyProps() );

    addPropGroup( { tr("Inputs"), IoComponent::inputProps(),0 } );
    addPropGroup( { tr("Outputs"), IoComponent::outputProps(),0 } );
    addPropGroup( { tr("Timing"), IoComponent::edgeProps(),0 } );
}
LatchSR::~LatchSR(){}

void LatchSR::stamp()
{
    if( m_trigger != Clock )
    {
        m_inpPin[0]->changeCallBack( this ); // S
        m_inpPin[1]->changeCallBack( this ); // R
    }
    LogicComponent::stamp();

    m_outPin[0]->setOutState( false ); // Q
    m_outPin[1]->setOutState( true );  // !Q
    m_nextOutVal = m_outValue = 2;
}

void LatchSR::voltChanged()
{
    updateClock();
    if( m_clkState != Clock_Allow ) return; // Hold while not enabled

    bool set   = m_inpPin[0]->getInpState();
    bool reset = m_inpPin[1]->getInpState();

    if( set || reset )
    {
        m_nextOutVal = (set? 1:0) + (reset? 2:0); // bit0 = Q, bit1 = !Q
        scheduleOutPuts( this );
    }
}
