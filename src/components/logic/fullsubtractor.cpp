/***************************************************************************
 *   Copyright (C) 2026 by Santiago González                               *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 3 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "fullsubtractor.h"
#include "itemlibrary.h"
#include "circuit.h"
#include "iopin.h"

#include "intprop.h"

#define tr(str) simulideTr("FullSubtractor",str)

Component* FullSubtractor::construct( QString type, QString id)
{ return new FullSubtractor( type, id); }

LibraryItem* FullSubtractor::libraryItem()
{
    return new LibraryItem(
        tr("Full Subtractor"),
        "Arithmetic",
        "3to2.svg",
        "FullSubtractor",
        FullSubtractor::construct );
}

FullSubtractor::FullSubtractor( QString type, QString id)
         : IoComponent( type, id )
         , eElement( id )
{
    m_width  = 3;
    m_height = 4;
    m_bits   = 0;

    m_area = QRect(-8,-(m_height/2)*8, m_width*8, m_height*8 );
    m_inpPin.resize( 1 );
    m_outPin.resize( 1 );

    m_inpPin[0] = m_biPin = createPin("IL01Bi", m_id+"-bi");
    m_outPin[0] = m_boPin = createPin("OR03Bo", m_id+"-bo");
    setBits( 1 );

    addPropGroup( { tr("Main"), {
        new IntProp <FullSubtractor>("Bits", tr("Size"),"_bits"
                            , this, &FullSubtractor::bits, &FullSubtractor::setBits, propNoCopy,"uint" ),
    }, groupNoCopy} );

    appendPropGroup( tr("Main"), IoComponent::familyProps() );

    addPropGroup( { tr("Inputs"), IoComponent::inputProps(),0 } );
    addPropGroup( { tr("Outputs"), IoComponent::outputProps(),0 } );

    addPropGroup( { tr("Timing")  , IoComponent::edgeProps(),0 } );
}
FullSubtractor::~FullSubtractor(){}

void FullSubtractor::stamp()
{
    IoComponent::initState();
    for( IoPin* pin : m_inpPin ) pin->changeCallBack( this );
}

void FullSubtractor::voltChanged()
{
    int Bi = m_biPin->getInpState() ? 1 : 0;

    int A=0, B=0;
    for( int i=0; i<m_bits; ++i )
    {
        if( m_inpPin[1+i]->getInpState()        ) A |= 1<<i;
        if( m_inpPin[1+i+m_bits]->getInpState() ) B |= 1<<i;
    }
    int diff = A - B - Bi;
    bool Bo = (diff < 0);

    int mask = (1 << m_bits) - 1;
    diff &= mask;

    m_nextOutVal = diff;
    m_nextOutVal <<= 1;
    if( Bo ) m_nextOutVal |= 1;

    scheduleOutPuts( this );
}

void FullSubtractor::setBits( int b )
{
    if( b < 1 ) b = 1;
    if( b == m_bits ) return;

    setNumInps( 1+b*2, "I", 0, 10 );
    setNumOuts( 1+b  , "S", 0, 10 );

    m_height = b*2 + 2;
    int halfW = (m_width/2)*8;
    int halfH = (m_height/2)*8;
    m_area = QRect(-halfW, -halfH, m_width*8, m_height*8);

    m_biPin->setY( m_area.y()+8 );

    for( int i=0; i<b; ++i )
    {
        QString iStr = ( b > 1 ) ? QString::number(i) : "";

        m_inpPin[1+i]->setY( m_area.y()+i*8+16 );
        m_inpPin[1+i]->setLabelText("A"+iStr );
        m_inpPin[1+b+i]->setY( m_area.y()+(b+i)*8+16 );
        m_inpPin[1+b+i]->setLabelText("B"+iStr );
        m_outPin[1+i]->setY( m_area.y()+i*8+8 );
        m_outPin[1+i]->setLabelText("D"+iStr );
    }
    m_boPin->setY( m_area.y()+b*2*8+8 );
    m_bits = b;
    Circuit::self()->update();
}

Pin* FullSubtractor::getPin( QString pinName )
{
    if( pinName == "in0" ) return m_inpPin[1];
    if( pinName == "in1" ) return m_inpPin[2];
    if( pinName == "in2" ) return m_biPin;
    if( pinName == "out0") return m_outPin[1];
    if( pinName == "out1") return m_boPin;
    return nullptr;
}
