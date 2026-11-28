/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QPainterPath>
#include <QSvgRenderer>
#include <QFile>
#include <QApplication>
#include <QHash>
#include "theme.h"
#include <QTextDocumentFragment>
#include <QTextOption>
#include <QCompleter>
#include <QAbstractItemView>
#include <QStringListModel>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QStyle>
#include <QScrollBar>
#include <QRegularExpression>
#include <QTimer>
#include <QMouseEvent>
#include <QDesktopServices>
#include <QUrl>
#include <QDialog>
#include <QVBoxLayout>
#include <QLabel>
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QProgressBar>
#include <QPushButton>
#include <QToolButton>
#include <QScrollArea>
#include <QFrame>
#include <QTextBlock>
#include <QToolTip>
#include <QDebug>

#include "codeeditor.h"
#include "findbar.h"
#include "outpaneltext.h"
#include "comproperty.h"
#include "highlighter.h"
#include "basedebugger.h"
#include "mainwindow.h"
#include "circuitwidget.h"
#include "editorwindow.h"
#include "propdialog.h"
#include "circuit.h"
#include "utils.h"

#include "stringprop.h"
#include "boolprop.h"

static QVector<QPair<QString, QString>> pairs = {
    {"(", ")"},
    {"{", "}"},
    {"[", "]"},
    {"\"", "\""},
    {"'", "'"}
};

QStringList CodeEditor::m_picInstr = QString("addlw addwf andlw andwf banksel bcf bov bsf btfsc btg btfss clrf clrw clrwdt comf decf decfsz goto incf incfsz iorlw iorwf movf movlw movwf reset retfie retlw return rlf rrf sublw subwf swapf xorlw xorwf").split(" ");
QStringList CodeEditor::m_avrInstr = QString("nop add adc adiw call inc sleep sub subi sbc sbci sbiw and andi or ori eor elpm fmul fmuls fmulsu mul muls smp com neg sbr cbr dec tst clr ser mul rjmp ijmp jmp rcall icall ret reti cpse cp cpc cpi sbrc sbrs sbic sbis brbs brbc breq brne brcs break brcc brsh brlo brmi brpl brge brlt brhs brhc brts brtc brvs brvc brie brid mov movw ldi lds ld ldd sts st std lpm in out push pop lsl lsr rol ror asr swap bset bclr sbi cbi bst bld sec clc sen cln sez clz sei cli ses cls sev clv set clt seh clh wdr des eicall eijmp lac las lat spm xch").split(" ");
QStringList CodeEditor::m_i51Instr = QString("nop ajmp ljmp rr inc jbc acall lcall rrc dec jb ajmp ret rl add jnb reti rlc addc jc jnz orl jmp jnc anl jz xrl mov sjmp ajmp movc subb mul cpl cjne push clr swap xch pop setb da djnz xchd movx").split(" ");

QList<CodeEditor*> CodeEditor::m_documents;

// Card renderer for the #include library popup, styled like the card-style
// library browser. Each item is a roomy, rounded card:
//   row 1  package glyph + library name (bold) ............ header pill (mono)
//   row 2  one-line description
//   footer author • version .......................... [ Add to Code → ] button
// The teal button is the primary action; clicking anywhere on the card inserts
// the include (the popup's normal activation). Plain keyword/member items (no
// card roles) fall back to default single-line painting, since this view is
// shared with that popup.
namespace {
// Whole-card size. kScale scales every metric together; tweak this one number
// to rescale (0.6 was the compact design, bumped 30% on request). Geometry
// shared by paint(), sizeHint() and the hit-test helper addButtonRect().
constexpr qreal kScale      = 0.78;
constexpr qreal kCardInsetX = 4.0;              // gap between item rect and card edge
constexpr qreal kCardInsetY = 3.0;
constexpr qreal kPadX       = 20.0 * kScale;    // card edge → content
constexpr qreal kPadY       = 18.0 * kScale;
constexpr qreal kIcon       = 22.0 * kScale;    // package glyph box (px)
constexpr qreal kIconGap    = 12.0 * kScale;    // glyph → name
constexpr qreal kTitleGap   =  8.0 * kScale;    // title → description
constexpr qreal kFooterGap  = 16.0 * kScale;    // description → footer row

// Copy of a colour with a new alpha — for translucent fills/borders.
inline QColor alpha( QColor c, int a ){ c.setAlpha( a ); return c; }
// Font sized as a fraction of the editor body font, floored so it never
// collapses. Handles point- and pixel-sized fonts (WASM uses either).
inline QFont scaledFont( const QFont& base, qreal factor, bool bold = false )
{
    QFont g = base;
    if( base.pointSizeF() > 0 )     g.setPointSizeF( qMax( 6.0, base.pointSizeF()*factor ) );
    else if( base.pixelSize() > 0 ) g.setPixelSize( qMax( 8, int(base.pixelSize()*factor + 0.5) ) );
    g.setBold( bold );
    return g;
}
// Card fonts — scaled with the card (30% up from the compact design).
inline QFont titleFontFor ( const QFont& base ){ return scaledFont( base, 1.00, true ); }
inline QFont descFontFor  ( const QFont& base ){ return scaledFont( base, 0.83 ); }
inline QFont metaFontFor  ( const QFont& base ){ return scaledFont( base, 0.75 ); }
inline QFont addFontFor   ( const QFont& base ){ return scaledFont( base, 0.86, true ); }
// Monospace font for the header pill (bundled mono family), so "FastLED.h"
// reads as code.
inline QFont pillFontFor( const QFont& base )
{
    QFont f( Theme::monoFamily() );
    if( base.pointSizeF() > 0 )     f.setPointSizeF( qMax( 6.0, base.pointSizeF()*0.78 ) );
    else if( base.pixelSize() > 0 ) f.setPixelSize( qMax( 8, int(base.pixelSize()*0.78 + 0.5) ) );
    return f;
}
// Content rect inside a card (item rect → card → padded interior).
inline QRectF innerRect( const QRectF& itemRect )
{
    return itemRect.adjusted( kCardInsetX, kCardInsetY, -kCardInsetX, -kCardInsetY )
                   .adjusted( kPadX, kPadY, -kPadX, -kPadY );
}
// "Add to Code" button size, derived from the (bold) button font + scaled padding.
inline QSizeF addButtonSize( const QFont& base )
{
    const QFontMetricsF m( addFontFor( base ) );
    const qreal textW = m.horizontalAdvance( QStringLiteral("Add to Code") );
    const qreal arrow = 16.0*kScale, gapTA = 8.0*kScale, padX = 16.0*kScale;
    return QSizeF( padX*2 + textW + gapTA + arrow, qMax( 34.0*kScale, m.height() + 16.0*kScale ) );
}
// Header pill rect + (possibly elided) text, centred in the title row.
struct PillInfo { QRectF rect; QString text; };
inline PillInfo computePill( const QRectF& c, qreal rowTop, qreal rowH, const QString& header, const QFont& base )
{
    const QFont pf = pillFontFor( base );
    const QFontMetricsF pfm( pf );
    QString hdr = header;
    const qreal padX = 10.0*kScale;
    const qreal maxW = c.width()*0.5;
    if( pfm.horizontalAdvance( hdr )+padX*2 > maxW )
        hdr = pfm.elidedText( hdr, Qt::ElideMiddle, maxW-padX*2 );
    const qreal w = hdr.isEmpty() ? 0.0 : pfm.horizontalAdvance( hdr )+padX*2;
    const qreal h = pfm.height() + 8*kScale;
    return { QRectF( c.right()-w, rowTop + (rowH-h)/2.0, w, h ), hdr };
}
// Paint the Lucide "package" glyph, tinted to `ink` at `op` opacity, cached by
// colour+size so hover repaints don't re-parse the SVG (WASM is perf-sensitive).
inline void paintPackageIcon( QPainter* p, const QRectF& rect, const QColor& ink, qreal op )
{
    static QHash<QString, QPixmap> cache;
    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
    const int   px  = qRound( rect.width() );
    const QString key = ink.name() + '_' + QString::number( px ) + '_' + QString::number( dpr );

    QPixmap pm = cache.value( key );
    if( pm.isNull() )
    {
        const QString svg = QStringLiteral(
            "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' "
            "stroke='%1' stroke-width='1.75' stroke-linecap='round' stroke-linejoin='round'>"
            "<path d='m7.5 4.27 9 5.15'/>"
            "<path d='M21 8a2 2 0 0 0-1-1.73l-7-4a2 2 0 0 0-2 0l-7 4A2 2 0 0 0 3 8v8a2 2 0 0 0 1 1.73l7 4a2 2 0 0 0 2 0l7-4A2 2 0 0 0 21 16Z'/>"
            "<path d='m3.3 7 8.7 5 8.7-5'/>"
            "<path d='M12 22V12'/></svg>" ).arg( ink.name() );
        QSvgRenderer r( svg.toUtf8() );
        if( !r.isValid() ) return;
        pm = QPixmap( QSize( px, px ) * dpr );
        pm.fill( Qt::transparent );
        QPainter pp( &pm );
        pp.setRenderHint( QPainter::Antialiasing, true );
        r.render( &pp );
        pp.end();
        pm.setDevicePixelRatio( dpr );
        cache.insert( key, pm );
    }
    p->save();
    p->setOpacity( op );
    p->drawPixmap( rect.topLeft(), pm );
    p->restore();
}
// Lucide "arrow-right" (viewBox 24), stroked to fit `r`.
inline void paintArrowRight( QPainter* p, const QRectF& r, const QColor& col )
{
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );
    QPen pen( col, qMax( 1.5, r.width()/9.0 ) );
    pen.setCapStyle( Qt::RoundCap ); pen.setJoinStyle( Qt::RoundJoin );
    p->setPen( pen );
    const qreal x = r.left(), y = r.top(), w = r.width(), h = r.height();
    p->drawLine( QPointF( x + 5.0/24*w,  y + 12.0/24*h ),
                 QPointF( x + 19.0/24*w, y + 12.0/24*h ) );
    QPainterPath chev;
    chev.moveTo( x + 12.0/24*w, y +  5.0/24*h );
    chev.lineTo( x + 19.0/24*w, y + 12.0/24*h );
    chev.lineTo( x + 12.0/24*w, y + 19.0/24*h );
    p->drawPath( chev );
    p->restore();
}
// Debug current-execution-line pointer: renders the filled Lucide tag ":/brkpoint.svg",
// recolored to `col` and cached per color/size/dpr for the editor gutter.
inline QPixmap debugPointerPixmap( const QColor& col, int px, qreal dpr )
{
    static QHash<QString, QPixmap> cache;
    const QString key = col.name() + '_' + QString::number( px ) + '_' + QString::number( dpr );
    QPixmap pm = cache.value( key );
    if( pm.isNull() )
    {
        QFile f( ":/brkpoint.svg" );
        if( !f.open( QIODevice::ReadOnly ) ) return pm;
        QByteArray svg = f.readAll();
        svg.replace( "currentColor", col.name().toUtf8() );
        QSvgRenderer r( svg );
        if( !r.isValid() ) return pm;
        pm = QPixmap( QSize( px, px ) * dpr );
        pm.fill( Qt::transparent );
        QPainter pp( &pm );
        pp.setRenderHint( QPainter::Antialiasing, true );
        r.render( &pp );
        pp.end();
        pm.setDevicePixelRatio( dpr );
        cache.insert( key, pm );
    }
    return pm;
}
}
class IncludeItemDelegate : public QStyledItemDelegate
{
    private:
        CodeEditor* m_editor;

    public:
        IncludeItemDelegate( CodeEditor* editor, QObject* parent = nullptr )
            : QStyledItemDelegate( parent )
            , m_editor( editor )
        {}

        bool isCard( const QModelIndex& i ) const {
            return !i.data( CodeEditor::SentenceRole ).toString().isEmpty()
                || !i.data( CodeEditor::AuthorRole   ).toString().isEmpty()
                || !i.data( CodeEditor::HeaderRole   ).toString().isEmpty();
        }

        QSize sizeHint( const QStyleOptionViewItem& opt, const QModelIndex& i ) const override
        {
            if( !isCard(i) ) return QStyledItemDelegate::sizeHint( opt, i );
            const qreal titleH = QFontMetricsF( titleFontFor( opt.font ) ).height();
            const qreal descH  = QFontMetricsF( descFontFor( opt.font ) ).height();
            const qreal btnH   = addButtonSize( opt.font ).height();
            const qreal innerH = titleH + kTitleGap + descH + kFooterGap + btnH;
            return QSize( 416, qRound( innerH + 2*kPadY + 2*kCardInsetY ) );
        }

        // Rect of the teal "Add to Code" button (bottom-right of the card).
        // Shared by paint() and CodeEditor's event filter (hover + cursor)
        // so highlight and hit-testing agree exactly.
        static QRectF addButtonRect( const QRectF& itemRect, const QFont& base )
        {
            const QRectF c = innerRect( itemRect );
            const QSizeF s = addButtonSize( base );
            return QRectF( c.right()-s.width(), c.bottom()-s.height(), s.width(), s.height() );
        }

        void paint( QPainter* p, const QStyleOptionViewItem& opt, const QModelIndex& i ) const override
        {
            if( !isCard(i) ){ QStyledItemDelegate::paint( p, opt, i ); return; }

            QStyleOptionViewItem o = opt;
            initStyleOption( &o, i );
            const bool sel   = o.state & QStyle::State_Selected;
            const bool hover = o.state & QStyle::State_MouseOver;

            const QString name     = i.data( Qt::DisplayRole ).toString();
            const QString header   = i.data( CodeEditor::HeaderRole ).toString();
            const QString sentence = i.data( CodeEditor::SentenceRole ).toString();
            const QString author   = i.data( CodeEditor::AuthorRole ).toString();
            const QString version  = i.data( CodeEditor::VersionRole ).toString();

            const QColor fg    = o.palette.text().color();
            const QColor ink   = alpha( fg, 255 );      // opaque, for the tinted glyph
            const QColor sub   = alpha( fg, 170 );      // description
            const QColor faint = alpha( fg, 120 );      // author • version
            const QColor brand = Theme::iconColor( Theme::IconActive );   // #0E9BB0

            p->save();
            p->setRenderHint( QPainter::Antialiasing, true );

            // ---- card: a softly elevated surface; teal border marks selection ----
            QRectF card = QRectF( o.rect ).adjusted( kCardInsetX, kCardInsetY, -kCardInsetX, -kCardInsetY );
            QPainterPath cardPath; cardPath.addRoundedRect( card, 9, 9 );
            p->fillPath( cardPath, alpha( fg, sel ? 18 : (hover ? 13 : 9) ) );
            p->setPen( QPen( sel ? alpha( brand, 190 ) : (hover ? alpha( fg, 70 ) : alpha( fg, 38 )),
                             sel ? 1.4 : 1.0 ) );
            p->drawPath( cardPath );

            const QRectF c    = innerRect( QRectF( o.rect ) );
            const QFont  base = o.font;

            // ---- row 1: package glyph + name (bold) + header pill ----
            const QFont tf = titleFontFor( base );
            const QFontMetricsF tfm( tf );
            const qreal titleH  = tfm.height();
            const qreal titleTop = c.top();

            QRectF iconR( c.left(), titleTop + (titleH-kIcon)/2.0, kIcon, kIcon );
            paintPackageIcon( p, iconR, ink, (sel||hover) ? 0.85 : 0.6 );
            const qreal nameLeft = c.left() + kIcon + kIconGap;

            const PillInfo pill = computePill( c, titleTop, titleH, header, base );
            if( !pill.text.isEmpty() )
            {
                // Subtle, code-styled pill: faint ink fill + hairline border,
                // monospace, secondary text — reads as a header, not a tag.
                QPainterPath pillPath; pillPath.addRoundedRect( pill.rect, 5, 5 );
                p->fillPath( pillPath, alpha( fg, sel ? 24 : (hover ? 18 : 14) ) );
                p->setPen( QPen( alpha( fg, 32 ), 1.0 ) );
                p->drawPath( pillPath );
                p->setPen( sub );
                p->setFont( pillFontFor( base ) );
                p->drawText( pill.rect, Qt::AlignCenter, pill.text );
            }

            const qreal nameRight = pill.text.isEmpty() ? c.right() : pill.rect.left() - kIconGap;
            QRectF r1( nameLeft, titleTop, nameRight - nameLeft, titleH );
            p->setFont( tf );
            p->setPen( fg );
            p->drawText( r1, Qt::AlignLeft|Qt::AlignVCenter,
                         tfm.elidedText( name, Qt::ElideRight, int(r1.width()) ) );

            // ---- row 2: description ----
            const QFont df = descFontFor( base );
            const QFontMetricsF dfm( df );
            QRectF r2( c.left(), titleTop + titleH + kTitleGap, c.width(), dfm.height() );
            p->setFont( df );
            p->setPen( sub );
            p->drawText( r2, Qt::AlignLeft|Qt::AlignVCenter,
                         dfm.elidedText( sentence, Qt::ElideRight, int(r2.width()) ) );

            // ---- footer: author • version (left) + teal "Add to Code" button ----
            const QRectF btn = addButtonRect( QRectF( o.rect ), base );

            const bool addHover = ( m_editor && m_editor->hoveredIndex() == i && m_editor->hoveredOnAdd() );
            const QColor btnCol = addHover ? brand.lighter( 112 ) : brand;
            QPainterPath btnPath; btnPath.addRoundedRect( btn, 6, 6 );
            p->fillPath( btnPath, btnCol );

            const QFont bf = addFontFor( base );
            const QFontMetricsF bfm( bf );
            const QString label = QStringLiteral("Add to Code");
            const qreal arrowSz = 16.0*kScale, gapTA = 8.0*kScale;
            const qreal labelW  = bfm.horizontalAdvance( label );
            const qreal groupX  = btn.center().x() - (labelW + gapTA + arrowSz)/2.0;
            const QColor onBrand( 255, 255, 255 );
            p->setFont( bf );
            p->setPen( onBrand );
            p->drawText( QRectF( groupX, btn.top(), labelW, btn.height() ),
                         Qt::AlignLeft|Qt::AlignVCenter, label );
            paintArrowRight( p, QRectF( groupX + labelW + gapTA,
                                        btn.center().y() - arrowSz/2.0, arrowSz, arrowSz ), onBrand );

            const QFont mf = metaFontFor( base );
            const QFontMetricsF mfm( mf );
            QString meta = author;
            if( !version.isEmpty() ){ if( !meta.isEmpty() ) meta += "  •  "; meta += "v"+version; }
            QRectF mRect( c.left(), btn.top(), (btn.left()-kFooterGap) - c.left(), btn.height() );
            p->setFont( mf );
            p->setPen( faint );
            p->drawText( mRect, Qt::AlignLeft|Qt::AlignVCenter,
                         mfm.elidedText( meta, Qt::ElideRight, int(qMax( 0.0, mRect.width() )) ) );

            p->restore();
        }
};

