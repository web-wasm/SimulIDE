/***************************************************************************
 *   Copyright (C) 2010 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>

#include <QTimer>
#include <QSvgGenerator>
#include <QMimeData>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QStandardPaths>
#include <QBuffer>
#include <QSettings>
#include <QGuiApplication>
#include <QScrollBar>
#include <QTreeWidgetItem>

#include "circuitview.h"
#include "circuitwidget.h"
#include "theme.h"
#include "circuit.h"
#include "componentlist.h"
#include "mainwindow.h"
#include "wasmui.h"
#include "component.h"
#include "subcircuit.h"
#include "utils.h"
#include "e-diode.h"
#include "linker.h"
#include "mcu.h"
#include "mcutemplates.h"
#include "editorwindow.h"
#include "codeeditor.h"
#include "basedebugger.h"
#include "infowidget.h"

#ifdef __EMSCRIPTEN__
#include "jsbridge.h"
#endif

#define tr(str) QCoreApplication::translate("CircuitView",str)

// Zoom limits. Each component caches itself as a DeviceCoordinateCache pixmap
// sized to (item * view-scale), so cost grows with the SQUARE of the zoom -- on
// WASM software raster, high zoom rasterizes/blits huge pixmaps and freezes.
// Clamp the view scale to keep that bounded. Tune here if needed.
static constexpr qreal MAX_ZOOM = 4.0;   // 4x in
static constexpr qreal MIN_ZOOM = 0.2;   // 5x out

CircuitView*  CircuitView::m_pSelf = nullptr;

CircuitView::CircuitView( QWidget *parent )
           : QGraphicsView( parent )
{
    setObjectName( "CircuitView" );
    m_pSelf = this;

    //setBackgroundBrush(QColor("red"));

    m_scale = 1;
    m_help = "";
    m_circuit   = nullptr;
    m_enterItem = nullptr;

    //viewport()->setFixedSize( 3200, 2400 );
    bool scrollBars = MainWindow::self()->settings()->value( "Circuit/showScroll" ).toBool();
    setShowScroll( scrollBars );

    //setViewportUpdateMode( QGraphicsView::FullViewportUpdate );
    //setCacheMode( CacheBackground );
    //setRenderHint( QPainter::Antialiasing );
#ifdef __EMSCRIPTEN__
    // NOTE: a GPU viewport (setViewport(new QOpenGLWidget)) does NOT work on Qt
    // WASM. Qt already owns the single WebGL context for its RHI backing store,
    // so a second context triggers "Too many active WebGL contexts" -> context
    // loss -> gray screen + crash. Scene rasterization therefore stays software.
    // Make it cheap instead: minimal render hints, per-dirty-rect updates, and
    // DeviceCoordinateCache on components (set in the Component ctor) so static/
    // zoomed items blit a cached pixmap rather than re-rasterizing every repaint.
    setRenderHints( QPainter::TextAntialiasing );
    setOptimizationFlags( QGraphicsView::DontSavePainterState
                        | QGraphicsView::DontAdjustForAntialiasing );
    setViewportUpdateMode( QGraphicsView::MinimalViewportUpdate );
    // Cache the dotted-grid background (antialiased drawEllipse per dot is costly
    // to re-rasterize every repaint). Static while not panning/zooming -> blit.
    setCacheMode( QGraphicsView::CacheBackground ); // TEST: B
#else
    setRenderHints( QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
#endif
    setTransformationAnchor( AnchorUnderMouse );
    setResizeAnchor( AnchorUnderMouse );
    setDragMode( RubberBandDrag );

    setAcceptDrops(true);
}
CircuitView::~CircuitView() { }

void CircuitView::clear()
{
    if( m_circuit ){
        m_circuit->clearCircuit();
        m_circuit->deleteLater();
    }
    // Large scene so the dotted canvas feels effectively never-ending when
    // panning. The grid itself is drawn per-viewport (see Circuit::drawBackground),
    // this only widens how far the user can scroll.
    m_circuit = new Circuit( 8000, 6000, this );
    setScene( m_circuit );

    // Re-wire the load-fit on every Circuit recreation: the connection below
    // dies with the instance deleted above, so it must be re-made here for
    // armFitOnLoad() to survive the newCircuit() inside load flows. The fit
    // is deferred one tick so it runs after loadCircuit fully returns.
    connect( m_circuit, &Circuit::circuitLoaded, this, [this](){
        if( !m_fitOnNextLoad ) return;
        m_fitOnNextLoad = false;
        QTimer::singleShot( 0, [](){
            if( CircuitView::self() ) CircuitView::self()->fitOnLoad();
        });
    });

#ifdef __EMSCRIPTEN__
    // Same re-wiring reason as the fit above, and the same reason it hangs off
    // circuitLoaded rather than a load call site: the signal is emitted only by
    // a load that actually succeeded, and by every path into one — the bridge's
    // own setCircuit, openProjectFromUrl, and a file the user opens. That is
    // where a sketch the parent handed over before the board existed gets
    // placed. Deferred a tick like the fit, so it runs after loadCircuit has
    // fully returned and the MCU's editor tab is settled.
    connect( m_circuit, &Circuit::circuitLoaded, this, [](){
        QTimer::singleShot( 0, [](){
            SimulIDEBridge::instance()->onCircuitLoaded();
        });
    });
#endif

    resetTransform();

    // Default zoom > 1 so every component reads clearly without the user
    // having to scroll-zoom each session. Tweakable via the Circuit/zoom
    // setting; falls back to 1.25 (≈ +25%). Component geometry, pin
    // positions, and snap-to-grid are unchanged — this is purely a view
    // transform.
    qreal defaultZoom = MainWindow::self()->settings()
        ->value( "Circuit/zoom", 1.50 ).toDouble();
    if( defaultZoom <= 0 ) defaultZoom = 1.0;
    scale( defaultZoom, defaultZoom );
    m_scale = defaultZoom;

    m_enterItem = nullptr;
    centerOn( 0, 0 );
}

void CircuitView::setShowScroll( bool show )
{
    m_showScroll = show;
    if( show ){
        setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOn );
        setVerticalScrollBarPolicy( Qt::ScrollBarAlwaysOn );
        MainWindow::self()->settings()->setValue( "Circuit/showScroll", "true" );
    }else{
        setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
        setVerticalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
        MainWindow::self()->settings()->setValue( "Circuit/showScroll", "false" );
}   }

// Reserve `px` on the LEFT of the viewport so the drawable canvas starts to the
// right of whatever overlay occupies the left edge (the component panel or the
// code drawer). QGraphicsView keeps its scrollbars/scene inside the reduced
// viewport, so zoom-to-fit and panning stay correct — the visible canvas simply
// shifts right instead of being hidden behind the overlay.
void CircuitView::setLeftInset( int px )
{
    if( px < 0 ) px = 0;
    setViewportMargins( px, 0, 0, 0 );
}

void CircuitView::wheelEvent( QWheelEvent* event )
{
    m_fitPending = false;   // user takes over the view (see fitOnLoad)
    QPoint delta = event->angleDelta();
    qreal scaleFactor = pow( 2.0, delta.y()/700.0 );

    // Clamp into [MIN_ZOOM, MAX_ZOOM] using the real transform scale (m_scale can
    // be stale after fitInView). Keep the single scale() call so zoom-to-cursor
    // (AnchorUnderMouse) is preserved; at a limit scaleFactor becomes 1 (no-op).
    qreal current = transform().m11();
    qreal target  = current*scaleFactor;
    if     ( target > MAX_ZOOM ) scaleFactor = MAX_ZOOM/current;
    else if( target < MIN_ZOOM ) scaleFactor = MIN_ZOOM/current;

    if( scaleFactor != 1.0 ) scale( scaleFactor, scaleFactor );
    m_scale = transform().m11(); // keep in sync with the actual transform
}

void CircuitView::dragEnterEvent( QDragEnterEvent* event )
{
    m_enterItem = nullptr;

    QString text  = event->mimeData()->text();

    if( text.startsWith( "file://" ) )
    {
        QGraphicsView::dragEnterEvent( event );
        return;
    }

    QStringList data = text.split(",");
    if( data.size() != 2 ) return;

    QString type = data.last();
    QString name = data.first();

    if( type.isEmpty() || name.isEmpty() ) return;

    event->accept(); // Not moving items in the list (this will prevent removing items from the list)

    m_enterItem = m_circuit->createComponent( type, name, mapToScene( event->pos() ).toPoint() );
    if( m_enterItem )
    {
        m_circuit->clearSelection();
        m_enterItem->setSelected( true );
        this->setFocus();
    }
#ifdef __EMSCRIPTEN__
    wasmFlushUi();  // show the component appearing under the cursor on drag-enter
#endif
}

void CircuitView::dragMoveEvent( QDragMoveEvent* event )
{
    event->accept();
    if( !m_enterItem ) return;

    QPointF itemPos = mapToScene( event->pos() );
    if( !m_enterItem->freeMove( false ) ) itemPos = toGrid( itemPos );
    m_enterItem->moveTo( itemPos );
#ifdef __EMSCRIPTEN__
    wasmFlushUi();  // keep the item following the cursor during external drag
#endif
}

void CircuitView::dragLeaveEvent( QDragLeaveEvent* event )
{
    event->accept();
    if( !m_enterItem ) return;

    m_circuit->removeComp( m_enterItem );
    Circuit::self()->removeLastUndo();
    m_enterItem = nullptr;
}

void CircuitView::dropEvent( QDropEvent* event )
{
    QGraphicsView::dropEvent( event );
    if( !m_enterItem ) return;

    QString boardName;
    Mcu* mcu = Circuit::mcuFromComp( m_enterItem, &boardName );
    if( mcu ){
        openEditorForMcu( mcu, boardName );
        // A freshly placed MCU becomes the active one: switch the editor
        // dropdown to it so it's both shown and set as the main MCU
        // (showMcuFiles() makes the selected MCU main). This keeps "newly
        // added MCU is the main/upload target" consistent with the dropdown.
        // Only on user placement — circuit load keeps its first selection.
        if( EditorWindow::self() ) EditorWindow::self()->selectMcu( mcu->getUid() );
    }
}

void CircuitView::startComponentPlacement( const QString& type, const QString& name )
{
    if( type.isEmpty() || name.isEmpty() ) return;

    if( m_placing ) cancelPlacement(); // Replace any pending placement

    // Spawn the component under the current cursor; it follows the mouse
    // from here until placed. Mouse tracking is on by default for the
    // QGraphicsView viewport, so moveEvents arrive without a button held.
    QPoint  viewPos  = viewport()->mapFromGlobal( QCursor::pos() );
    QPointF scenePos = mapToScene( viewPos );

    m_enterItem = m_circuit->createComponent( type, name, scenePos.toPoint() );
    if( !m_enterItem ) return;

    m_placing = true;
    m_circuit->clearSelection();
    m_enterItem->setSelected( true );

    QPointF itemPos = scenePos;
    if( !m_enterItem->freeMove( false ) ) itemPos = toGrid( itemPos );
    m_enterItem->moveTo( itemPos );

    setFocus();
}

void CircuitView::finishPlacement()
{
    m_placing = false;
    if( !m_enterItem ) return;

    Component* placed = m_enterItem;
    m_enterItem = nullptr;

    QString boardName;
    Mcu* mcu = Circuit::mcuFromComp( placed, &boardName );
    if( mcu ) openEditorForMcu( mcu, boardName );
}

void CircuitView::cancelPlacement()
{
    m_placing = false;
    if( !m_enterItem ) return;

    m_circuit->removeComp( m_enterItem );
    Circuit::self()->removeLastUndo();
    m_enterItem = nullptr;
}

void CircuitView::openEditorForMcu( Mcu* mcu, const QString& boardName ) // static
{
    EditorWindow* ew = EditorWindow::self();
    if( !ew ) return;

    // SubCircuit drops (boardName non-empty) are Arduino-style boards in
    // the current catalog → use .ino + Arduino blink template so the
    // Arduino compiler attaches via the existing extension auto-detect.
    // Raw MCUs fall back to the Mcu virtuals (.cpp + generic main).
    const bool    asArduino = !boardName.isEmpty();
    // AVR raw MCUs (ATtiny/ATmega/AT90...) get the Generic-AVR compiler so
    // GenericAvrDebugger attaches and DWARF stepping works against the .elf
    // returned by remoteCompile. Non-AVR families keep the plain Generic.
    const QString devLower  = mcu->device().toLower();
    const bool    isAvrFam  = devLower.startsWith("mega")
                           || devLower.startsWith("tiny")
                           || devLower.startsWith("at90");
    const bool    isPicFam  = devLower.contains("pic")
                           || devLower.contains("16f")
                           || devLower.contains("12f")
                           || devLower.contains("10f")
                           || devLower.contains("18f")
                           || devLower.startsWith("p16")
                           || devLower.startsWith("p18")
                           || devLower.startsWith("p12")
                           || devLower.startsWith("p10");
    // MCS-51 (8051) is compiled server-side by the SDCC compile service.
    const bool    isSdccFam = devLower.contains("8051")
                           || devLower.contains("mcs51")
                           || devLower.startsWith("at89");
    const QString tpl       = asArduino ? QString::fromUtf8( McuTemplates::arduinoBlink )
                                        : mcu->templateContent();
    const QString path      = Circuit::mcuSourcePath( mcu, boardName ); // creates the MCU folder

    QFileInfo fi( path );
    if( !fi.exists() ){
        QFile f( path );
        if( f.open( QIODevice::WriteOnly | QIODevice::Text ) ){
            f.write( tpl.toUtf8() );
            f.close();
        }
    }

    // CodeEditor::setFile attaches a "None" debugger for .cpp (not nullptr),
    // so a "missing compiler" check would skip the swap. Force the right
    // compiler unconditionally — setCompName is a no-op when the same
    // compiler is already attached.
    const QString compilerName = asArduino  ? QStringLiteral("Arduino")
                                : isAvrFam  ? QStringLiteral("Generic-AVR")
                                : isPicFam  ? QStringLiteral("XC8")
                                : isSdccFam ? QStringLiteral("SDCC")
                                            : QStringLiteral("Generic");

    // Register this MCU with the editor. The header dropdown lists it; the
    // currently selected MCU is the "main" one whose files are shown and
    // which compile/upload targets. The label uses the board name when this
    // is an Arduino-style board, otherwise the raw device, plus the uid so
    // two MCUs of the same kind stay distinguishable.
    EditorWidget::McuInfo info;
    info.uid       = mcu->getUid();
    info.label     = ( asArduino ? boardName : mcu->device() ) + " (" + mcu->getUid() + ")";
    info.dir       = Circuit::mcuSourceDir( mcu );
    info.mainFile  = path;
    info.compiler  = compilerName;
    info.device    = mcu->device();
    info.boardName = boardName;
    info.hexMode   = mcu->hexMode(); // persisted CODE/HEX mode (default CODE)

    ew->registerMcu( info );

    // Do NOT auto-open the code window on drop — let the user finish wiring the
    // circuit and open Code explicitly. The MCU is registered above, so the
    // editor already has its source ready when the user does open it.
}

void CircuitView::mousePressEvent( QMouseEvent* event )
{
    m_fitPending = false;   // user takes over the view (see fitOnLoad)
    if( m_placing ) // Click-tag placement: left commits, any other button cancels
    {
        if( event->button() == Qt::LeftButton ) finishPlacement();
        else {
            cancelPlacement();
            if( event->button() == Qt::RightButton ) m_ignoreContextMenu = true;
        }
        event->accept();
#ifdef __EMSCRIPTEN__
        wasmFlushUi();  // reflect commit/cancel of click-tag placement
#endif
        return;
    }

    m_waitForDragStart = false;

    if( event->button()   == Qt::LeftButton )
    {
        if( event->modifiers() & Qt::ControlModifier
         && event->modifiers() & Qt::ShiftModifier
         && !m_circuit->is_constarted() )                   // Prepare Copy by drag
        {
            QGraphicsItem* item = itemAt( event->pos() );
            if( item ){                                                 // Check if item exists before start drag:
                while ( item->parentItem() ) item = item->parentItem(); // Make sure the item deselected is the top graphic item.

                if( !item->isSelected() ) m_circuit->clearSelection();  // If the comp is not selected when drag starts, clear all the selections.
                else                      item->setSelected( false );
                m_mousePressPos = event->pos();
                m_waitForDragStart = true;
            }
        }
        else if( event->modifiers() & Qt::ShiftModifier
            && !(event->modifiers() & Qt::ControlModifier) )
        {
            event->accept();
            setDragMode( QGraphicsView::ScrollHandDrag );
        }
    }
    else if( event->button() == Qt::MiddleButton )
    {
        event->accept();
        setDragMode( QGraphicsView::ScrollHandDrag );

        QGraphicsView::mousePressEvent( event );
        if( event->isAccepted() ) return;

        event = new QMouseEvent( QEvent::MouseButtonPress, event->pos(),
                                 Qt::LeftButton, Qt::LeftButton, Qt::ShiftModifier );
    }
    QGraphicsView::mousePressEvent( event );
#ifdef __EMSCRIPTEN__
    wasmFlushUi();  // reflect selection / start-of-drag without waiting for the idle tick
#endif
}

void CircuitView::mouseMoveEvent( QMouseEvent* event )
{
    if( m_placing && m_enterItem ) // Component follows the cursor until placed
    {
        QPointF itemPos = mapToScene( event->pos() );
        if( !m_enterItem->freeMove( false ) ) itemPos = toGrid( itemPos );
        m_enterItem->moveTo( itemPos );
        event->accept();
#ifdef __EMSCRIPTEN__
        wasmFlushUi();  // keep the placing component following the cursor
#endif
        return;
    }

    if( m_waitForDragStart )
    {
        m_waitForDragStart = false;

        if( event->modifiers() & Qt::ControlModifier
         && event->modifiers() & Qt::ShiftModifier
         && !m_circuit->selectedItems().isEmpty() )     // Start Copy by drag
        {
            event->accept();
            m_circuit->beginCircuitBatch();     // Do this to force paste() to not save changes
            m_circuit->copy( m_mousePressPos ); // Component move after paste() will save changes
            m_circuit->paste( event->pos() );   // paste() will call beginUndoStep()
        }
    }
    QGraphicsView::mouseMoveEvent( event );
#ifdef __EMSCRIPTEN__
    // While dragging items or rubber-band selecting (button held) keep the view
    // live; plain hover moves are left to the idle tick to avoid needless paints.
    if( event->buttons() != Qt::NoButton ) wasmFlushUi();
#endif
}

void CircuitView::mouseReleaseEvent( QMouseEvent* event )
{
    if( event->button() == Qt::MiddleButton
     || ( event->button() == Qt::LeftButton
        && event->modifiers() & Qt::ShiftModifier
        && !(event->modifiers() & Qt::ControlModifier) ) )
    {
        event->accept();
        QMouseEvent eve( QEvent::MouseButtonRelease, event->pos(),
            Qt::LeftButton, Qt::LeftButton, Qt::NoModifier   );

        QGraphicsView::mouseReleaseEvent( &eve );
    }
    else QGraphicsView::mouseReleaseEvent( event );

    if( dragMode() != QGraphicsView::RubberBandDrag )
        setDragMode( QGraphicsView::RubberBandDrag );
#ifdef __EMSCRIPTEN__
    wasmFlushUi();  // commit end-of-drag / selection result to the view immediately
#endif
}

void CircuitView::overrideCursor( const QCursor &cursor )
{
    setDragMode( QGraphicsView::ScrollHandDrag );
    setCursor( cursor );
    setDragMode( QGraphicsView::RubberBandDrag );
}

void CircuitView::keyPressEvent( QKeyEvent* event )
{
    if( m_placing && event->key() == Qt::Key_Escape ) // Cancel click-tag placement
    {
        cancelPlacement();
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent( event );
}

void CircuitView::contextMenuEvent( QContextMenuEvent* event )
{
    if( m_ignoreContextMenu ) // Swallow the menu raised by a right-click cancel
    {
        m_ignoreContextMenu = false;
        event->accept();
        return;
    }
    if( CircuitWidget::self()->isHiddenGui() ) return;

    if( Linker::m_selecComp ){ // Cancel link to components
        Linker::stopLinking();
        return;
    }
    QGuiApplication::restoreOverrideCursor();
    QGraphicsView::contextMenuEvent( event );

    if( m_circuit->is_constarted() ) m_circuit->deleteNewConnector();
    else if( !event->isAccepted() )
    {
        QPointF eventPos = mapToScene( event->globalPos() ) ;
        m_eventpoint = mapToScene( event->pos()  );

        QMenu menu;

        menu.addSeparator();

        QAction* pasteAction = menu.addAction(Theme::icon(":/paste.svg"),tr("Paste")+"\tCtrl+V");
        connect( pasteAction, &QAction::triggered,
                        this, &CircuitView::slotPaste, Qt::UniqueConnection );

        QAction* undoAction = menu.addAction(Theme::icon(":/undo.svg"),tr("Undo")+"\tCtrl+Z");
        connect( undoAction, &QAction::triggered,
                  m_circuit, &Circuit::undo, Qt::UniqueConnection );

        QAction* redoAction = menu.addAction(Theme::icon(":/redo.svg"),tr("Redo")+"\tCtrl+Y");
        connect( redoAction, &QAction::triggered,
                  m_circuit, &Circuit::redo, Qt::UniqueConnection );

        menu.addSeparator();

        QAction* importCircAct = menu.addAction(Theme::icon(":/open.svg"), tr("Import Circuit") );
        connect(importCircAct, &QAction::triggered,
                         this, &CircuitView::importCirc, Qt::UniqueConnection );

        QAction* saveImgAct = menu.addAction( Theme::icon(":/saveimage.svg"), tr("Save Circuit as Image") );
        connect( saveImgAct, &QAction::triggered,
                       this, &CircuitView::saveImage, Qt::UniqueConnection );

        /*QAction* createBomAct = menu.addAction(QIcon(":/savecirc.png"), tr("Bill of Materials") );
        connect(createBomAct, &QAction::triggered,
                   m_circuit, &Circuit::bom, Qt::UniqueConnection );*/

        menu.exec( mapFromScene( eventPos ) );
}   }

