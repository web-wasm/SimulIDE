/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "gate_xnor.h"
#include "itemlibrary.h"
#include "iopin.h"

#define tr(str) simulideTr("XnorGate",str)

Component* XnorGate::construct( QString type, QString id )
{ return new XnorGate( type, id ); }

LibraryItem* XnorGate::libraryItem()
{
    return new LibraryItem(
        tr("Xnor Gate" ),
        "Gates",
        "xnorgate.svg",
        "Xnor Gate",
        XnorGate::construct );
}

XnorGate::XnorGate( QString type, QString id )
        : XorGate( type, id )
{
    m_outPin[0]->setInverted( true ); // Xnor = Xor with inverted output
}
XnorGate::~XnorGate(){}
