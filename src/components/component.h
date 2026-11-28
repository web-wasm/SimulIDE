/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QGraphicsItem>
#include <QGraphicsSceneMouseEvent>
#include <QElapsedTimer>
#include <QStringList>

#include "compbase.h"
#include "updatable.h"

class Pin;
class eNode;
class Label;
class Connector;
class ConnectorLine;
class Linker;

class Component : public CompBase, public QGraphicsItem, public Updatable
{
    Q_INTERFACES( QGraphicsItem )

    public:
        QRectF boundingRect() const override { return QRectF( m_area.x()-2, m_area.y()-2, m_area.width()+4, m_area.height()+4 ); }

        // The part's "screen": the sub-rect of boundingRect(), in item
        // coordinates, holding only the pixels the device displays — the LCD
        // glass, the OLED panel, the TFT image — with no PCB, bezel, mounting
        // holes, pins or id label around it.
        //
        // Default is an empty rect, meaning "this part has no distinct screen"
        // (a resistor, an LED, the whole component IS the picture). Display
        // components override it; the WASM bridge's getDisplayImage() crops to
        // it so a parent gets the screen contents alone.
        virtual QRectF screenRect() { return QRectF(); }

        // What the part is currently SHOWING, as data rather than pixels —
        // so a caller can assert on it, not just look at it. All three
        // default to "not a display"; the display components override them.
        //
        //  screenText()   one string per text row, for character LCDs.
        //                 Printable ASCII verbatim; every other character
        //                 code (CGRAM glyphs, the extended ROM) becomes
        //                 U+FFFD, which no real glyph maps to.
        //  screenPixels() one string per pixel row, top row first, '1' for a
        //                 lit pixel and '0' for a dark one — monochrome
        //                 panels only. Colour panels return nothing: their
        //                 content is only meaningful as an image.
        //  displayOn()    false when the panel is powered down or blanked,
        //                 which is what distinguishes an off screen from a
        //                 cleared one (both read back empty).
        virtual QStringList screenText()   { return QStringList(); }
        virtual QStringList screenPixels() { return QStringList(); }
        virtual bool        displayOn()    { return false; }

        Component( QString type, QString id );
        ~Component();

        // Recolour every component's id label to the current Theme (live
        // light/dark switch) — called from MainWindow::applyTheme.
 static void updateTheme();

        virtual bool setPropStr( QString prop, QString val );

        virtual void setup() override;

        enum { Type = UserType + 1 };
        int type() const override { return Type; }

        QPointF position() { return pos(); }
        void setPosition( QPointF pos ) { setPos( pos ); }

        double getAngle() { return rotation(); }
        virtual void setAngle( double angle ) { setRotation( angle ); }

        QString idLabel();
        virtual void setIdLabel( QString id );

        bool showId() { return m_showId; }
        void setShowId( bool show );

        QPointF getIdPos();
        void setIdPos( QPointF p );

        int getIdRot();
        void setIdRot( int r );

        void setLabelPos( float x, float y, int rot=0 );
        void updtLabelPos();

        bool showVal() { return m_showVal; }
        void setShowVal( bool show );

        QPointF getValPos();
        virtual void setValPos( QPointF p );

        int  getValRot();
        void setValRot( int r );

        void setValLabelPos( float x, float y, int rot );
        void updtValLabelPos();

        void setValLabelText( QString t );
        QString getValLabelText();

        QString showProp();
        void setShowProp( QString prop );

        bool isGraphical() { return m_graphical; }

        QPointF boardPos() { return m_boardPos; }
        void    setBoardPos( QPointF pos ) { m_boardPos = pos; }

        QPointF circPos() { return m_circPos; }
        void    setCircPos( QPointF pos ) { m_circPos = pos; }

        double boardRot() { return m_boardRot; }
        void   setBoardRot( double rot ) { m_boardRot = rot; }

        double circRot() { return m_circRot; }
        void   setCircRot( double rot ) { m_circRot = rot; }

        int  boardVflip() { return m_boardVflip; }
        void setBoardVflip( int vf ) { m_boardVflip = vf; }

        int  boardHflip() { return m_boardHflip; }
        void setBoardHflip( int hf ) { m_boardHflip = hf; }

        int  circVflip() { return m_circVflip; }
        void setCircVflip( int vf ) { m_circVflip = vf; }

        int  circHflip() { return m_circHflip; }
        void setCircHflip( int hf ) { m_circHflip = hf; }

        int  hflip() { return m_Hflip; }
        virtual void setHflip( int hf );

        int  vflip() { return m_Vflip; }
        void setVflip( int vf );

        bool isMainComp() { return m_isMainComp; }
        void setMainComp( bool m ) { m_isMainComp = m; }