CodeEditor::CodeEditor( QWidget* parent, OutPanelText* outPane )
          : QPlainTextEdit( parent )
          , CompBase("File", "" )
{
    m_documents.append( this );

    m_outPane   = outPane;

    // Swap in a document that uses CodeLineLayout so line spacing actually
    // renders (the stock QPlainTextDocumentLayout ignores line-height). Done
    // before the highlighter binds, so it attaches to this final document.
    // setDocument() keeps our layout because CodeLineLayout is-a
    // QPlainTextDocumentLayout, and rewires QPlainTextEdit's connections.
    {
        QTextDocument* doc = new QTextDocument( this );
        m_lineLayout = new CodeLineLayout( doc );
        doc->setDocumentLayout( m_lineLayout );
        setDocument( doc );
    }

    m_lNumArea  = new LineNumberArea( this );
    m_hexHeader = new HexHeaderArea( this );
    m_hexHeader->hide();                     // shown only in hex-viewer mode
    m_hlighter  = new Highlighter( document() );

    // Keep the pinned hex header in horizontal sync with the dump below it.
    // NOTE: no Qt::UniqueConnection here — it is invalid with a lambda/functor
    // and makes Qt emit a qWarning on every CodeEditor construction, which on
    // the WASM build aborts in the message handler (re-entrant text layout →
    // std::__throw_bad_array_new_length). The ctor runs once, so it's not needed.
    connect( horizontalScrollBar(), &QScrollBar::valueChanged,
             this, [this](int){ if( m_hexHeader->isVisible() ) m_hexHeader->update(); } );

    m_saveAtClose  = false;
    m_openFiles    = false;
    m_openCircuit  = false;
    m_loadCompiler = false;
    m_loadBreakp   = false;

    m_completer = nullptr;
    m_compiler  = nullptr;
    m_hoveredIndex = QModelIndex();
    m_hoveredOnAdd = false;
    m_debugLine = 0;
    m_brkAction = 0;
    m_help = "";

    m_tab = EditorWindow::self()->tabString();

    setFont( EditorWindow::self()->getFont() );

    setAcceptDrops( false );

    // No sunken panel around the code area: QPlainTextEdit inherits QFrame's
    // default StyledPanel|Sunken border, which reads as a boxed-in editor. VS
    // Code has none — the canvas runs edge to edge.
    setFrameShape( QFrame::NoFrame );

    applyTheme();   // editor palette from the current Theme (light/dark)

    m_completer = new QCompleter( this );
    m_completer->setWidget( this );
    m_completer->setCompletionMode( QCompleter::PopupCompletion );
    m_completer->setCaseSensitivity( Qt::CaseInsensitive );

    connect( m_completer, QOverload<const QString&>::of( &QCompleter::activated ),
             this       , &CodeEditor::insertCompletion );

    // Card renderer + container chrome for the #include popup. The view is
    // shared with keyword completion: the delegate paints plain rows for
    // keyword items (no card roles) and rich cards for library items, and the
    // rounded/bordered frame below looks fine for both.
    QAbstractItemView* popup = m_completer->popup();
    popup->setMouseTracking( true );
    popup->setItemDelegate( new IncludeItemDelegate( this, popup ) );
    // Watch popup clicks so a hit on a card's "docs" pill opens the library's
    // info page instead of selecting/inserting the item.
    popup->viewport()->installEventFilter( this );
    popup->setStyleSheet(
        "QListView{"
        "  background: palette(base);"
        "  border: 1px solid rgba(127,127,127,90);"
        "  border-radius: 10px;"
        "  padding: 4px;"
        "  outline: 0;"
        "}"
        "QListView::item{ border: 0; }"
        // Keep the default highlight for plain keyword rows (a QSS frame can
        // otherwise blank it out). Card rows draw their own selection and don't
        // hit this rule (the delegate paints them without the base item path).
        "QListView::item:selected{"
        "  background: palette(highlight);"
        "  color: palette(highlighted-text);"
        "}"
    );

    // Debounce per-keystroke #include library searches: each keypress
    // restarts the timer, so only a typing pause triggers a server call.
    m_includeTimer = new QTimer( this );
    m_includeTimer->setSingleShot( true );
    m_includeTimer->setInterval( 250 );
    connect( m_includeTimer, &QTimer::timeout,
             this, &CodeEditor::requestIncludeLibraries );

    // Blinks the multi-cursor carets. While multi-cursor is active the native
    // caret is hidden (width 0) and we paint every caret ourselves off a single
    // phase, so primary + extras blink together. Runs only while extras exist.
    setCursorWidth( 2 );                       // spec: 2px caret
    m_baseCaretW = qMax( 1, cursorWidth() );
    m_caretTimer = new QTimer( this );
    m_caretTimer->setInterval( 530 );   // Qt's default cursorFlashTime cadence
    connect( m_caretTimer, &QTimer::timeout, this, &CodeEditor::blinkCarets );

    connect( this, &CodeEditor::blockCountChanged,
             this, &CodeEditor::updateLineNumberAreaWidth, Qt::UniqueConnection );

    connect( this, &CodeEditor::updateRequest,
             this, &CodeEditor::updateLineNumberArea, Qt::UniqueConnection);

    connect( this, &CodeEditor::cursorPositionChanged,
             this, &CodeEditor::onCursorPositionChanged, Qt::UniqueConnection);
    
    setLineWrapMode( QPlainTextEdit::NoWrap );
    updateLineNumberAreaWidth( 0 );
    applyLineSpacing();   // roomier default; typed lines inherit the format
    highlightCurrentLine();

    addPropGroup( { "type", {
        new StrProp <CodeEditor>("itemtype" ,"",""
                                , this, &CodeEditor::itemType, &CodeEditor::setItemType ),
            }, groupHidden} );

    QString enums = EditorWindow::self()->compilers().join(",")
            +","+EditorWindow::self()->assemblers().join(",");

    enums = "None,"+enums+";"+tr("None")+","+enums;

    addPropGroup( { tr("File Settings"), {
        new StrProp <CodeEditor>("Compiler", tr("Compiler"), enums
                                , this, &CodeEditor::compName, &CodeEditor::setCompName, 0, "enum"),

        new BoolProp<CodeEditor>("SaveAtClose", tr("Save Settings at file close"),""
                                , this, &CodeEditor::saveAtClose, &CodeEditor::setSaveAtClose ),

        new ComProperty("", "separator","","",0),

        new ComProperty("", tr("Actions after opening this file:"),"","",0),

        new BoolProp<CodeEditor>("LoadCompiler", tr("Load Compiler"),""
                                , this, &CodeEditor::loadCompiler, &CodeEditor::setLoadCompiler ),

        new BoolProp<CodeEditor>("LoadBreakp", tr("Load Breakpoints"),""
                                , this, &CodeEditor::loadBreakp, &CodeEditor::setLoadBreakp ),

        new BoolProp<CodeEditor>("OpenFiles", tr("Restore files"),""
                                , this, &CodeEditor::openFiles, &CodeEditor::setOpenFiles ),
    }, 0} );

    addPropGroup( { "Hidden", {
        //new StrProp <CodeEditor>("File", "File",""
        //                        , this, &CodeEditor::getFile, &CodeEditor::dummySetter, 0 ),

        new StrProp <CodeEditor>("Circuit", "Circuit",""
                                , this, &CodeEditor::circuit, &CodeEditor::setCircuit, 0 ),

        new StrProp <CodeEditor>("FileList", "FileList",""
                                , this, &CodeEditor::fileList, &CodeEditor::setFileList, 0 ),

        new StrProp <CodeEditor>("Breakpoints", "Breakpoints",""
                                , this, &CodeEditor::breakpoints, &CodeEditor::setBreakpoints, 0 ),
    }, groupHidden} );

    applyTheme();
}
CodeEditor::~CodeEditor()
{
    m_documents.removeAll( this );
}

void CodeEditor::setSyntaxFile( QString file )
{
    QStringList keyWords = m_hlighter->readSyntaxFile( file );
    addKeyWords( keyWords );
}

void CodeEditor::fileProps()
{
    if( !m_propDialog )
    {
        if( m_help == "" ) m_help = MainWindow::self()->getHelp( "codeeditor" );

        m_propDialog = new PropDialog( this, m_help );
        m_propDialog->setComponent( this, false );
    }
    m_propDialog->show();
}

QString CodeEditor::compName()
{
    if( m_compiler ) return m_compiler->compName();
    return "";
}

void CodeEditor::setCompName( QString name )
{
    if( name .isEmpty() ) return;

    if( m_compiler )
    {
        if( m_compiler->compName() == name  ) return ;
        delete m_compiler;
    }
    m_compiler = EditorWindow::self()->createDebugger( name , this );
    EditorWindow::self()->updateDoc();
}

QString CodeEditor::circuit()
{
    if( !m_openFiles ) return "";
    QString file = Circuit::self()->getFilePath();
    QDir fileDir = QFileInfo( m_file ).absoluteDir();
    file = fileDir.relativeFilePath( file );
    return file;
}
void CodeEditor::setCircuit( QString c )
{
    if( !m_openFiles ) return;
    QDir fileDir = QFileInfo( m_file ).absoluteDir();
    c = fileDir.absoluteFilePath( c );
    Circuit::self()->loadCircuit( c );
}

QString CodeEditor::breakpoints()
{
    if( !m_loadBreakp ) return "";
    QString brkListStr;
    for( int brk : m_brkPoints ) brkListStr.append( QString::number( brk )+"," );
    return brkListStr;
}

void CodeEditor::setBreakpoints( QString bp )
{
    if( !m_loadBreakp ) return;
    QStringList list = bp.split(",");
    list.removeAll("");
    for( QString brk : list ) addBreakPoint( brk.toInt() );
}

QString CodeEditor::fileList()
{
    if( !m_openFiles ) return "";
    QStringList list = EditorWindow::self()->getFiles();

    QString files;
    QDir fileDir = QFileInfo( m_file ).absoluteDir();
    for( QString file : list )
    {
        if( file == m_file ) continue;
        file = fileDir.relativeFilePath( file );
        files.append( file+",");
    }
    return files;
}

void CodeEditor::setFileList( QString fl )
{
    if( !m_openFiles ) return;
    QStringList fileList = fl.split(",");
    fileList.removeOne("");

    QDir fileDir = QFileInfo( m_file ).absoluteDir();
    for( QString file : fileList )
    {
        file = fileDir.absoluteFilePath( file );
        EditorWindow::self()->restoreFile( file );
    }
}

void  CodeEditor::addKeyWords( QStringList words )
{
    m_keyWords.append( words );

    QStringListModel* model = new QStringListModel( m_keyWords );
    m_completer->setModel( model );
}

void CodeEditor::setExtraTypes( QStringList types )
{
    m_hlighter->setExtraTypes( types );
}

void CodeEditor::setFunctions( QStringList words )
{
    m_keyWords.append( words );
    QStringListModel* model = new QStringListModel( m_keyWords + m_objects );
    m_completer->setModel( model );

    QStringList functs;
    for( QString func : words ) functs.append( func.split("(").first() );
    m_hlighter->addMembers( functs );
}

void CodeEditor::setMemberWords( QMap<QString, QStringList> mb )
{
    m_memberWords = mb;
   m_objects = mb.keys();

    QStringListModel* model = new QStringListModel( m_keyWords + m_objects );
    m_completer->setModel( model );

    m_hlighter->addObjects( m_objects );

    QStringList members;
    for( QString object : m_objects )
    {
        QStringList m = mb.value( object );
        for( QString member : m )
        {
            member = "."+member.split("(").first();
            if( !members.contains( member ) ) members.append( member );
        }
    }
    m_hlighter->setMembers( members );
}

void CodeEditor::insertCompletion( QString text )
{
    // #include selection: `text` is the library name (DisplayRole); insert the
    // full directive with its header. Handling it here (rather than via the
    // activated(QModelIndex) overload) avoids a double insertion, since
    // QCompleter emits both activated() overloads for one selection.
    if( m_includeMode ){ insertIncludeHeader( text ); return; }

    QTextCursor tc = textCursor();
    tc.select( QTextCursor::WordUnderCursor );
    tc.insertText( text );
    if( text.endsWith(")") && !text.endsWith("()") )
    {
        QString charact = "";
        while( charact != "(" ){
            tc.movePosition( QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
            if( tc.atStart() or (tc.positionInBlock() == 0) ) break;
            // selectedText() can be empty in WASM edge cases even when the
            // movePosition above succeeded; guard before [0] or Q_ASSERT
            // fires inside qt_message and aborts the wasm runtime.
            const QString sel = tc.selectedText();
            if( sel.isEmpty() ) break;
            charact = sel.left(1);
        }
        tc.removeSelectedText();
        tc.insertText( "()" );
        tc.movePosition( QTextCursor::PreviousCharacter, QTextCursor::MoveAnchor );
    }
    setTextCursor( tc );
}

void CodeEditor::complete( QKeyEvent* e )
{
    QString text = e->text();
    auto ctrlOrShift = e->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier);

    if( (ctrlOrShift && text.isEmpty()) || e->key() == Qt::Key_Delete)
    {
        return;
    }

    // #include <...> / "..." → drive the popup from the server library list
    // instead of the keyword model. Handled before the keyword logic and
    // returns early, so it never mixes with member/function completion.
    QString incQuery;
    if( includeContext( incQuery ) )
    {
        m_includeMode  = true;
        m_includeQuery = incQuery;

        if( incQuery.length() < 2 )      // too short: don't query/show yet
        {
            m_includeTimer->stop();
            m_completer->popup()->hide();
            return;
        }
        m_includeTimer->start();         // debounced server search for incQuery
        showIncludePopup();              // show suggestions gathered so far
        return;
    }
    else if( m_includeMode )             // cursor left the #include token
    {
        m_includeMode = false;
        m_includeQuery.clear();
        m_includeTimer->stop();
        m_completer->setCompletionMode( QCompleter::PopupCompletion );
        m_completer->setModel( new QStringListModel( m_keyWords + m_objects ) );
    }

    QString word = wordUnderCursor();

    QString lastChar = text.right(1);
    if( word.contains(".") )                // Check if we should match members
    {
        QStringList words = word.split(".");
        word = words.takeLast();
        QString object = words.takeLast();
        QStringList keyWords = m_memberWords.value( object );
        if( !keyWords.isEmpty() )       // This is an object with members
        {
            m_object = object;
            QStringListModel* model = new QStringListModel( keyWords );
            m_completer->setModel( model );
        }
        else m_completer->setModel( new QStringListModel( m_keyWords + m_objects ) );
    }
    else if( !m_object.isEmpty() )
    {
        m_completer->setModel( new QStringListModel( m_keyWords + m_objects ) );
        m_object.clear();
    }

    if( text.isEmpty() || (m_object.length()+word.length() < 2)  )
    {
        m_completer->popup()->hide();
        return;
    }

    if( word != m_completer->completionPrefix() )
    {
        m_completer->setCompletionPrefix( word  );
        m_completer->popup()->setCurrentIndex( m_completer->completionModel()->index(0, 0) );
    }

    auto cursRect = cursorRect();
    cursRect.setWidth(
        m_completer->popup()->sizeHintForColumn(0) +
        m_completer->popup()->verticalScrollBar()->sizeHint().width()
    );

    m_completer->complete( cursRect );
}

