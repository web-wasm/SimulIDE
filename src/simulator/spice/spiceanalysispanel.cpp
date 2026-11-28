/***************************************************************************
 *   Left-rail "Analysis" panel: a grid of SPICE analyses (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 2b.
 ***( see copyright.txt file at root folder )*******************************/

#include <QVBoxLayout>
#include <QGridLayout>
#include <QScrollArea>
#include <QLabel>
#include <QToolButton>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QPropertyAnimation>
#include <QTransform>
#include <QApplication>
#include <QRegularExpression>

#include "spiceanalysispanel.h"
#include "spiceplot.h"
#include "spiceengine.h"
#include "spicenetlister.h"
#include "spiceannotate.h"
#include "spicecosim.h"
#include "componentcard.h"
#include "simulator.h"
#include "circuit.h"
#include "circuitwidget.h"
#include "theme.h"

SpiceAnalysisPanel* SpiceAnalysisPanel::m_pSelf = nullptr;

static const int kBodyPad = 10;

SpiceAnalysisPanel::SpiceAnalysisPanel( QWidget* parent ) : QWidget( parent )
{
    m_pSelf = this;

    // Reuse the component panel's object names: the theme already styles them,
    // so the analysis panel matches without touching any .qss.
    setObjectName( "componentPanel" );
    setAttribute( Qt::WA_StyledBackground, true );

    QHBoxLayout* outer = new QHBoxLayout( this );
    outer->setContentsMargins( 0, 0, 0, 0 );
    outer->setSpacing( 0 );

    QWidget* body = new QWidget( this );
    body->setObjectName( "componentPanelBody" );
    body->setAttribute( Qt::WA_StyledBackground, true );
    QVBoxLayout* bodyLay = new QVBoxLayout( body );
    bodyLay->setContentsMargins( kBodyPad, 16, kBodyPad, 0 );
    bodyLay->setSpacing( 12 );

    m_scroll = new QScrollArea( body );
    m_scroll->setWidgetResizable( true );
    m_scroll->setFrameShape( QFrame::NoFrame );
    m_scroll->setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
    m_scroll->setVerticalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
    bodyLay->addWidget( m_scroll, 1 );

    m_content = new QWidget;
    m_content->setObjectName( "componentPanelContent" );
    m_contentLay = new QVBoxLayout( m_content );
    m_contentLay->setContentsMargins( 0, 4, 0, 8 );
    m_contentLay->setSpacing( 8 );
    m_contentLay->setAlignment( Qt::AlignTop );
    m_scroll->setWidget( m_content );

    outer->addWidget( body, 1 );

    m_anim = new QPropertyAnimation( this, "geometry", this );
    m_anim->setDuration( 250 );
    m_anim->setEasingCurve( QEasingCurve::InOutQuad );
    connect( m_anim, &QPropertyAnimation::valueChanged, this,
             [this]( const QVariant& ){ emit slid(); } );
    connect( m_anim, &QPropertyAnimation::finished, this, [this](){
        if( m_hideOnAnimEnd ){ m_hideOnAnimEnd = false; hide(); emit slid(); }
    });

    build();
    hide();
}

