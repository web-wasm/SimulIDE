/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "latcht.h"
#include "itemlibrary.h"
#include "circuit.h"
#include "iopin.h"

#include "stringprop.h"
#include "boolprop.h"
#include "intprop.h"

#define tr(str) simulideTr("LatchT",str)

Component* LatchT::construct( QString type, QString id )
{ return new LatchT( type, id ); }

LibraryItem* LatchT::libraryItem()
{
    return new LibraryItem(
        tr( "Latch T" ),
        "Memory",
        "subc.svg",
        "LatchT",
        LatchT::construct );
}

LatchT::LatchT( QString type, QString id )
      : LogicComponent( type, id )
{
    m_width  = 4;
    m_height = 10;
    m_area = QRect(-(m_width*8/2),-(m_height*8/2), m_width*8, m_height*8 );

    m_clkPin = new IoPin( 180, QPoint(-24, 0 ), m_id+"-Pin_clock", 0, this, input );
    m_clkPin->setLabelColor( QColor( 0, 0, 0 ) );

    m_channels = 0;
    m_lastGate = 0;
    setChannels( 1 );
    setTriggerStr("Enable");

    addPropGroup( { tr("Main"), {
        new IntProp <LatchT>("Channels", tr("Size"),"_bits"
                            , this, &LatchT::channels, &LatchT::setChannels, propNoCopy,"uint" ),

        new StrProp <LatchT>("Trigger", tr("Trigger Type"), LogicComponent::m_triggerList
                            , this, &LatchT::triggerStr, &LatchT::setTriggerStr, propNoCopy,"enum" ),
    }, groupNoCopy } );

    appendPropGroup( tr("Main"), IoComponent::familyProps() );

    addPropGroup( { tr("Inputs"),
        IoComponent::inputProps()
        +QList<ComProperty*>({
            new BoolProp<LatchT>("Invert_Inputs", tr("Invert Inputs"),""
                                , this, &LatchT::invertInps, &LatchT::setInvertInps,propNoCopy )
        })
    ,0 } );

    addPropGroup( { tr("Outputs"),
          IoComponent::outputProps()
        + IoComponent::outputType()
    ,0 } );

    addPropGroup( { tr("Timing"), IoComponent::edgeProps(),0 } );
}
LatchT::~LatchT(){}

void LatchT::stamp()
{
    m_lastGate = 0;
    if( m_trigger != Clock )
    { for( uint i=0; i<m_inpPin.size(); ++i ) m_inpPin[i]->changeCallBack( this ); }

    LogicComponent::stamp();
}

void LatchT::voltChanged()
{
    updateClock();

    bool allow = ( m_clkState == Clock_Allow );

    m_nextOutVal = 0;
    for( uint i=0; i<m_outPin.size(); ++i )
    {
        bool q    = m_outPin[i]->getOutState();
        bool gate = allow && m_inpPin[i]->getInpState();    // enable & T[i]
        bool prev = m_lastGate & (1<<i);

        if( gate && !prev ) q = !q;                         // Toggle on rising edge

        if( gate ) m_lastGate |=  (1<<i);
        else       m_lastGate &= ~(1<<i);

        if( q ) m_nextOutVal |= 1<<i;
    }
    scheduleOutPuts( this );
}

void LatchT::setChannels( int channels )
{
    if( channels == m_channels ) return;
    if( channels < 1 ) return;

    setNumInps( channels, "T");
    setNumOuts( channels );
    m_channels = channels;

    m_height = channels+2;
    int y = -(m_height/2)*8+8;

    for( int i=0; i<channels; i++ )
    {
        m_inpPin[i]->setY( y+i*8 );
        m_outPin[i]->setY( y+i*8 );
    }
    updateSize();
}

void LatchT::setTrigger( trigger_t trigger )
{
    eClockedDevice::setTrigger( trigger );
    updateSize();
}

void LatchT::updateSize()
{
    int height = m_height-1;
    if( m_trigger != None ) height++;

    int y = -(m_height/2)*8;
    m_area = QRect( -(m_width/2)*8, y, m_width*8, height*8 );
    y += m_channels*8+8;
    m_clkPin->setY( y );
    Circuit::self()->update();
}
