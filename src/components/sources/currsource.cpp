/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "currsource.h"
#include "itemlibrary.h"
#include "propdialog.h"
#include "simulator.h"
#include "custombutton.h"
#include "pin.h"

#include "doubleprop.h"

#define tr(str) simulideTr("CurrSource",str)

Component* CurrSource::construct( QString type, QString id )
{ return new CurrSource( type, id ); }

LibraryItem* CurrSource::libraryItem()
{
    return new LibraryItem(
        tr("Current Source"),
        "Sources",
        "cursource.svg",
        "Current Source",
        CurrSource::construct );
}

CurrSource::CurrSource( QString type, QString id )
          : VarSource( type, id )
{
    m_pin.resize(1);
    m_pin[0] = m_outPin = new Pin( 0, QPoint(34,16), id+"-outPin", 0, this );
    m_outPin->setColor( Qt::red );   // Match the "+" terminal marking on the panel

    m_unit = "A";

    addPropGroup( { tr("Main"), {
        new DoubProp<CurrSource>("Value_Amp", tr("Current Value"), "A"
                                , this, &CurrSource::getVal, &CurrSource::setVal ),

        new DoubProp<CurrSource>("MaxValue", tr("Max. Current"), "A"
                                , this, &CurrSource::maxValue, &CurrSource::setMaxValue ),

        new DoubProp<CurrSource>("MinValue", tr("Min. Current"), "A"
                                , this, &CurrSource::minValue, &CurrSource::setMinValue )
    }, 0} );

    setShowProp("MaxValue");
    setPropStr( "MaxValue", "1 A" );

    m_button->setChecked( true ); // Output enabled by default
    dialChanged( 0 );
}
CurrSource::~CurrSource(){}

void CurrSource::stamp()
{
    m_outPin->createCurrent();
}
void CurrSource::updateStep()
{
    if( m_changed ) 
    {
        double current = m_button->isChecked() ? m_outValue : 0;
        m_outPin->stampCurrent( current );
        if( m_propDialog ) m_propDialog->updtValues();
        m_changed = false;
}   }

