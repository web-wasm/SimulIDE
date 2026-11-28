/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QToolButton>
#include <QPropertyAnimation>
#include <QTransform>
#include <QAction>
#include <QResizeEvent>
#include <QMouseEvent>

#include "componentpanel.h"
#include "componentcard.h"
#include "componentlist.h"
#include "treeitem.h"
#include "theme.h"

// Shared grid geometry so every grid in the panel (sections, expanded
// categories, search results) lines up with consistent spacing.
static const int kGridCols    = 3;
static const int kGridSpacing = 6;
// L/R padding inside the panel body. Load-bearing for the column count: both
// the body layout margins and columnsForWidth() derive from it, so the two
// can't drift apart.
static const int kBodyPad     = 10;
// Padding inside the boxes that wrap an expanded category's content
// (makeExpandedWidget) and a plain-row list (buildCompCards). This padding is
// NOT free: those boxes contain card grids, so it narrows the room a grid has
// by 2*kExpanderPad. columnsForWidth() subtracts it for exactly that reason and
// m_panelWidth is derived from the same sum — see componentpanel.h.
static const int kExpanderPad = 6;

ComponentPanel* ComponentPanel::m_pSelf = nullptr;

ComponentPanel::ComponentPanel( QWidget* parent )
              : QWidget( parent )
{
    m_pSelf = this;

    setObjectName( "componentPanel" );
    setAttribute( Qt::WA_StyledBackground, true );

    // Outer row: [ body (search + scroll) | notch ]. Collapsing slides the
    // whole panel left until only the notch peeks out at the screen edge.
    QHBoxLayout* outer = new QHBoxLayout( this );
    outer->setContentsMargins( 0, 0, 0, 0 );
    outer->setSpacing( 0 );

    QWidget* body = new QWidget( this );
    body->setObjectName( "componentPanelBody" );
    body->setAttribute( Qt::WA_StyledBackground, true );
    QVBoxLayout* bodyLay = new QVBoxLayout( body );
    bodyLay->setContentsMargins( kBodyPad, 16, kBodyPad, 0 );
    bodyLay->setSpacing( 12 );

    m_search = new QLineEdit( body );
    m_search->setObjectName( "componentSearch" );
    m_search->setPlaceholderText( tr("Search components...") );
    m_search->setClearButtonEnabled( true );
    m_search->setFixedHeight( 40 );
    // Leading magnifier glyph, theme-tinted like the rest of the icons.
    m_search->addAction( Theme::icon(":/find.svg"), QLineEdit::LeadingPosition );
    connect( m_search, &QLineEdit::textChanged, this, &ComponentPanel::onSearch );
    bodyLay->addWidget( m_search );

    m_scroll = new QScrollArea( body );
    m_scroll->setWidgetResizable( true );
    m_scroll->setFrameShape( QFrame::NoFrame );
    m_scroll->setHorizontalScrollBarPolicy( Qt::ScrollBarAlwaysOff );
    m_scroll->setVerticalScrollBarPolicy( Qt::ScrollBarAlwaysOff );   // wheel still scrolls
    bodyLay->addWidget( m_scroll, 1 );

    m_content = new QWidget;
    m_content->setObjectName( "componentPanelContent" );
    m_contentLay = new QVBoxLayout( m_content );
    // Compact vertical rhythm between sections.
    m_contentLay->setContentsMargins( 0, 4, 0, 8 );
    m_contentLay->setSpacing( 8 );
    m_contentLay->setAlignment( Qt::AlignTop );
    m_scroll->setWidget( m_content );

    outer->addWidget( body, 1 );

    // Compact tab, vertically centered on the panel's right edge (not a
    // full-height strip): a small rounded handle that's clearly visible.
    m_notch = new QToolButton( this );
    m_notch->setObjectName( "componentPanelHandle" );
    m_notch->setSizePolicy( QSizePolicy::Fixed, QSizePolicy::Fixed );
    m_notch->setFixedSize( m_notchWidth, m_notchHeight );
    m_notch->setIconSize( QSize( 26, 26 ) );
    m_notch->setCursor( Qt::PointingHandCursor );
    m_notch->setToolTip( tr("Collapse / expand components") );
    m_notch->setAutoRaise( true );
    connect( m_notch, &QToolButton::clicked, this, &ComponentPanel::toggleCollapse );
    outer->addWidget( m_notch, 0, Qt::AlignVCenter );
    m_notch->setVisible( false );   // notch removed: the rail Components button
                                    // is the show/hide toggle now

    // Panel width is fixed — no drag-to-resize handle. The component list is
    // not expandable/shrinkable, so cards never reflow under the cursor.

    m_anim = new QPropertyAnimation( this, "geometry", this );
    m_anim->setDuration( 250 );   // spec: panel transitions 250ms
    m_anim->setEasingCurve( QEasingCurve::InOutQuad );   // spec: ease-in-out

    // Notch chevron points the way the panel will move: left to hide it,
    // right (mirrored glyph) to bring it back. Re-tinted by Theme.
    auto updateNotch = [this](){
        QPixmap ch = Theme::icon(":/chevron-left.svg").pixmap( 26, 26 );
        if( ch.isNull() ){ m_notch->setArrowType( m_collapsed ? Qt::RightArrow : Qt::LeftArrow ); return; }
        if( m_collapsed ) ch = ch.transformed( QTransform().scale( -1, 1 ) );
        m_notch->setIcon( QIcon( ch ) );
    };
    updateNotch();
    connect( m_anim, &QPropertyAnimation::finished, this, updateNotch );
    // Drive the host's canvas-inset update on every frame so the circuit shifts
    // in step with the panel, and complete a slide-out by actually hiding.
    connect( m_anim, &QPropertyAnimation::valueChanged, this,
             [this]( const QVariant& ){ emit slid(); } );
    connect( m_anim, &QPropertyAnimation::finished, this, [this](){
        if( m_hideOnAnimEnd ){ m_hideOnAnimEnd = false; hide(); emit slid(); }
    });

    rebuild();
}

