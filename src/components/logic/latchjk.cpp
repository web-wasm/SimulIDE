/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "latchjk.h"
#include "itemlibrary.h"
#include "iopin.h"

#include "stringprop.h"

#define tr(str) simulideTr("LatchJK",str)

Component* LatchJK::construct( QString type, QString id )
{ return new LatchJK( type, id ); }

LibraryItem* LatchJK::libraryItem()
{
    return new LibraryItem(
        tr( "Latch JK" ),
        "Memory",
        "2to2.png",
        "LatchJK",
        LatchJK::construct );
}

LatchJK::LatchJK( QString type, QString id )
       : LogicComponent( type, id )
{
    m_width  = 3;
    m_height = 4;

    init({         // Inputs:
            "IL01J",
            "IL03K",
            "IL02",    // Enable
                   // Outputs:
            "OR01Q",
            "OR03!Q",
        });

    m_clkPin = m_inpPin[2];
    m_clkPin->setLabelColor( QColor( 0, 0, 0 ) );

    setTriggerStr("Enable");

    addPropGroup( { tr("Main"), {
        new StrProp <LatchJK>("Trigger", tr("Trigger Type"), LogicComponent::m_triggerList
                             , this, &LatchJK::triggerStr, &LatchJK::setTriggerStr, propNoCopy,"enum" ),
    }, groupNoCopy } );

    appendPropGroup( tr("Main"), IoComponent::familyProps() );

    addPropGroup( { tr("Inputs"), IoComponent::inputProps(),0 } );
    addPropGroup( { tr("Outputs"), IoComponent::outputProps(),0 } );
    addPropGroup( { tr("Timing"), IoComponent::edgeProps(),0 } );
}
LatchJK::~LatchJK(){}

void LatchJK::stamp()
{
    if( m_trigger != Clock )
    {
        m_inpPin[0]->changeCallBack( this ); // J
        m_inpPin[1]->changeCallBack( this ); // K
    }
    LogicComponent::stamp();

    m_outPin[0]->setOutState( false ); // Q
    m_outPin[1]->setOutState( true );  // !Q
    m_nextOutVal = m_outValue = 2;
}

void LatchJK::voltChanged()
{
    updateClock();
    if( m_clkState != Clock_Allow ) return; // Hold while not enabled

    bool J = m_inpPin[0]->getInpState();
    bool K = m_inpPin[1]->getInpState();
    bool Q = m_outPin[0]->getOutState();

    bool nextQ = (J && !Q) || (!K && Q);

    m_nextOutVal = nextQ? 1:2; // bit0 = Q, bit1 = !Q
    scheduleOutPuts( this );
}
