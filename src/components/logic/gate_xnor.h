/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "gate_xor.h"
#include "component.h"

class LibraryItem;

class XnorGate : public XorGate
{
    public:
        XnorGate( QString type, QString id );
        ~XnorGate();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();
};
