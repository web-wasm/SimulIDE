/***************************************************************************
 *   Copyright (C) 2018 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "logiccomponent.h"

class BcdBase : public LogicComponent
{
    public:
        BcdBase( QString type, QString id );
        ~BcdBase();

        void initialize() override;
        void stamp() override;
        void voltChanged() override;

        QString customChars() { return m_customChars; }
        void setCustomChars( QString chars );

        // Decoded numeric value currently shown (0..15). Used by the WASM
        // bridge so the 7-seg BCD display can be read as an output meter.
        int value() { return m_value; }

    protected:
        uint8_t m_segments[17];

        uint8_t m_digit;
        int     m_value = 0;

        QString m_customChars;
};
