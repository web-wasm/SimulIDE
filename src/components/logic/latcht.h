/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "logiccomponent.h"

class LibraryItem;

class LatchT : public LogicComponent
{
    public:
        LatchT( QString type, QString id );
        ~LatchT();

 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void stamp() override;
        void voltChanged() override;
        void runEvent() override{ IoComponent::runOutputs(); }

        int channels() { return m_channels; }
        void setChannels( int channels );

        void setTrigger( trigger_t trigger ) override;

    private:
        void updateSize();

        int m_channels;
        int m_lastGate; // Per-bit rising-edge tracker of (enable & T)
};
