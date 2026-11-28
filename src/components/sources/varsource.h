/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "component.h"
#include "sourcewidget.h"
#include "e-element.h"

class VarSource : public Component, public eElement
{
    public:
        VarSource( QString type, QString id );
        ~VarSource();

        double getVal() { return m_outValue; }
        void setVal( double val );

        double maxValue() { return m_maxValue; }
        void setMaxValue( double v );

        double minValue() { return m_minValue; }
        void setMinValue( double v );

        bool running();
        void setRunning( bool r );

        void initialize() override;

    public slots:
        void onbuttonclicked();
        void dialChanged( int val );

    protected:
        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;
        void paintDisplay( QPainter* p );   // Red LED panel meter on top of the body
        void paintKnobWell( QPainter* p );  // Recess the knob sits in
        void paintScrew( QPainter* p, QPointF c, bool dark );
        void updateButton();
        void updtValue( double v );

        virtual void setflip() override;
        
        double m_maxValue;
        double m_minValue;
        double m_outValue;

        QString m_unit;
        QString m_dispText;   // Reading painted on the LED display

        SourceWidget m_voltw;

        CustomButton* m_button;
        QGraphicsProxyWidget* m_proxy;
};