bool CodeEditor::includeContext( QString& query )
{
    // Match the text from the start of the line up to the cursor against an
    // unterminated #include directive, capturing the search text. e.g.
    // `  #include <Ser` or `#include "adafruit servo`. The capture is anything
    // that isn't the closing > / " (so spaces are allowed — the user can type
    // multi-word queries like "adafruit servo" to search name/author/desc),
    // and the end-anchor makes a closing bracket terminate the directive.
    QTextCursor tc = textCursor();
    const QString line = tc.block().text().left( tc.positionInBlock() );

    static const QRegularExpression incRe(
        QStringLiteral("^\\s*#\\s*include\\s*[<\"]([^<>\"]*)$") );

    const QRegularExpressionMatch m = incRe.match( line );
    if( !m.hasMatch() ) return false;
    query = m.captured( 1 );
    return true;
}

void CodeEditor::requestIncludeLibraries()
{
    if( !m_includeMode || m_includeQuery.length() < 2 ) return;
    if( m_compiler ) m_compiler->fetchIncludeLibraries( m_includeQuery );
}

void CodeEditor::setIncludeLibraries( QList<IncludeLib> libs, QString forQuery )
{
    m_includeLibs = libs;
    // Only repaint the popup if the user is still inside the same #include
    // prefix that produced this response (otherwise it's a stale reply).
    if( m_includeMode && forQuery == m_includeQuery ) showIncludePopup();
}

void CodeEditor::showIncludePopup()
{
    if( m_includeLibs.isEmpty() ){ m_completer->popup()->hide(); return; }

    // Each row: DisplayRole = library name (also the completion column, looked
    // up by insertIncludeHeader() to find the header); metadata carried in
    // custom roles for IncludeItemDelegate to render. Unfiltered: the server
    // already returned the matches for m_includeQuery (its ranking is fuzzier
    // than QCompleter's prefix filter), so show the list verbatim.
    QStandardItemModel* model = new QStandardItemModel( m_completer );
    for( const IncludeLib& lib : m_includeLibs )
    {
        QStandardItem* it = new QStandardItem( lib.name );
        it->setEditable( false );
        it->setData( lib.header,   HeaderRole );
        it->setData( lib.sentence, SentenceRole );
        it->setData( lib.author,   AuthorRole );
        it->setData( lib.version,  VersionRole );
        it->setData( lib.status,   StatusRole );
        it->setData( lib.link,     LinkRole );
        model->appendRow( it );
    }

    m_completer->setCompletionMode( QCompleter::UnfilteredPopupCompletion );
    m_completer->setModel( model );
    m_completer->setCompletionPrefix( m_includeQuery );
    m_completer->popup()->setCurrentIndex( m_completer->completionModel()->index(0, 0) );

    QRect cursRect = cursorRect();
    cursRect.setWidth(
        m_completer->popup()->sizeHintForColumn(0) +
        m_completer->popup()->verticalScrollBar()->sizeHint().width()
    );
    // The popup anchors to the bottom of this rect; the bare caret rect sits a
    // touch high and overlaps the line being typed, so drop it a few pixels.
    cursRect.setBottom( cursRect.bottom() + 6 );
    m_completer->complete( cursRect );
}

bool CodeEditor::eventFilter( QObject* obj, QEvent* event )
{
    // A library card has two click targets:
    //   • the teal "Add to Code" button → insert the header (the popup's normal
    //     activation, which also opens the resolving picker for multi-header
    //     libraries). We let that click fall through untouched.
    //   • anywhere else on the card → open the library's source page and DO NOT
    //     insert, so we swallow the click. Button geometry matches
    //     IncludeItemDelegate::addButtonRect() exactly.
    if( m_completer && obj == m_completer->popup()->viewport() )
    {
        QAbstractItemView* popup = m_completer->popup();
        auto isCardIdx = [popup]( const QModelIndex& idx ){
            return idx.isValid()
                && ( !idx.data( SentenceRole ).toString().isEmpty()
                  || !idx.data( AuthorRole   ).toString().isEmpty()
                  || !idx.data( HeaderRole   ).toString().isEmpty() );
        };
        auto onAddButton = [popup]( const QModelIndex& idx, const QPoint& pos ){
            return IncludeItemDelegate::addButtonRect( popup->visualRect( idx ), popup->font() )
                       .contains( pos );
        };

        if( event->type() == QEvent::MouseMove )
        {
            QMouseEvent* me = static_cast<QMouseEvent*>( event );
            QModelIndex idx = popup->indexAt( me->pos() );
            const bool card  = isCardIdx( idx );
            const bool onAdd = card && onAddButton( idx, me->pos() );
            if( idx != m_hoveredIndex || onAdd != m_hoveredOnAdd )
            {
                m_hoveredIndex = idx;
                m_hoveredOnAdd = onAdd;
                // Whole card is clickable (button = add, body = open source).
                popup->viewport()->setCursor( card ? Qt::PointingHandCursor : Qt::ArrowCursor );
                popup->viewport()->update();
            }
        }
        else if( event->type() == QEvent::Leave )
        {
            if( m_hoveredIndex.isValid() || m_hoveredOnAdd )
            {
                m_hoveredIndex = QModelIndex();
                m_hoveredOnAdd = false;
                popup->viewport()->setCursor( Qt::ArrowCursor );
                popup->viewport()->update();
            }
        }
        else if( event->type() == QEvent::MouseButtonPress
              || event->type() == QEvent::MouseButtonRelease )
        {
            QMouseEvent* me = static_cast<QMouseEvent*>( event );
            QModelIndex idx = popup->indexAt( me->pos() );
            if( isCardIdx( idx ) && !onAddButton( idx, me->pos() )
             && me->button() == Qt::LeftButton )
            {
                // Card body: open the library source, never insert. Act on
                // release; swallow both press and release so the popup neither
                // selects nor activates the item.
                if( event->type() == QEvent::MouseButtonRelease )
                {
                    const QString link = idx.data( LinkRole ).toString();
                    if( !link.isEmpty() ) QDesktopServices::openUrl( QUrl( link ) );
                }
                return true;
            }
            // Otherwise (the "Add to Code" button) fall through: the popup
            // activates the item → insertIncludeHeader() adds the header, and
            // opens the resolving dialog when the library ships several.
        }
    }
    return QPlainTextEdit::eventFilter( obj, event );
}

namespace {
// Shared chrome for the editor's modal cards (#includeHeadersDialog /
// #headerResolveDialog): the native WASM title bar reads dated, so the dialog
// is frameless (the .qss paints the card) and gets its own header row — bold
// title left, ✕ close right — over a hairline divider. The window stays
// OPAQUE: WA_TranslucentBackground doesn't composite on Qt-WASM (the whole
// dialog turned see-through), so the rounded corners are cut with a widget
// mask instead. All colours/typography come from the light/dark theme .qss.
class RoundedCardMask : public QObject
{
    public:
        using QObject::QObject;
        static constexpr qreal kRadius = 14.0;   // matches the .qss border-radius
    protected:
        bool eventFilter( QObject* obj, QEvent* e ) override
        {
            if( e->type() == QEvent::Resize || e->type() == QEvent::Show )
            {
                QWidget* w = static_cast<QWidget*>( obj );
                QPainterPath path;
                path.addRoundedRect( QRectF( w->rect() ), kRadius, kRadius );
                w->setMask( QRegion( path.toFillPolygon().toPolygon() ) );
            }
            return false;
        }
};
void makeDialogCard( QDialog* dlg, const QString& objectName )
{
    dlg->setObjectName( objectName );
    dlg->setWindowFlags( Qt::Dialog | Qt::FramelessWindowHint );
    dlg->installEventFilter( new RoundedCardMask( dlg ) );
}
QHBoxLayout* addDialogHeader( QDialog* dlg, QVBoxLayout* lay, const QString& title )
{
    QHBoxLayout* head = new QHBoxLayout();
    head->setContentsMargins( 28, 20, 20, 18 );
    head->setSpacing( 8 );

    QLabel* t = new QLabel( title, dlg );
    t->setObjectName( "dialogHeaderTitle" );
    head->addWidget( t );
    head->addStretch();

    QToolButton* close = new QToolButton( dlg );
    close->setObjectName( "dialogCloseBtn" );
    close->setText( QStringLiteral("✕") );
    close->setAutoRaise( true );
    close->setCursor( Qt::PointingHandCursor );
    QObject::connect( close, &QToolButton::clicked, dlg, &QDialog::reject );
    head->addWidget( close );

    lay->addLayout( head );

    QFrame* line = new QFrame( dlg );
    line->setObjectName( "dialogHeaderLine" );
    line->setFixedHeight( 1 );
    lay->addWidget( line );
    return head;
}
}

void CodeEditor::insertIncludeHeader( const QString& libName )
{
    // Recover the library's known headers (library names are unique in the
    // arduino index). `includes` is empty when the registry entry carried no
    // provides_includes; in that case we resolve the real headers from the
    // server instead of guessing one from the name.
    QStringList includes;
    for( const IncludeLib& lib : m_includeLibs )
        if( lib.name == libName ){ includes = lib.includes; break; }

    // Capture the include line the cursor is on now, before the popup closes
    // and an async resolve possibly rewrites it later.
    captureIncludeLineContext();
    resetIncludeMode();

    if( includes.isEmpty() )
    {
        // No headers in the index: ask the server, which installs the library
        // if needed and returns its true headers. Show a busy indicator until
        // the reply lands in setResolvedHeaders().
        m_pendingIncludeLib = libName;

        // Themed busy modal — the same frameless card chrome as the header
        // picker (#headerResolveDialog in the light/dark .qss): custom header
        // row with ✕, muted body line, slim indeterminate teal bar.
        if( !m_headerResolveDlg )
        {
            m_headerResolveDlg = new QDialog( this );
            makeDialogCard( m_headerResolveDlg, "headerResolveDialog" );
            m_headerResolveDlg->setWindowModality( Qt::WindowModal );
            m_headerResolveDlg->setWindowTitle( tr("Resolving headers") );

            QVBoxLayout* lay = new QVBoxLayout( m_headerResolveDlg );
            lay->setContentsMargins( 0, 0, 0, 0 );
            lay->setSpacing( 0 );

            addDialogHeader( m_headerResolveDlg, lay, tr("Resolving headers") );

            QVBoxLayout* body = new QVBoxLayout();
            body->setContentsMargins( 28, 22, 28, 26 );
            body->setSpacing( 6 );

            m_headerResolveLabel = new QLabel( m_headerResolveDlg );
            m_headerResolveLabel->setObjectName( "dialogSubtitle" );
            m_headerResolveLabel->setWordWrap( true );
            body->addWidget( m_headerResolveLabel );

            body->addSpacing( 12 );

            QProgressBar* bar = new QProgressBar( m_headerResolveDlg );
            bar->setRange( 0, 0 );          // indeterminate / busy
            bar->setTextVisible( false );
            bar->setFixedHeight( 6 );
            body->addWidget( bar );

            lay->addLayout( body );
            m_headerResolveDlg->setFixedWidth( 440 );
        }
        m_headerResolveLabel->setText( tr("Fetching the headers of %1 from the build server…").arg( libName ) );
        m_headerResolveDlg->show();

        if( m_compiler ) m_compiler->fetchLibraryHeaders( libName );
        return;
    }

    chooseAndInsertHeaders( libName, includes );
}

void CodeEditor::setResolvedHeaders( const QString& libName, const QStringList& headers )
{
    if( m_headerResolveDlg ) m_headerResolveDlg->hide();

    // Drop a stale reply for a selection the user has since superseded.
    if( !m_pendingIncludeLib.isEmpty() && libName != m_pendingIncludeLib ) return;
    m_pendingIncludeLib.clear();

    if( headers.isEmpty() )
    {
        m_outPane->appendLine( tr("Could not resolve headers for library: %1").arg( libName ) );
        return;
    }
    chooseAndInsertHeaders( libName, headers );
}

void CodeEditor::captureIncludeLineContext()
{
    QTextCursor tc = textCursor();
    const QString line = tc.block().text();
    m_inclBlock = tc.blockNumber();

    // Preserve the user's indentation and the bracket style (<...> vs "...")
    // they opened the directive with.
    const int hashPos = line.indexOf('#');
    m_inclLead = hashPos > 0 ? line.left( hashPos ) : QString();

    const int lt = line.indexOf('<');
    const int qt = line.indexOf('"');
    const bool quoted = ( qt >= 0 && (lt < 0 || qt < lt) );
    m_inclOpen  = quoted ? '"' : '<';
    m_inclClose = quoted ? '"' : '>';
}

void CodeEditor::resetIncludeMode()
{
    m_completer->popup()->hide();
    m_includeMode = false;
    m_includeQuery.clear();
    m_includeTimer->stop();
    m_hoveredIndex = QModelIndex();
    m_hoveredOnAdd = false;

    // Restore filtered keyword completion for subsequent typing.
    m_completer->setCompletionMode( QCompleter::PopupCompletion );
    m_completer->setModel( new QStringListModel( m_keyWords + m_objects ) );
}

void CodeEditor::chooseAndInsertHeaders( const QString& libName, const QStringList& headers )
{
    QStringList chosen;
    if( headers.size() == 1 ) chosen = headers;                  // nothing to choose
    else                      chosen = pickHeaders( libName, headers );

    if( chosen.isEmpty() ) return;   // user cancelled the picker
    writeIncludeLines( chosen );
}

