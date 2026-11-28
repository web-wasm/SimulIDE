/***************************************************************************
 *   Copyright (C) 2010 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "gate_not.h"
#include "itemlibrary.h"
#include "iopin.h"

#define tr(str) simulideTr("NotGate",str)

Component* NotGate::construct( QString type, QString id )
{ return new NotGate( type, id ); }

LibraryItem* NotGate::libraryItem()
{
    return new LibraryItem(
        tr("Not Gate" ),
        "Gates",
        "notgate.svg",
        "Not Gate",
        NotGate::construct );
}

NotGate::NotGate( QString type, QString id )
       : Buffer( type, id )
{
    m_outPin[0]->setInverted( true ); // Not = Buffer (Inverter) with inverted output
}
NotGate::~NotGate(){}