void ComponentPanel::setAvailableGeometry( int top, int height )
{
    m_top = top;
    m_availH = height;
    if( m_anim->state() != QAbstractAnimation::Running ) applyGeometry();
}

void ComponentPanel::applyGeometry()
{
    // OLD: fixed m_panelWidth everywhere. Now use the responsive effective
    // width so the panel shrinks instead of overflowing on small screens.
    const int w = effectivePanelWidth();
    int x = m_collapsed ? -( w - m_notchWidth ) : 0;
    setGeometry( x, m_top, w, m_availH );
}

void ComponentPanel::toggleCollapse()
{
    m_collapsed = !m_collapsed;

    const int w = effectivePanelWidth();
    int x = m_collapsed ? -( w - m_notchWidth ) : 0;
    m_hideOnAnimEnd = false;                 // collapse leaves the notch, never hides
    m_anim->stop();
    m_anim->setStartValue( geometry() );
    m_anim->setEndValue( QRect( x, m_top, w, m_availH ) );
    m_anim->start();
}

// Animated full show / hide. Opening slides in from the left edge; closing
// slides fully off and hides on completion. slid() (wired in the ctor) keeps
// the canvas inset tracking the motion the whole way.
void ComponentPanel::setPanelShown( bool shown )
{
    const int w = effectivePanelWidth();
    if( shown ){
        m_collapsed     = false;
        m_hideOnAnimEnd = false;
        if( isHidden() ){
            setGeometry( -w, m_top, w, m_availH );   // start just off the left edge
            show();
        }
        m_anim->stop();
        m_anim->setStartValue( geometry() );
        m_anim->setEndValue( QRect( 0, m_top, w, m_availH ) );
        m_anim->start();
    }else{
        if( isHidden() ) return;
        m_hideOnAnimEnd = true;                      // hide once fully slid out
        m_anim->stop();
        m_anim->setStartValue( geometry() );
        m_anim->setEndValue( QRect( -w, m_top, w, m_availH ) );
        m_anim->start();
    }
}

// Normally the full m_panelWidth; clamped to the parent width (leaving a sliver
// of canvas) on screens too narrow for it, but never below m_minPanelWidth. On
// a normal desktop this returns m_panelWidth unchanged, so nothing regresses.
int ComponentPanel::effectivePanelWidth() const
{
    const int avail = parentWidget() ? parentWidget()->width() : 0;
    if( avail <= 0 ) return m_panelWidth;                 // not laid out yet
    const int w = qMin( m_panelWidth, avail - m_edgeGap );
    return qMax( w, m_minPanelWidth );
}

