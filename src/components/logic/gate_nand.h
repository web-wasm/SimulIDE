/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "gate_and.h"
#include "component.h"

class LibraryItem;

class NandGate : public AndGate
{
    public:
        NandGate( QString type, QString id );
        ~NandGate();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();
};
