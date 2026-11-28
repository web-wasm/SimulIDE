/***************************************************************************
 *   Copyright (C) 2025 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "st77xx.h"

class LibraryItem;

class St7789 : public St77xx
{
    public:
        St7789( QString type, QString id );
        ~St7789();

        static Component* construct( QString type, QString id );
        static LibraryItem* libraryItem();

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;
};
