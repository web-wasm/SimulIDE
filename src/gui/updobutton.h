/***************************************************************************
 *   Copyright (C) 2025 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QPainterPath>
#include <QColor>
#include <QToolButton>

class UpDoButton : public QToolButton
{
    Q_OBJECT
    public:
        UpDoButton( bool up, QWidget* parent=nullptr );
        void setColor( QColor color ) { m_color = color; }

    private:
        virtual void paintEvent( QPaintEvent* ) override;

        QPainterPath m_path;
        QColor m_color;
};
