/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPushButton>
#include <QHBoxLayout>
#include <QPointer>

#include "buttonval.h"
#include "actionprop.h"
#include "propdialog.h"

ButtonVal::ButtonVal( PropDialog* parent, CompBase* comp, ComProperty* prop )
         : PropVal( parent, comp, prop )
{
    QHBoxLayout* layout = new QHBoxLayout( this );
    layout->setContentsMargins( 0, 0, 0, 0 );

    m_button = new QPushButton( prop->capt(), this );
    m_button->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
    layout->addWidget( m_button );

    QPointer<ButtonVal> alive( this );
    QObject::connect( m_button, &QPushButton::clicked, this, [ alive ]()
    {
        if( !alive ) return;
        ActionProp* action = static_cast<ActionProp*>( alive->m_property );
        action->run();

        // The action can change what the other properties show (a new card
        // image, an ejected card...) and which buttons still apply. Guarded:
        // an action may close the dialog.
        if( alive ) alive->m_propDialog->updtValues();
    });
}
ButtonVal::~ButtonVal() {}

void ButtonVal::setup( bool )
{
    updtValues();
    this->adjustSize();
}

void ButtonVal::updtValues()
{
    m_button->setEnabled( static_cast<ActionProp*>( m_property )->enabled() );
}
