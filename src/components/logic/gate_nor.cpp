/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "gate_nor.h"
#include "itemlibrary.h"
#include "iopin.h"

#define tr(str) simulideTr("NorGate",str)

Component* NorGate::construct( QString type, QString id )
{ return new NorGate( type, id ); }

LibraryItem* NorGate::libraryItem()
{
    return new LibraryItem(
        tr("Nor Gate" ),
        "Gates",
        "norgate.svg",
        "Nor Gate",
        NorGate::construct );
}

NorGate::NorGate( QString type, QString id )
       : OrGate( type, id )
{
    m_outPin[0]->setInverted( true ); // Nor = Or with inverted output
}
NorGate::~NorGate(){}