        QString invertedPins(); // { return m_invertedPins; }
        void setInvertPins( QString pins );

        void setAnsiSymbol( bool an ) { m_ansiSymbol = an; }

        virtual std::vector<Pin*> getPins() { return m_pin; }
        virtual Pin* getPin( QString pinName ){ return nullptr; }

        //QString print();

        virtual bool isHidden() override { return m_hidden; }
        virtual void setHidden( bool hid, bool hidArea=false, bool hidLabel=false );

        virtual QString background() { return m_background; }
        virtual void setBackground( QString bck );

        virtual void registerEnode( eNode*, int=-1 ) {;}

        virtual void pinMessage( int ){;}

        virtual void move( QPointF delta ) { setPos( pos() + delta ); moveSignal(); }//emit moved(); }
        void moveTo( QPointF pos ){ setPos( pos ); moveSignal(); }//emit moved(); }

        virtual void moveSignal();

        virtual void rotateAngle( double a );

        virtual void remove();

        virtual void setflip();

        void deletePin( Pin* pin );
        void addSignalPin( Pin* pin );
        void remSignalPin( Pin* pin );

        virtual bool freeMove( bool ctrlMod );

        virtual void paint( QPainter* painter, const QStyleOptionGraphicsItem*, QWidget* ) override;

        virtual QVariant itemChange( GraphicsItemChange change, const QVariant &value ) override;
        // Link components
        virtual void setLinkedValue( double v, int i=0 ){;}
        virtual void setLinkedString( QString str, int i=0 ){;}
        virtual bool setLinkedTo( Linker* li );
        bool isLinked() { return m_linkedTo != nullptr; }

        bool m_isLinker;
        int m_linkNumber;

 static bool m_boardMode;

        virtual void contextMenu( QGraphicsSceneContextMenuEvent* event, QMenu* menu );
        virtual void rotateCW();
        virtual void rotateCCW();
        void slotH_flip();
        void slotV_flip();

    protected:
        void mousePressEvent( QGraphicsSceneMouseEvent* event ) override;
        void mouseMoveEvent( QGraphicsSceneMouseEvent* event ) override;
        void mouseReleaseEvent( QGraphicsSceneMouseEvent* event ) override;
        void contextMenuEvent( QGraphicsSceneContextMenuEvent* event ) override;
        void mouseDoubleClickEvent( QGraphicsSceneMouseEvent* event ) override;

        virtual void slotProperties();

        // Right-click > Measurements: this part's live voltages and currents in a
        // tooltip at the cursor. Refreshes the pin currents first, so the reading
        // is taken at the click and not one animation frame earlier — and works
        // with current animation switched off, which the wire tooltip does too.
        // See planning/COMPONENT_PROBE_PLAN.md, Phase 4.
        void slotMeasurements( QPoint screenPos );

        void rotateHalf();
        void slotRemove();
        void slotGroup();
        void slotCopy();
        void slotCut();

        void paintSelected( QPainter* );

        // Repaint at most once per 'ms' (item-local). For components repainted
        // every simulation frame -- graphical displays especially, which rebuild
        // a full QImage each paint -- this caps the cost on the single WASM
        // thread without the heavy per-frame redraw causing freezes.
        void updateThrottled( int ms );

        virtual void findHelp(){;}

        QString findIdLabel();

        bool m_isMainComp;
        bool m_graphical;
        bool m_showId;
        bool m_showVal;
        bool m_moving;
        bool m_warning;
        bool m_crashed;
        bool m_hidden;
        bool m_moveFree;
        bool m_ansiSymbol;

        QElapsedTimer m_repaintTimer; // paces updateThrottled()

        QPointF m_boardPos;
        QPointF m_circPos;
        double  m_boardRot;
        double  m_circRot;
        int     m_boardHflip;
        int     m_boardVflip;
        int     m_circHflip;
        int     m_circVflip;

        QString m_showProperty; // Property shown in val Label

        double  m_opCount;
        
        int m_Hflip;
        int m_Vflip;

 static int m_error;

        Linker* m_linkedTo;

        QString  m_background;  // BackGround Image path
        QPixmap* m_backPixmap;  // Background Pixmap

        QColor  m_color;

        QRectF  m_area;         // bounding rect
        QPointF m_eventpoint;

        Label* m_idLabel;
        Label* m_valLabel;

        QList<Connector*> m_conMoveList;
        QList<Component*> m_compMoveList;
        QList<ConnectorLine*> m_lineMoveList;

        std::vector<Pin*> m_pin;
        QList<Pin*> m_signalPin;

        QString m_invertedPins;

        //QGraphicsItemGroup* m_group;
};
