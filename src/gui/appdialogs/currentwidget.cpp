/***************************************************************************
 *   Copyright (C) 2023 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

//#include <QDebug>
#include <math.h>

#include "currentwidget.h"
#include "mainwindow.h"

CurrentWidget* CurrentWidget::m_pSelf = nullptr;

CurrentWidget::CurrentWidget( QWidget* parent )
             : QWidget( parent )
{
    setupUi( this );
    m_pSelf = this;

    QFont font( MainWindow::self()->defaultFontName() , 10, QFont::Bold );
    double fontScale = MainWindow::self()->fontScale();
    font.setPixelSize( 12*fontScale );

    currSpeedLabel->setFont( font );

    // Gain from current (A) to flow-dot phase per frame: pow(value/150, 4.5).
    // 417 gives ~100, so the dots reach their top speed (the s_maxStep clamp in
    // Connector) at 30 mA and scale with the current below that — the 1..30 mA
    // range these circuits actually work in. The old 500 gave ~225, which pinned
    // everything over 13 mA to the clamp: adding a resistor changed nothing.
    currSpeedSlider->setValue( 417 );
    on_currSpeedSlider_valueChanged( 417 );

    //showCurrentWidget( false );
    setVisible( false );
}

/*void CurrentWidget::showCurrentWidget( bool c )
{
    currSpeedLine->setVisible( c );
    currSpeedLabel->setVisible( c );
    currSpeedSlider->setVisible( c );
}*/

void CurrentWidget::on_currSpeedSlider_valueChanged( int speed )
{
    m_currentSpeed = pow( (double)speed/150, 4.5 );
    //qDebug() << m_CurrentWidget;
}
