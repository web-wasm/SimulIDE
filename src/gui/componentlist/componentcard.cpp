/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QApplication>
#include <QMouseEvent>
#include <QMimeData>
#include <QDrag>
#include <QPainter>
#include <QFontMetrics>
#include <QStringList>
#include <QStyleOptionToolButton>
#include <QSvgRenderer>
#include <QFile>

#include "componentcard.h"
#include "circuitview.h"
#include "theme.h"

// Fixed grid-card geometry, shared by CategoryCard and LeafCard. The grid's
// equal-stretch columns space them evenly across the sidebar.
//
// Premium spec: a square icon on top, a gap, then the label, with a minimum
// padding on every edge. Width 70 keeps three cards fitting the panel:
// 3*70 + 2*6 gaps = 222, which is exactly the inner width the narrowest grid
// gets (nested inside an expanded category — see kBodyPad / kExpanderPad in
// componentpanel.cpp and m_panelWidth in componentpanel.h, which must stay in
// step with this width).
//
// Height is derived from content rather than scaled blindly: the label font is
// deliberately NOT shrunk with the card (11px stays the legibility floor), so
// the 81px budget is spent exactly, with no dead space and no overlap:
//   6 pad + 28 icon + 8 gap + 26 (2 label lines) + 13 chevron strip = 81
// A leaf card has no chevron, so its label just gets the extra 7px below it.
// Growing s_cardGap without taking the room from another line here pushes the
// label into the chevron.
static const int s_cardW      = 70;   // 3 per row; wide enough to stop eliding
static const int s_cardH      = 81;   // fits icon + 2-line label + chevron
static const int s_cardIcon   = 28;   // icon size (px), square (1:1)
static const int s_cardPad    = 6;    // minimum padding on every edge (px)
static const int s_cardGap    = 8;    // gap between icon and label (px)
static const int s_cardFontPx = 11;   // label font size (px) — must NOT scale
static const int s_rowIcon    = 25;   // ListRow icon (px), square (1:1)
static const int s_rowGap     = 12;   // ListRow gap between icon and label (px)
// Smallest label width a ListRow asks for. This is a floor, not the real width:
// rows are Expanding, so the layout stretches them to the panel. Its only job is
// to stop a long name from becoming a minimum width the panel must honour.
static const int s_rowMinTextW = 40;
// Expand/collapse chevron on a CategoryCard, and the strip reserved for it at
// the bottom of the card. The strip is what keeps the 2-line label off the
// chevron, so the two must be derived together, never tuned independently.
static const int s_chevSize   = 10;   // chevron glyph (px), square
static const int s_chevInset  = 3;    // chevron's gap to the card's bottom edge
static const int s_chevStrip  = s_chevSize + s_chevInset;   // 13
// Label text width available inside a card (s_cardW - left/right padding):
// used to pre-wrap/elide the caption to two lines.
static const int s_cardLabelW = s_cardW - 2*s_cardPad;   // 58
// Vertical room a wrapped 2-line label needs: 13px/line for the 11px UI font.
// The card height budget below is tight by design, so this is asserted rather
// than assumed — a card too short to hold it clips the second line silently,
// which is exactly the kind of thing that survives review.
static const int s_cardLabel2H = 26;
static_assert( s_cardPad + s_cardIcon + s_cardGap + s_cardLabel2H + s_chevStrip <= s_cardH,
               "s_cardH too small: the 2-line card label would run into the chevron. "
               "Take the room from the icon/padding rather than shrinking s_cardFontPx." );

