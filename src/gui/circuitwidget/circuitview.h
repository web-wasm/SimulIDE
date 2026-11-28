/***************************************************************************
 *   Copyright (C) 2010 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QGraphicsView>

class Component;
class Circuit;
class Mcu;
class SimuProp;
class QPlainTextEdit;

class CircuitView : public QGraphicsView
{
    public:
        CircuitView( QWidget *parent );
        ~CircuitView();

 static CircuitView* self() { return m_pSelf; }
 
        void clear();

        bool showScroll() { return m_showScroll; }
        void setShowScroll( bool show );

        // Reserve `px` on the left of the viewport so the visible canvas shifts
        // right of the component panel / code drawer instead of being covered.
        void setLeftInset( int px );

        QRectF selectedRect();

        void overrideCursor( const QCursor &cursor );

        qreal getScale() { return m_scale; }

        // Click-tag placement: create a component that follows the cursor
        // (no mouse button held) until the user clicks to place it, or
        // cancels with Esc / right-click. Started from the component list
        // on a plain click; the press-and-drag path is unaffected.
        void startComponentPlacement( const QString& type, const QString& name );
        bool isPlacing() { return m_placing; }

    public slots:
        void saveImage();
        void slotPaste();
        void importCirc();
        void zoomToFit();
        void zoomSelected();
        void zoomOne();

        // Fit now AND keep the fit authoritative across viewport resizes until
        // the user pans/zooms. Needed for bridge-initiated loads on WASM: the
        // embedding page may still be laying out (iframe sizing, panel insets)
        // when the load finishes, so a one-shot fit can be computed against a
        // viewport that changes moments later. resizeEvent re-applies the fit
        // while armed; any wheel/mouse interaction disarms it.
        void fitOnLoad();

        // Arm fitOnLoad() for the NEXT successful circuit load. Lives on the
        // view (not as a connection on Circuit) because clear() deletes and
        // recreates the Circuit on every load — a connection armed on the
        // outgoing instance dies with it before the incoming one ever emits
        // circuitLoaded. clear() re-wires the new instance to this flag.
        void armFitOnLoad() { m_fitOnNextLoad = true; }

    protected:
        void capZoom();
        void wheelEvent( QWheelEvent* event ) override;
        void dragMoveEvent( QDragMoveEvent* event ) override;
        void dragEnterEvent( QDragEnterEvent* event ) override;
        void dragLeaveEvent( QDragLeaveEvent* event ) override;
        void dropEvent( QDropEvent* event ) override;
        void resizeEvent( QResizeEvent* event ) override;
        void scrollContentsBy( int dx, int dy ) override;

    public:
        // Open (or focus) an editor tab keyed to the MCU's id with the
        // right extension/template, seed device/board on the editor's
        // compiler, and reveal the editor pane. Static so non-CircuitView
        // callers (Circuit::loadCircuit / Circuit::paste) can reuse it.
        static void openEditorForMcu( Mcu* mcu, const QString& boardName );

    private:
        void mousePressEvent( QMouseEvent* event ) override;
        void mouseMoveEvent( QMouseEvent *event ) override;
        void mouseReleaseEvent( QMouseEvent* event ) override;
        void contextMenuEvent( QContextMenuEvent* event ) override;
        void keyPressEvent( QKeyEvent* event ) override;
        void drawBackground( QPainter* painter, const QRectF &rect ) override;

        void finishPlacement();   // commit the click-tag component in place
        void cancelPlacement();   // remove the click-tag component

    private:
 static CircuitView*  m_pSelf;

        bool m_fitPending    = false;   // see fitOnLoad()
        bool m_fitOnNextLoad = false;   // see armFitOnLoad()

        bool m_showScroll;

        qreal m_scale;
        QString m_help;
 
        Component* m_enterItem;
        Circuit*   m_circuit;

        QPointF m_eventpoint;

        QPoint m_mousePressPos;
        bool m_waitForDragStart;

        bool m_placing = false;            // click-tag placement in progress
        bool m_ignoreContextMenu = false;  // swallow the menu after a right-click cancel
};
