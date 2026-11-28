/***************************************************************************
 *   Copyright (C) 2023 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "custombutton.h"
#include "theme.h"
#include "mainwindow.h"

#include <QPainter>
#include <QColor>

CustomButton::CustomButton( QWidget* parent )
            : QToolButton( parent )
{
    QFont f = this->font();
    f.setFamily( MainWindow::self()->defaultFontName() );
    f.setPixelSize(11);
    setFont( f );

    setCursor( Qt::PointingHandCursor );
    setAttribute( Qt::WA_TranslucentBackground );
}

void CustomButton::paintEvent( QPaintEvent* )
{
    QPainter painter(this);
    painter.setRenderHint( QPainter::Antialiasing ); // Smooth out the circle
    QPen pen = painter.pen();

    int h = height()-2;
    int w = width();

    bool dark = Theme::isDark();
    bool isSourceSwitch = false;
    if( parent() && (parent()->inherits("SourceWidget") || parent()->inherits("DialWidget")) ) {
        isSourceSwitch = true; // Output ON/OFF switch of a Source, the value is on its LED display
    }

    if( isSourceSwitch )
    {
        QRectF rect( 0.5, 0.5, w - 1.0, height() - 1.0 );

        QLinearGradient grad( rect.topLeft(), rect.bottomLeft() );   // Switch body
        if( dark ){
            grad.setColorAt( 0.0, isDown() ? QColor( 40, 41, 44 ) : QColor( 62, 63, 67 ) );
            grad.setColorAt( 1.0, isDown() ? QColor( 30, 31, 33 ) : QColor( 38, 39, 42 ) );
        }else{
            grad.setColorAt( 0.0, isDown() ? QColor( 214, 216, 220 ) : QColor( 252, 252, 253 ) );
            grad.setColorAt( 1.0, isDown() ? QColor( 190, 192, 197 ) : QColor( 214, 216, 220 ) );
        }
        pen.setColor( dark ? QColor(18, 18, 20) : QColor(166, 168, 173) );
        painter.setPen( pen );
        painter.setBrush( grad );
        painter.drawRoundedRect( rect, 2.5, 2.5 );

        pen.setColor( QColor( 255, 255, 255, dark ? 22 : 200 ) );    // Top bevel
        painter.setPen( pen );
        painter.drawLine( rect.topLeft()+QPointF(2.0,0.8), rect.topRight()+QPointF(-2.0,0.8) );

        QPointF led( rect.left()+4.5, rect.center().y() );           // State LED
        if( isChecked() ){
            painter.setPen( Qt::NoPen );
            painter.setBrush( QColor( 60, 230, 130, 60 ) );          // Halo
            painter.drawEllipse( led, 3.4, 3.4 );
            painter.setBrush( QColor( 64, 226, 128 ) );
        }else{
            painter.setPen( Qt::NoPen );
            painter.setBrush( dark ? QColor( 46, 48, 50 ) : QColor( 176, 179, 184 ) );
        }
        painter.drawEllipse( led, 1.7, 1.7 );

        pen.setColor( dark ? QColor(224, 226, 230) : QColor(52, 54, 58) );  // Label
        painter.setPen( pen );
        painter.drawText( rect.adjusted( 7.0, 0, -1.0, 0 ), Qt::AlignCenter, text() );
    }
    else
    {
        // Standard CustomButton drawing (theme-aware)
        pen.setColor( dark ? QColor(50, 50, 53) : QColor(180, 180, 185) );
        painter.setPen( pen );
        painter.drawRoundedRect( QRectF( .8, .8, w-2+.4, h+.4 ),2,2 );
        painter.setPen( QPen(Qt::NoPen) );

        QRectF rect;
        QLinearGradient linearGrad( QPointF(w/2, 0), QPointF(w/2, h) );

        if( this->isDown() || isChecked() ){
            if( dark ) {
                linearGrad.setColorAt( 0, QColor( 50, 50, 52 ) );
                linearGrad.setColorAt( 1, QColor( 35, 35, 37 ) );
            } else {
                linearGrad.setColorAt( 0, QColor( 200, 200, 200 ) );
                linearGrad.setColorAt( 1, QColor( 150, 150, 150 ) );
            }
            rect = QRectF( 1.3, 1.3, w-2, h );
        }else{
            if( dark ) {
                linearGrad.setColorAt(0, QColor( 75, 75, 80 ));
                linearGrad.setColorAt(1, QColor( 55, 55, 58 ) );
            } else {
                linearGrad.setColorAt(0, Qt::white);
                linearGrad.setColorAt(1, QColor( 200, 200, 200 ) );
            }
            rect = QRectF( 1, 1, w-2, h );
        }
        painter.setBrush( linearGrad );
        painter.drawRoundedRect( rect, 2, 2 );

        pen.setColor( dark ? QColor( 240, 240, 245 ) : QColor( 0, 0, 20 ) );
        painter.setPen( pen );
        painter.drawText( rect, Qt::AlignCenter, text() );
    }
}