ComponentCard::ComponentCard( Kind kind, const QString& name, const QString& nameTr,
                              const QString& compType, const QIcon& icon, const QString& iconPath, QWidget* parent )
             : QToolButton( parent )
             , m_kind( kind )
             , m_name( name )
             , m_compType( compType )
{
    setText( nameTr );
    setIcon( icon );

    if( !iconPath.isEmpty() && iconPath.endsWith( ".svg", Qt::CaseInsensitive ) )
    {
        QFile file( iconPath );
        if( file.open( QIODevice::ReadOnly ) )
        {
            QByteArray svgData = file.readAll();
            file.close();

            QString svgText = QString::fromUtf8( svgData );
            QString targetColor = Theme::isDark() ? "#ffffff" : "#454545";

            svgText.replace( "#000000", targetColor, Qt::CaseInsensitive );
            svgText.replace( "#212121", targetColor, Qt::CaseInsensitive );
            svgText.replace( "#454546", targetColor, Qt::CaseInsensitive );
            svgText.replace( "#454545", targetColor, Qt::CaseInsensitive );
            svgText.replace( "#454746", targetColor, Qt::CaseInsensitive );
            svgText.replace( "stroke=\"#000\"", "stroke=\"" + targetColor + "\"", Qt::CaseInsensitive );
            svgText.replace( "fill=\"#000\"", "fill=\"" + targetColor + "\"", Qt::CaseInsensitive );
            svgText.replace( "stroke:#000;", "stroke:" + targetColor + ";", Qt::CaseInsensitive );
            svgText.replace( "fill:#000;", "fill:" + targetColor + ";", Qt::CaseInsensitive );

            // Some icons (e.g. an IC body) export as a bare <path> with no fill
            // attribute, so they fall back to SVG's default fill:black — but
            // carry no "#000000" string for the replaces above to catch, so
            // they'd stay black in both themes. Set an explicit fill on the root
            // <svg> element; SVG inheritance carries the theme ink down to those
            // default-filled elements, while anything with its own fill (colour
            // accents, fill:none strokes) overrides it and is left untouched.
            const int svgTag = svgText.indexOf( "<svg" );
            if( svgTag >= 0 ) {
                svgText.insert( svgTag + 4, " fill=\"" + targetColor + "\"" );
            }

            QSvgRenderer renderer( svgText.toUtf8() );
            if( renderer.isValid() )
            {
                QSize size = ( kind == ListRow ) ? QSize( s_rowIcon, s_rowIcon )
                                                 : QSize( s_cardIcon, s_cardIcon );
                const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
                QPixmap pm( size * dpr );
                pm.fill( Qt::transparent );
                QPainter p( &pm );
                p.setRenderHint( QPainter::Antialiasing, true );
                p.scale( dpr, dpr );          // draw in logical px, stay crisp on HiDPI

                // Every icon occupies the same square 1:1 box. A bare render()
                // stretches the artwork to fill that box, so a non-square viewBox
                // would come out distorted and visually inconsistent with its
                // neighbours. Fit the viewBox into the square instead, preserving
                // the aspect ratio and centring the remainder. Square icons (all
                // of today's card art) are unaffected.
                QRectF box( 0, 0, size.width(), size.height() );
                QRectF target = box;
                const QRectF vb = renderer.viewBoxF();
                if( vb.width() > 0 && vb.height() > 0 )
                {
                    QSizeF art = vb.size().scaled( box.size(), Qt::KeepAspectRatio );
                    target = QRectF( QPointF( (box.width()  - art.width() ) / 2.0,
                                              (box.height() - art.height()) / 2.0 ), art );
                }
                renderer.render( &p, target );
                p.end();
                pm.setDevicePixelRatio( dpr );
                setIcon( QIcon( pm ) );
            }
        }
    }

    setAutoRaise( true );
    setFocusPolicy( Qt::NoFocus );

    // Full name is always reachable on hover, even when the label is wrapped
    // and elided to two lines.
    setToolTip( nameTr );

    if( kind == ListRow )
    {
        setObjectName( "componentListRow" );
        // QToolButton ignores QSS text-align in TextBesideIcon mode (and a
        // null icon makes it center/mis-align), so use TextOnly when there's
        // no icon — then the stylesheet's `text-align: left` is honoured.
        setToolButtonStyle( icon.isNull() ? Qt::ToolButtonTextOnly
                                          : Qt::ToolButtonTextBesideIcon );
        setIconSize( QSize( s_rowIcon, s_rowIcon ) );
        setLayoutDirection( Qt::LeftToRight );
        setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
        setMinimumHeight( 33 );   // clears the row icon + its padding
        setCursor( Qt::OpenHandCursor );
    }
    else // CategoryCard / LeafCard: grid card, icon on top, label below
    {
        setObjectName( "componentCard" );
        setToolButtonStyle( Qt::ToolButtonTextUnderIcon );
        setIconSize( QSize( s_cardIcon, s_cardIcon ) );
        setFixedSize( s_cardW, s_cardH );

        // Label font pinned to s_cardFontPx in code, so the wrap metrics below
        // are measured with exactly the font that gets painted.
        QFont f = font();
        f.setPixelSize( s_cardFontPx );
        setFont( f );

        // Wrap the label to at most two lines, eliding the overflow, so long
        // component names stay inside the card. The untruncated name remains
        // available through the tooltip set above.
        setText( wrapTwoLines( nameTr, QFontMetrics( f ), s_cardLabelW ) );

        if( kind == CategoryCard ){
            setCheckable( true );          // drives the :checked QSS highlight
            setCursor( Qt::PointingHandCursor );
        }
        else setCursor( Qt::OpenHandCursor );
    }
}