// How many grid columns fit the body (effective width minus the notch and the
// L/R padding). Clamped to 2..kGridCols so cards never overflow.
int ComponentPanel::columnsForWidth() const
{
    const int body  = effectivePanelWidth() - m_notchWidth;
    // Size for the DEEPEST place a grid appears — nested inside an expanded
    // category box, which insets it by kExpanderPad on both sides — not for the
    // roomier top level. Sizing for the top level returns a column count the
    // nested grid cannot honour: the grid then demands more width than the
    // viewport, and since the horizontal scrollbar is off, the whole content
    // (cards included) is pushed right and clipped off the panel's edge rather
    // than scrolling. Top-level grids simply get the slack as wider columns.
    const int inner = body - 2*kBodyPad - 2*kExpanderPad;
    const int unit  = ComponentCard::gridCardWidth() + kGridSpacing;
    if( unit <= 0 ) return kGridCols;
    const int n = ( inner + kGridSpacing ) / unit;        // cards + gaps that fit
    return qBound( 2, n, kGridCols );
}

void ComponentPanel::resizeEvent( QResizeEvent* event )
{
    QWidget::resizeEvent( event );
    // Don't churn during the collapse/expand animation (geometry is mid-flight).
    if( m_anim && m_anim->state() == QAbstractAnimation::Running ) return;

    const int c = columnsForWidth();
    if( c != m_cols ){          // only rebuild when the column count truly changes
        m_cols = c;
        rebuild();
    }
}

// ---- content building ------------------------------------------------------

void ComponentPanel::clearContent()
{
    QLayoutItem* it;
    while( ( it = m_contentLay->takeAt( 0 ) ) ){
        if( it->widget() ) it->widget()->deleteLater();
        delete it;
    }
}

void ComponentPanel::onSearch( const QString& text )
{
    m_filter = text.trimmed();
    rebuild();
    m_scroll->verticalScrollBar()->setValue( 0 );
}

void ComponentPanel::onCategoryToggled( const QString& name )
{
    // OLD (multi-expand): toggled this category independently of the others,
    // so clicking a second card left the first one open too.
    // if( m_expanded.contains( name ) ) m_expanded.remove( name );
    // else                              m_expanded.insert( name );

    // NEW (accordion): only one category open at a time. Clicking the already
    // open card closes it; clicking a different card closes the previous one
    // and opens the new one.
    if( m_expandedCat == name ) m_expandedCat.clear();
    else                        m_expandedCat = name;
    rebuild();
}

void ComponentPanel::rebuild()
{
    clearContent();

    ComponentList* cl = ComponentList::self();
    if( !cl ){ return; }

    if( !m_filter.isEmpty() ){
        buildSearchResults();
    }else{
        for( int i = 0; i < cl->topLevelItemCount(); ++i ){
            QTreeWidgetItem* item = cl->topLevelItem( i );
            if( !item || item->isHidden() ) continue;
            TreeItem* ti = static_cast<TreeItem*>( item );
            if( ti->itemType() == categ_MAIN ) buildSection( item );
        }
    }
    m_contentLay->addStretch( 1 );
}

/* ===== OLD buildSection — retained for reference (compiled out). =============
   This version inserted the expander INTO the section's card grid as a
   column-spanning cell directly under the clicked card's row. The problem
   (see screenshot): a spanning cell wider than 3 cards forces the grid's
   SHARED column widths to grow, which pushed the parent cards sideways and
   clipped them at the panel's right edge. Replaced by the split-grid version
   below, which keeps the parent cards in their own independent grid so they
   never shift horizontally. ========================================== */
