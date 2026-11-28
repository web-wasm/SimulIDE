/***************************************************************************
 *   Copyright (C) 2023 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QDial>
#include <QColor>

class CustomDial : public QDial
{
    Q_OBJECT
    public:
        CustomDial( QWidget* parent=nullptr );

        // Color of the pointer, per theme. Unset colors keep the default look.
        void setMarkColors( QColor dark, QColor light );

    private:
        virtual void paintEvent( QPaintEvent* e ) override;
        bool eventFilter(QObject *object, QEvent *event) override;

        double m_arrowX;
        double m_arrowY;
        double m_arrowR = 2.5;   // Pointer radius, set while painting

        QColor m_markDark;
        QColor m_markLight;
};
