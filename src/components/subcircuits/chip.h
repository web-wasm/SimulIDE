/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "component.h"
#include "e-element.h"

class QSvgRenderer;
class Mcu;

class Chip : public Component, public eElement
{
    public:
        Chip( QString type, QString id, QString device=""  );
        ~Chip();

        bool propNotFound( QString prop, QString val ) override;

        bool isBoard() { return m_isBoard; }

        QString package() { return m_package; }
        virtual void setPackage( QString package );
        
        bool logicSymbol() { return m_isLS; }
        virtual void setLogicSymbol( bool ls );

        virtual void setBckGndData( QString data );
        void setBackground( QString bck ) override;

        bool customColor() { return m_customColor; }
        virtual void setCustomColor( bool c ){ m_customColor = c; }

        QString pkgColorStr() { return m_pkgColor.name(); }
        void setPkgColorStr( QString color );

        bool border() { return m_border; }
        void setBorder( bool b ) { m_border = b; update(); }

        QString name() { return m_name; }
        void setName( QString name );

        //subcType_t subcType() { return m_subcType; }
        QString subcTypeStr() { return m_subcType; }
        virtual void setSubcTypeStr( QString s ){ m_subcType = s; }

        int pkgWidth() { return m_width; }
        void setWidth( int w );
        void setHeight( int h );

        void setBackData( std::vector<std::vector<int>>* d ) { m_backData = d; }

        void setMargins( int top, int bottom, int right, int left );
        void setMargins( QString margins );
        QString getMargins() { return m_margins; }

        void setflip() override;

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;
        QRectF boundingRect() const override;         // extended to cover the monitor icon
        QPainterPath shape() const override;          // body + icon = click area

        // The MCU whose monitor the top-right "open monitor" icon opens, or
        // nullptr for components that shouldn't show it. Set as plain data (NOT a
        // virtual) — adding a virtual to this multiply-inherited base corrupts
        // vtable dispatch on the WASM build. A raw Mcu points it at itself; a
        // board/subcircuit points it at the MCU it contains.
        void setMonitorMcu( Mcu* m ) { m_monitorMcu = m; }

 static QMap<QString, QString> getPackages( QString compText );
 static QString convertPackage( QString pkgText );
 static QString cleanPinName( QString name );
 static QString getDevice( QString id );
 static QString s_subcType;

    protected:
        virtual Pin* addPin( QString, QString, QString,
                             int, int, int, int, int=8, int=0 ){return nullptr;}

        virtual Pin* updatePin( QString, QString, QString,
                                int, int, int, int, int=0  ){return nullptr;}

        virtual void addNewPin( QString id, QString type, QString label,
                        int pos, int xpos, int ypos, int angle, int length=8, int space=0 );

        void initPackage(  QString pkgStr  );

        void setPinStr( QVector<propStr_t> properties );

        virtual void embeedBackground( QString pixmapPath );

 static bool isSvgData( const QByteArray& data );

        void findHelp() override;

        void updateColor();

        // ---- top-right "open monitor" icon (debug-mode only) ----
        void mousePressEvent( QGraphicsSceneMouseEvent* event ) override;
        bool monitorIconVisible() const;      // structural: has an MCU + top-level
        QRectF monitorIconRect() const;       // floating box above the top-right corner
        QSvgRenderer* monitorRenderer();      // lazy, re-tinted on theme change
        Mcu* m_monitorMcu = nullptr;          // MCU the icon opens (data, not virtual)
        QSvgRenderer* m_monIcon = nullptr;
        QString m_monIconColor;

        int m_width;
        int m_height;
        int m_topMargin;
        int m_bottomMargin;
        int m_rightMargin;
        int m_leftMargin;
        QString m_margins;
        
        bool m_isLS;
        bool m_initialized;
        bool m_customColor;
        bool m_isBoard;
        bool m_border;
        bool m_hasBckGndData;

        QString m_subcType;

        QColor m_lsColor;
        QColor m_icColor;
        QColor m_pkgColor;

        QString m_name;
        QString m_device;
        QString m_package;
        QString m_dataFile;

        QMap<QString, QString> m_packageList;

        QList<Pin*> m_ncPins;
        QList<Pin*> m_tempPins;
        QMap<QString, Pin*> m_pinMap;

        std::vector<std::vector<int>>* m_backData;

        QSvgRenderer* m_backSvg; // Vector (SVG) background

        QGraphicsTextItem m_label;
};
