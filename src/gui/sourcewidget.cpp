/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QVBoxLayout>

#include "sourcewidget.h"
#include "custombutton.h"
#include "customdial.h"
#include "customslider.h"
#include "mainwindow.h"

SourceWidget::SourceWidget()
{
    DialWidget::setSize( 34 );   // VarSource re-sets this to DIAL_SIZE
    m_dial->setValue( 0 );

    // Neutral pointer: the red LED display is the only accent on this panel
    m_knob->setMarkColors( QColor(236, 237, 241), QColor(58, 60, 64) );

    pushButton = new CustomButton( this );
    pushButton->setCheckable( true );

    QFont font;
    font.setFamily( MainWindow::self()->defaultFontName() );
    font.setPixelSize(8);
    font.setLetterSpacing( QFont::PercentageSpacing, 100 );
#ifdef _WIN32
    font.setLetterSpacing( QFont::PercentageSpacing, 90 );
#endif
    pushButton->setFont( font );

    // Must stay equal to GAP in varsource.cpp: the panel height is laid out as
    // DIAL_SIZE + GAP + BUTT_H, and the knob well is painted against it.
    m_verticalLayout->setSpacing( 6 );
    m_verticalLayout->setAlignment( m_dial, Qt::AlignHCenter );

    m_verticalLayout->addWidget( pushButton );
    m_verticalLayout->setAlignment( pushButton, Qt::AlignHCenter );
}
SourceWidget::~SourceWidget() {}
