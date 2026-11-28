/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "compbase.h"
#include "updatable.h"
#include <QColor>
#include <QSet>

class ConnectorLine;
class Pin;

class Connector : public CompBase, public Updatable
{
    friend class Node;
    friend class ConnectorLine;

    public:
        Connector( QString type, QString id, Pin* startpin, Pin* endpin = nullptr );
        ~Connector();

        void updateStep() override;
        void animateStep();   // Advance the flow-dot phase by one animation frame

        QString pListStr() { return m_pointList.join(","); }
        QStringList pointList() { refreshPointList(); return m_pointList; }
        void setPointListStr( QString pl );
        void setPointList( QStringList pl );

        void dummySetter( QString ) {;}

        QString startPinId();
        QString endPinId();
        Pin* startPin() { return m_startPin;}
        void setStartPin( Pin* pin ) { m_startPin = pin; }
        Pin* endPin() { return m_endPin; }
        void setEndPin( Pin* pin) { m_endPin = pin; }

        double getVoltage();

        QList<ConnectorLine*>* lineList() { return &m_conLineList; }

        // True when ANY segment of this wire is selected.
        //
        // Selection is a whole-wire concept everywhere it has consequences:
        // Circuit::removeItems() deletes the entire Connector when even one of
        // its lines is selected. The selection overlay must therefore follow the
        // same granularity — keying it on the individual line made a rubber band
        // that grabbed one segment of a square wire highlight only that segment,
        // while Delete would still have removed the whole thing.
        bool isSelected();

        // Net = every connector electrically joined to this one through Node
        // junctions. Computed on demand (cheap, bounded by junctions); used so
        // color, hover and selection act on the whole wire net, not one segment.
        QList<Connector*> netConnectors();

        void incActLine() { if( m_actLine < m_conLineList.size()-1 ) m_actLine += 1; }

        ConnectorLine* addConLine( int x1, int y1, int x2, int y2, int index );
        void addConLine( ConnectorLine* line, int index );
        void remNullLines();
        void straighten();      // Force orthogonal (H/V only) routing: split any diagonal segment into an L
        void refreshPointList();
        void updateConRoute( Pin* nod, QPointF this_point );
        void closeCon( Pin* endpin );
        void splitCon( int index, Pin* pin0, Pin* pin2 );

        void updateLines();
        void animate( bool an );

        void setVisib(  bool vis );
        void setSelected( bool selected );

        // Hover highlight is tracked as a scene-wide "currently hovered net": the
        // set of every connector electrically joined to the one under the cursor.
        // Each ConnectorLine forwards its hover enter/leave to its connector, which
        // expands to the whole net (netConnectors()) so the entire wire network —
        // parent, branches, junction-connected segments and extensions — lights up
        // together as one electrical object.
        void setHovered( bool hovered );
        bool isHovered() { return s_hoverNet.contains( this ); }


        void setIsBus( bool bus );
        bool isBus() { return m_isBus; }

        void setColor( QColor color );
        QColor getColor() { return m_color; }
        QString colorStr();
        void setColorStr( QString colorStr );

        static const QStringList& wirePalette();
        
        void move( QPointF delta );
        void isMoved();

        void remove();
        void remLines();

        double getCurrent();

    private:
        void remConLine( ConnectorLine* line  );
        void updateCon();
        void connectLines( int index1, int index2 );
        void disconnectLines( int index1, int index2 );

        int m_actLine;
        int m_lastindex;

        static QSet<Connector*> s_hoverNet; // Every connector in the net currently under the cursor
        static void repaintNet( const QSet<Connector*>& cons ); // repaint a net's lines + junction nodes

        bool m_isBus;
        bool m_animate;


        double m_step;
        double m_current;
        double m_currentSpeed;

        Pin*    m_startPin;
        Pin*    m_endPin;

        QStringList  m_pointList;

        QList<ConnectorLine*> m_conLineList;
        QColor m_color;
};
