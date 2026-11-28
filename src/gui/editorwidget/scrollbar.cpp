/***************************************************************************
 *   Copyright (C) 2022 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QPaintEvent>

#include "scrollbar.h"
#include "codeeditor.h"
#include "basedebugger.h"

scrollWidget::scrollWidget( CodeEditor* editor, Qt::Orientation o, QWidget* parent )
            : QScrollBar( o, parent)
{
    m_editor = editor;
}
scrollWidget::~scrollWidget(){}

void scrollWidget::paintEvent( QPaintEvent* event )
{
    QScrollBar::paintEvent( event );

    if( !m_editor ) return;

    QPainter painter;
    painter.begin( this );
    painter.setRenderHint( QPainter::Antialiasing );

    qreal lines = qMax( 1, m_editor->blockCount() );
    qreal w     = width();
    qreal h     = (height() - 2*w) / lines;

    // Breakpoints — soft red pill (VS Code gutter match)
    for( int line : *m_editor->getBreakPoints() )
    {
        qreal y = (line-1)*h + w;
        painter.setBrush( QColor("#ef4444") );
        painter.setPen( Qt::NoPen );
        painter.drawRoundedRect( QRectF( 2, y - 2, w - 4, 4 ), 2, 2 );
    }

    // Search/Find results — yellow highlight (VS Code)
    for( int line : m_editor->getFound() )
    {
        qreal y = (line-1)*h + w;
        painter.setBrush( QColor("#e6a817") );
        painter.setPen( Qt::NoPen );
        painter.drawRect( QRectF( 2, y - 1, w - 4, 2 ) );
    }

    // Errors — red marker, full width
    for( int line : *m_editor->getErrors() )
    {
        qreal y = (line-1)*h + w;
        painter.setBrush( QColor("#e06c75") );
        painter.setPen( Qt::NoPen );
        painter.drawRect( QRectF( 0, y - 1.5, w, 3 ) );
    }

    // Warnings — orange marker
    for( int line : *m_editor->getWarnings() )
    {
        qreal y = (line-1)*h + w;
        painter.setBrush( QColor("#d19a66") );
        painter.setPen( Qt::NoPen );
        painter.drawRect( QRectF( 0, y - 1, w, 2 ) );
    }

    // Debug line — brand teal arrow/marker
    int debugLine = m_editor->debugLine();
    if( debugLine > 0 )
    {
        qreal y  = (debugLine-1)*h + w;
        qreal w2 = w - 2;
        painter.setBrush( QColor("#0a626f") );
        painter.setPen( Qt::NoPen );
        painter.drawRoundedRect( QRectF( 1, y - 3, w2, 6 ), 2, 2 );
    }

    painter.end();
}