// Expose the fixed grid-card width so the panel can compute how many columns
// fit the available width (responsive reflow on small screens).
int ComponentCard::gridCardWidth()      { return s_cardW; }
int ComponentCard::gridCardHeight()     { return s_cardH; }
int ComponentCard::gridCardIconSize()   { return s_cardIcon; }
int ComponentCard::gridCardFontPx()     { return s_cardFontPx; }
int ComponentCard::gridCardLabelWidth() { return s_cardLabelW; }

QSize ComponentCard::minimumSizeHint() const
{
    if( m_kind != ListRow ) return QToolButton::minimumSizeHint();

    // Height still comes from the base hint (QSS padding + font), floored by the
    // setMinimumHeight() in the ctor; only the width is deliberately decoupled
    // from the label. See the header for why.
    const int h = qMax( minimumHeight(), QToolButton::minimumSizeHint().height() );
    return QSize( s_rowIcon + s_rowGap + s_rowMinTextW, h );
}

QString ComponentCard::wrapTwoLines( const QString& text, const QFontMetrics& fm, int maxW )
{
    if( maxW <= 0 || fm.horizontalAdvance( text ) <= maxW ) return text;

    // Greedily pack words onto line 1; everything that doesn't fit goes to
    // line 2, which is elided to maxW. A single over-long word is elided too.
    QStringList words = text.split( ' ', Qt::SkipEmptyParts );
    QString line1, rest;
    for( int i = 0; i < words.size(); ++i ){
        QString test = line1.isEmpty() ? words[i] : line1 + ' ' + words[i];
        if( fm.horizontalAdvance( test ) <= maxW ) line1 = test;
        else { rest = QStringList( words.mid( i ) ).join( ' ' ); break; }
    }
    if( line1.isEmpty() ){                       // first word alone overflows
        return fm.elidedText( text, Qt::ElideRight, maxW );
    }
    if( rest.isEmpty() ) return line1;
    return line1 + '\n' + fm.elidedText( rest, Qt::ElideRight, maxW );
}

void ComponentCard::setExpanded( bool e )
{
    if( m_expanded == e ) return;
    m_expanded = e;
    if( m_kind == CategoryCard ) setChecked( e );
    update();
}

void ComponentCard::mousePressEvent( QMouseEvent* event )
{
    if( event->button() == Qt::LeftButton ){
        m_pressPos = event->pos();
        m_dragStarted = false;
    }
    QToolButton::mousePressEvent( event );
}

void ComponentCard::mouseMoveEvent( QMouseEvent* event )
{
    // Categories never drag — they only toggle their list.
    if( m_kind != CategoryCard
     && (event->buttons() & Qt::LeftButton)
     && !m_dragStarted
     && (event->pos() - m_pressPos).manhattanLength() >= QApplication::startDragDistance() )
    {
        m_dragStarted = true;

        QMimeData* mime = new QMimeData;
        mime->setText( m_name + "," + m_compType );

        QDrag* drag = new QDrag( this );
        drag->setMimeData( mime );
        QPixmap pm( 1, 1 );
        pm.fill( Qt::transparent );
        drag->setPixmap( pm );
        drag->exec( Qt::MoveAction, Qt::MoveAction );
        return;
    }
    QToolButton::mouseMoveEvent( event );
}