QRectF CircuitView::selectedRect()
{
    QRectF rect;
    for( QGraphicsItem* item : m_circuit->items() )
        if( item->isSelected() ) rect |= item->sceneBoundingRect();
    return rect;
}

void CircuitView::zoomToFit()
{
    QRectF rect = m_circuit->itemsBoundingRect();
    if( rect.isNull() ) return;
    fitInView( rect, Qt::KeepAspectRatio );
    capZoom();
}

void CircuitView::fitOnLoad()
{
    m_fitPending = true;
    zoomToFit();
}

void CircuitView::zoomSelected()
{
    m_fitPending = false;   // explicit zoom choice overrides a pending fit
    QRectF rect = selectedRect();
    if( rect.isNull() ) return;
    fitInView( rect, Qt::KeepAspectRatio );
    capZoom();
}

void CircuitView::capZoom() // cap the MAX after a fitInView (tiny target -> huge zoom)
{
    qreal s = transform().m11();
    if( s > MAX_ZOOM ){ qreal f = MAX_ZOOM/s; scale( f, f ); }
    m_scale = transform().m11();
}

void CircuitView::zoomOne()
{
    m_fitPending = false;   // explicit zoom choice overrides a pending fit
    resetTransform();
    m_scale = 1;
}

void CircuitView::importCirc() { Circuit::self()->importCircuit(); }

