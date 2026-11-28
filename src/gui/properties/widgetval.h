/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "propval.h"

class PropDialog;

// Hosts the widget a WidgetProp builds. Nothing to edit here: the embedded
// widget is the interface, and updtValues() just asks it to refresh.
class WidgetVal : public PropVal
{
    public:
        WidgetVal( PropDialog* parent, CompBase* comp, ComProperty* prop );
        ~WidgetVal();

        virtual void setup( bool ) override;
        virtual void updtValues() override;

    private:
        QWidget* m_widget;
};