void SpiceAnalysisPanel::build()
{
    const QList<Item> items = {
        { "op",   tr("Operating point"),  ":/probe.svg",           tr("DC bias, annotated on the schematic") },
        { "ac",   tr("AC sweep"),         ":/frequence-meter.svg", tr("Bode: gain and phase vs frequency") },
        { "dc",   tr("DC sweep"),         ":/voltsource.svg",      tr("Sweep a source and plot every node") },
        { "tran", tr("Transient"),        ":/oscilloscope.svg",    tr("Accurate time-domain run") },
        { "tf",   tr("Transfer function"),":/voltimeter.svg",  tr("Gain, input and output impedance") },
        { "noise",tr("Noise"),            ":/wavegen.svg",         tr("Input and output noise density") },
        { "four", tr("Fourier / THD"),    ":/clock.svg",           tr("Harmonics of the fundamental") },
        { "cosim",tr("Co-sim transient"),  ":/monitor.svg",         tr("Accurate analog WITH the firmware running") },
    };

    QLabel* header = new QLabel( tr("SPICE ANALYSIS") );
    header->setObjectName( "compSectionHeader" );
    m_contentLay->addWidget( header );

    QWidget* grid = new QWidget( m_content );
    QGridLayout* g = new QGridLayout( grid );
    g->setContentsMargins( 0, 0, 0, 0 );
    g->setSpacing( 8 );
    g->setAlignment( Qt::AlignTop|Qt::AlignLeft );

    const int cardW = ComponentCard::gridCardWidth();
    const int cols  = qMax( 2, (m_panelWidth - 2*kBodyPad + 8)/(cardW + 8) );

    for( int i=0; i<items.size(); ++i )
    {
        const Item& it = items[i];

        // A plain QToolButton, NOT a ComponentCard: a ComponentCard carries
        // drag-and-click *placement* behaviour, which would try to drop an
        // analysis onto the canvas as if it were a part.
        QToolButton* card = new QToolButton( grid );
        card->setObjectName( "componentCard" );
        card->setToolButtonStyle( Qt::ToolButtonTextUnderIcon );
        card->setIcon( Theme::icon( it.icon ) );
        card->setIconSize( QSize( ComponentCard::gridCardIconSize(),
                                  ComponentCard::gridCardIconSize() ) );
        card->setToolTip( it.hint );
        card->setCursor( Qt::PointingHandCursor );
        card->setFixedSize( cardW, ComponentCard::gridCardHeight() );
        card->setSizePolicy( QSizePolicy::Fixed, QSizePolicy::Fixed );

        // The component card's label font is pinned in CODE, not in the .qss —
        // inheriting the stylesheet alone leaves these cards visibly larger than
        // the component grid beside them. Take the same size, and wrap with the
        // same helper so long labels break identically.
        QFont cf = card->font();
        cf.setPixelSize( ComponentCard::gridCardFontPx() );
        card->setFont( cf );
        card->setText( ComponentCard::wrapTwoLines( it.label, QFontMetrics( cf ),
                                                    ComponentCard::gridCardLabelWidth() ) );

        const QString id = it.id;
        connect( card, &QToolButton::clicked, this, [this,id](){ run( id ); } );

        g->addWidget( card, i/cols, i%cols );
    }

    m_contentLay->addWidget( grid );

    // ---- custom command ----------------------------------------------------
    // The cards cover the common cases with sensible defaults; this is the way
    // out for anything else (a narrower sweep, a different output vector, a
    // second command). Same field the test harness exposes.
    QLabel* customHdr = new QLabel( tr("CUSTOM COMMAND") );
    customHdr->setObjectName( "compSectionHeader" );
    m_contentLay->addWidget( customHdr );

    m_custom = new QPlainTextEdit( m_content );
    m_custom->setPlaceholderText( tr("e.g.  ac dec 100 1 1G\nOne command per line.") );
    m_custom->setFixedHeight( 56 );
    QFont mf( "monospace" );
    mf.setPixelSize( ComponentCard::gridCardFontPx()+1 );
    m_custom->setFont( mf );
    m_contentLay->addWidget( m_custom );

    QPushButton* runBtn = new QPushButton( tr("Run"), m_content );
    runBtn->setCursor( Qt::PointingHandCursor );
    connect( runBtn, &QPushButton::clicked, this, [this](){
        const QString cmd = m_custom ? m_custom->toPlainText().trimmed() : QString();
        if( cmd.isEmpty() ){
            SpicePlotWindow::self()->showText( tr("Analysis"),
                tr("<b>Type a command first.</b><br><br>"
                   "For example <tt>ac dec 100 1 1G</tt> for a frequency sweep, "
                   "or <tt>op</tt> for the operating point.") );
            return;
        }
        runCommand( cmd, tr("Custom") );
    });
    m_contentLay->addWidget( runBtn );

    // ---- SPICE model library (Phase 4) -------------------------------------
    // Paste a manufacturer's .model / .subckt here, then name it in a
    // component's "SPICE Model" property. Saved with the circuit.
    // Collapsed by default. Pasting a card straight into a component's "SPICE
    // Model" property is the everyday path now, so this box is for the two jobs
    // that still need it: .subckt models (several lines, they cannot go in a
    // property field) and cards shared by many components. Same disclosure idiom
    // as ComponentPanel::addSubGroup so it looks native.
    QToolButton* modelHdr = new QToolButton( m_content );
    modelHdr->setObjectName( "compSubHeader" );
    modelHdr->setText( tr("SHARED & SUBCIRCUIT MODELS") );
    modelHdr->setCheckable( true );
    modelHdr->setChecked( false );                     // default collapsed
    modelHdr->setToolButtonStyle( Qt::ToolButtonTextBesideIcon );
    modelHdr->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
    modelHdr->setCursor( Qt::PointingHandCursor );
    m_contentLay->addWidget( modelHdr );

    QWidget*     modelBox = new QWidget( m_content );
    QVBoxLayout* modelLay = new QVBoxLayout( modelBox );
    modelLay->setContentsMargins( 0, 0, 0, 0 );
    modelLay->setSpacing( 4 );
    m_contentLay->addWidget( modelBox );
    modelBox->setVisible( false );

    QLabel* modelHelp = new QLabel(
        tr("For one part, paste the card straight into the component's\n"
           "\"SPICE Model\" property — no need to name it here.\n\n"
           "Use this box for .subckt models (they span several lines)\n"
           "and for cards shared by several components; then set the\n"
           "component's \"SPICE Model\" to the name defined here.") );
    modelHelp->setWordWrap( true );
    QFont hf = modelHelp->font();
    hf.setPixelSize( ComponentCard::gridCardFontPx() );
    modelHelp->setFont( hf );
    modelLay->addWidget( modelHelp );

    m_models = new QPlainTextEdit( m_content );
    m_models->setPlaceholderText( tr(".model D1N4148 D(IS=2.52n RS=0.568 N=1.752)") );
    m_models->setFixedHeight( 92 );
    m_models->setFont( mf );
    modelLay->addWidget( m_models );

    QPushButton* applyBtn = new QPushButton( tr("Apply models"), m_content );
    applyBtn->setCursor( Qt::PointingHandCursor );
    connect( applyBtn, &QPushButton::clicked, this, [this](){
        if( !m_models || !Circuit::self() ) return;
        Circuit::self()->setSpiceModels( m_models->toPlainText() );

        // Say what was understood. A silent Apply gives no way to tell a typo'd
        // .model from one that simply is not used yet.
        QStringList names;
        for( QString l : m_models->toPlainText().split('\n') ){
            l = l.trimmed();
            const QStringList t = l.split( QRegularExpression("[\\s(]+"), Qt::SkipEmptyParts );
            if( t.size() > 1 && (t[0].toLower() == ".model" || t[0].toLower() == ".subckt") )
                names << t[1];
        }
        SpicePlotWindow::self()->showText( tr("SPICE models"),
            names.isEmpty()
            ? tr("<b>Saved, but no models were recognised.</b><br><br>"
                 "A line must begin with <tt>.model</tt> or <tt>.subckt</tt> "
                 "followed by the name.")
            : tr("<b>Saved with the circuit.</b><br><br>Defined: <tt>%1</tt>"
                 "<br><br>Set a component's <b>SPICE Model</b> property to one "
                 "of these names to use it.").arg( names.join(", ") ) );
    });
    modelLay->addWidget( applyBtn );

    // Chevron down while open, up while collapsed — the same flip idiom the
    // component panel uses for its sub-groups.
    auto setChevron = [modelHdr]( bool open ){
        QPixmap ch = Theme::icon(":/chevron-down.svg").pixmap( 12, 12 );
        if( !ch.isNull() ){
            if( !open ) ch = ch.transformed( QTransform().scale( 1, -1 ) );
            modelHdr->setIcon( QIcon( ch ) );
        }
    };
    setChevron( false );
    connect( modelHdr, &QToolButton::toggled, modelBox, [modelBox, setChevron]( bool open ){
        modelBox->setVisible( open );
        setChevron( open );
    });

    // Open it automatically when the circuit already has a library, so existing
    // models are never hidden behind a collapsed header the user must discover.
    m_modelHdr = modelHdr;

    m_contentLay->addStretch( 1 );
}