QStringList CodeEditor::pickHeaders( const QString& libName, const QStringList& headers )
{
    // Modern modal card (mock: "Include headers"): custom header row, muted
    // prompt, a bordered scrollable list of separator-divided checkbox rows,
    // and a teal "Add to Code" + quiet "Cancel" footer. Styled entirely by the
    // light/dark theme .qss via #includeHeadersDialog — no inline styles.
    QDialog dlg( this );
    makeDialogCard( &dlg, "includeHeadersDialog" );
    dlg.setWindowTitle( tr("Include headers — %1").arg( libName ) );   // a11y/taskbar

    QVBoxLayout* lay = new QVBoxLayout( &dlg );
    lay->setContentsMargins( 0, 0, 0, 0 );
    lay->setSpacing( 0 );

    addDialogHeader( &dlg, lay, tr("Include headers — %1").arg( libName ) );

    QVBoxLayout* body = new QVBoxLayout();
    body->setContentsMargins( 28, 22, 28, 26 );
    body->setSpacing( 6 );

    QLabel* title = new QLabel( libName, &dlg );
    title->setObjectName( "dialogTitle" );
    body->addWidget( title );

    QLabel* sub = new QLabel( tr("This library provides multiple headers — "
                                 "select the ones you want to include in your code."), &dlg );
    sub->setObjectName( "dialogSubtitle" );
    sub->setWordWrap( true );
    body->addWidget( sub );

    body->addSpacing( 14 );

    // Bordered rounded list box; each row a full-width checkbox with a
    // hairline separator (border-bottom in the .qss). Scrolls past ~7 rows.
    QScrollArea* scroll = new QScrollArea( &dlg );
    scroll->setObjectName( "headerListBox" );
    scroll->setWidgetResizable( true );
    scroll->setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOff );

    QWidget* listW = new QWidget( scroll );
    listW->setObjectName( "headerListInner" );
    QVBoxLayout* rows = new QVBoxLayout( listW );
    rows->setContentsMargins( 6, 4, 6, 4 );
    rows->setSpacing( 0 );

    QList<QCheckBox*> boxes;
    for( const QString& h : headers )
    {
        QCheckBox* cb = new QCheckBox( h, listW );
        cb->setObjectName( "headerCheck" );
        cb->setChecked( true );           // all pre-checked
        cb->setCursor( Qt::PointingHandCursor );
        rows->addWidget( cb );
        boxes.append( cb );
    }
    scroll->setWidget( listW );
    // Fit the content, cap so long lists scroll inside the card.
    scroll->setFixedHeight( qMin( listW->sizeHint().height() + 10, 380 ) );
    body->addWidget( scroll );

    body->addSpacing( 20 );

    // Footer, right-aligned: [ Add to Code ] [ Cancel ] — primary first (mock).
    QHBoxLayout* foot = new QHBoxLayout();
    foot->setSpacing( 12 );
    foot->addStretch();

    QPushButton* add = new QPushButton( tr("Add to Code"), &dlg );
    add->setDefault( true );              // brand teal via QPushButton:default
    add->setCursor( Qt::PointingHandCursor );
    connect( add, &QPushButton::clicked, &dlg, &QDialog::accept );
    foot->addWidget( add );

    QPushButton* cancel = new QPushButton( tr("Cancel"), &dlg );
    cancel->setObjectName( "dialogCancelBtn" );
    cancel->setCursor( Qt::PointingHandCursor );
    connect( cancel, &QPushButton::clicked, &dlg, &QDialog::reject );
    foot->addWidget( cancel );

    body->addLayout( foot );
    lay->addLayout( body );

    dlg.setFixedWidth( 560 );

    if( dlg.exec() != QDialog::Accepted ) return {};

    QStringList chosen;
    for( int i = 0; i < boxes.size(); ++i )
        if( boxes.at(i)->isChecked() ) chosen.append( headers.at(i) );
    return chosen;
}

void CodeEditor::writeIncludeLines( const QStringList& headers )
{
    if( headers.isEmpty() ) return;

    // Rewrite the captured include line, expanding it to one #include per
    // chosen header (the user typed only the first one).
    QTextBlock block = ( m_inclBlock >= 0 )
                     ? document()->findBlockByNumber( m_inclBlock )
                     : textCursor().block();
    if( !block.isValid() ){ m_inclBlock = -1; return; }

    QStringList lines;
    for( const QString& h : headers )
        lines.append( m_inclLead + "#include " + m_inclOpen + h + m_inclClose );

    QTextCursor tc( block );
    tc.beginEditBlock();
    tc.movePosition( QTextCursor::StartOfBlock );
    tc.movePosition( QTextCursor::EndOfBlock, QTextCursor::KeepAnchor );
    tc.insertText( lines.join( "\n" ) );
    tc.endEditBlock();
    setTextCursor( tc );           // cursor ends after the last closing bracket

    m_inclBlock = -1;
}

QString CodeEditor::wordUnderCursor()
{
    QTextCursor tc = textCursor();
    //tc.select( QTextCursor::WordUnderCursor );
    //return tc.selectedText();

    bool isStartOfWord = false;
    if( tc.atStart() || (tc.positionInBlock() == 0) )
        isStartOfWord = true;

    while( !isStartOfWord ){
        tc.movePosition( QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor);
        if( tc.atStart() or (tc.positionInBlock() == 0) )
            isStartOfWord = true;
        else {
            // selectedText() can be empty in WASM edge cases even when the
            // movePosition above appeared to succeed; bare [0] would hit
            // Q_ASSERT inside QString → qFatal → wasm abort.
            const QString sel = tc.selectedText();
            if( sel.isEmpty() || sel.at(0).isSpace() )
                isStartOfWord = true;
        }
    }
    return tc.selectedText().trimmed();
}

// Decode an Intel HEX text image into the flat byte array it describes.
// Returns false when `text` is not Intel HEX (no ':' records), so the caller
// can fall back to dumping the raw file bytes.
static bool decodeIntelHex( const QByteArray& text, QByteArray& out )
{
    bool any = false;
    uint32_t base = 0;          // upper 16 bits set by extended-address records
    for( const QByteArray& rawLine : text.split('\n') )
    {
        QByteArray line = rawLine.trimmed();
        if( line.isEmpty() || line.at(0) != ':' ) continue;
        if( line.size() < 11 ) continue;                 // : + len + addr + type
        bool ok = false;
        int len  = line.mid(1,2).toInt( &ok, 16 ); if( !ok ) continue;
        int addr = line.mid(3,4).toInt( &ok, 16 ); if( !ok ) continue;
        int type = line.mid(7,2).toInt( &ok, 16 ); if( !ok ) continue;
        if( line.size() < 9 + len*2 ) continue;          // truncated record

        if( type == 0x00 ){                              // data record
            any = true;
            uint32_t off = base + addr;
            if( off + len > (uint32_t)out.size() ) out.resize( off + len );
            for( int i=0; i<len; ++i )
                out[off+i] = (char)line.mid( 9 + i*2, 2 ).toInt( &ok, 16 );
        }
        else if( type == 0x02 )                          // extended segment
            base = line.mid(9,4).toInt( &ok, 16 ) << 4;
        else if( type == 0x04 )                          // extended linear
            base = line.mid(9,4).toInt( &ok, 16 ) << 16;
        else if( type == 0x01 ) break;                   // end of file
    }
    return any;
}

// Stock SimulIDE firmware view: the raw Intel-HEX text with hex.syntax
// highlighting (re-themed to our palette via Theme::editorToken), read-only.
// This is what the .hex tabs use today; the polished hexdump viewer below
// (setHexDumpContent) is preserved for future use.
void CodeEditor::setHexContent( const QByteArray& content )
{
    m_hexText   = true;    // read-only firmware tab (isHexViewer() semantics)
    m_hexViewer = false;   // ... but rendered as normal syntax-highlighted text

    setReadOnly( true );
    setSaveAtClose( false );

    setFont( m_font );
    setPlainText( QString::fromUtf8( content ) );
    setSyntaxFile( "hex.syntax" );                 // Intel-HEX record highlighting
    if( m_hlighter ){ m_hlighter->applyTheme(); m_hlighter->rehighlight(); }  // themed colours
    document()->setModified( false );

    applyLineSpacing();
    updateLineNumberAreaWidth( 0 );                // normal line-number gutter
    highlightCurrentLine();
}

void CodeEditor::setHexDumpContent( const QByteArray& content )
{
    m_hexText = false;
    // Prefer the decoded firmware image; fall back to the raw file bytes for
    // non-Intel-HEX content so the viewer always shows something sensible.
    QByteArray bytes;
    if( !decodeIntelHex( content, bytes ) ) bytes = content;

    const int size = bytes.size();

    // Offset column: 8 hex digits (full address), widened further for very
    // large images so the columns always stay aligned.
    int offW = 8;
    for( int s = size; s > 0xFFFFFFF; s >>= 4 ) ++offW;

    const QString gap1 = "  ";    // gap after the offset column
    const QString gap2 = "   ";    // gap before the ASCII gutter

    // Separator before byte `col`: nothing for the first, a wider gap at the
    // 8|8 group boundary, a single space otherwise — so each row reads as two
    // tidy groups of eight, like a classic hex editor.
    auto sep = []( int col )->QString {
        if( col == 0 ) return QString();
        return col == 8 ? QStringLiteral("   ") : QStringLiteral(" ");
    };

    QString out;
    out.reserve( size*4 + 256 );

    // Column-index header (00 01 .. 0F) aligned to the byte columns. It is NOT
    // part of the document — it's painted in the pinned HexHeaderArea so it stays
    // put while scrolling — so data row N is block N (offset N*16), no header row.
    m_hexHeaderText = QString( offW, ' ' ) + gap1;
    for( int c=0; c<16; ++c ){
        m_hexHeaderText += sep( c );
        m_hexHeaderText += QString("%1").arg( c, 2, 16, QChar('0') ).toUpper();
    }

    // One row per 16 bytes: OFFSET | hex bytes | ASCII gutter.
    for( int row=0; row<size; row += 16 )
    {
        out += QString("%1").arg( row, offW, 16, QChar('0') ).toUpper() + gap1;

        QString ascii;
        for( int col=0; col<16; ++col ){
            out += sep( col );
            if( row+col < size ){
                uint8_t b = (uint8_t)bytes.at( row+col );
                out += QString("%1").arg( b, 2, 16, QChar('0') );   // lowercase data
                ascii += ( b>=0x20 && b<0x7F ) ? QChar(b) : QChar('.');
            }else{
                out   += "  ";     // pad missing byte so the hex columns stay aligned
                ascii += ' ';      // and the ASCII gutter keeps its 16-char width
            }
        }
        // ASCII wrapped in |…| pipes (classic `hexdump -C`), a fixed 16-wide
        // field so the closing pipe lines up on every row, partial last row too.
        out += gap2 + '|' + ascii + '|' + '\n';
    }
    if( size == 0 ) out = tr("(empty firmware)");

    // Plain background: never render whitespace markers (the grey/yellow space
    // dots) in the firmware viewer, regardless of the global "show spaces"
    // setting. This MUST happen before setPlainText() — setDefaultTextOption()
    // only affects text laid out afterwards, so clearing it later would leave
    // the already-rendered dump with markers still on.
    m_hexViewer    = true;
    m_hexOffW      = offW;          // remember the address width for pos↔byte maths
    m_hexByteCount = size;

    // Column alignment is only as good as the font: force a guaranteed-loaded
    // fixed-pitch face (keeping the current pixel size) so every glyph — 0, f,
    // e — has identical advance and the columns never drift.
    QFont hf = font();
    hf.setFamilies({ Theme::monoFamily(), "monospace" });
    hf.setStyleHint( QFont::Monospace );
    hf.setFixedPitch( true );
    setFont( hf );
    applyLineSpacing();             // collapse line spacing to 0 for the hex dump

    QTextOption opt = document()->defaultTextOption();
    opt.setFlags( opt.flags() & ~QTextOption::ShowTabsAndSpaces );
    document()->setDefaultTextOption( opt );

    setReadOnly( true );            // not editable: inspection only
    setSaveAtClose( false );        // never write the dump back over the .hex
    setPlainText( out );
    document()->setModified( false );

    // Detach the code syntax highlighter: the dump is not source, and a live
    // highlighter would fight the static address/ASCII colouring below (which
    // it can't reproduce). applyHexFormats() paints the column roles once.
    if( m_hlighter ) m_hlighter->setDocument( nullptr );
    applyHexFormats();
    document()->setModified( false );   // formatting must not flag the tab dirty

    // Live hover needs move events even with no button pressed.
    setMouseTracking( true );
    viewport()->setMouseTracking( true );

    // Reserve the top margin (updateLineNumberAreaWidth also sets the top inset
    // now) and show + position the pinned column header.
    updateLineNumberAreaWidth( 0 );   // collapse line gutter + reserve header row
    QRect cr = contentsRect();
    m_hexHeader->setGeometry( cr.left(), cr.top(), cr.width(), hexHeaderHeight() );
    m_hexHeader->show();
    m_hexHeader->update();
}

// Char index of the first hex digit of byte column `c` within a data row.
// Layout per row: OFFSET(offW) + gap1(2) + [ sep(i) + 2 hex ]*16 + gap2(3) + ascii.
// sep(i) = i==0 ? 0 : i==8 ? 3 : 1  (the wide gap splits the two 8-byte groups).
int CodeEditor::hexHexStart( int c ) const
{
    int start = m_hexOffW + 2;                 // past the address + gap1
    for( int i=0; i<c; ++i ) start += ( i==0 ? 0 : i==8 ? 3 : 1 ) + 2;
    start += ( c==0 ? 0 : c==8 ? 3 : 1 );      // separator immediately before byte c
    return start;
}

// Which byte column (0..15) the character at `posInBlock` belongs to, whether it
// sits on the hex pair or on the matching ASCII glyph. -1 if neither (gaps, the
// address, the header row's own columns are handled by the caller via block 0).
int CodeEditor::hexColAtPos( const QString& line, int pos ) const
{
    for( int c=0; c<16; ++c ){
        const int hs = hexHexStart( c );
        if( pos >= hs && pos < hs+2 ) return c;
    }
    const int as = hexAsciiStart();
    if( pos >= as && pos < as+16 && pos < line.length() ) return pos - as;
    return -1;
}

// Colour the address column (muted) and the ASCII gutter (distinct tone) once;
// the hex bytes keep the default editor foreground. The 00..0F header is not in
// the document (it's the pinned HexHeaderArea), so every block is a data row.
// Runs on a read-only doc with the highlighter detached, so the formats stick.
void CodeEditor::applyHexFormats()
{
    QTextCharFormat addrFmt;  addrFmt.setForeground(  Theme::hexAddress() );
    QTextCharFormat asciiFmt; asciiFmt.setForeground( Theme::hexAscii() );

    const int asciiStart = hexAsciiStart();
    QTextCursor cur( document() );
    for( QTextBlock b = document()->firstBlock(); b.isValid(); b = b.next() )
    {
        const int start = b.position();
        const int len   = b.length() - 1;      // minus the block separator
        if( len <= 0 ) continue;

        // Address column.
        cur.setPosition( start );
        cur.setPosition( start + qMin( m_hexOffW, len ), QTextCursor::KeepAnchor );
        cur.setCharFormat( addrFmt );
        // ASCII gutter incl. its |…| pipes (to end of line), as one muted unit.
        if( len > asciiStart-1 ){
            cur.setPosition( start + asciiStart-1 );   // the leading '|'
            cur.setPosition( start + len, QTextCursor::KeepAnchor );
            cur.setCharFormat( asciiFmt );
        }
    }
}

// Byte offset for the status bar: hovered byte if any, else the text cursor's.
// The header isn't in the document, so data row == blockNumber (16 bytes each).
int CodeEditor::hexCursorOffset() const
{
    int block, col;
    if( !hexActiveByte( block, col ) ) return -1;
    return block*16 + col;
}

// The "active" byte drives the highlight + status: prefer the live hover, fall
// back to wherever the (invisible, read-only) text cursor last landed on click.
bool CodeEditor::hexActiveByte( int& block, int& col ) const
{
    int bl = -1, bc = -1;
    if( m_hexHoverBlock >= 0 && m_hexHoverCol >= 0 ){
        bl = m_hexHoverBlock; bc = m_hexHoverCol;
    }else{
        QTextCursor c = textCursor();
        bl = c.blockNumber();
        bc = hexColAtPos( c.block().text(), c.positionInBlock() );
    }
    if( bl < 0 || bc < 0 ) return false;
    if( bl*16 + bc >= m_hexByteCount ) return false;      // padding slot past EOF
    block = bl; col = bc; return true;
}

// Row band + accent chip on the active byte and its ASCII twin, kept in sync so
// hovering a hex pair lights its character and vice-versa.
void CodeEditor::hexHighlight()
{
    QList<QTextEdit::ExtraSelection> sels;
    int block, col;
    if( hexActiveByte( block, col ) )
    {
        QTextBlock b = document()->findBlockByNumber( block );
        if( b.isValid() )
        {
            // Full-width row band.
            QTextEdit::ExtraSelection row;
            row.format.setBackground( Theme::hexRowHighlight() );
            row.format.setProperty( QTextFormat::FullWidthSelection, true );
            row.cursor = QTextCursor( b );
            row.cursor.clearSelection();
            sels.append( row );

            // Accent chip: the hex pair + its ASCII glyph.
            const int base = b.position();
            auto chip = [&]( int from, int count ){
                if( from < 0 || count <= 0 ) return;
                QTextEdit::ExtraSelection s;
                s.format.setBackground( Theme::hexByteAccent() );
                s.format.setForeground( Theme::hexByteAccentText() );
                s.cursor = QTextCursor( document() );
                s.cursor.setPosition( base + from );
                s.cursor.setPosition( base + from + count, QTextCursor::KeepAnchor );
                sels.append( s );
            };
            chip( hexHexStart( col ), 2 );          // the two hex digits
            chip( hexAsciiStart() + col, 1 );       // the ASCII character
        }
    }
    if( m_found.size() ) sels.append( m_found );    // keep find/replace matches
    setExtraSelections( sels );
    viewport()->update();
}

