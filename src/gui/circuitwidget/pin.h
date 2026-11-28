/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QFont>

#include "component.h"
#include "updatable.h"
#include "e-pin.h"

enum pinState_t{
    undef_state=0,
    driven_low,    // State is open high, but driven low externally
    open_low,
    open_high,
    out_low,
    out_high,
    input_low,
    input_high
};

class Connector;
class LaChannel;

/// Floating label shown while hovering a Pin.
/// It is a top level Scene item (not a child of the Pin) so it can be stacked
/// above Connectors, Nodes and any other Component, and so it is never rotated
/// or mirrored by its Component transform.
class PinTip : public QGraphicsItem
{
    public:
        PinTip();

        enum { Type = UserType + 13 };
        int type() const override { return Type; }

        QRectF boundingRect() const override { return m_rect.adjusted(-1,-1,1,1 ); }

        void setTip( QRectF rect, QString text, QFont font );

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

    private:
        QRectF  m_rect;
        QString m_text;
        QFont   m_font;
};

class Pin : public QGraphicsItem, public ePin, public Updatable
{
    Q_INTERFACES(QGraphicsItem)

    public:
        Pin( int angle, const QPoint pos, QString id, int index, Component* parent=0, int length=8 );
        ~Pin();

        enum pinType_t{
            pinNormal=0,
            pinSocket,
            pinHeader,
            pinNull,
            pinRst
        };

        enum { Type = UserType + 3 };
        int type() const override { return Type; }

        QRectF boundingRect() const override { return m_area.adjusted( -5, -5, 5, 5 ); }
        QPainterPath shape() const override
        {
            QPainterPath path;
            path.addRect( m_area );
            return path;
        }

        QString pinId() { return m_id; }
        
        bool unused() { return m_unused; }
        void setUnused( bool unused );

        int length() { return m_length; }
        virtual void setLength( double length );

        void setColor( QColor color ) { m_color[0] = color; }
        void setPinAngle( int angle );
        int pinAngle() { return m_angle; }

        void setX( double x );
        void setY( double y );

        void setBoundingRect( QRect area ) { m_area = area; }
        
        Component* component() { return m_component; }

        Connector* connector() { return my_connector; }
        void setConnector( Connector* c );
        void removeConnector();

        void setConPin( Pin* pin ) { m_conPin = pin; }
        Pin* conPin(){ return m_conPin; }

        Pin* connectPin( bool connect );

        QString getLabelText() { return m_labelText; }
        virtual void setLabelText( QString label, bool over=true );

        // Name shown only when hovering the Pin, for Pins with no label
        // painted on the Component (Led anode/cathode, passives, etc.)
        void setTipText( QString text );
        void setLabelPos();
        void setLabelColor( QColor color );
        void setFontSize( int size );
        int  labelSizeX() { return m_labelWidth; }

        void setSpace( double s );
        double space() { return m_space; }

        void setPinId( QString id ) { m_id = id; }
        void setVisible( bool visible );

        void moveBy( int dx, int dy );

        void connectorRemoved();

        void registerEnode( eNode* enode, int n=-1 );
        void registerPinsW( eNode* enode, int n=-1 );
        
        void setIsBus( bool bus );
        bool isBus() { return m_isBus; }

        void setPinType( pinType_t ty ) { m_pinType = ty; }
        pinType_t pinType() { return m_pinType; }

        void setDataChannel( LaChannel* ch ) { m_dataCannel = ch; }

        void warning( bool w );
        void animate( bool an );
        virtual void updateStep() override;

        virtual Pin* getPin() override { return this; }

        void isMoved();
        void flip( int h, int v );

        bool isHovered() const { return m_isHovered; }

    protected:
        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;
        void mousePressEvent( QGraphicsSceneMouseEvent* event ) override;
        void hoverEnterEvent( QGraphicsSceneHoverEvent* event ) override;
        void hoverLeaveEvent( QGraphicsSceneHoverEvent* event ) override;

        QFont tipFont();          // Font used by the hover label tip
        void  updateLabelTip();   // Recalculate hover label tip text & size
        void  showLabelTip();     // Create/update & place the floating label
        void  hideLabelTip();     // Remove the floating label from the Scene

        pinType_t  m_pinType;
        pinState_t m_pinState;
        pinState_t m_lastPinState; // last repainted state — updateStep() skips
                                   // the cache re-raster when unchanged

        double m_space;
        double m_length;
        int m_angle;
        int m_Hflip;
        int m_Vflip;
        int m_overScore;
        int m_labelheight;
        int m_labelWidth;

        bool m_blocked;
        bool m_isBus;
        bool m_unused;
        bool m_animate;
        bool m_warning;
        bool m_isHovered;

        double  m_opCount;

        QString m_labelText;
        QString m_tipName;        // Hover only name, used when there is no label
        QString m_tipText;        // Label shown floating next to the Pin while hovered
        QRectF  m_tipRect;        // Size of the hover label tip, centered at origin
        PinTip* m_tipItem;        // Scene item painting the hover label tip
        static constexpr double m_tipSpace = 5; // Gap between Pin end and label tip

        QColor m_color[8];
        QRectF     m_area;
        Connector* my_connector;
        Component* m_component;
        LaChannel* m_dataCannel;    // connect to Logic Analyzer
        Pin*       m_conPin;        // Pin at the other side of connector

        QGraphicsSimpleTextItem m_label;
};
