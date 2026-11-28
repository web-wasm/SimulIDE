/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "gate_nand.h"
#include "itemlibrary.h"
#include "iopin.h"

#define tr(str) simulideTr("NandGate",str)

Component* NandGate::construct( QString type, QString id )
{ return new NandGate( type, id ); }

LibraryItem* NandGate::libraryItem()
{
    return new LibraryItem(
        tr("Nand Gate" ),
        "Gates",
        "nandgate.svg",
        "Nand Gate",
        NandGate::construct );
}

NandGate::NandGate( QString type, QString id )
        : AndGate( type, id )
{
    m_outPin[0]->setInverted( true ); // Nand = And with inverted output
}
NandGate::~NandGate(){}
