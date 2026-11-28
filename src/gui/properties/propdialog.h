/***************************************************************************
 *   Copyright (C) 2021 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QDialog>
#include <QHash>

#include "ui_propdialog.h"

class CompBase;
class PropVal;

class PropDialog : public QDialog, private Ui::PropDialog
{
    Q_OBJECT

    public:
        PropDialog( QWidget* parent=0, QString help="" );

        void setComponent( CompBase* comp, bool isComp=true );
        void showProp( QString name, bool show );
        void enableProp( QString name, bool en );
        void updtValues();

        void changed();

        PropVal* getPropWidget( QString propName );

    public slots:
        void on_labelBox_editingFinished();
        void on_showButton_toggled( bool checked );
        void on_tabList_currentChanged( int );
        void on_helpButton_clicked();
        void on_closeButton_clicked();
        void on_resetButton_clicked();
        void adjustWidgets();

    protected:
        /* Commented out because dragging and resizing are now handled globally
           by WindowResizeFilter in dialogchrome.cpp.
        void mousePressEvent( QMouseEvent* event ) override;
        void mouseMoveEvent( QMouseEvent* event ) override;
        void mouseReleaseEvent( QMouseEvent* event ) override;
        */

    private:
        CompBase* m_component;

        bool m_isComp;
        bool m_helpExpanded;

        /* Commented out because dragging state is now managed globally
           by WindowResizeFilter in dialogchrome.cpp.
        bool    m_dragging;
        QPoint  m_dragPos;
        */

        float m_scale;
        int m_minW;
        int m_minH;

        QList<PropVal*> m_propList;
        QHash<QString,QString> m_original;   // values snapshotted on open, for Reset
};