#if 0
void ComponentPanel::buildSection( QTreeWidgetItem* mainCat )
{
    if( m_contentLay->count() > 0 ) m_contentLay->addSpacing( 14 );

    QLabel* header = new QLabel( mainCat->text( 0 ).toUpper() );
    header->setObjectName( "compSectionHeader" );
    m_contentLay->addWidget( header );

    QWidget* gridW = new QWidget;
    QGridLayout* grid = new QGridLayout( gridW );
    grid->setContentsMargins( 0, 0, 0, 0 );
    grid->setSpacing( kGridSpacing );
    grid->setAlignment( Qt::AlignTop );

    const int cols = m_cols;
    for( int c = 0; c < cols; ++c ) grid->setColumnStretch( c, 1 );

    QList<QTreeWidgetItem*> kids;
    for( int j = 0; j < mainCat->childCount(); ++j ){
        QTreeWidgetItem* child = mainCat->child( j );
        if( !child->isHidden() ) kids << child;
    }

    int expandedPos = -1;
    for( int p = 0; p < kids.size(); ++p ){
        TreeItem* ti = static_cast<TreeItem*>( kids[p] );
        if( kids[p]->childCount() > 0 && ti->name() == m_expandedCat ){ expandedPos = p; break; }
    }
    const int expandedRow = ( expandedPos >= 0 ) ? expandedPos / cols : -1;

    int rowOffset = 0;
    for( int p = 0; p < kids.size(); ++p ){
        QTreeWidgetItem* child = kids[p];
        TreeItem* ti = static_cast<TreeItem*>( child );
        const bool isCategory = ( child->childCount() > 0 );

        ComponentCard* card = new ComponentCard(
            isCategory ? ComponentCard::CategoryCard : ComponentCard::LeafCard,
            ti->name(), child->text( 0 ), ti->compType(), child->icon( 0 ),
            child->data( 0, Qt::UserRole ).toString(), gridW );

        if( isCategory ){
            card->setExpanded( ti->name() == m_expandedCat );
            connect( card, &ComponentCard::categoryToggled,
                     this, &ComponentPanel::onCategoryToggled );
        }

        grid->addWidget( card, p / cols + rowOffset, p % cols );

        const bool lastInRow = ( p % cols == cols - 1 ) || ( p == kids.size() - 1 );
        if( expandedRow >= 0 && p / cols == expandedRow && lastInRow ){
            QWidget* exp = makeExpandedWidget( kids[expandedPos] );
            grid->addWidget( exp, p / cols + rowOffset + 1, 0, 1, cols );
            rowOffset += 1;
        }
    }
    m_contentLay->addWidget( gridW );
}
#endif
/* ===== end OLD buildSection ============================================== */

void ComponentPanel::buildSection( QTreeWidgetItem* mainCat )
{
    // Clear visual gap between consecutive sections (SOURCES, METERS, ...).
    // Added in code (not via QSS margin, which Qt doesn't reliably honour in
    // layouts) and skipped before the first section so there's no leading gap.
    if( m_contentLay->count() > 0 ) m_contentLay->addSpacing( 14 );

    QLabel* header = new QLabel( mainCat->text( 0 ).toUpper() );
    header->setObjectName( "compSectionHeader" );
    m_contentLay->addWidget( header );

    // Visible children of this section, in order.
    QList<QTreeWidgetItem*> kids;
    for( int j = 0; j < mainCat->childCount(); ++j ){
        QTreeWidgetItem* child = mainCat->child( j );
        if( !child->isHidden() ) kids << child;
    }

    // Locate the open category (if any) in THIS section.
    const int cols = m_cols;
    int expandedPos = -1;
    for( int p = 0; p < kids.size(); ++p ){
        TreeItem* ti = static_cast<TreeItem*>( kids[p] );
        if( kids[p]->childCount() > 0 && ti->name() == m_expandedCat ){ expandedPos = p; break; }
    }

    // Nothing open here → a single plain grid of all the section's cards.
    if( expandedPos < 0 ){ buildCardGrid( kids ); return; }

    // FIX (parent cards shifting/clipping): split the section into two
    // INDEPENDENT grids — the rows up to and including the clicked card's row,
    // then the remaining rows — and drop the full-width expander BETWEEN them in
    // the vertical content layout. Because the expander is no longer a cell in
    // the card grid, it can't widen the cards' shared columns, so the parent
    // cards stay put. The expander still sits right beneath the clicked row.
    const int splitCount = qMin( ( expandedPos / cols + 1 ) * cols, kids.size() );
    buildCardGrid( kids.mid( 0, splitCount ) );
    m_contentLay->addWidget( makeExpandedWidget( kids[expandedPos] ) );
    if( splitCount < kids.size() ) buildCardGrid( kids.mid( splitCount ) );
}

