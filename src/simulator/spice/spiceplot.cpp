/***************************************************************************
 *   Bode / XY plot for ngspice results (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 2b.
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QMouseEvent>
#include <QCheckBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QApplication>
#include <QStackedWidget>
#include <QTextBrowser>
#include <QFontMetrics>
#include <QtMath>

#include "spiceplot.h"
#include "spiceannotate.h"
#include "wasmui.h"
#include "mainwindow.h"
#include "simulator.h"

namespace {

const int M_LEFT = 62, M_RIGHT = 58, M_TOP = 12, M_BOTTOM = 38;

// A "nice" step (1, 2, 5 x 10^k) so tick labels stay readable.
double niceStep( double range, int wanted )
{
    if( range <= 0 || wanted < 1 ) return 1;
    const double raw = range/wanted;
    const double mag = qPow( 10, qFloor( qLn( raw )/qLn( 10.0 ) ) );
    const double n   = raw/mag;
    if( n < 1.5 ) return mag;
    if( n < 3   ) return 2*mag;
    if( n < 7   ) return 5*mag;
    return 10*mag;
}

// SI-suffixed number for axis labels: 1e-6 reads as "1u", not "1e-06".
QString axisNum( double v )
{
    if( qFabs( v ) < 1e-15 ) return "0";
    static const char* suf[] = { "f","p","n","u","m","","k","M","G","T" };
    int i = 5;
    double a = qFabs( v );
    while( a >= 1000 && i < 9 ){ v /= 1000; a /= 1000; ++i; }
    while( a <  1    && i > 0 ){ v *= 1000; a *= 1000; --i; }
    const int dec = (a < 10) ? 2 : (a < 100 ? 1 : 0);
    QString s = QString::number( v, 'f', dec );
    while( s.contains('.') && (s.endsWith('0')) ) s.chop(1);
    if( s.endsWith('.') ) s.chop(1);
    return s + suf[i];
}

} // namespace

// ---------------------------------------------------------------- SpicePlot

SpicePlot::SpicePlot( QWidget* parent ) : QWidget( parent )
{
    setMinimumSize( 420, 260 );
    setMouseTracking( true );          // cursor readout without a click
    setAutoFillBackground( true );
}

QColor SpicePlot::traceColor( int i )
{
    static const QColor pal[] = {
        QColor( 20, 90,200), QColor(200, 40, 40), QColor( 20,150, 60),
        QColor(200,120,  0), QColor(140, 50,180), QColor(  0,150,160),
        QColor(180, 90,120), QColor( 90, 90, 90) };
    return pal[ i % 8 ];
}

void SpicePlot::setData( Mode mode, const QString& xLabel, const QString& yLabel,
                         const QList<Trace>& traces )
{
    m_mode   = mode;
    m_xLabel = xLabel;
    m_yLabel = yLabel;
    m_traces = traces;

    for( int i=0; i<m_traces.size(); ++i )
        if( !m_traces[i].color.isValid() ) m_traces[i].color = traceColor( i );

    recalcRanges();
    update();
}

void SpicePlot::setTraceVisible( int i, bool v )
{
    if( i < 0 || i >= m_traces.size() ) return;
    m_traces[i].visible = v;
    recalcRanges();        // hiding a trace should rescale to what is left
    update();
}

void SpicePlot::recalcRanges()
{
    bool first = true;
    m_hasPhase = false;
    double xmin=0, xmax=0, ymin=0, ymax=0, pmin=0, pmax=0;

    for( const Trace& t : m_traces )
    {
        if( !t.visible ) continue;
        for( int i=0; i<t.x.size() && i<t.y.size(); ++i )
        {
            double x = t.x[i];
            // A log axis cannot show DC: ngspice's ac sweep never returns f<=0,
            // but a hand-typed `dc` command reaching this mode would.
            if( logX() ){
                if( x <= 0 ) continue;
                x = qLn( x )/qLn( 10.0 );
            }
            const double y = t.y[i];
            if( !qIsFinite( x ) || !qIsFinite( y ) ) continue;

            if( first ){ xmin=xmax=x; ymin=ymax=y; first=false; }
            else{
                xmin = qMin( xmin, x ); xmax = qMax( xmax, x );
                ymin = qMin( ymin, y ); ymax = qMax( ymax, y );
            }
        }
        if( !t.phase.isEmpty() ){
            for( int i=0; i<t.phase.size(); ++i ){
                const double d = t.phase[i];
                if( !qIsFinite( d ) ) continue;
                if( !m_hasPhase ){ pmin=pmax=d; m_hasPhase=true; }
                else{ pmin = qMin( pmin, d ); pmax = qMax( pmax, d ); }
            }
        }
    }

    if( first ){ m_xMin=0; m_xMax=1; m_yMin=0; m_yMax=1; return; }

    // Flat traces (a DC sweep of a constant node) would divide by zero.
    if( xmax - xmin < 1e-300 ){ xmin -= 0.5; xmax += 0.5; }
    if( ymax - ymin < 1e-300 ){ ymin -= 0.5; ymax += 0.5; }
    const double pad = (ymax-ymin)*0.06;
    m_xMin = xmin; m_xMax = xmax;
    m_yMin = ymin-pad; m_yMax = ymax+pad;

    if( m_hasPhase ){
        if( pmax - pmin < 1 ){ pmin -= 5; pmax += 5; }
        m_pMin = pmin; m_pMax = pmax;
    }
}

QRectF SpicePlot::plotArea() const
{
    const int right = (m_mode == Bode && m_hasPhase) ? M_RIGHT : 14;
    return QRectF( M_LEFT, M_TOP,
                   qMax( 10, width()-M_LEFT-right ),
                   qMax( 10, height()-M_TOP-M_BOTTOM ) );
}

double SpicePlot::xToPx( double x, const QRectF& a ) const
{
    if( logX() ) x = (x > 0) ? qLn( x )/qLn( 10.0 ) : m_xMin;
    return a.left() + (x-m_xMin)/(m_xMax-m_xMin)*a.width();
}
double SpicePlot::yToPx( double y, const QRectF& a ) const
{
    return a.bottom() - (y-m_yMin)/(m_yMax-m_yMin)*a.height();
}
double SpicePlot::phaseToPx( double d, const QRectF& a ) const
{
    return a.bottom() - (d-m_pMin)/(m_pMax-m_pMin)*a.height();
}

void SpicePlot::drawGrid( QPainter& p, const QRectF& a )
{
    const QColor grid( 226, 226, 226 ), sub( 243, 243, 243 ), axis( 120, 120, 120 );
    QFont f = p.font(); f.setPointSizeF( 7.5 ); p.setFont( f );

    // ---- X ----------------------------------------------------------------
    if( logX() )
    {
        // One line per decade, plus the 2..9 minors that make a log axis readable.
        for( int d = qFloor( m_xMin ); d <= qCeil( m_xMax ); ++d )
        {
            for( int m=2; m<=9; ++m ){
                const double lx = d + qLn( (double)m )/qLn( 10.0 );
                if( lx < m_xMin || lx > m_xMax ) continue;
                const double px = a.left() + (lx-m_xMin)/(m_xMax-m_xMin)*a.width();
                p.setPen( sub );
                p.drawLine( QPointF( px, a.top() ), QPointF( px, a.bottom() ) );
            }
            if( d < m_xMin || d > m_xMax ) continue;
            const double px = a.left() + (d-m_xMin)/(m_xMax-m_xMin)*a.width();
            p.setPen( grid );
            p.drawLine( QPointF( px, a.top() ), QPointF( px, a.bottom() ) );
            p.setPen( axis );
            p.drawText( QRectF( px-40, a.bottom()+3, 80, 14 ), Qt::AlignHCenter|Qt::AlignTop,
                        axisNum( qPow( 10, d ) ) );
        }
    }
    else
    {
        const double step = niceStep( m_xMax-m_xMin, 8 );
        for( double x = qCeil( m_xMin/step )*step; x <= m_xMax; x += step ){
            const double px = a.left() + (x-m_xMin)/(m_xMax-m_xMin)*a.width();
            p.setPen( grid );
            p.drawLine( QPointF( px, a.top() ), QPointF( px, a.bottom() ) );
            p.setPen( axis );
            p.drawText( QRectF( px-40, a.bottom()+3, 80, 14 ), Qt::AlignHCenter|Qt::AlignTop,
                        axisNum( x ) );
        }
    }

    // ---- Y (left) ----------------------------------------------------------
    const double ystep = niceStep( m_yMax-m_yMin, 6 );
    for( double y = qCeil( m_yMin/ystep )*ystep; y <= m_yMax; y += ystep ){
        const double py = yToPx( y, a );
        p.setPen( grid );
        p.drawLine( QPointF( a.left(), py ), QPointF( a.right(), py ) );
        p.setPen( axis );
        p.drawText( QRectF( 2, py-7, M_LEFT-6, 14 ), Qt::AlignRight|Qt::AlignVCenter,
                    axisNum( y ) );
    }

    // ---- Y (right, phase) --------------------------------------------------
    if( m_mode == Bode && m_hasPhase ){
        const double pstep = niceStep( m_pMax-m_pMin, 6 );
        p.setPen( QColor( 150, 120, 120 ) );
        for( double d = qCeil( m_pMin/pstep )*pstep; d <= m_pMax; d += pstep ){
            const double py = phaseToPx( d, a );
            p.drawText( QRectF( a.right()+4, py-7, M_RIGHT-8, 14 ),
                        Qt::AlignLeft|Qt::AlignVCenter, QString::number( d, 'f', 0 )+"°" );
        }
    }

    p.setPen( QColor( 150, 150, 150 ) );
    p.drawRect( a );

    // ---- axis titles -------------------------------------------------------
    p.setPen( QColor( 80, 80, 80 ) );
    p.drawText( QRectF( a.left(), a.bottom()+17, a.width(), 16 ),
                Qt::AlignHCenter|Qt::AlignTop, m_xLabel );
    p.save();
    p.translate( 12, a.center().y() );
    p.rotate( -90 );
    p.drawText( QRectF( -100, -10, 200, 14 ), Qt::AlignCenter, m_yLabel );
    p.restore();
    if( m_mode == Bode && m_hasPhase ){
        p.save();
        p.translate( width()-11, a.center().y() );
        p.rotate( -90 );
        p.setPen( QColor( 150, 100, 100 ) );
        p.drawText( QRectF( -100, -10, 200, 14 ), Qt::AlignCenter, tr("phase (deg)") );
        p.restore();
    }
}

void SpicePlot::paintEvent( QPaintEvent* )
{
    QPainter p( this );
    p.setRenderHint( QPainter::Antialiasing, true );
    p.fillRect( rect(), QColor( 252, 252, 252 ) );

    const QRectF a = plotArea();
    p.fillRect( a, Qt::white );

    if( m_traces.isEmpty() ){
        p.setPen( QColor( 130, 130, 130 ) );
        p.drawText( a, Qt::AlignCenter, tr("No data.") );
        return;
    }

    drawGrid( p, a );
    p.setClipRect( a );

    for( const Trace& t : m_traces )
    {
        if( !t.visible || t.x.isEmpty() ) continue;

        QPolygonF poly;
        const int n = qMin( t.x.size(), t.y.size() );
        for( int i=0; i<n; ++i ){
            if( logX() && t.x[i] <= 0 ) continue;
            if( !qIsFinite( t.y[i] ) ) continue;
            poly << QPointF( xToPx( t.x[i], a ), yToPx( t.y[i], a ) );
        }
        p.setPen( QPen( t.color, 1.6 ) );
        p.drawPolyline( poly );

        // Phase on the right axis, dashed so it is never confused with magnitude.
        if( m_mode == Bode && !t.phase.isEmpty() ){
            QPolygonF ph;
            const int m = qMin( t.x.size(), t.phase.size() );
            for( int i=0; i<m; ++i ){
                if( t.x[i] <= 0 || !qIsFinite( t.phase[i] ) ) continue;
                ph << QPointF( xToPx( t.x[i], a ), phaseToPx( t.phase[i], a ) );
            }
            QPen pen( t.color, 1.0, Qt::DashLine );
            p.setPen( pen );
            p.drawPolyline( ph );
        }
    }

    p.setClipping( false );
    drawCursor( p, a );
}

void SpicePlot::drawCursor( QPainter& p, const QRectF& a )
{
    if( m_cursorX < a.left() || m_cursorX > a.right() ) return;

    // Value of the x axis under the cursor, then the nearest sample per trace.
    double xv = m_xMin + (m_cursorX-a.left())/a.width()*(m_xMax-m_xMin);
    if( logX() ) xv = qPow( 10, xv );

    p.setPen( QPen( QColor( 120, 120, 120 ), 1, Qt::DashLine ) );
    p.drawLine( QPointF( m_cursorX, a.top() ), QPointF( m_cursorX, a.bottom() ) );

    QStringList  rows;
    QList<QColor> cols;      // carried WITH the row: rows skip hidden traces, so
                             // re-deriving the colour from the row index mis-paints
                             // every entry below a hidden one.
    rows << (m_xLabel.section(' ',0,0)+" "+axisNum( xv ));
    cols << QColor( 70, 70, 70 );

    for( const Trace& t : m_traces )
    {
        if( !t.visible || t.x.isEmpty() ) continue;
        int best = 0;
        double bd = qFabs( t.x[0]-xv );
        for( int i=1; i<t.x.size(); ++i ){
            const double d = qFabs( t.x[i]-xv );
            if( d < bd ){ bd = d; best = i; }
        }
        if( best >= t.y.size() ) continue;
        QString s = t.name+"  "+QString::number( t.y[best], 'f', 3 );
        if( m_mode == Bode ){
            s += " dB";
            if( best < t.phase.size() ) s += "  "+QString::number( t.phase[best], 'f', 1 )+"°";
        }
        rows << s;
        cols << t.color;
    }
    if( rows.size() < 2 ) return;

    QFont f = p.font(); f.setPointSizeF( 7.5 ); p.setFont( f );
    const QFontMetrics fm( f );
    int w = 0;
    for( const QString& s : rows ) w = qMax( w, fm.horizontalAdvance( s ) );
    const int h = rows.size()*(fm.height()+1)+6;
    w += 10;

    // Flip to the other side near the right edge so the box stays on screen.
    double bx = m_cursorX+10;
    if( bx+w > a.right() ) bx = m_cursorX-10-w;
    const double by = a.top()+6;

    p.setPen( QColor( 170, 170, 170 ) );
    p.setBrush( QColor( 255, 255, 255, 232 ) );
    p.drawRect( QRectF( bx, by, w, h ) );
    p.setBrush( Qt::NoBrush );

    double ty = by+3;
    for( int i=0; i<rows.size(); ++i ){
        p.setPen( cols.value( i, QColor( 70, 70, 70 ) ) );
        p.drawText( QRectF( bx+5, ty, w-10, fm.height() ), Qt::AlignLeft|Qt::AlignVCenter, rows[i] );
        ty += fm.height()+1;
    }
}

void SpicePlot::mouseMoveEvent( QMouseEvent* e )
{
    m_cursorX = e->pos().x();
    update();
}

void SpicePlot::leaveEvent( QEvent* )
{
    m_cursorX = -1;
    update();
}

// ---------------------------------------------------------- SpicePlotWindow

SpicePlotWindow* SpicePlotWindow::s_self = nullptr;

SpicePlotWindow* SpicePlotWindow::self()
{
    if( !s_self ) s_self = new SpicePlotWindow();
    return s_self;
}

// Parented to MainWindow rather than left top-level. A parentless QDialog is a
// free-floating window that Qt-WASM can drop when the main window re-lays-out —
// which is why the results window appeared to close by itself whenever the
// circuit was edited. A dialog with a parent is still its own window; it just
// has an owner that keeps it alive and stacked above the app.
SpicePlotWindow::SpicePlotWindow() : QDialog( MainWindow::self() )
{
    setWindowFlag( Qt::Window, true );
    setWindowTitle( tr("SPICE analysis") );
    resize( 760, 460 );

    m_title = new QLabel( this );
    QFont tf = m_title->font(); tf.setBold( true ); m_title->setFont( tf );

    m_plot = new SpicePlot( this );
    m_text = new QTextBrowser( this );
    m_text->setOpenExternalLinks( false );

    m_stack = new QStackedWidget( this );
    m_stack->addWidget( m_plot );      // page 0: curves
    m_stack->addWidget( m_text );      // page 1: scalars / message

    m_legend = new QWidget( this );
    m_legendLay = new QVBoxLayout( m_legend );
    m_legendLay->setContentsMargins( 2, 2, 2, 2 );
    m_legendLay->setSpacing( 1 );
    m_legendLay->addStretch( 1 );

    QScrollArea* scroll = new QScrollArea( this );
    scroll->setWidget( m_legend );
    scroll->setWidgetResizable( true );
    // Both directions scroll on demand, and names are never shortened. Two nets
    // in the same circuit can differ only in their tail ("…_p0_0#branch" vs
    // "…_p1_0#branch"), so an elided legend can show two identical-looking
    // entries for two different curves — which is worse than a scrollbar.
    // showResult() sizes the column to the content it actually has.
    scroll->setHorizontalScrollBarPolicy( Qt::ScrollBarAsNeeded );
    scroll->setFrameShape( QFrame::NoFrame );

    QPushButton* close = new QPushButton( tr("Close"), this );
    connect( close, &QPushButton::clicked, this, &QDialog::hide );

    QHBoxLayout* mid = new QHBoxLayout();
    mid->addWidget( m_stack, 1 );
    mid->addWidget( scroll );

    m_legendScroll = scroll;

    QVBoxLayout* lay = new QVBoxLayout( this );
    lay->addWidget( m_title );
    lay->addLayout( mid, 1 );
    lay->addWidget( close, 0, Qt::AlignRight );
}

// The .op labels on the schematic belong to the result in this window. They are a
// frozen snapshot of one operating point, so leaving them on the canvas after the
// window is gone is precisely how a stale reading gets mistaken for a live one.
void SpicePlotWindow::markStale( const QString& why )
{
    // Never create the window just to mark it stale.
    if( !s_self || s_self->isHidden() || s_self->m_baseTitle.isEmpty() ) return;

    s_self->m_title->setText( s_self->m_baseTitle+"     ⚠ "+why );
    QPalette p = s_self->m_title->palette();
    p.setColor( QPalette::WindowText, QColor( 190, 90, 0 ) );
    s_self->m_title->setPalette( p );

    // The on-canvas labels are a snapshot of the same run, and a component that
    // moved leaves them pointing at nothing. Drop them rather than leave numbers
    // floating next to the wrong pins.
    SpiceAnnotator::clear();
}

void SpicePlotWindow::hideEvent( QHideEvent* event )
{
    SpiceAnnotator::clear();
    QDialog::hideEvent( event );
}

void SpicePlotWindow::showText( const QString& title, const QString& html )
{
    m_baseTitle = title;
    m_title->setText( title );
    QPalette tp = m_title->palette();
    tp.setColor( QPalette::WindowText, QApplication::palette().color( QPalette::WindowText ) );
    m_title->setPalette( tp );
    m_text->setHtml( html );
    m_stack->setCurrentIndex( 1 );
    if( m_legendScroll ) m_legendScroll->hide();   // no traces to legend

    show();
    raise();
#ifdef __EMSCRIPTEN__
    wasmFlushUi();
#endif
}

void SpicePlotWindow::showResult( const QString& title, const SpiceEngine::Result& res,
                                  const SpiceNetlister::Result* nl )
{
    for( QCheckBox* c : m_checks ){ m_legendLay->removeWidget( c ); c->deleteLater(); }
    m_checks.clear();

    // Group by plot AND length, then take the biggest group. `noise` returns two
    // plots of different lengths and `fourier` adds a 30-point vector to the
    // transient plot, so "every vector in the result" is not one curve.
    QMap<QString, QList<const SpiceEngine::Vector*>> groups;
    for( const SpiceEngine::Vector& v : res.vectors )
        groups[ v.plot+" "+QString::number( v.size() ) ].append( &v );

    QList<const SpiceEngine::Vector*> best;
    for( const auto& g : groups ) if( g.size() > best.size() ||
        (g.size() == best.size() && !g.isEmpty() && !best.isEmpty()
         && g.first()->size() > best.first()->size()) ) best = g;

    // The scale is ngspice's own: `frequency` for ac/noise, `time` for tran,
    // `v-sweep`/`i-sweep` for a dc sweep.
    const SpiceEngine::Vector* scale = nullptr;
    for( const SpiceEngine::Vector* v : best ){
        const QString n = v->name.toLower();
        if( n=="frequency" || n=="time" || n=="v-sweep" || n=="i-sweep" ){ scale = v; break; }
    }

    QList<SpicePlot::Trace> traces;
    bool complexData = false;

    for( const SpiceEngine::Vector* v : best )
    {
        if( v == scale ) continue;
        SpicePlot::Trace t;
        t.name  = v->name;
        t.color = SpicePlot::traceColor( traces.size() );

        const int n = v->size();
        t.x.reserve( n ); t.y.reserve( n );
        for( int i=0; i<n; ++i ) t.x << (scale ? scale->re.value( i ) : i);

        if( v->isComplex ){
            complexData = true;
            t.phase.reserve( n );
            for( int i=0; i<n; ++i ){
                const double re = v->re.value( i ), im = v->im.value( i );
                const double mag = std::hypot( re, im );
                t.y     << (mag > 0 ? 20*std::log10( mag ) : -300);
                t.phase << std::atan2( im, re )*180.0/M_PI;
            }
        }
        else for( int i=0; i<n; ++i ) t.y << v->re.value( i );

        traces.append( t );
    }

    const bool isFreq = scale && scale->name.compare("frequency", Qt::CaseInsensitive) == 0;
    const SpicePlot::Mode mode = (isFreq && complexData) ? SpicePlot::Bode : SpicePlot::Linear;

    QString xl = scale ? scale->name : tr("index");
    if( isFreq ) xl = tr("frequency (Hz)");
    else if( scale && scale->name.compare("time", Qt::CaseInsensitive) == 0 ) xl = tr("time (s)");

    m_plot->setData( mode, xl, mode == SpicePlot::Bode ? tr("magnitude (dB)") : tr("value"), traces );

    for( int i=0; i<traces.size(); ++i )
    {
        QCheckBox* c = new QCheckBox( traces[i].name, m_legend );
        c->setChecked( true );

        // The indicator must carry the trace colour: the legend is the ONLY way to
        // tell which curve is which. A palette role does not do it — QCheckBox's
        // indicator is drawn by the style and ignores WindowText — so style the
        // indicator directly. Filled = plotted, hollow = hidden, colour identifies
        // the curve either way.
        const QString col = SpicePlot::traceColor( i ).name();
        c->setStyleSheet( QString(
            "QCheckBox{ color:%1; spacing:6px; }"
            "QCheckBox::indicator{ width:11px; height:11px;"
                                 " border:2px solid %1; border-radius:2px; background:%1; }"
            "QCheckBox::indicator:unchecked{ background:transparent; }" ).arg( col ) );
        c->setToolTip( traces[i].name );

        connect( c, &QCheckBox::toggled, this, [this,i]( bool on ){ m_plot->setTraceVisible( i, on ); } );
        m_legendLay->insertWidget( i, c );
        m_checks.append( c );
    }

    // Size the legend column to the names it actually holds, so the common case
    // (n0, n1, …) is compact and a deck full of "#branch" names is readable.
    // Bounded at both ends: below the minimum the checkboxes crowd, above the
    // maximum the legend starts eating the plot — past that it scrolls sideways.
    if( m_legendScroll )
    {
        int w = 0;
        for( QCheckBox* c : m_checks )
            w = qMax( w, QFontMetrics( c->font() ).horizontalAdvance( c->text() ) );

        m_legendScroll->setFixedWidth( qBound( 110, w+56, 320 ) );  // +indicator, spacing, scrollbar
    }

    m_baseTitle = title + (best.isEmpty() ? QString()
                 : QString("  —  %1, %2 point(s)").arg( best.first()->plot ).arg( best.first()->size() ));
    m_title->setText( m_baseTitle );

    // A one- or two-point result is not a curve: .op returns a bias table and .tf
    // three scalars. Drawing those as a plot gives an empty box, so show the
    // numbers instead — same window, so the user still gets what they clicked.
    const int points = best.isEmpty() ? 0 : best.first()->size();
    if( points <= 2 )
    {
        QString html = "<table cellspacing='0' cellpadding='3'>";
        for( const SpiceEngine::Vector& v : res.vectors ){
            if( v.size() == 0 ) continue;
            QString val = v.isComplex
                        ? QString("%1, %2j").arg( v.re.value(0), 0,'g',7 ).arg( v.im.value(0), 0,'g',7 )
                        : QString::number( v.re.value(0), 'g', 7 );
            html += QString("<tr><td><tt>%1</tt></td>"
                            "<td align='right'><tt><b>%2</b></tt></td></tr>")
                    .arg( v.name.toHtmlEscaped(), val );
        }
        html += "</table>";
        m_text->setHtml( html );
        m_stack->setCurrentIndex( 1 );
        if( m_legendScroll ) m_legendScroll->hide();
    }
    else{
        m_stack->setCurrentIndex( 0 );
        if( m_legendScroll ) m_legendScroll->show();

        // Tie the legend back to the schematic: a trace called "n2" is unusable
        // unless the canvas says WHICH node n2 is. Colour-keyed to the curves.
        // Only on the plot page — the text page is `.op`/`.tf`, and `.op` draws
        // its own richer annotation (name AND voltage) which this would wipe.
        if( nl )
        {
            QHash<QString,QColor> colors;
            for( int i=0; i<traces.size(); ++i )
                colors.insert( traces[i].name.toLower(), SpicePlot::traceColor( i ) );

            QStringList unplaced;
            SpiceAnnotator::showTraces( *nl, colors, &unplaced );

            // Say which entries have no home on the canvas, rather than let them
            // look like the annotation failed. Italic, because the name itself
            // must stay exactly as ngspice reports it to remain matchable.
            for( QCheckBox* c : m_checks )
            {
                if( !unplaced.contains( c->text().toLower() ) ) continue;

                QFont f = c->font(); f.setItalic( true ); c->setFont( f );
                c->setToolTip( c->text()+"\n"
                             +tr("Not on the schematic: this vector is not a net, "
                                 "and no component owns it.") );
            }
        }
    }

    // A new result clears any stale banner left from the previous one.
    QPalette tp = m_title->palette();
    tp.setColor( QPalette::WindowText, QApplication::palette().color( QPalette::WindowText ) );
    m_title->setPalette( tp );

    show();
    raise();
#ifdef __EMSCRIPTEN__
    // Without this the dialog does not paint: in ASYNCIFY WASM the event loop is
    // suspended inside app.exec(), so a show() alone never reaches a repaint.
    wasmFlushUi();
#endif
}
