/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <functional>

#include "comproperty.h"

class QWidget;

// A property that is a whole widget supplied by the component — the SD card's
// file explorer, for example. The dialog only hosts it: the widget owns what it
// shows and refreshes itself (see WidgetVal, which calls its "refresh" slot if
// it has one).
//
// Stores nothing, so it never reaches the circuit file.
class WidgetProp : public ComProperty
{
    public:
        // factory is handed the parent widget and returns the widget to embed.
        WidgetProp( QString name, QString caption,
                    std::function<QWidget*(QWidget*)> factory, uint8_t flags=0 )
        : ComProperty( name, caption, "", "widget", flags )
        {
            m_factory = factory;
        }
        ~WidgetProp(){;}

        QWidget* create( QWidget* parent ){ return m_factory ? m_factory( parent ) : nullptr; }

    private:
        std::function<QWidget*(QWidget*)> m_factory;
};