// Build one independent grid of cards and append it to the panel content
// layout. Splitting the rows above/below an open card into separate grids is
// what keeps the parent cards from being resized by the expander's width.
void ComponentPanel::buildCardGrid( const QList<QTreeWidgetItem*>& cards )
{
    if( cards.isEmpty() ) return;

    QWidget* gridW = new QWidget;
    QGridLayout* grid = new QGridLayout( gridW );
    grid->setContentsMargins( 0, 0, 0, 0 );
    grid->setSpacing( kGridSpacing );    // equal horizontal & vertical gaps
    grid->setAlignment( Qt::AlignTop );

    const int cols = m_cols;
    for( int c = 0; c < cols; ++c ) grid->setColumnStretch( c, 1 );

    for( int i = 0; i < cards.size(); ++i ){
        QTreeWidgetItem* child = cards[i];
        TreeItem* ti = static_cast<TreeItem*>( child );
        const bool isCategory = ( child->childCount() > 0 );

        ComponentCard* card = new ComponentCard(
            isCategory ? ComponentCard::CategoryCard : ComponentCard::LeafCard,
            ti->name(), child->text( 0 ), ti->compType(), child->icon( 0 ),
            child->data( 0, Qt::UserRole ).toString(), gridW );

        if( isCategory ){
            card->setExpanded( ti->name() == m_expandedCat );
            connect( card, &ComponentCard::categoryToggled,
                     this, &ComponentPanel::onCategoryToggled );
        }
        grid->addWidget( card, i / cols, i % cols );
    }
    m_contentLay->addWidget( gridW );
}

// OLD: appended the expanded category's cards straight onto the panel content
// layout (m_contentLay), which placed them below the whole section grid.
// Superseded by makeExpandedWidget(), which returns a self-contained widget the
// section grid drops in right under the clicked card's row.
// void ComponentPanel::buildExpandedList( QTreeWidgetItem* category )
// {
//     QList<QTreeWidgetItem*> comps;
//     collectComponents( category, comps );
//     buildCompCards( comps );
// }

QWidget* ComponentPanel::makeExpandedWidget( QTreeWidgetItem* category )
{
    // Highlighted container (styled via objectName "componentExpandedBox") that
    // shares the brand accent of the open card, so the menu is clearly tied to
    // it. Holds the category's component cards / rows.
    QWidget* box = new QWidget;
    box->setObjectName( "componentExpandedBox" );
    box->setAttribute( Qt::WA_StyledBackground, true );

    QVBoxLayout* lay = new QVBoxLayout( box );
    lay->setContentsMargins( kExpanderPad, kExpanderPad, kExpanderPad, kExpanderPad );
    lay->setSpacing( 6 );

    // Split the category's DIRECT children into sub-category nodes (which have
    // their own children — e.g. 7400 Series → 00-99 / 100-199, AVR → atmega /
    // attiny, PIC → p10F / p12F / p16F …) and any loose components directly
    // under the category.
    QList<QTreeWidgetItem*> subCats;
    QList<QTreeWidgetItem*> directComps;
    for( int i = 0; i < category->childCount(); ++i ){
        QTreeWidgetItem* child = category->child( i );
        if( child->isHidden() ) continue;
        TreeItem* ti = static_cast<TreeItem*>( child );
        if( child->childCount() > 0 )           subCats     << child;
        else if( ti->itemType() == component )  directComps << child;
    }

    // OLD: flattened every descendant into one undifferentiated list:
    //     QList<QTreeWidgetItem*> comps;
    //     collectComponents( category, comps );
    //     buildCompCards( comps, lay );
    // NEW: keep the existing sub-category nodes as labelled, collapsible groups
    // (default expanded) so long catalogues (7400 series, AVR, PIC) are scannable.

    if( !directComps.isEmpty() ) buildCompCards( directComps, lay );

    for( QTreeWidgetItem* sub : subCats ){
        QList<QTreeWidgetItem*> comps;
        collectComponents( sub, comps );        // flatten this sub-tree's leaves
        if( comps.isEmpty() ) continue;
        addSubGroup( lay, sub->text( 0 ), comps );
    }

    // Fallback for an unusual tree (no sub-cats, no direct comps but deeper
    // nesting): flatten so something always shows.
    if( subCats.isEmpty() && directComps.isEmpty() ){
        QList<QTreeWidgetItem*> comps;
        collectComponents( category, comps );
        buildCompCards( comps, lay );
    }
    return box;
}

