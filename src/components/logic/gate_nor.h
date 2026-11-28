/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "gate_or.h"
#include "component.h"

class LibraryItem;

class NorGate : public OrGate
{
    public:
        NorGate( QString type, QString id );
        ~NorGate();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();
};
