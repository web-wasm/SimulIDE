/***************************************************************************
 *   Bode / XY plot for ngspice results (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 2b.
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QWidget>
#include <QDialog>
#include <QVector>
#include <QList>
#include <QColor>
#include <QPointF>

#include "spiceengine.h"
#include "spicenetlister.h"

class QScrollArea;
class QCheckBox;
class QVBoxLayout;
class QLabel;
class QStackedWidget;
class QTextBrowser;

// A plain 2-D plot, deliberately NOT built on PlotDisplay: that is an
// oscilloscope bound to a picosecond time base and a real-valued ring buffer
// (m_buffer[8]/m_time[8]). An AC sweep is complex data on a logarithmic
// frequency axis, so only the visual style carries over, not the data path.
class SpicePlot : public QWidget
{
    Q_OBJECT

    public:
        SpicePlot( QWidget* parent=nullptr );

        struct Trace
        {
            QString name;
            QVector<double> x;      // scale: Hz, s or V
            QVector<double> y;      // dB in Bode mode, the raw value otherwise
            QVector<double> phase;  // degrees; empty when the data is real
            QColor  color;
            bool    visible = true;
        };

        enum Mode { Bode,     // log frequency axis, dB + phase (complex ac)
                    Linear,   // linear axes (tran, dc)
                    LogX      // log x, linear y — `noise` is REAL data on a
                              // logarithmic frequency sweep, so it is neither
                  };

        void setData( Mode mode, const QString& xLabel, const QString& yLabel,
                      const QList<Trace>& traces );
        void setTraceVisible( int i, bool v );
        const QList<Trace>& traces() const { return m_traces; }

        // Palette entry i, wrapping. Shared with the legend checkboxes.
        static QColor traceColor( int i );

    protected:
        void paintEvent( QPaintEvent* ) override;
        void mouseMoveEvent( QMouseEvent* ) override;
        void leaveEvent( QEvent* ) override;

    private:
        bool   logX() const { return m_mode == Bode || m_mode == LogX; }
        void   recalcRanges();
        QRectF plotArea() const;
        double xToPx( double x, const QRectF& a ) const;
        double yToPx( double y, const QRectF& a ) const;
        double phaseToPx( double d, const QRectF& a ) const;
        void   drawGrid( QPainter& p, const QRectF& a );
        void   drawCursor( QPainter& p, const QRectF& a );

        Mode    m_mode = Linear;
        QString m_xLabel, m_yLabel;
        QList<Trace> m_traces;

        double m_xMin = 0, m_xMax = 1;      // already log10'd in Bode mode
        double m_yMin = 0, m_yMax = 1;
        double m_pMin = -180, m_pMax = 180;
        bool   m_hasPhase = false;

        int    m_cursorX = -1;              // widget coords, -1 = no cursor
};

// Result window: the plot plus one checkbox per trace. Non-modal on purpose —
// QDialog::exec() re-enters the event loop, which under WASM means ASYNCIFY
// unwinding the whole simulation.
class SpicePlotWindow : public QDialog
{
    Q_OBJECT

    public:
        static SpicePlotWindow* self();

        // Marks a shown result as no longer describing the live circuit, instead
        // of discarding it: comparing a plot against a circuit you are editing is
        // useful, silently trusting a stale one is not. Cheap and safe to call
        // when no window exists — it will NOT create one.
        static void markStale( const QString& why );

        // Builds traces from a finished analysis and shows the window. Picks the
        // largest (plot, length) group of vectors — `noise` returns two plots and
        // `fourier` adds a short vector to the transient plot, so "everything in
        // the result" is not one curve.
        //
        // Pass `nl` (the netlist the analysis was run from) to also label the
        // schematic in the trace colours. Without it a legend entry like "n2"
        // names something the user has no way to locate on their circuit.
        void showResult( const QString& title, const SpiceEngine::Result& res,
                         const SpiceNetlister::Result* nl = nullptr );

        // Free-form text page, for a result that is not a curve (an .op bias
        // table, a .tf's three scalars) or for an error worth showing in the
        // same window the user just asked for.
        void showText( const QString& title, const QString& html );

    protected:
        // hideEvent, NOT closeEvent: the Close button and Esc both go through
        // hide() without ever raising a close event, so closeEvent alone would
        // leave the annotation behind on two of the three ways out.
        void hideEvent( QHideEvent* event ) override;

    private:
        SpicePlotWindow();

 static SpicePlotWindow* s_self;   // nullptr until something publishes a result
        QString m_baseTitle;              // title without the stale banner


        QStackedWidget* m_stack = nullptr;
        QTextBrowser*   m_text  = nullptr;
        SpicePlot*   m_plot   = nullptr;
        QLabel*      m_title  = nullptr;
        QWidget*     m_legend = nullptr;
        QScrollArea* m_legendScroll = nullptr;   // hidden on the text page
        QVBoxLayout* m_legendLay = nullptr;
        QList<QCheckBox*> m_checks;
};
