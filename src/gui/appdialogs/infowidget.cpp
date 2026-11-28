/***************************************************************************
 *   Copyright (C) 2023 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "infowidget.h"
#include "theme.h"
#include "mainwindow.h"
#include <QHBoxLayout>
#include <QLabel>
#include <QResizeEvent>
#include <QShowEvent>

InfoWidget* InfoWidget::m_pSelf = nullptr;

InfoWidget::InfoWidget( QWidget* parent )
          : QWidget( parent )
{
    m_pSelf = this;

    QHBoxLayout* layout = new QHBoxLayout( this );
    layout->setContentsMargins( 14, 7, 14, 7 );
    layout->setSpacing( 5 );
    layout->setSizeConstraint( QLayout::SetFixedSize );

    m_timeIconLabel = new QLabel( this );
    m_timeIconLabel->setObjectName( "simTimeIconLabel" );
    m_timeIconLabel->setAlignment( Qt::AlignCenter );

    m_timeLabel = new QLabel( this );
    m_timeLabel->setObjectName( "simTimeLabel" );

    QLabel* sep1 = new QLabel( this );
    sep1->setObjectName( "simInfoSeparator" );
    sep1->setFixedWidth( 1 );

    m_speedIconLabel = new QLabel( this );
    m_speedIconLabel->setObjectName( "simSpeedIconLabel" );
    m_speedIconLabel->setAlignment( Qt::AlignCenter );

    m_speedLabel = new QLabel( this );
    m_speedLabel->setObjectName( "simSpeedLabel" );

    // Only time + performance (real-time ratio); FPS is intentionally omitted.
    layout->addWidget( m_timeIconLabel );
    layout->addWidget( m_timeLabel );
    layout->addWidget( sep1 );
    layout->addWidget( m_speedIconLabel );
    layout->addWidget( m_speedLabel );

    setObjectName( "simInfoOverlay" );
    setAttribute( Qt::WA_StyledBackground, true );

    updateTheme(); // stylesheet + icon pixmaps; re-run on theme change (MainWindow::applyTheme)
    setCircTime( 0 );
    setRate( 0, 0, 0, 0 );
}

void InfoWidget::setTargetSpeed( double s )
{
    // No-op for minimalist overlay
}

void InfoWidget::updtMcu()
{
    // No-op for minimalist overlay
}

void InfoWidget::updateTheme()
{
    // Card chrome (surface/border/text) is themed in themes/*.qss via
    // #simInfoOverlay. Only the icon pixmaps need re-tinting on a theme switch —
    // ThemedIconEngine bakes the colour at pixmap() time, so re-set them here.
    m_timeIconLabel->setPixmap( Theme::icon(":/timer.svg").pixmap( 16, 16 ) );
    m_speedIconLabel->setPixmap( Theme::icon(":/speed.svg").pixmap( 16, 16 ) );
}

void InfoWidget::setRate( double rate, double simLoad, double guiLoad, int fps )
{
    // Real-time ratio as a multiplier (100% = 1.00× real time).
    QString text;
    if( rate < 0 )
    {
        if( rate == -1 ) text = tr("Debugger");
        else             text = tr("ERROR!!!");
    }else{
        text = QString::number( rate/100, 'f', 2 ) + QStringLiteral("×"); // ×
    }
    if( text != m_lastRateStr ){
        m_lastRateStr = text;
        m_speedLabel->setText( text );
    }
    // FPS is intentionally not shown.
}

void InfoWidget::setCircTime( uint64_t tStep )
{
    // Called every sim tick; the label only shows ms resolution, so skip all
    // the string building + QLabel relayout when the displayed ms is the same.
    uint64_t timeMs = tStep/1000000000ULL; // ps -> ms
    if( timeMs == m_lastTimeMs ) return;
    m_lastTimeMs = timeMs;

    double step = tStep/1e6;
    int mins  = step/60e6;
    step -= mins*60e6;
    int secs  = step/1e6;
    step -= secs*1e6;
    int mSecs = step/1e3;

    QString strM = QString::number( mins );
    if( strM.length() < 2 ) strM = "0"+strM;
    QString strS = QString::number( secs );
    if( strS.length() < 2 ) strS = "0"+strS;
    QString strMS = QString::number( mSecs );
    while( strMS.length() < 3 ) strMS = "0"+strMS;

    m_timeLabel->setText( strM + ":" + strS + "." + strMS );
}

void InfoWidget::resizeEvent( QResizeEvent* event )
{
    QWidget::resizeEvent( event );
    reposition();
}

void InfoWidget::showEvent( QShowEvent* event )
{
    QWidget::showEvent( event );
    reposition();
}

void InfoWidget::reposition()
{
    QWidget* parent = parentWidget();
    if( !parent ) return;

    // Fallback (before the zoom card exists): top-right corner, 12px margin.
    int x = parent->width() - width() - 12;
    int y = 12;

    MainWindow* mw = MainWindow::self();
    if( mw && mw->centralWidget() )
    {
        const QRect z = mw->zoomCardGeometry();   // centralWidget coords
        if( z.width() > 0 )
        {
            // Anchor just below the zoom card, right edges aligned, 4px gap.
            // Map the card's bottom-right into this widget's parent coords
            // (the overlay lives in the circuit-view viewport).
            const QPoint br = parent->mapFrom( mw->centralWidget(),
                                   QPoint( z.x() + z.width(), z.y() + z.height() ) );
            x = br.x() - width();
            y = br.y() + 4;
        }
    }
    move( x, y );
    raise();
}