// One collapsible sub-category group inside an expanded category: a clickable
// header (label + chevron) over a content block of the sub-category's
// components. Default expanded; clicking the header hides/shows the content
// instantly (no rebuild) for a snappy, premium feel.
void ComponentPanel::addSubGroup( QVBoxLayout* lay, const QString& title,
                                  const QList<QTreeWidgetItem*>& comps )
{
    QToolButton* hdr = new QToolButton;
    hdr->setObjectName( "compSubHeader" );
    hdr->setText( title.toUpper() );
    hdr->setCheckable( true );
    hdr->setChecked( true );                                   // default expanded
    hdr->setToolButtonStyle( Qt::ToolButtonTextBesideIcon );
    hdr->setSizePolicy( QSizePolicy::Expanding, QSizePolicy::Fixed );
    hdr->setCursor( Qt::PointingHandCursor );
    lay->addWidget( hdr );

    QWidget* content = new QWidget;
    QVBoxLayout* cLay = new QVBoxLayout( content );
    cLay->setContentsMargins( 0, 0, 0, 0 );
    cLay->setSpacing( 4 );
    buildCompCards( comps, cLay );
    lay->addWidget( content );

    // Chevron points down while open, up while collapsed (same flip idiom as
    // the panel notch / category cards), tinted by the active theme.
    auto setChevron = [hdr]( bool open ){
        QPixmap ch = Theme::icon(":/chevron-down.svg").pixmap( 12, 12 );
        if( !ch.isNull() ){
            if( !open ) ch = ch.transformed( QTransform().scale( 1, -1 ) );
            hdr->setIcon( QIcon( ch ) );
        }
    };
    setChevron( true );

    connect( hdr, &QToolButton::toggled, content, [content, setChevron]( bool open ){
        content->setVisible( open );
        setChevron( open );
    });
}

void ComponentPanel::buildSearchResults()
{
    ComponentList* cl = ComponentList::self();

    QList<QTreeWidgetItem*> all;
    for( int i = 0; i < cl->topLevelItemCount(); ++i )
        collectComponents( cl->topLevelItem( i ), all );

    // A component matches when the query hits its own label OR any of its
    // ancestor category names (category / sub-category / sub-sub-category).
    // So typing "Displays", "Motors", "Arduino", etc. surfaces every component
    // under that branch, not just components whose own name contains the text.
    //
    // Matches are grouped under their immediate parent category and rendered
    // with that category's header, so e.g. searching "Arduino" shows an
    // "ARDUINO" section listing all its boards instead of a flat, unlabelled
    // grid. Groups appear in tree order (first-seen). Parallel lists are used
    // instead of a QHash to avoid pulling in an extra include.
    QList<QTreeWidgetItem*> groupParents;             // parent category, first-seen order
    QList<QList<QTreeWidgetItem*>> groupComps;         // matched components per parent

    for( QTreeWidgetItem* c : all ){
        bool hit = c->text( 0 ).contains( m_filter, Qt::CaseInsensitive );
        for( QTreeWidgetItem* p = c->parent(); p && !hit; p = p->parent() )
            hit = p->text( 0 ).contains( m_filter, Qt::CaseInsensitive );
        if( !hit ) continue;

        QTreeWidgetItem* parent = c->parent();
        int g = groupParents.indexOf( parent );
        if( g < 0 ){ groupParents << parent; groupComps << QList<QTreeWidgetItem*>(); g = groupParents.size()-1; }
        groupComps[g] << c;
    }

    if( groupParents.isEmpty() ){
        QWidget* box = new QWidget;
        box->setObjectName( "componentListBox" );
        box->setAttribute( Qt::WA_StyledBackground, true );
        QVBoxLayout* lay = new QVBoxLayout( box );
        lay->setContentsMargins( 6, 6, 6, 6 );
        QLabel* none = new QLabel( tr("No components found") );
        none->setObjectName( "compSectionHeader" );
        lay->addWidget( none );
        m_contentLay->addWidget( box );
        return;
    }

    // OLD: buildCompCards( matched );   // single flat grid, no category headers
    for( int g = 0; g < groupParents.size(); ++g ){
        if( m_contentLay->count() > 0 ) m_contentLay->addSpacing( 14 );

        QTreeWidgetItem* parent = groupParents[g];
        QLabel* header = new QLabel( ( parent ? parent->text( 0 ) : tr("Components") ).toUpper() );
        header->setObjectName( "compSectionHeader" );
        m_contentLay->addWidget( header );

        buildCompCards( groupComps[g], m_contentLay );
    }
}

