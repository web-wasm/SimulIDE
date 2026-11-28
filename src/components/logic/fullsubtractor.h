/***************************************************************************
 *   Copyright (C) 2026 by Santiago González                               *
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 3 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#pragma once

#include "iocomponent.h"
#include "e-element.h"

class LibraryItem;

class FullSubtractor : public IoComponent, public eElement
{
    public:
        FullSubtractor( QString type, QString id );
        ~FullSubtractor();

        static Component* construct( QString type, QString id );
        static LibraryItem* libraryItem();

        void stamp() override;
        void voltChanged() override;
        void runEvent() override { IoComponent::runOutputs(); }

        int bits() { return m_bits; }
        void setBits( int b );

        Pin* getPin( QString pinName ) override;

    private:
        int m_bits;
        IoPin* m_biPin;
        IoPin* m_boPin;
};
