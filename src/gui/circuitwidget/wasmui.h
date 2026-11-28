/***************************************************************************
 *   WASM-only UI flush helper.                                            *
 *                                                                         *
 *   In single-thread ASYNCIFY WASM the Qt event loop is suspended inside  *
 *   app.exec() and a browser/timer wake does NOT run a full loop          *
 *   iteration: posted events are not delivered and no repaint happens.    *
 *   After an interactive scene change we must pump posted events and ask  *
 *   the platform window for a paint, otherwise the view only refreshes    *
 *   on the next event that forces a viewport transform (e.g. zoom).       *
 ***************************************************************************/

#ifndef WASMUI_H
#define WASMUI_H

#ifdef __EMSCRIPTEN__
#include <QWindow>
#include <QCoreApplication>
#include "mainwindow.h"

static inline void wasmFlushUi()
{
    // Twice: the first pass may post further events (layout/geometry) that
    // the second pass then delivers before we schedule the paint.
    QCoreApplication::sendPostedEvents();
    QCoreApplication::sendPostedEvents();
    if( MainWindow* mw = MainWindow::self() )
        if( QWindow* w = mw->windowHandle() ) w->requestUpdate();
}
#endif

#endif
