/***************************************************************************
 *   Copyright (C) 2026 by Santiago González                               *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 3 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include "halfsubtractor.h"
#include "itemlibrary.h"
#include "circuit.h"
#include "iopin.h"

#include "intprop.h"

#define tr(str) simulideTr("HalfSubtractor",str)

Component* HalfSubtractor::construct( QString type, QString id)
{ return new HalfSubtractor( type, id); }

LibraryItem* HalfSubtractor::libraryItem()
{
    return new LibraryItem(
        tr("Half Subtractor"),
        "Arithmetic",
        "2to2.svg",
        "HalfSubtractor",
        HalfSubtractor::construct );
}

HalfSubtractor::HalfSubtractor( QString type, QString id)
         : IoComponent( type, id )
         , eElement( id )
{
    m_width  = 3;
    m_height = 4;
    m_bits   = 0;

    m_area = QRect(-8,-(m_height/2)*8, m_width*8, m_height*8 );
    m_inpPin.resize( 0 );
    m_outPin.resize( 1 );

    m_outPin[0] = m_boPin = createPin("OR03Bo", m_id+"-bo");
    setBits( 1 );

    addPropGroup( { tr("Main"), {
        new IntProp <HalfSubtractor>("Bits", tr("Size"),"_bits"
                            , this, &HalfSubtractor::bits, &HalfSubtractor::setBits, propNoCopy,"uint" ),
    }, groupNoCopy} );

    appendPropGroup( tr("Main"), IoComponent::familyProps() );

    addPropGroup( { tr("Inputs"), IoComponent::inputProps(),0 } );
    addPropGroup( { tr("Outputs"), IoComponent::outputProps(),0 } );

    addPropGroup( { tr("Timing")  , IoComponent::edgeProps(),0 } );
}
HalfSubtractor::~HalfSubtractor(){}

void HalfSubtractor::stamp()
{
    IoComponent::initState();
    for( IoPin* pin : m_inpPin ) pin->changeCallBack( this );
}

void HalfSubtractor::voltChanged()
{
    int A=0, B=0;
    for( int i=0; i<m_bits; ++i )
    {
        if( m_inpPin[i]->getInpState()        ) A |= 1<<i;
        if( m_inpPin[i+m_bits]->getInpState() ) B |= 1<<i;
    }
    int diff = A - B;
    bool Bo = (A < B);

    int mask = (1 << m_bits) - 1;
    diff &= mask;

    m_nextOutVal = diff;
    m_nextOutVal <<= 1;
    if( Bo ) m_nextOutVal |= 1;

    scheduleOutPuts( this );
}

void HalfSubtractor::setBits( int b )
{
    if( b < 1 ) b = 1;
    if( b == m_bits ) return;

    setNumInps( b*2, "I", 0, 10 );
    setNumOuts( 1+b, "S", 0, 10 );

    m_height = b*2 + 2;
    int halfW = (m_width/2)*8;
    int halfH = (m_height/2)*8;
    m_area = QRect(-halfW, -halfH, m_width*8, m_height*8);

    for( int i=0; i<b; ++i )
    {
        QString iStr = ( b > 1 ) ? QString::number(i) : "";

        m_inpPin[i]->setY( m_area.y()+i*8+8 );
        m_inpPin[i]->setLabelText("A"+iStr );
        m_inpPin[b+i]->setY( m_area.y()+(b+i)*8+16 );
        m_inpPin[b+i]->setLabelText("B"+iStr );
        m_outPin[1+i]->setY( m_area.y()+i*8+8 );
        m_outPin[1+i]->setLabelText("D"+iStr );
    }
    m_boPin->setY( m_area.y()+b*8+16 );
    m_bits = b;
    Circuit::self()->update();
}

Pin* HalfSubtractor::getPin( QString pinName )
{
    if( pinName == "in0" ) return m_inpPin[0];
    if( pinName == "in1" ) return m_inpPin[1];
    if( pinName == "out0") return m_outPin[1];
    if( pinName == "out1") return m_boPin;
    return nullptr;
}
