/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QVBoxLayout>
#include <QLabel>
#include <QMetaObject>

#include "widgetval.h"
#include "widgetprop.h"
#include "propdialog.h"

WidgetVal::WidgetVal( PropDialog* parent, CompBase* comp, ComProperty* prop )
         : PropVal( parent, comp, prop )
{
    QVBoxLayout* layout = new QVBoxLayout( this );
    layout->setContentsMargins( 0, 0, 0, 0 );
    layout->setSpacing( 3 );

    if( !prop->capt().isEmpty() ) layout->addWidget( new QLabel( prop->capt(), this ) );

    m_widget = static_cast<WidgetProp*>( prop )->create( this );
    if( m_widget ) layout->addWidget( m_widget );
}
WidgetVal::~WidgetVal() {}

void WidgetVal::setup( bool )
{
    this->adjustSize();
}

void WidgetVal::updtValues()
{
    // The hosted widget knows what it is showing; ask it to re-read. Widgets
    // without a refresh slot simply don't need one.
    if( m_widget && m_widget->metaObject()->indexOfMethod("refresh()") >= 0 )
        QMetaObject::invokeMethod( m_widget, "refresh" );
}