// Pull the circuit's library into the editor whenever the panel is opened, so a
// loaded circuit shows its own models rather than a stale or empty box.
void SpiceAnalysisPanel::syncModels()
{
    if( !m_models || !Circuit::self() || m_models->hasFocus() ) return;

    const QString lib = Circuit::self()->spiceModels();
    m_models->setPlainText( lib );

    // Auto-expand when the circuit HAS a library. Collapsing by default is only
    // safe if existing content cannot end up hidden behind a closed header —
    // otherwise a loaded circuit's models look lost. Never auto-collapse: that
    // would fight the user if they opened it deliberately.
    if( m_modelHdr && !lib.trimmed().isEmpty() && !m_modelHdr->isChecked() )
        m_modelHdr->setChecked( true );
}

// --------------------------------------------------------------- geometry

void SpiceAnalysisPanel::setAvailableGeometry( int top, int height )
{
    m_top = top;
    m_availH = height;
    if( m_anim->state() != QAbstractAnimation::Running ) applyGeometry();
}

int SpiceAnalysisPanel::effectiveWidth() const
{
    const int avail = parentWidget() ? parentWidget()->width() : 0;
    if( avail <= 0 ) return m_panelWidth;
    return qMax( 200, qMin( m_panelWidth, avail-40 ) );
}