void CodeEditor::mouseMoveEvent( QMouseEvent* event )
{
    if( m_hexViewer )
    {
        QTextCursor c = cursorForPosition( event->pos() );
        int block = c.blockNumber();
        int col   = ( block >= 0 ) ? hexColAtPos( c.block().text(), c.positionInBlock() ) : -1;
        if( block != m_hexHoverBlock || col != m_hexHoverCol ){
            m_hexHoverBlock = ( col >= 0 ) ? block : -1;
            m_hexHoverCol   = col;
            hexHighlight();
        }
    }
    QPlainTextEdit::mouseMoveEvent( event );
}

void CodeEditor::leaveEvent( QEvent* event )
{
    if( m_hexViewer && m_hexHoverCol != -1 ){
        m_hexHoverBlock = -1;
        m_hexHoverCol   = -1;
        hexHighlight();
    }
    QPlainTextEdit::leaveEvent( event );
}

void CodeEditor::setFile( QString filePath )
{
    if( m_file == filePath ) return;
    m_file = filePath;
    m_id = getFileName( m_file );

    m_numLines = document()->blockCount();

    if( m_compiler ) delete m_compiler;
    m_compiler = nullptr;
    loadConfig();

    m_outPane->appendLine( "-------------------------------------------------------" );
    m_outPane->appendLine( tr(" File: ")+filePath+"\n" );

    QDir::setCurrent( m_file );
    QString extension = getFileExt( filePath );
    QString code = "00";

    if( extension == ".gcb" )
    {
        setSyntaxFile("gcbasic.syntax");
        if( !m_compiler ) m_compiler = EditorWindow::self()->createDebugger( "GcBasic", this );
    }
    else if( extension == ".cpp"
          || extension == ".c"
          || extension == ".ino"
          || extension == ".h"
          || extension == ".as" )
    {
        setSyntaxFile("cpp.syntax");
        if( extension == ".ino" )
        {   if( !m_compiler ) m_compiler = EditorWindow::self()->createDebugger( "Arduino", this );}
        else if( extension == ".as" )
        {   if( !m_compiler ) m_compiler = EditorWindow::self()->createDebugger( "AScript", this );}
        else if( extension == ".cpp" || extension == ".c") code = "10";
    }
    /*else if( extension == ".s" )
    {
        setSyntaxFile( "avrasm.syntax" );
        m_compiler = EditorWindow::self()->createDebugger( "Avrgcc-asm", this );
    }*/
    else if( extension == ".a51" ) // 8051
    {
        m_outPane->appendLine( "I51 asm\n" );
        setSyntaxFile("i51asm.syntax");
    }
    else if( extension == ".asm" ) // We should identify if pic, avr or i51 asm
    {
        m_outPane->appendText( tr("File recognized as: ") );

        int type = getSyntaxCoincidences();
        if( type == 1 )   // Is Pic
        {
            m_outPane->appendLine( "Pic asm\n" );
            setSyntaxFile("pic14asm.syntax");
        }
        else if( type == 2 )  // Is Avr
        {
            m_outPane->appendLine( "Avr asm\n" );
            setSyntaxFile("avrasm.syntax");
        }
        else if( type == 3 )  // Is 8051
        {
            m_outPane->appendLine( "I51 asm\n" );
            setSyntaxFile("i51asm.syntax");
        }
        else m_outPane->appendLine( "Unknown asm\n" );
    }
    else if( extension == ".xml"
         ||  extension == ".html"
         ||  extension == ".package"
         ||  extension == ".mcu"
         ||  extension == ".sim2"
         ||  extension == ".sim1"
         ||  extension == ".simu" )
    {
        setSyntaxFile("xml.syntax");
    }
    else if( getFileName( m_file ).toLower() == "makefile"  )
    {
        setSyntaxFile("makef.syntax");
    }
    else if( extension == ".hex"
         ||  extension == ".ihx" )
    {
        setFont( m_font );
        setSyntaxFile("hex.syntax");
    }
    else if( extension == ".js" )
    {
        setSyntaxFile("js.syntax");
    }
    /*else if( extension == ".sac" )
    {
        //m_compiler = new B16AsmDebugger( this, m_outPane );
    }*/
    if( !m_compiler ) m_compiler = EditorWindow::self()->createDebugger( "None", this, code );
    m_outPane->appendLine( "-------------------------------------------------------" );
}

int CodeEditor::getSyntaxCoincidences()
{
    QStringList lines = fileToStringList( m_file, "CodeEditor::getSintaxCoincidences" );

    double avr=1, pic=1, i51=1; // Avoid divide by 0
    int nlines = 0;
    int matches = 0;

    for( QString line : lines )
    {
        QStringList words = line.toLower().replace("\t", " ").split(" ");
        words.removeAll("");
        if( words.isEmpty() ) continue;
        line = words.first();
        if( line.contains(":") )
        {
            if( words.size() > 1 ) line = words.at(1);
            else continue;
        }
        if( line.isEmpty()
         || line.startsWith("#")
         || line.startsWith(";")
         || line.startsWith(".") ) continue;

        for( QString instruction : m_avrInstr )
        { if( line.contains( QRegularExpression( "\\b"+instruction+"\\b" ) )) {avr++; matches++;} }
        for( QString instruction : m_picInstr )
        { if( line.contains( QRegularExpression( "\\b"+instruction+"\\b" ) )) {pic++; matches++;} }
        for( QString instruction : m_i51Instr )
        { if( line.contains( QRegularExpression( "\\b"+instruction+"\\b" ) )) {i51++; matches++;} }
        if( matches > 200 || ++nlines > 400 ) break;
    }
    if( matches == 0 ) return 0;
    int result = 0;
    pic = matches/pic; avr = matches/avr; i51 = matches/i51;

    if     ( pic < 3 && pic < avr && pic < i51 ) result = 1;
    else if( avr < 3 && avr < pic && avr < i51 ) result = 2;
    else if( i51 < 3 && i51 < pic && i51 < avr ) result = 3;

    return result;
}

bool CodeEditor::compile( bool debug )
{
#ifdef __EMSCRIPTEN__
    // WASM: saveAs() triggers a browser download and does not stage the buffer
    // on MEMFS, so calling save() here is both unhelpful (no file written) and
    // user-hostile (extra download per Compile click). The compiler reads the
    // source directly from the editor buffer instead.
    document()->setModified( false );
#else
    if( document()->isModified() )
    {
        if( !EditorWindow::self()->save() )
        {
            m_outPane->appendLine( "Error: File not saved" );
            return false;
    }   }
#endif
    m_outPane->appendLine( "-------------------------------------------------------" );
    m_outPane->appendLine( tr("INFO: Compiling %1...\n").arg( QFileInfo( m_file ).fileName() ) );
    if( CircuitWidget::self() ) CircuitWidget::self()->setMsg( " "+tr("Compiling")+" ", 3 );
    m_errors.clear();
    m_warnings.clear();
    m_diagnostics.clear();
    highlightCurrentLine();   // drop stale squiggles from the previous build
#ifdef __EMSCRIPTEN__
    // Bypass per-language overrides (InoDebugger, SdccDebugger, asDebugger)
    // that all assume a host toolchain. The remote build endpoint accepts the
    // raw source; selection of the actual toolchain happens server-side.
    int error = m_compiler->remoteCompile( debug );
#else
    int error = m_compiler->compile( debug );
#endif
    update();

#ifndef __EMSCRIPTEN__
    if( error == 0 )
    {
        m_outPane->appendLine( tr("SUCCESS: Compilation successful.") );
        if( CircuitWidget::self() )
        {
            if( Simulator::self()->isRunning() ) CircuitWidget::self()->setMsg( " "+tr("Running")+" ", 0 );
            else                                 CircuitWidget::self()->setMsg( "", 1 );
        }
        return true;
    }
    m_outPane->appendLine( tr("ERROR: Compilation failed (Compilation Error).") );
    if( CircuitWidget::self() ) CircuitWidget::self()->setMsg( " "+tr("Compilation Error")+" ", 2 );
    if( error > 0 ) // goto error line number
    {
        setTextCursor( QTextCursor(document()->findBlockByNumber( error-1 )));
        ensureCursorVisible();
    }
    else
    {
        m_outPane->appendLine( "\n"+tr("     WARNING: Compilation Not Done")+"\n" );
    }
#else
    if( error == 0 ) return true;
    m_outPane->appendLine( tr("ERROR: Compilation failed (Compilation Error).") );
    if( CircuitWidget::self() ) CircuitWidget::self()->setMsg( " "+tr("Compilation Error")+" ", 2 );
#endif
    return false;
}

void CodeEditor::addBreakPoint( int line )
{
    if( EditorWindow::self()->debugState() == DBG_RUNNING ) return;
    if( EditorWindow::self()->debugState() > DBG_STOPPED )
        line = EditorWindow::self()->debugger()->getValidLine( {m_file, line} );
    if( line > 0 && !m_brkPoints.contains( line ) )
    {
        //QTextBlock block = document()->findBlockByNumber( line-1 );
        //UserData* data = (UserData*)block.userData();
        //if( !data ) data = new UserData();
        //data->breakp = true;
        //block.setUserData( data );

        m_brkPoints.append( line );
        update();
    }
}

void CodeEditor::remBreakPoint( int line )
{
    m_brkPoints.removeOne( line );
    //QTextBlock block = document()->findBlockByNumber( line-1 );
    //UserData* data = (UserData*)block.userData();
    //data->breakp = false;
    update();
}

void CodeEditor::startDebug()
{
    setReadOnly( true );
    QList<int> brkPoints;
    for( int line : m_brkPoints )
    {
        line = EditorWindow::self()->debugger()->getValidLine( {m_file, line} );
        if( line > 0 && !brkPoints.contains( line ) ) brkPoints.append( line );
    }
    m_brkPoints = brkPoints;
    update();
}

void CodeEditor::stopDebug()
{
    setReadOnly( false );
    setDebugLine( 0 );
    update();
}

void CodeEditor::showMsg( QString msg )
{
    m_outPane->appendLine( msg+"\n" );
}

void CodeEditor::updateScreen()
{
    setTextCursor( QTextCursor(document()->findBlockByLineNumber( m_debugLine-1 )));
    ensureCursorVisible();
    update();
}

void CodeEditor::keyPressEvent( QKeyEvent* event )
{
    // Read-only firmware viewer: the custom handlers below insert text via the
    // cursor, which bypasses the read-only flag. Defer to the base class, which
    // honours it (allows navigation/copy, blocks edits).
    if( isReadOnly() ){ QPlainTextEdit::keyPressEvent( event ); return; }

    if( m_completer && m_completer->popup()->isVisible() && event->key() == Qt::Key_Return )
    {
        event->ignore();
        return;
    }

    // ---- VS Code line-editing commands (handled before the chain below) ----
    const Qt::KeyboardModifiers mods = event->modifiers();
    const bool ctrl  = mods & Qt::ControlModifier;
    const bool alt   = mods & Qt::AltModifier;
    const bool shift = mods & Qt::ShiftModifier;
    const int  key   = event->key();

    // ---- Multi-cursor gestures (may start from a single cursor) ----
    if( ctrl && alt && (key == Qt::Key_Up || key == Qt::Key_Down) )
    {
        addCursorVertical( key == Qt::Key_Up );   // Ctrl+Alt+Up/Down: add caret above/below
        return;
    }
    if( ctrl && !alt && key == Qt::Key_D )        // Ctrl/Cmd+D: add next occurrence
    {
        addNextOccurrence();
        return;
    }
    if( ctrl && shift && key == Qt::Key_L )       // Ctrl/Cmd+Shift+L: select all occurrences
    {
        selectAllOccurrences();
        return;
    }
    // While extra cursors are live, route editing/movement to all of them.
    if( !m_extraCursors.isEmpty() && handleMultiCursorKey( event ) ) return;

    if( alt && !ctrl && (key == Qt::Key_Up || key == Qt::Key_Down) )
    {
        const bool up = ( key == Qt::Key_Up );
        if( shift ) duplicateLines( up );   // Shift+Alt+Up/Down: copy line(s)
        else        moveLines( up );        // Alt+Up/Down: move line(s)
        return;
    }
    if( ctrl && !alt && key == Qt::Key_Slash )   // Ctrl+/: toggle line comment
    {
        toggleLineComment();
        return;
    }
    if( ctrl && !alt && key == Qt::Key_F )   // Ctrl/Cmd+F: inline find
    {
        openFindBar( false );
        return;
    }
    if( ctrl && !alt && key == Qt::Key_H )   // Ctrl/Cmd+H: inline find + replace
    {
        openFindBar( true );
        return;
    }

    if( event->key() == Qt::Key_Plus && (event->modifiers() & Qt::ControlModifier) )
    {
        EditorWindow::self()->scaleFont( 1 );
    }
    else if( event->key() == Qt::Key_Minus && (event->modifiers() & Qt::ControlModifier) )
    {
        EditorWindow::self()->scaleFont( -1 );
    }
    else if( event->key() == Qt::Key_Tab )
    {
        if( textCursor().hasSelection() ) indentSelection( false );
        else                              insertPlainText( m_tab );
    }
    else if( event->key() == Qt::Key_Backtab )
    {
        if( textCursor().hasSelection() ) indentSelection( true );
        else textCursor().movePosition( QTextCursor::PreviousCharacter, QTextCursor::MoveAnchor , m_tab.size() );
    }
    else
    {
        QString indent;
        bool extraIndent = false;
        bool indentBrackect = false;
        if( event->key() == Qt::Key_Return )
        {
            QTextCursor tc = textCursor();

            int n0 = 0;
            int n = m_tab.size();
            QString line = tc.block().text();

            while(1)
            {
                QString part = line.mid( n0, n );
                if( part == m_tab ) { n0 += n; indent += m_tab; }
                else break;
            }

            if( tc.positionInBlock() != 0 ) // Indent brackets
            {
                tc.movePosition( QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor );
                if( tc.selectedText() == "{" ) extraIndent = true;
                tc.movePosition( QTextCursor::NextCharacter, QTextCursor::MoveAnchor );

                if( extraIndent ){
                    tc.movePosition( QTextCursor::NextCharacter, QTextCursor::KeepAnchor );
                    if( tc.selectedText() == "}" ) indentBrackect = true;
                    tc.movePosition( QTextCursor::PreviousCharacter, QTextCursor::MoveAnchor );
                }
            }
        }
        QPlainTextEdit::keyPressEvent( event );

        if( event->key() == Qt::Key_Return )
        {
            insertPlainText( indent );
            if( extraIndent ){
                if( indentBrackect ){
                    insertPlainText( "\n"+indent );
                    moveCursor( QTextCursor::MoveOperation::PreviousBlock );
                    moveCursor( QTextCursor::MoveOperation::EndOfBlock );
                }
                insertPlainText( m_tab );
            }
        }else{
            QString text = event->text();
            for( int i=0; i<pairs.size(); ++i )  // Auto close pairs
            {
                QPair<QString, QString> pair = pairs.at(i);
                if( pair.first != text ) continue;
                if( !(m_autoClose & 1<<i) ) continue;
                insertPlainText( pair.second );
                moveCursor( QTextCursor::MoveOperation::Left );
                break;
            }
        }
        if( m_completer ) complete( event );
    }
}

void CodeEditor::deleteSelected()
{
    textCursor().insertText( "" );
}