void ComponentPanel::buildCompCards( const QList<QTreeWidgetItem*>& comps, QVBoxLayout* targetLay )
{
    if( comps.isEmpty() ) return;

    // Components with an icon become grid cards (gates, arithmetic, memory,
    // passive, etc.); the few without one fall back to compact list rows.
    QList<QTreeWidgetItem*> iconned;
    QList<QTreeWidgetItem*> plain;
    for( QTreeWidgetItem* c : comps ){
        if( c->icon( 0 ).isNull() ) plain << c;
        else                        iconned << c;
    }

    // Responsive column count (3 normally, fewer when the panel is width-capped
    // on small screens). OLD code used the fixed kGridCols (3) directly.
    const int cols = m_cols;

    if( !iconned.isEmpty() ){
        QWidget* gridW = new QWidget;
        QGridLayout* grid = new QGridLayout( gridW );
        grid->setContentsMargins( 0, 0, 0, 0 );
        grid->setSpacing( kGridSpacing );
        grid->setAlignment( Qt::AlignTop );
        // OLD: for( int c = 0; c < kGridCols; ++c ) grid->setColumnStretch( c, 1 );
        for( int c = 0; c < cols; ++c ) grid->setColumnStretch( c, 1 );

        int idx = 0;
        for( QTreeWidgetItem* c : iconned ){
            TreeItem* ti = static_cast<TreeItem*>( c );
            ComponentCard* card = new ComponentCard( ComponentCard::LeafCard,
                ti->name(), c->text( 0 ), ti->compType(), c->icon( 0 ),
                c->data( 0, Qt::UserRole ).toString(), gridW );
            // OLD: grid->addWidget( card, idx / kGridCols, idx % kGridCols );
            grid->addWidget( card, idx / cols, idx % cols );
            ++idx;
        }
        // OLD: m_contentLay->addWidget( gridW );
        targetLay->addWidget( gridW );
    }

    if( !plain.isEmpty() ){
        QWidget* box = new QWidget;
        box->setObjectName( "componentListBox" );
        box->setAttribute( Qt::WA_StyledBackground, true );
        QVBoxLayout* lay = new QVBoxLayout( box );
        lay->setContentsMargins( kExpanderPad, kExpanderPad, kExpanderPad, kExpanderPad );
        lay->setSpacing( 2 );
        for( QTreeWidgetItem* c : plain ){
            TreeItem* ti = static_cast<TreeItem*>( c );
            ComponentCard* row = new ComponentCard( ComponentCard::ListRow,
                ti->name(), c->text( 0 ), ti->compType(), c->icon( 0 ),
                c->data( 0, Qt::UserRole ).toString(), box );
            lay->addWidget( row );
        }
        // OLD: m_contentLay->addWidget( box );
        targetLay->addWidget( box );
    }
}

void ComponentPanel::collectComponents( QTreeWidgetItem* node, QList<QTreeWidgetItem*>& out ) const
{
    if( !node ) return;
    for( int i = 0; i < node->childCount(); ++i ){
        QTreeWidgetItem* child = node->child( i );
        if( child->isHidden() ) continue;
        TreeItem* ti = static_cast<TreeItem*>( child );
        if( ti->itemType() == component ) out << child;
        else collectComponents( child, out );   // recurse into sub-categories
    }
}