void SpiceAnalysisPanel::applyGeometry()
{
    setGeometry( 0, m_top, effectiveWidth(), m_availH );
}

void SpiceAnalysisPanel::setPanelShown( bool shown )
{
    const int w = effectiveWidth();
    if( shown ){
        syncModels();
        m_hideOnAnimEnd = false;
        if( isHidden() ){
            setGeometry( -w, m_top, w, m_availH );
            show();
        }
        m_anim->stop();
        m_anim->setStartValue( geometry() );
        m_anim->setEndValue( QRect( 0, m_top, w, m_availH ) );
        m_anim->start();
    }else{
        if( isHidden() ) return;
        m_hideOnAnimEnd = true;
        m_anim->stop();
        m_anim->setStartValue( geometry() );
        m_anim->setEndValue( QRect( -w, m_top, w, m_availH ) );
        m_anim->start();
    }
}

// --------------------------------------------------------------- running

bool SpiceAnalysisPanel::inventory( QString& srcRef, double& srcFreq,
                                    QString& outNet, QString& err )
{
    SpiceNetlister::Result nl = SpiceNetlister::build( "SimulIDE inventory" );
    if( !nl.ok() ){ err = nl.error; return false; }

    // Prefer a source that actually drives something: an AcSource (it has a
    // frequency) over a plain rail, and a non-zero DC value over a zero one.
    for( const SpiceNetlister::Result::Source& s : nl.sources ){
        if( srcRef.isEmpty() ){ srcRef = s.ref; srcFreq = s.freq; }
        else if( s.freq > 0 && srcFreq <= 0 ){ srcRef = s.ref; srcFreq = s.freq; }
    }

    // Output node: the highest-numbered non-ground net. For a signal chain laid
    // out left to right that is very often the one worth looking at, and the
    // user can always re-run from the harness with an explicit vector.
    int bestNum = -1;
    for( const SpiceNetlister::Result::Net& n : nl.nets ){
        if( n.name == "0" ) continue;
        if( n.nodeNum > bestNum ){ bestNum = n.nodeNum; outNet = n.name; }
    }
    return true;
}