void CodeEditor::contextMenuEvent( QContextMenuEvent* event )
{
    QMenu menu;

    // Read-only firmware viewer: only offer non-mutating actions. Editing
    // entries (and Reload, which would replace the dump with the raw file)
    // don't apply here.
    if( isReadOnly() )
    {
        QAction* copyAction = menu.addAction(Theme::icon(":/copy.svg"),tr("Copy")+"\tCtrl+C");
        connect( copyAction, &QAction::triggered, this, &CodeEditor::copy, Qt::UniqueConnection );
        copyAction->setEnabled( textCursor().hasSelection() );

        QAction* selectAllAction = menu.addAction( tr("Select All")+"\tCtrl+A");
        connect( selectAllAction, &QAction::triggered, this, &CodeEditor::selectAll, Qt::UniqueConnection );

        menu.exec( event->globalPos() );
        return;
    }

    QAction* undoAction = menu.addAction(Theme::icon(":/undo.svg"),tr("Undo")+"\tCtrl+Z");
    connect( undoAction, &QAction::triggered,
              this, &CodeEditor::undo, Qt::UniqueConnection );

    QAction* redoAction = menu.addAction(Theme::icon(":/redo.svg"),tr("Redo")+"\tCtrl+Y");
    connect( redoAction, &QAction::triggered,
              this, &CodeEditor::redo, Qt::UniqueConnection );

    menu.addSeparator();

    QAction* cutAction = menu.addAction(Theme::icon(":/cut.svg"),tr("Cut")+"\tCtrl+X");
    connect( cutAction, &QAction::triggered,
                  this, &CodeEditor::cut, Qt::UniqueConnection );

    QAction* copyAction = menu.addAction(Theme::icon(":/copy.svg"),tr("Copy")+"\tCtrl+C");
    connect( copyAction, &QAction::triggered,
                   this, &CodeEditor::copy, Qt::UniqueConnection );

    QAction* pasteAction = menu.addAction(Theme::icon(":/paste.svg"),tr("Paste")+"\tCtrl+V");
    connect( pasteAction, &QAction::triggered,
                    this, &CodeEditor::paste, Qt::UniqueConnection );

    QAction* removeAction = menu.addAction( Theme::icon(":/remove.svg"),tr("Remove") );
    connect( removeAction, &QAction::triggered,
                     this, &CodeEditor::deleteSelected, Qt::UniqueConnection );

    if( !textCursor().hasSelection() ) removeAction->setDisabled( true );

    menu.addSeparator();

    QAction* reloadAction = menu.addAction(Theme::icon(":/reload.svg"), tr("Reload Document")+"\tCtrl+R");
    connect( reloadAction, &QAction::triggered,
             EditorWindow::self(), &EditorWindow::reload, Qt::UniqueConnection );

    menu.exec( event->globalPos() );
}

void CodeEditor::loadConfig()
{
    QString fileF = m_file +".cfg";
    QFile file( fileF );
    if( !file.exists() )  // No .cfg file, Still support old brk files and file info
    {
        QString fileF = m_file +".brk";
        QFile fileB( fileF );
        if( fileB.exists() )
        {
            QString bp = fileToString( fileF, "EditorWidget::loadConfig" );
            QStringList list = bp.split(",");
            list.removeOne("");
            for( QString brk : list ) addBreakPoint( brk.toInt() );
        }

        QString line = this->document()->findBlockByLineNumber(0).text();
        QString compiler = BaseDebugger::getValueInFile( line, "compiler" );
        if( !compiler.isEmpty() )
        {
            m_outPane->appendLine( tr("Found Compiler definition in file: ") + compiler );
            if( m_compiler != nullptr )
            {
                if( m_compiler->compName() == compiler ) return ;
                delete m_compiler;
            }
            m_compiler = EditorWindow::self()->createDebugger( compiler, this );

            if( m_compiler ){
                m_compiler->setFamily( BaseDebugger::getValueInFile( line, "family" ) );
                m_compiler->setDevice( BaseDebugger::getValueInFile( line, "device" ) );
            }
        }
        return;
    }//---------------------------------------------------------------------------

    QStringList docLines = fileToStringList( fileF, "EditorWidget::loadConfig" );

    for( QString line : docLines )
    {
        if( !line.startsWith("<item") ) continue;
        QVector<propStr_t> properties = parseXmlProps( line );

        propStr_t itemType = properties.takeFirst();
        if( itemType.name != "itemtype") continue;
        QString type = itemType.value;

        if     ( type == m_type ) loadProperties( properties ); // CodeEditor
        else if( type == "Compiler" && m_compiler ) m_compiler->loadProperties( properties ); // Compiler
    }
}

void CodeEditor::saveConfig()
{
    if( !m_compiler ) return;

    QString fileName = m_file +".cfg";
    QFile file( fileName );
    if( file.exists() ) file.remove();

    QString config = "<document version=\""+QString( APP_VERSION )+"\" rev=\""+QString( REVNO )+"\" ";
    //config += "file=\""+m_file+"\" ";
    config += ">\n";
    config += this->toString();
    if( !compName().isEmpty() ) config += m_compiler->toString();
    config += "\n</document>";

    if( !file.open( QFile::WriteOnly | QFile::Text) )
    {
        m_outPane->appendLine( tr("Cannot write file")+":\n"+fileName+"\n"+file.errorString() );
        return;
    }
    QTextStream out( &file );
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    out.setCodec("UTF-8");
#else
    out.setEncoding(QStringConverter::Utf8);
#endif
    out << config;
    file.close();
}

int CodeEditor::lineNumberAreaWidth()
{
    if( m_hexViewer ) return 0;   // offset column is the address; no line gutter
    int digits = 1;
    int max = qMax( 1, blockCount() );
    while( max >= 10 ) { max /= 10; ++digits; }
    // Reserve: breakpoint column (left ~18px) + digits + gap + divider + gap to text.
    int width = fontMetrics().horizontalAdvance( QLatin1Char( '9' ) ) * digits + 34;
    return qMax( 56, width );
}

void CodeEditor::updateLineNumberArea( const QRect &rect, int dy )
{
    if( dy ) m_lNumArea->scroll( 0, dy );
    else     m_lNumArea->update( 0, rect.y(), m_lNumArea->width(), rect.height() );
    if( rect.contains( viewport()->rect() ) ) updateLineNumberAreaWidth( 0 );
}

void CodeEditor::resizeEvent( QResizeEvent* e )
{
    QPlainTextEdit::resizeEvent( e );
    QRect cr = contentsRect();
    const int hh = hexHeaderHeight();   // 0 unless a hex viewer
    // Line gutter sits below the pinned header (a no-op in hex mode, width 0).
    m_lNumArea->setGeometry( QRect( cr.left(), cr.top()+hh, lineNumberAreaWidth(), cr.height()-hh ) );
    if( m_hexHeader && hh )
        m_hexHeader->setGeometry( QRect( cr.left(), cr.top(), cr.width(), hh ) );
    if( m_findBar && m_findBar->isVisible() ) m_findBar->reposition();
}

int CodeEditor::hexHeaderHeight() const
{
    if( !m_hexViewer ) return 0;
    return fontMetrics().height() + 10;   // one text row + breathing room
}

// Paint the pinned 00..0F column header. Aligned to the byte columns below by
// sharing the document's horizontal origin (contentOffset().x(), which already
// folds in the horizontal scroll), so the labels track the columns as the user
// scrolls sideways and stay put vertically.
void CodeEditor::hexHeaderPaintEvent( QPaintEvent* event )
{
    if( !m_hexViewer ) return;
    QPainter p( m_hexHeader );
    p.fillRect( event->rect(), Theme::editorBg() );      // match the editor surface

    const QRect  r = m_hexHeader->rect();
    const qreal  x = contentOffset().x();                // same left origin as the text

    p.setFont( font() );
    p.setPen( Theme::hexAddress() );                     // muted, like the address column
    p.drawText( QRectF( x, 0, r.width()*4.0, r.height() ),
                Qt::AlignVCenter | Qt::AlignLeft, m_hexHeaderText );

    p.setPen( Theme::editorIndentGuide() );              // faint hairline, no heavy border
    p.drawLine( r.bottomLeft(), r.bottomRight() );
}

void CodeEditor::paintEvent( QPaintEvent* event )
{
    QPlainTextEdit::paintEvent( event );   // text, selections, cursor

    // Firmware hex viewer: plain dump only — no bracket-match boxes or indent
    // guides (those drew the stray vertical lines over the byte columns).
    if( m_hexViewer ) return;

    // Bracket match — a 1px outline box around each bracket of the pair, the
    // way VS Code draws editorBracketMatch (border, not a fill).
    if( m_bracketPos.size() == 2 )
    {
        QPainter bp( viewport() );
        bp.setPen( Theme::editorBracketMatch() );
        bp.setBrush( Qt::NoBrush );
        for( int p : m_bracketPos )
        {
            QTextCursor c = textCursor();
            c.setPosition( p );
            QRect r = cursorRect( c );
            qreal w = fontMetrics().horizontalAdvance( document()->characterAt( p ) );
            bp.drawRect( QRectF( r.left(), r.top(), w, r.height()-1 ) );
        }
    }

    // Indentation guides — faint vertical lines at each indent level (VS Code).
    int tab = m_tab.size();
    if( tab < 1 ) tab = 4;
    const qreal spaceW = fontMetrics().horizontalAdvance( QLatin1Char(' ') );
    if( spaceW <= 0 ) return;

    QPainter painter( viewport() );
    painter.setPen( Theme::editorIndentGuide() );

    QTextBlock block = firstVisibleBlock();
    while( block.isValid() )
    {
        QRectF r = blockBoundingGeometry( block ).translated( contentOffset() );
        if( r.top() > event->rect().bottom() ) break;

        if( block.isVisible() )
        {
            const QString text = block.text();
            int cols = 0;                       // leading indentation in columns
            for( const QChar ch : text ){
                if     ( ch == ' '  ) cols++;
                else if( ch == '\t' ) cols += tab - (cols % tab);
                else break;
            }
            for( int col = tab; col < cols; col += tab )
            {
                qreal x = r.left() + col*spaceW;
                painter.drawLine( QPointF( x, r.top() ), QPointF( x, r.bottom()-1 ) );
            }
        }
        block = block.next();
    }

    // Multi-cursor: the native caret is hidden (width 0) while extras exist, so
    // we paint EVERY caret here — primary included — off the single m_caretOn
    // phase, so they all blink together.
    if( !m_extraCursors.isEmpty() && m_caretOn )
    {
        QPainter cp( viewport() );
        cp.setPen( QPen( Theme::editorCaret(), m_baseCaretW ) );

        QRect pr = cursorRect();                 // primary caret
        cp.drawLine( pr.topLeft(), pr.bottomLeft() );
        for( const QTextCursor& c : m_extraCursors )
        {
            if( c.isNull() ) continue;           // guard: cursorRect() on a null cursor
            QRect r = cursorRect( c );
            cp.drawLine( r.topLeft(), r.bottomLeft() );
        }
    }
}

QList<int> CodeEditor::getFound()
{
    QList<int> found;
    for( QTextEdit::ExtraSelection es : m_found )
        found.append( es.cursor.blockNumber() );
    return found;
}

void CodeEditor::setFound( QList<QTextEdit::ExtraSelection> sel )
{
    m_found = sel;
    //update();
    highlightCurrentLine();
}

void CodeEditor::addError( int line, const QString& msg, int col )
{
    if( !m_errors.contains( line ) ) m_errors.append( line );   // gutter marker
    addDiagnostic( line, col, msg, true );
}

void CodeEditor::addWarning( int line, const QString& msg, int col )
{
    if( !m_warnings.contains( line ) ) m_warnings.append( line );
    addDiagnostic( line, col, msg, false );
}

void CodeEditor::addDiagnostic( int line, int col, const QString& msg, bool error )
{
    QTextBlock block = document()->findBlockByNumber( line-1 );
    if( !block.isValid() ) return;

    const QString text = block.text();
    if( text.isEmpty() ) return;

    // Squiggle range: the identifier at the compiler's column when we have one
    // (like VS Code underlining the offending token), otherwise the whole
    // trimmed line.
    int start = 0;
    while( start < text.length() && text.at( start ).isSpace() ) start++;
    int end = text.length();
    while( end > start && text.at( end-1 ).isSpace() ) end--;

    if( col > 0 && col <= text.length() )
    {
        int tokStart = col-1;
        int tokEnd   = tokStart;
        auto isIdent = []( QChar ch ){ return ch.isLetterOrNumber() || ch == '_'; };
        while( tokEnd < text.length() && isIdent( text.at( tokEnd ) ) ) tokEnd++;
        if( tokEnd == tokStart && tokStart < text.length()
         && !text.at( tokStart ).isSpace() ) tokEnd = tokStart+1;  // punctuation token
        if( tokEnd > tokStart ){ start = tokStart; end = tokEnd; }
    }
    if( end <= start ) return;

    Diagnostic d;
    d.cursor = QTextCursor( block );
    d.cursor.setPosition( block.position() + start );
    d.cursor.setPosition( block.position() + end, QTextCursor::KeepAnchor );
    d.msg    = msg;
    d.error  = error;
    m_diagnostics.append( d );

    // Diagnostics arrive after compile() returned (remote builds are async),
    // so repaint squiggles + gutter markers as each one lands.
    highlightCurrentLine();
    if( m_lNumArea ) m_lNumArea->update();
}

void CodeEditor::diagnosticSelections( QList<QTextEdit::ExtraSelection>& sels )
{
    for( const Diagnostic& d : m_diagnostics )
    {
        if( d.cursor.isNull() || !d.cursor.hasSelection() ) continue;
        QTextEdit::ExtraSelection s;
        s.format.setUnderlineStyle( QTextCharFormat::WaveUnderline );
        s.format.setUnderlineColor( d.error ? QColor("#f14c4c")     // vivid red
                                            : QColor("#f5a623") );  // orange
        s.cursor = d.cursor;
        sels.append( s );
    }
}

bool CodeEditor::viewportEvent( QEvent* event )
{
    if( event->type() == QEvent::ToolTip && !m_diagnostics.isEmpty() && !isHexViewer() )
    {
        QHelpEvent* he = static_cast<QHelpEvent*>( event );
        const int pos = cursorForPosition( he->pos() ).position();

        // Collect every diagnostic whose squiggled range is under the pointer
        // (a line can carry an error and a warning at once).
        QStringList rows;
        for( const Diagnostic& d : m_diagnostics )
        {
            if( d.cursor.isNull() || !d.cursor.hasSelection() ) continue;
            if( pos < d.cursor.selectionStart() || pos > d.cursor.selectionEnd() ) continue;

            const QString color = d.error ? "#f14c4c" : "#f5a623";
            const QString label = d.error ? tr("Error") : tr("Warning");
            const QString body  = d.msg.isEmpty() ? label : d.msg.toHtmlEscaped();
            rows.append( QString("<p style='margin:2px 0; white-space:pre-wrap;'>"
                                 "<span style='color:%1; font-weight:bold;'>%2:</span> %3</p>")
                         .arg( color, label, body ) );
        }
        if( !rows.isEmpty() )
        {
            QToolTip::showText( he->globalPos(), rows.join(""), viewport() );
            return true;
        }
        QToolTip::hideText();
        event->ignore();
        return true;
    }
    return QPlainTextEdit::viewportEvent( event );
}

void CodeEditor::highlightCurrentLine()
{
    if( m_hexViewer ){ hexHighlight(); return; }   // row + byte↔ASCII sync instead

    QList<QTextEdit::ExtraSelection> extraSelections;

    if( !isReadOnly() )   // current-line highlight (full width, subtle)
    {
        QTextEdit::ExtraSelection selection;
        selection.format.setBackground( Theme::editorCurrentLine() );
        selection.format.setProperty( QTextFormat::FullWidthSelection, true );
        selection.cursor = textCursor();
        selection.cursor.clearSelection();
        extraSelections.append( selection );

        // Multi-cursor: give every extra caret the same line highlight, and
        // paint the background of any extra selection (Qt only draws the native
        // one). Selection colour matches the native palette Highlight.
        for( const QTextCursor& c : m_extraCursors )
        {
            if( c.isNull() ) continue;   // never hand a null cursor to setExtraSelections
            QTextEdit::ExtraSelection line;
            line.format.setBackground( Theme::editorCurrentLine() );
            line.format.setProperty( QTextFormat::FullWidthSelection, true );
            line.cursor = c;
            line.cursor.clearSelection();
            extraSelections.append( line );

            if( c.hasSelection() )
            {
                QTextEdit::ExtraSelection sel;
                sel.format.setBackground( Theme::editorSelection() );
                sel.cursor = c;
                extraSelections.append( sel );
            }
        }
    }
    if( m_extraCursors.isEmpty() )
        wordOccurrences( extraSelections );         // other uses of word at cursor
    if( m_found.size() ) extraSelections.append( m_found ); // find/replace matches
    diagnosticSelections( extraSelections );        // compiler error/warning squiggles

    setExtraSelections( extraSelections );

    matchBrackets();                                // outline drawn in paintEvent
    viewport()->update();
}

// Invoked when user navigates or clicks around inside the code editor.
// If the cursor enters/stays in an #include line (pointing at library text), we automatically
// reopen or filter the library details card list popup for a better user experience.
void CodeEditor::onCursorPositionChanged()
{
    highlightCurrentLine();
    if( !m_completer ) return;

    QString query;
    if( includeContext( query ) )
    {
        bool queryChanged = ( query != m_includeQuery );
        m_includeMode  = true;
        m_includeQuery = query;

        if( query.length() >= 2 )
        {
            m_includeTimer->start();
            if( !m_completer->popup()->isVisible() || queryChanged )
            {
                showIncludePopup();
            }
        }
        else
        {
            m_includeTimer->stop();
            m_completer->popup()->hide();
        }
    }
    else if( m_includeMode )
    {
        m_includeMode = false;
        m_includeQuery.clear();
        m_includeTimer->stop();
        m_completer->popup()->hide();
        m_completer->setCompletionMode( QCompleter::PopupCompletion );
        m_completer->setModel( new QStringListModel( m_keyWords + m_objects ) );
    }
}