void CircuitView::slotPaste() { m_circuit->paste( m_eventpoint ); }

void CircuitView::saveImage()
{
    QString circPath = changeExt( Circuit::self()->getFilePath(), ".png" );

#ifdef __EMSCRIPTEN__
    // No Save dialog on WASM. Default to PNG via the browser download flow.
    QString defName = QFileInfo( circPath ).fileName();
    if( defName.isEmpty() ) defName = "circuit.png";

    QPixmap pixMap = this->grab();
    QByteArray ba;
    QBuffer buf( &ba );
    buf.open( QIODevice::WriteOnly );
    pixMap.save( &buf, "PNG" );
    QFileDialog::saveFileContent( ba, defName );
#else
    QString fileName = QFileDialog::getSaveFileName( MainWindow::self()
                            , tr( "Save as Image" )
                            , circPath
                            , "PNG (*.png);;JPEG (*.jpeg);;BMP (*.bmp);;SVG (*.svg);;All (*.*)"  );
    if( !fileName.isNull() )
    {
        if( fileName.endsWith( ".svg" ) )
        {
            QSvgGenerator svgGen;

            svgGen.setFileName( fileName );
            svgGen.setSize( QSize(3200, 2400) );
            svgGen.setViewBox( QRect(0, 0, 3200, 2400) );
            svgGen.setTitle("Circuit Name");
            svgGen.setDescription("Generated by SimulIDE");

            QPainter painter( &svgGen );
            m_circuit->render( &painter );
        }else{
            QPixmap pixMap = this->grab();
            pixMap.save( fileName );
        }
    }
#endif
}

void CircuitView::resizeEvent( QResizeEvent* event )
{
    QGraphicsView::resizeEvent( event );
    // A load-triggered fit stays authoritative until the user takes over:
    // re-fit on every viewport size change while armed (see fitOnLoad).
    if( m_fitPending ) zoomToFit();
    if( InfoWidget::self() ) InfoWidget::self()->reposition();
}

void CircuitView::scrollContentsBy( int dx, int dy )
{
    QGraphicsView::scrollContentsBy( dx, dy );
    if( InfoWidget::self() ) InfoWidget::self()->reposition();
}

void CircuitView::drawBackground( QPainter* p, const QRectF &rect )
{
    //This is the main background color, the grid is drawn over it in Circuit::drawBackground
    p->fillRect( rect, Theme::canvasBg() );
    if( m_circuit ) m_circuit->drawBackground( p, rect );
}