void SpiceAnalysisPanel::run( const QString& id )
{
    SpicePlotWindow* win = SpicePlotWindow::self();

    if( !SpiceEngine::available() ){
        win->showText( tr("Analysis"),
            tr("<b>Analysis is not available in this build.</b>") );
        return;
    }

    // Just start it. Analysis needs the live net graph (built by the simulator),
    // and telling someone to go press another button first is a worse answer
    // than doing the obvious thing for them.
    if( Simulator::self() && Simulator::self()->simState() < SIM_STARTING )
    {
        if( CircuitWidget::self() ) CircuitWidget::self()->powerCircOn();

        if( !Simulator::self() || Simulator::self()->simState() < SIM_STARTING ){
            win->showText( tr("Analysis"),
                tr("<b>The circuit could not be started.</b><br><br>"
                   "Check that it has a power source and a ground, then try again.") );
            return;
        }
    }

    QString src, out, err;
    double freq = 0;
    if( !inventory( src, freq, out, err ) ){
        win->showText( tr("Analysis"),
            tr("<b>This circuit cannot be analysed yet.</b><br><br>"
               "Every circuit needs a ground symbol and at least one component "
               "connected by wires.") );
        return;
    }

    const bool needsSrc = (id=="dc" || id=="tf" || id=="noise");
    if( needsSrc && src.isEmpty() ){
        win->showText( tr("Analysis"),
            tr("<b>This analysis needs a power source.</b><br><br>"
               "Add a battery or an AC source to the circuit, then try again.") );
        return;
    }
    if( (id=="tf" || id=="noise") && out.isEmpty() ){
        win->showText( tr("Analysis"),
            tr("<b>There is nothing to measure.</b><br><br>"
               "Everything in this circuit is connected to ground.") );
        return;
    }

    QString cmd, title;
    if( id == "op" ){ cmd = "op"; title = tr("Operating point"); }
    else if( id == "ac" ){ cmd = "ac dec 100 1 1G"; title = tr("AC sweep"); }
    else if( id == "dc" ){
        // Sweep a range that contains the source's present value rather than a
        // fixed 0..5: a 12 V rail swept to 5 V would show only its bottom half.
        SpiceNetlister::Result nl = SpiceNetlister::build( "x" );
        double v = 5;
        for( const SpiceNetlister::Result::Source& s : nl.sources )
            if( s.ref == src ) v = qMax( 5.0, qAbs( s.value )*2 );
        cmd = QString("dc %1 0 %2 %3").arg( src ).arg( v ).arg( v/500 );
        title = tr("DC sweep");
    }
    else if( id == "tran" ){
        const double f = (freq > 0) ? freq : 1000;
        cmd = QString("tran %1 %2").arg( 1/(f*200), 0,'g',4 ).arg( 5/f, 0,'g',4 );
        title = tr("Transient");
    }
    else if( id == "tf" ){
        cmd = QString("tf v(%1) %2").arg( out, src );
        title = tr("Transfer function");
    }
    else if( id == "noise" ){
        // `alter ... ac = 1` first: a Battery is emitted as a pure DC card and
        // ngspice refuses noise with "input source has no AC value".
        cmd = QString("alter %1 ac = 1\nnoise v(%2) %1 dec 100 1 1G").arg( src, out );
        title = tr("Noise");
    }
    else if( id == "cosim" ){
        // Co-simulation drives the host engine from ngspice's own timestep, so
        // it does not go through runCommand() like the others.
        const double f = (freq > 0) ? freq : 1000;
        const QString c2 = QString("tran %1 %2").arg( 1/(f*200), 0,'g',4 ).arg( 5/f, 0,'g',4 );

        QApplication::setOverrideCursor( Qt::WaitCursor );
        SpiceCoSim::Result cr = SpiceCoSim::run( c2 );
        QApplication::restoreOverrideCursor();

        if( !cr.ok ){
            win->showText( tr("Co-simulated transient"),
                tr("<b>The co-simulated run did not finish.</b><br><br>%1"
                   "<br><br><small>%2</small>")
                .arg( cr.error.toHtmlEscaped(), cr.log.toHtmlEscaped().left( 4000 ) ) );
            return;
        }
        SpiceEngine::Result shown;
        shown.ok = true;
        shown.vectors = cr.vectors;
        for( const SpiceEngine::Vector& v : cr.vectors )
            if( !shown.plots.contains( v.plot ) ) shown.plots << v.plot;

        win->showResult( tr("Co-simulated transient")+"  —  "+c2
                        +QString("  (%1 host events, %2 clamps, %3 retries)")
                         .arg( cr.events ).arg( cr.clamps ).arg( cr.redos ), shown, &cr.deck );
        return;
    }
    else if( id == "four" ){
        const double f = (freq > 0) ? freq : 1000;
        cmd = QString("tran %1 %2\nlinearize\nfourier %3 v(%4)")
              .arg( 1/(f*200), 0,'g',4 ).arg( 3/f, 0,'g',4 ).arg( f, 0,'g',6 ).arg( out );
        title = tr("Fourier / THD");
    }
    else return;

    runCommand( cmd, title );
}

