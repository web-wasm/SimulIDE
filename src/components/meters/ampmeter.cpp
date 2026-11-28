/***************************************************************************
 *   Copyright (C) 2017 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "ampmeter.h"
#include "itemlibrary.h"

#define tr(str) simulideTr("Amperimeter",str)

Component* Amperimeter::construct( QString type, QString id )
{ return new Amperimeter( type, id ); }

LibraryItem* Amperimeter::libraryItem()
{
    return new LibraryItem(
        tr("Ampmeter"),
        "Meters",
        "amperimeter.svg",
        "Amperimeter",
        Amperimeter::construct);
}

Amperimeter::Amperimeter( QString type, QString id )
           : Meter( type, id )
{
    m_unit = "A";
    m_dispValue = 0;
    setResistance( 1e-6 );
    // m_display.setText(" 0.000\n A"); // Commented: original layout split over two lines.
    m_display.setText(" 0.000 A"); // Initialized with value and unit on a single line.
    centerText();
}
Amperimeter::~Amperimeter(){}

void Amperimeter::updateStep()
{
    double curr = liveValue();

    if( curr != m_dispValue )
    {
        m_dispValue = curr;
        Meter::updateStep();
}   }

// Current through the meter as it stands right now, with no dependency on when
// updateStep() last ran. updateStep() is itself expressed in terms of this so
// the displayed value and a live read can never drift apart.
double Amperimeter::liveValue()
{
    return current();
}
