/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "propval.h"

class QPushButton;
class PropDialog;

// Widget for ActionProp: one full-width push button that runs the property's
// callback. No .ui file — there is nothing to lay out but the button.
class ButtonVal : public PropVal
{
    public:
        ButtonVal( PropDialog* parent, CompBase* comp, ComProperty* prop );
        ~ButtonVal();

        virtual void setup( bool ) override;
        virtual void updtValues() override;

    private:
        QPushButton* m_button;
};
