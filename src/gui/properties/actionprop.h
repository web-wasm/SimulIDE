/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <functional>

#include "comproperty.h"

// A property that is an action, not a value: the properties dialog draws it as
// a push button and runs the callback when clicked. Lets a component offer the
// operations from its context menu in the properties window too — users who
// double-click a component land there and never see the right-click menu.
//
// Nothing is stored: getValStr() stays "" (inherited), so it is never written
// to the circuit file and Reset can't touch it.
class ActionProp : public ComProperty
{
    public:
        // enabled: optional, decides whether the button is clickable right now
        // (re-checked every time the dialog refreshes).
        ActionProp( QString name, QString caption, std::function<void()> action,
                    std::function<bool()> enabled = nullptr, uint8_t flags=0 )
        : ComProperty( name, caption, "", "action", flags )
        {
            m_action  = action;
            m_enabled = enabled;
        }
        ~ActionProp(){;}

        void run(){ if( m_action ) m_action(); }
        bool enabled(){ return m_enabled ? m_enabled() : true; }

    private:
        std::function<void()> m_action;
        std::function<bool()> m_enabled;
};