void CodeEditor::matchBrackets()
{
    m_bracketPos.clear();

    static const QString openCh  = "([{";
    static const QString closeCh = ")]}";

    int pos = textCursor().position();
    QChar at   = document()->characterAt( pos );
    QChar prev = document()->characterAt( pos-1 );

    int bpos; QChar b;
    if     ( openCh.contains(at)   || closeCh.contains(at)   ) { bpos = pos;   b = at;   }
    else if( openCh.contains(prev) || closeCh.contains(prev) ) { bpos = pos-1; b = prev; }
    else return;

    int dir = openCh.contains(b) ? 1 : -1;
    QChar match = dir > 0 ? closeCh.at( openCh.indexOf(b) )
                          : openCh.at( closeCh.indexOf(b) );
    int depth = 0;
    int n = document()->characterCount();
    for( int i = bpos; i >= 0 && i < n; i += dir )
    {
        QChar ch = document()->characterAt( i );
        if( ch == b ) depth++;
        else if( ch == match )
        {
            if( --depth == 0 ){ m_bracketPos << bpos << i; return; }
        }
    }
}

void CodeEditor::wordOccurrences( QList<QTextEdit::ExtraSelection>& sels )
{
    if( textCursor().hasSelection() ) return;

    QTextCursor wc = textCursor();
    wc.select( QTextCursor::WordUnderCursor );
    QString word = wc.selectedText();
    if( word.size() < 2 ) return;
    if( !(word.at(0).isLetter() || word.at(0) == '_') ) return;

    QTextDocument::FindFlags flags = QTextDocument::FindWholeWords
                                   | QTextDocument::FindCaseSensitively;
    QColor bg = Theme::editorWordOccurrence();
    int count = 0;
    QTextCursor c = document()->find( word, 0, flags );
    while( !c.isNull() && count < 2000 )
    {
        QTextEdit::ExtraSelection s;
        s.cursor = c;
        s.format.setBackground( bg );
        sels.append( s );
        count++;
        c = document()->find( word, c, flags );
    }
}

void CodeEditor::applyTheme()
{
    QPalette p = palette();
    p.setColor( QPalette::Base,            Theme::editorBg() );
    p.setColor( QPalette::Text,            Theme::editorText() );
    p.setColor( QPalette::Highlight,       Theme::editorSelection() );
    p.setColor( QPalette::HighlightedText, Theme::editorText() );
    setPalette( p );

    if( m_completer && m_completer->popup() )
    {
        QPalette popPal = m_completer->popup()->palette();
        popPal.setColor( QPalette::Base,            Theme::editorBg() );
        popPal.setColor( QPalette::Text,            Theme::editorText() );
        popPal.setColor( QPalette::Highlight,       Theme::editorSelection() );
        popPal.setColor( QPalette::HighlightedText, Theme::editorText() );
        m_completer->popup()->setPalette( popPal );

        QString bg = Theme::editorBg().name();
        QString fg = Theme::editorText().name();
        QString border = Theme::isDark() ? "rgba(255,255,255,45)" : "rgba(0,0,0,45)";
        m_completer->popup()->setStyleSheet(
            QString(
                "QListView{"
                "  background-color: %1;"
                "  color: %2;"
                "  border: 1px solid %3;"
                "  border-radius: 10px;"
                "  padding: 4px;"
                "  outline: 0;"
                "}"
                "QListView::item{ border: 0; }"
                "QListView::item:selected{"
                "  background-color: %4;"
                "  color: %5;"
                "}"
            ).arg( bg ).arg( fg ).arg( border )
             .arg( Theme::editorSelection().name() )
             .arg( Theme::editorText().name() )
        );
    }

    if( m_hexViewer ){
        // Highlighter is detached in hex mode; re-bake the static address/ASCII
        // colours for the new theme (highlightCurrentLine() below refreshes the
        // live accent/row selections). Re-colouring dirties the doc — clear it.
        applyHexFormats();
        document()->setModified( false );
        if( m_hexHeader ) m_hexHeader->update();   // re-colour the pinned header
    }
    else if( m_hlighter ) m_hlighter->applyTheme();
    if( m_lNumArea ) m_lNumArea->update();
    if( m_findBar ) m_findBar->applyTheme();
    highlightCurrentLine();
    viewport()->update();
}

void CodeEditor::applyLineSpacing()
{
    if( !m_lineLayout ) return;

    // Hex dump keeps its natural, tight row height; code gets +25% per line.
    // Round to a whole pixel: the gutter advances line tops with integer math,
    // so a fractional extra would truncate a little each row and drift the line
    // numbers out of alignment with the code over the page.
    const qreal extra = m_hexViewer ? 0.0
                                    : qRound( fontMetrics().height() * cLineHeightExtra );
    m_lineLayout->setExtraSpacing( extra );

    if( m_lNumArea ) m_lNumArea->update();
    viewport()->update();
}

void CodeEditor::updateTheme()
{
    for( CodeEditor* ed : m_documents ) ed->applyTheme();
}

void CodeEditor::lineNumberAreaPaintEvent( QPaintEvent* event )
{
    if( m_hexViewer ) return;   // gutter hidden in the firmware viewer

    QPainter painter( m_lNumArea );
    painter.fillRect( event->rect(), Theme::editorGutterBg() );

    // Vertical divider separating the line-number gutter from the text canvas,
    // so the two panels read as distinct surfaces. Held a few px in from the
    // edge so the code gets breathing room after the line number.
    const int sepX = m_lNumArea->width() - 10;
    painter.setPen( Theme::editorGutterBorder() );
    painter.drawLine( sepX, event->rect().top(), sepX, event->rect().bottom() );

    int currentLine = textCursor().blockNumber() + 1;

    QTextBlock block = firstVisibleBlock();

    int top       = (int)blockBoundingGeometry( block ).translated( contentOffset() ).top();
    int fontSize  = fontMetrics().height();

    int numLines = document()->blockCount();
    if( m_numLines != numLines )                 // Line added or removed: move or remove points
    {
        int delta = m_numLines - numLines;
        m_numLines = numLines;
        bool found = false;
        QTextBlock cBlock = textCursor().block().next();

        QList<int> errors    = m_errors;  // Copy lists to make substitutions
        QList<int> warnings  = m_warnings;
        QList<int> brkPoints = m_brkPoints;

        while( block.isValid() )
        {
            int newLine = block.blockNumber() + 1;
            int oldLine = newLine + delta;
            if( oldLine > numLines )
            {
                if( brkPoints.contains( oldLine ) ) brkPoints.removeOne( oldLine );
                if( errors.contains(    oldLine ) ) errors.removeOne(    oldLine );
                if( warnings.contains(  oldLine ) ) warnings.removeOne(  oldLine );
            }
            if( block == cBlock )
            {
                if( delta > 0 ) // Line removed, check if point at cursor line and remove it
                {
                    if( m_brkPoints.contains( newLine ) ) brkPoints.removeOne( newLine );
                    if( m_errors.contains( newLine )    ) errors.removeOne( newLine );
                    if( m_warnings.contains( newLine )  ) warnings.removeOne( newLine );
                }
                found = true;
            }
            if( found ) // Replace lines
            {
                if( m_brkPoints.contains( oldLine ) ) brkPoints.replace( m_brkPoints.indexOf( oldLine ), newLine ); // Replace breakpoint line
                if( m_errors.contains( oldLine )    ) errors.replace(    m_errors.indexOf( oldLine )   , newLine ); // Replace error line
                if( m_warnings.contains( oldLine )  ) warnings.replace(  m_warnings.indexOf( oldLine ) , newLine ); // Replace warning line
            }
            block = block.next();
        }
        m_errors    = errors;      // Replace old lists with new ones
        m_warnings  = warnings;
        m_brkPoints = brkPoints;

        block = firstVisibleBlock();
    }
    BaseDebugger* debugger = EditorWindow::self() ? EditorWindow::self()->debugger() : nullptr;

    while( block.isValid()  && top <= event->rect().bottom() )
    {
        int blockSize = (int)blockBoundingRect( block ).height();
        int bottom = top + blockSize;
        int lineNumber = block.blockNumber() + 1;

        if( block.isVisible() && bottom >= event->rect().top() )
        {
            // Mapped-line indicator: while a debug session is active, fill the
            // full gutter width behind lines that have a compiled address
            // (breakpoint-eligible) with a faint grey band.
            if( debugger && debugger->isMappedLine( {m_file, lineNumber} ) )
                painter.fillRect( 0, top, m_lNumArea->width(), blockSize,
                                  Theme::editorGutterMapped() );

            if( m_compiler )                            // Breakpoints an error indicator
            {
                painter.setRenderHint( QPainter::Antialiasing );
                //UserData* data = (UserData*)block.userData();

                int pos = m_lNumArea->lastPos;
                if( pos > top && pos < bottom ) // Check if there is a new breakpoint request from context menu
                {
                    if     ( m_brkAction == 1 ) addBreakPoint( lineNumber );
                    else if( m_brkAction == 2 ) remBreakPoint( lineNumber );
                    else if( m_brkAction == 3 ){
                        if( m_brkPoints.contains( lineNumber ) ) remBreakPoint( lineNumber );
                        else                                     addBreakPoint( lineNumber );
                    }
                    m_brkAction = 0;
                    m_lNumArea->lastPos = 0;
                }

                if( m_brkPoints.contains( lineNumber ) ) // Draw breakPoint icon
                {
                    painter.setBrush( QColor("#ef4444") ); // soft red
                    painter.setPen( Qt::NoPen );
                    painter.drawEllipse( 6, top + (fontSize - 10)/2, 10, 10 );
                }

                if( lineNumber == m_debugLine ) // Draw debug execution-line pointer
                {
                    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
                    const int   px  = 16;
                    QPixmap pm = debugPointerPixmap( QColor("#f7a407"), px, dpr ); // amber
                    if( !pm.isNull() )
                        painter.drawPixmap( QPointF( 2, top + (fontSize - px)/2.0 ), pm );
                }

                if( m_warnings.contains( lineNumber ) ) // Draw warning
                {
                    painter.setBrush( QColor(220, 120, 0) ); // Orange
                    painter.setPen( Qt::NoPen );
                    QPolygon polygon;
                    int midX = 11;
                    int midY = top + fontSize / 2;
                    polygon << QPoint(midX - 5, midY + 4) << QPoint(midX, midY - 5) << QPoint(midX + 5, midY + 4);
                    painter.drawPolygon( polygon );
                    painter.setPen( Qt::white );
                    painter.drawText( midX - 5, midY - 5, 10, 10, Qt::AlignCenter, "!" );
                }
                if( m_errors.contains( lineNumber ) ) // Draw error
                {
                    painter.setBrush( QColor(Qt::red) );
                    painter.setPen( Qt::NoPen );
                    int midX = 11;
                    int midY = top + fontSize / 2;
                    painter.drawEllipse( midX - 5, midY - 5, 10, 10 );
                    painter.setPen( Qt::white );
                    painter.drawText( midX - 5, midY - 5, 10, 10, Qt::AlignCenter, "!" );
                }
            }
            QString number = QString::number( lineNumber ); // Draw line number
            QColor numColor = lineNumber == currentLine ? Theme::editorGutterCurrent()
                                                        : Theme::editorGutterText();
            painter.setPen( numColor );
            // Centre the number in the NATURAL glyph row (block height minus the
            // extra line spacing, which sits below the text). This keeps the
            // number vertically locked to the code glyph regardless of the +50%
            // line height. Right-aligned, ending a few px before the divider.
            const int extra = m_lineLayout ? (int)m_lineLayout->extraSpacing() : 0;
            const int textH = blockSize - extra;
            painter.drawText( 0, top, m_lNumArea->width()-18, textH, Qt::AlignRight | Qt::AlignVCenter, number );
        }
        block = block.next();
        top = bottom;
    }
}

void CodeEditor::indentSelection( bool unIndent )
{
    QTextCursor cur = textCursor();
    int a = cur.anchor();
    int p = cur.position();
    
    cur.beginEditBlock();
     
    if( a > p ) std::swap( a, p );
    
    QString str = cur.selection().toPlainText();
    QString str2 = "";
    QStringList list = str.split("\n");
    
    int lines = list.count();
 
    for( int i=0; i<lines; ++i )
    {
        QString line = list[i];

        if( unIndent ) 
        {
            int n = m_tab.size();
            int n1 = n;
            int n2 = 0;
            
            while( n1 > 0 )
            {
                if( line.size() <= n2 ) break;
                QString car = line.at(n2);
                
                if     ( car == " " ) { n1 -= 1; n2 += 1; }
                else if( car == "\t" ) { n1 -= n; if( n1 >= 0 ) n2 += 1; }
                else n1 = 0;
            }
            line.replace( 0, n2, "" );
        }
        else line.insert( 0, m_tab );
        
        if( i < lines-1 ) line += "\n";
        str2 += line;
    }
    cur.removeSelectedText();
    cur.insertText(str2);
    p = cur.position();

    cur.setPosition( a );
    cur.setPosition( p, QTextCursor::KeepAnchor );

    setTextCursor(cur);
    cur.endEditBlock();
}

// The whole-line block span the current selection touches. A selection whose
// end sits at column 0 of a later block only "brushes" that block, so it is
// excluded (matches VS Code: selecting down to the next line's start doesn't
// operate on that next line).
void CodeEditor::selectedLineRange( QTextBlock& first, QTextBlock& last ) const
{
    const QTextCursor cur = textCursor();
    first = document()->findBlock( cur.selectionStart() );
    last  = document()->findBlock( cur.selectionEnd() );
    if( last.blockNumber() > first.blockNumber()
     && cur.selectionEnd() == last.position() )
        last = last.previous();
}

void CodeEditor::moveLines( bool up )
{
    QTextBlock firstBlk, lastBlk;
    selectedLineRange( firstBlk, lastBlk );

    const int firstNo = firstBlk.blockNumber();
    const int lastNo  = lastBlk.blockNumber();
    if(  up && firstNo == 0 )                          return;  // already at top
    if( !up && lastNo  == document()->blockCount()-1 ) return;  // already at bottom

    const QTextCursor cur = textCursor();
    // Keep the selection/caret glued to the chunk as it moves.
    const int anchorOff = cur.anchor()   - firstBlk.position();
    const int posOff    = cur.position() - firstBlk.position();

    QTextCursor edit( document() );
    edit.beginEditBlock();

    // The moving chunk, as plain text (block breaks are U+2029 here).
    edit.setPosition( firstBlk.position() );
    edit.setPosition( lastBlk.position() + lastBlk.length()-1, QTextCursor::KeepAnchor );
    const QString chunk = edit.selectedText();

    if( up )   // swap the chunk with the line above it
    {
        QTextBlock prev = firstBlk.previous();
        edit.setPosition( prev.position() );
        edit.setPosition( lastBlk.position() + lastBlk.length()-1, QTextCursor::KeepAnchor );
        edit.insertText( chunk + QChar( QChar::ParagraphSeparator ) + prev.text() );
    }
    else       // swap the chunk with the line below it
    {
        QTextBlock next = lastBlk.next();
        edit.setPosition( firstBlk.position() );
        edit.setPosition( next.position() + next.length()-1, QTextCursor::KeepAnchor );
        edit.insertText( next.text() + QChar( QChar::ParagraphSeparator ) + chunk );
    }
    edit.endEditBlock();

    // Re-select the chunk at its new home (its new first line is firstNo±1).
    const int newStart = document()->findBlockByNumber( up ? firstNo-1 : firstNo+1 ).position();
    QTextCursor restored( document() );
    restored.setPosition( newStart + anchorOff );
    restored.setPosition( newStart + posOff, QTextCursor::KeepAnchor );
    setTextCursor( restored );
}