// Everything past command-building is shared: a card and the custom field must
// behave identically once there is a command to run.
void SpiceAnalysisPanel::runCommand( const QString& cmd, const QString& title )
{
    SpicePlotWindow* win = SpicePlotWindow::self();

    if( !SpiceEngine::available() ){
        win->showText( tr("Analysis"), tr("<b>Analysis is not available in this build.</b>") );
        return;
    }
    if( Simulator::self() && Simulator::self()->simState() < SIM_STARTING ){
        if( CircuitWidget::self() ) CircuitWidget::self()->powerCircOn();
        if( !Simulator::self() || Simulator::self()->simState() < SIM_STARTING ){
            win->showText( tr("Analysis"),
                tr("<b>The circuit could not be started.</b><br><br>"
                   "Check that it has a power source and a ground, then try again.") );
            return;
        }
    }

    // A caller that supplies its own .control block keeps full control of it.
    const QString block = cmd.contains(".control")
                        ? cmd : QString(".control\n%1\n.endc").arg( cmd );

    SpiceNetlister::Result nl = SpiceNetlister::build( "SimulIDE "+title, block );
    if( !nl.ok() ){
        win->showText( title,
            tr("<b>This circuit cannot be analysed yet.</b><br><br>%1")
            .arg( nl.error.toHtmlEscaped() ) );
        return;
    }

    QApplication::setOverrideCursor( Qt::WaitCursor );
    SpiceEngine::Result res = SpiceEngine::run( nl.netlist );
    QApplication::restoreOverrideCursor();

    if( !res.ok ){
        // Keep the engine's own words, but behind a plain heading and folded
        // away — it is a diagnostic for whoever can act on it, not the message.
        win->showText( title,
            tr("<b>The analysis did not finish.</b><br><br>"
               "The circuit may be incomplete, or these settings may not suit it."
               "<br><br><small>%1</small><pre>%2</pre>")
            .arg( res.error.toHtmlEscaped(), res.log.toHtmlEscaped() ) );
        return;
    }

    QString shown = title+"  —  "+QString( cmd ).replace('\n', " ; ");

    // THD lives only in the log (ngspice prints "THD: 1.2e-12 %"), never as a
    // vector, so lift it into the title where the user is already looking.
    const int t = res.log.indexOf("THD:");
    if( t >= 0 ) shown += "  —  "+res.log.mid( t, res.log.indexOf('%', t)-t+1 ).simplified();

    // An operating point's natural output is the schematic itself. Keyed off the
    // command, not the card, so a hand-typed `op` annotates too.
    if( cmd.trimmed().startsWith("op") ) SpiceAnnotator::showOp( nl, res );

    // `nl` also lets the window label each net on the canvas in its trace colour,
    // so a curve named "n2" can be found on the schematic. It only does that for
    // a real plot, so the `.op` annotation just above survives.
    win->showResult( shown, res, &nl );
}