void ComponentCard::mouseReleaseEvent( QMouseEvent* event )
{
    QToolButton::mouseReleaseEvent( event );

    if( event->button() != Qt::LeftButton ) return;

    if( m_kind == CategoryCard ){
        emit categoryToggled( m_name );
    }
    // A left release that never crossed the drag threshold is a plain click:
    // hand the component to click-placement so it sticks to the cursor until
    // the user clicks the canvas to drop it (mirrors ComponentList).
    else if( !m_dragStarted ){
        place();
    }
}

void ComponentCard::place()
{
    if( m_compType.isEmpty() || m_name.isEmpty() ) return;
    CircuitView::self()->startComponentPlacement( m_compType, m_name );
}

void ComponentCard::paintEvent( QPaintEvent* event )
{
    if( m_kind == ListRow )
    {
        QPainter p( this );
        QStyleOptionToolButton opt;
        initStyleOption( &opt );

        // Draw background/frame without default text/icon
        opt.text = "";
        opt.icon = QIcon();
        style()->drawComplexControl( QStyle::CC_ToolButton, &opt, &p, this );

        // Compute text rectangle with padding
        QRect rect = contentsRect().adjusted( 8, 0, -8, 0 );

        // If there's an icon, draw it
        if( !icon().isNull() )
        {
            QPixmap pm = icon().pixmap( iconSize() );
            int iconY = rect.top() + ( rect.height() - pm.height() ) / 2;
            p.drawPixmap( rect.left(), iconY, pm );
            rect.setLeft( rect.left() + pm.width() + s_rowGap );
        }

        // Draw text left-aligned, elided to whatever room is left beside the
        // icon. drawText would otherwise hard-clip the label mid-glyph at the
        // rect edge; the untruncated name stays on the tooltip.
        p.setPen( palette().color( QPalette::ButtonText ) );
        p.drawText( rect, Qt::AlignLeft | Qt::AlignVCenter,
                    fontMetrics().elidedText( text(), Qt::ElideRight, rect.width() ) );
        return;
    }
    // Grid card (CategoryCard / LeafCard) custom paint
    QPainter p( this );
    QStyleOptionToolButton opt;
    initStyleOption( &opt );
    opt.text = "";
    opt.icon = QIcon();
    style()->drawComplexControl( QStyle::CC_ToolButton, &opt, &p, this );

    // Icon horizontally centred, sitting on the top padding.
    const int iconSizeW = iconSize().width();
    const int iconX = ( width() - iconSizeW ) / 2;
    const int iconY = s_cardPad;

    if( !icon().isNull() )
    {
        QIcon::Mode mode = isEnabled() ? QIcon::Normal : QIcon::Disabled;
        QPixmap pm = icon().pixmap( iconSize(), mode );
        p.drawPixmap( iconX, iconY, pm );
    }

    p.setPen( isEnabled() ? palette().color( QPalette::ButtonText )
                          : palette().color( QPalette::Disabled, QPalette::ButtonText ) );

    // Label starts s_cardGap below the icon and honours the side padding.
    // Category cards reserve a strip at the bottom for the expand/collapse
    // chevron; leaf cards use the full height down to the bottom padding.
    const int textTop   = iconY + iconSize().height() + s_cardGap;
    const int chevStrip = ( m_kind == CategoryCard ) ? s_chevStrip : s_cardPad;
    QRect textRect( s_cardPad, textTop,
                    width() - 2*s_cardPad, height() - textTop - chevStrip );
    p.drawText( textRect, Qt::AlignHCenter | Qt::AlignTop, text() );

    if( m_kind == CategoryCard )
    {
        const int chevW = s_chevSize;
        const int chevH = s_chevSize;
        QPixmap chevron = Theme::icon(":/chevron-down.svg").pixmap( chevW, chevH );
        if( !chevron.isNull() )
        {
            const int cx = ( width() - chevW ) / 2;
            const int cy = height() - s_chevInset - chevH;   // bottom of the reserved strip

            if( m_expanded )
            {
                p.save();
                p.translate( cx + chevW / 2.0, cy + chevH / 2.0 );
                p.scale( 1, -1 );
                p.drawPixmap( -chevW / 2, -chevH / 2, chevron );
                p.restore();
            }
            else
            {
                p.drawPixmap( cx, cy, chevron );
            }
        }
    }
}
