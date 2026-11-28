/***************************************************************************
 *   Copyright (C) 2010 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "buffer.h"

class LibraryItem;

class NotGate : public Buffer
{
    public:
        NotGate( QString type, QString id );
        ~NotGate();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();
};