void CodeEditor::duplicateLines( bool up )
{
    QTextBlock firstBlk, lastBlk;
    selectedLineRange( firstBlk, lastBlk );

    const int chunkStart = firstBlk.position();
    const int chunkEnd   = lastBlk.position() + lastBlk.length()-1;

    const QTextCursor cur = textCursor();
    const int anchorOff = cur.anchor()   - chunkStart;
    const int posOff    = cur.position() - chunkStart;

    QTextCursor edit( document() );
    edit.setPosition( chunkStart );
    edit.setPosition( chunkEnd, QTextCursor::KeepAnchor );
    const QString chunk = edit.selectedText();
    const QChar   sep( QChar::ParagraphSeparator );

    edit.beginEditBlock();
    if( up ) { edit.setPosition( chunkStart ); edit.insertText( chunk + sep ); }  // copy above
    else     { edit.setPosition( chunkEnd );   edit.insertText( sep + chunk ); }  // copy below
    edit.endEditBlock();

    // Leave the selection on the fresh copy (upper copy for up, lower for down).
    const int newStart = up ? chunkStart : chunkEnd + 1;
    QTextCursor restored( document() );
    restored.setPosition( newStart + anchorOff );
    restored.setPosition( newStart + posOff, QTextCursor::KeepAnchor );
    setTextCursor( restored );
}

QString CodeEditor::commentToken() const
{
    const QString ext = getFileExt( m_file ).toLower();
    if( ext == ".asm" || ext == ".a51" || ext == ".s" ) return ";";   // MCU asm
    if( ext == ".gcb" )                                 return "'";   // GCBasic
    if( getFileName( m_file ).toLower() == "makefile" ) return "#";
    if( ext == ".xml" || ext == ".html" || ext == ".package"
     || ext == ".mcu" || ext == ".sim1" || ext == ".sim2" || ext == ".simu" )
        return "";                                                    // block-comment only
    return "//";   // c / cpp / ino / h / as / js
}

void CodeEditor::toggleLineComment()
{
    const QString token = commentToken();
    if( token.isEmpty() ) return;   // language has no line-comment syntax

    QTextBlock firstBlk, lastBlk;
    selectedLineRange( firstBlk, lastBlk );
    const int lastNo = lastBlk.blockNumber();

    // Uncomment only when EVERY non-blank line in range is already commented;
    // otherwise a single stray line flips the whole block to commented.
    bool allCommented = true;
    for( QTextBlock b = firstBlk; b.isValid(); b = b.next() )
    {
        const QString trimmed = b.text().trimmed();
        if( !trimmed.isEmpty() && !trimmed.startsWith( token ) ){ allCommented = false; break; }
        if( b.blockNumber() == lastNo ) break;
    }

    QTextCursor edit( document() );
    edit.beginEditBlock();
    for( QTextBlock b = firstBlk; b.isValid(); b = b.next() )
    {
        const QString text = b.text();
        if( !text.trimmed().isEmpty() )   // skip blank lines
        {
            int firstNW = 0;
            while( firstNW < text.size() && text.at( firstNW ).isSpace() ) ++firstNW;

            if( allCommented )   // strip the token (and one following space, if we added it)
            {
                int len = token.size();
                if( firstNW+len < text.size() && text.at( firstNW+len ) == ' ' ) ++len;
                edit.setPosition( b.position() + firstNW );
                edit.setPosition( b.position() + firstNW + len, QTextCursor::KeepAnchor );
                edit.removeSelectedText();
            }
            else                 // insert the token at the first non-whitespace column
            {
                edit.setPosition( b.position() + firstNW );
                edit.insertText( token + " " );
            }
        }
        if( b.blockNumber() == lastNo ) break;
    }
    edit.endEditBlock();
}

void CodeEditor::openFindBar( bool replace )
{
    if( !m_findBar ) m_findBar = new FindBar( this );   // lazily created, floats over the viewport

    // Seed with the selection, but only a single-line one: a multi-line
    // selection is almost never a search term (Ctrl+F on a block).
    QString seed;
    const QTextCursor cur = textCursor();
    if( cur.hasSelection()
     && document()->findBlock( cur.selectionStart() ) == document()->findBlock( cur.selectionEnd() ) )
        seed = cur.selectedText();

    m_findBar->openBar( seed, replace );
}


// ******************** Multi-cursor (VS Code style) *************************
//
// QPlainTextEdit has a single native cursor (textCursor()); m_extraCursors
// holds the rest. Edits and moves fan out to all of them inside one edit block
// (single undo). QTextCursor keeps every position valid across edits, so we can
// mutate each in turn without manual offset math. Extra carets are painted in
// paintEvent and blink via m_caretTimer.

void CodeEditor::refreshCursors()
{
    // Drop any extra that has collapsed onto the primary or a duplicate, so a
    // later keystroke can't type twice at one spot.
    const QTextCursor prim = textCursor();
    QList<QTextCursor> kept;
    for( const QTextCursor& c : m_extraCursors )
    {
        if( c.isNull() ) continue;   // drop any invalidated caret before it reaches Qt
        if( c.position() == prim.position() && c.anchor() == prim.anchor() ) continue;
        bool dup = false;
        for( const QTextCursor& k : kept )
            if( k.position() == c.position() && k.anchor() == c.anchor() ){ dup = true; break; }
        if( !dup ) kept.append( c );
    }
    m_extraCursors = kept;

    if( m_extraCursors.isEmpty() )
    {
        if( m_caretTimer->isActive() ) m_caretTimer->stop();
        setCursorWidth( m_baseCaretW );   // native caret (and its own blink) back on
    }
    else
    {
        if( !m_caretTimer->isActive() ) m_caretTimer->start();
        setCursorWidth( 0 );              // hide native caret; we paint every caret in sync
    }

    highlightCurrentLine();   // rebuilds extra-cursor line/selection highlights
    viewport()->update();
}

void CodeEditor::resetCaretBlink()
{
    m_caretOn = true;                                   // show carets right after an action
    if( m_caretTimer->isActive() ) m_caretTimer->start();
    viewport()->update();
}

void CodeEditor::blinkCarets()
{
    if( m_extraCursors.isEmpty() ){ m_caretTimer->stop(); return; }
    m_caretOn = !m_caretOn;
    viewport()->update();
}

void CodeEditor::collapseCursors()
{
    if( m_extraCursors.isEmpty() ) return;
    m_extraCursors.clear();
    m_caretTimer->stop();
    m_caretOn = true;
    setCursorWidth( m_baseCaretW );   // restore the native caret
    highlightCurrentLine();
    viewport()->update();
}

void CodeEditor::addNextOccurrence()
{
    if( isReadOnly() ) return;
    QTextCursor prim = textCursor();

    // First press with no selection just selects the word under the caret; the
    // next press starts adding matches of it (VS Code behaviour).
    if( !prim.hasSelection() )
    {
        prim.select( QTextCursor::WordUnderCursor );
        if( !prim.hasSelection() ) return;
        setTextCursor( prim );
        return;
    }

    const QString needle = prim.selectedText();
    if( needle.isEmpty() ) return;

    QList<QTextCursor> existing = m_extraCursors;
    existing.append( prim );
    int maxEnd = prim.selectionEnd();
    for( const QTextCursor& c : m_extraCursors )
        if( c.selectionEnd() > maxEnd ) maxEnd = c.selectionEnd();

    auto taken = [&]( const QTextCursor& f )->bool{
        for( const QTextCursor& c : existing )
            if( c.selectionStart() == f.selectionStart() && c.selectionEnd() == f.selectionEnd() ) return true;
        return false;
    };

    const QTextDocument::FindFlags flags = QTextDocument::FindCaseSensitively;
    QTextCursor found = document()->find( needle, maxEnd, flags );
    if( found.isNull() ) found = document()->find( needle, 0, flags );   // wrap to top

    int guard = 0;
    while( !found.isNull() && taken( found ) && guard++ < 100000 )
        found = document()->find( needle, found.selectionEnd(), flags );
    if( found.isNull() || taken( found ) ) return;   // every occurrence already has a cursor

    m_extraCursors.append( prim );   // old primary joins the set; newest match leads
    setTextCursor( found );
    ensureCursorVisible();
    resetCaretBlink();
    refreshCursors();
}

void CodeEditor::selectAllOccurrences()
{
    if( isReadOnly() ) return;
    QTextCursor prim = textCursor();
    if( !prim.hasSelection() )
    {
        prim.select( QTextCursor::WordUnderCursor );
        if( !prim.hasSelection() ) return;
        setTextCursor( prim );
    }
    const QString needle = prim.selectedText();
    if( needle.isEmpty() ) return;

    m_extraCursors.clear();
    const QTextDocument::FindFlags flags = QTextDocument::FindCaseSensitively;
    QTextCursor c = document()->find( needle, 0, flags );
    int guard = 0;
    while( !c.isNull() && guard++ < 100000 )
    {
        if( !( c.selectionStart() == prim.selectionStart()
            && c.selectionEnd()   == prim.selectionEnd() ) )   // keep the original as primary
            m_extraCursors.append( c );
        c = document()->find( needle, c.selectionEnd(), flags );
    }
    resetCaretBlink();
    refreshCursors();
}

void CodeEditor::addCursorVertical( bool up )
{
    if( isReadOnly() ) return;

    QList<QTextCursor> all = m_extraCursors;
    all.append( textCursor() );
    QTextCursor anchor = all.first();               // extend from the edge of the set
    for( const QTextCursor& c : all )
    {
        if(  up && c.position() < anchor.position() ) anchor = c;
        if( !up && c.position() > anchor.position() ) anchor = c;
    }

    const int col = anchor.positionInBlock();
    QTextBlock target = up ? anchor.block().previous() : anchor.block().next();
    if( !target.isValid() ) return;                 // no line above/below

    QTextCursor nc( document() );
    nc.setPosition( target.position() + qMin( col, target.length()-1 ) );

    for( const QTextCursor& c : all )               // don't stack two carets on one spot
        if( c.position() == nc.position() && !c.hasSelection() ) return;

    m_extraCursors.append( textCursor() );
    setTextCursor( nc );
    ensureCursorVisible();
    resetCaretBlink();
    refreshCursors();
}

void CodeEditor::toggleCursorAt( const QTextCursor& click )
{
    const int pos = click.position();

    for( int i=0; i<m_extraCursors.size(); ++i )    // click on an extra caret removes it
        if( m_extraCursors[i].position() == pos && !m_extraCursors[i].hasSelection() )
        {
            m_extraCursors.removeAt( i );
            refreshCursors();
            return;
        }

    if( textCursor().position() == pos && !textCursor().hasSelection() )   // on the primary
    {
        if( m_extraCursors.isEmpty() ) return;      // keep at least one caret
        setTextCursor( m_extraCursors.takeLast() ); // promote an extra to primary
        refreshCursors();
        return;
    }

    m_extraCursors.append( textCursor() );          // add: click becomes the new primary
    QTextCursor nc = click;
    nc.clearSelection();
    setTextCursor( nc );
    resetCaretBlink();
    refreshCursors();
}

bool CodeEditor::handleMultiCursorKey( QKeyEvent* e )
{
    const int  k     = e->key();
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    const bool ctrl  = e->modifiers() & Qt::ControlModifier;

    if( k == Qt::Key_Escape ){ collapseCursors(); return true; }

    // Movement — every caret moves together; Shift extends the selections.
    QTextCursor::MoveOperation op = QTextCursor::NoMove;
    switch( k )
    {
        case Qt::Key_Left:  op = ctrl ? QTextCursor::WordLeft  : QTextCursor::Left;  break;
        case Qt::Key_Right: op = ctrl ? QTextCursor::WordRight : QTextCursor::Right; break;
        case Qt::Key_Up:    op = QTextCursor::Up;          break;
        case Qt::Key_Down:  op = QTextCursor::Down;        break;
        case Qt::Key_Home:  op = QTextCursor::StartOfLine; break;
        case Qt::Key_End:   op = QTextCursor::EndOfLine;   break;
        default: break;
    }
    if( op != QTextCursor::NoMove ){ moveAllCursors( op, shift ); return true; }

    if( k == Qt::Key_Backspace ){ deleteAtAllCursors( false ); return true; }
    if( k == Qt::Key_Delete    ){ deleteAtAllCursors( true  ); return true; }
    if( k == Qt::Key_Return || k == Qt::Key_Enter ){ insertAtAllCursors( "\n" ); return true; }
    if( k == Qt::Key_Tab ){ insertAtAllCursors( m_tab.isEmpty() ? QStringLiteral("    ") : m_tab ); return true; }

    const QString t = e->text();                    // printable char (not a shortcut)
    if( !t.isEmpty() && !ctrl && !(e->modifiers() & Qt::AltModifier) && t.at(0).isPrint() )
    {
        insertAtAllCursors( t );
        return true;
    }

    collapseCursors();   // anything else (copy/paste/undo/…): back to one cursor, handle normally
    return false;
}

void CodeEditor::moveAllCursors( QTextCursor::MoveOperation op, bool keepAnchor )
{
    const QTextCursor::MoveMode mode = keepAnchor ? QTextCursor::KeepAnchor : QTextCursor::MoveAnchor;
    QTextCursor prim = textCursor();
    prim.movePosition( op, mode );
    setTextCursor( prim );
    for( QTextCursor& c : m_extraCursors ) c.movePosition( op, mode );
    resetCaretBlink();
    refreshCursors();
}

void CodeEditor::insertAtAllCursors( const QString& text )
{
    if( isReadOnly() ) return;
    QTextCursor prim = textCursor();
    QTextCursor group( document() );
    group.beginEditBlock();                          // one undo step for the whole fan-out
    for( QTextCursor& c : m_extraCursors ) c.insertText( text );
    prim.insertText( text );                         // prim auto-adjusted by the edits above
    group.endEditBlock();
    setTextCursor( prim );
    resetCaretBlink();
    refreshCursors();
}

void CodeEditor::deleteAtAllCursors( bool forward )
{
    if( isReadOnly() ) return;
    QTextCursor prim = textCursor();
    QTextCursor group( document() );
    group.beginEditBlock();
    for( QTextCursor& c : m_extraCursors )
    {
        if( c.hasSelection() ) c.removeSelectedText();
        else if( forward )     c.deleteChar();
        else                   c.deletePreviousChar();
    }
    if( prim.hasSelection() ) prim.removeSelectedText();
    else if( forward )        prim.deleteChar();
    else                      prim.deletePreviousChar();
    group.endEditBlock();
    setTextCursor( prim );
    resetCaretBlink();
    refreshCursors();
}

void CodeEditor::mousePressEvent( QMouseEvent* event )
{
    if( (event->modifiers() & Qt::AltModifier) && event->button() == Qt::LeftButton && !isReadOnly() )
    {
        toggleCursorAt( cursorForPosition( event->pos() ) );
        return;
    }
    if( !m_extraCursors.isEmpty() ) collapseCursors();   // a plain click resets multi-cursor
    QPlainTextEdit::mousePressEvent( event );
}


// ********************* CLASS LineNumberArea **********************************

LineNumberArea::LineNumberArea( CodeEditor *editor )
              : QWidget(editor)
{
    m_codeEditor = editor;
    lastPos = 0;
}
LineNumberArea::~LineNumberArea(){}


// ********************* CLASS HexHeaderArea **********************************

HexHeaderArea::HexHeaderArea( CodeEditor* editor )
             : QWidget( editor ), m_codeEditor( editor ) {}

QSize HexHeaderArea::sizeHint() const
{ return QSize( 0, m_codeEditor->hexHeaderHeight() ); }


void LineNumberArea::contextMenuEvent( QContextMenuEvent *event)
{
    event->accept();
    
    QMenu menu;

    QAction* addBrkAction = menu.addAction( QIcon(":/breakpoint.png"),tr( "Add BreakPoint" ) );
    connect( addBrkAction, &QAction::triggered,
               m_codeEditor, &CodeEditor::slotAddBreak, Qt::UniqueConnection );

    QAction* remBrkAction = menu.addAction( QIcon(":/nobreakpoint.png"),tr( "Remove BreakPoint" ) );
    connect( remBrkAction, &QAction::triggered,
               m_codeEditor, &CodeEditor::slotRemBreak, Qt::UniqueConnection );

    menu.addSeparator();

    QAction* clrBrkAction = menu.addAction( Theme::icon(":/remove.svg"),tr( "Clear All BreakPoints" ) );
    connect( clrBrkAction, &QAction::triggered,
               m_codeEditor, &CodeEditor::slotClearBreak, Qt::UniqueConnection );

    if( menu.exec(event->globalPos()) != 0 ) lastPos = event->pos().y();
}

void LineNumberArea::mousePressEvent( QMouseEvent* event )
{
    if( event->button() == Qt::LeftButton )
    {
        lastPos = event->pos().y();
        m_codeEditor->toggleBreak();
        this->repaint();
    }
}

#include "moc_codeeditor.cpp"
