/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE authors                                *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QLineEdit>
#include <QToolButton>
#include <QLabel>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QKeyEvent>
#include <QRegularExpression>
#include <QTextEdit>
#include <QScrollBar>
#include <QStyle>
#include <QTimer>

#include "findbar.h"
#include "codeeditor.h"
#include "theme.h"

// Hard cap so a pathological pattern (e.g. an empty-width regex over a huge
// file) can never spin the match sweep into a freeze.
static const int cMaxMatches = 100000;

// Compact VS Code-style chrome (~30% smaller than default tool chrome).
static const QSize cIconSize( 11, 11 );
static const int   cFieldWidth = 150;   // fixed, so the bar never reflows while typing
static const int   cCountWidth = 60;    // fixed, so "12 of 340" can't shift the row

QToolButton* FindBar::iconButton( const QString& iconRes, const QString& tip, bool checkable )
{
    QToolButton* b = new QToolButton;
    b->setIcon( Theme::icon( iconRes ) );   // Lucide glyph, recoloured to follow the theme
    b->setIconSize( cIconSize );
    b->setToolTip( tip );
    b->setCheckable( checkable );
    b->setFocusPolicy( Qt::NoFocus );       // keep typing focus in the line edit
    b->setCursor( Qt::PointingHandCursor );
    b->setAutoRaise( true );
    return b;
}

// A VS Code-style field "box": a bordered frame that wraps a borderless line
// edit and any trailing in-field toggle buttons. The frame carries the border
// (themed via "#editorFindBar #<objName>"); the edit inside is transparent.
QFrame* FindBar::makeField( QLineEdit* edit, const QList<QToolButton*>& trailing, const char* objName )
{
    QFrame* field = new QFrame;
    field->setObjectName( objName );
    field->setFocusProxy( edit );

    QHBoxLayout* lay = new QHBoxLayout( field );
    lay->setContentsMargins( 5, 0, 2, 0 );
    lay->setSpacing( 0 );
    lay->addWidget( edit, 1 );
    for( QToolButton* b : trailing ) lay->addWidget( b, 0, Qt::AlignVCenter );

    edit->installEventFilter( this );   // Esc / Enter + focus ring on the wrapper
    return field;
}

FindBar::FindBar( CodeEditor* editor )
       : QFrame( editor )   // child of the editor (NOT its viewport): viewport children
                            // scroll with the text; editor children stay pinned, so the
                            // bar truly floats while the code scrolls under it.
       , m_editor( editor )
{
    setObjectName( "editorFindBar" );

    // Nudge the whole bar's text down ~15% so the compact chrome reads as one
    // small, tidy unit (fields, count, placeholders all inherit this).
    QFont f = font();
    if( f.pointSizeF() > 0 ) f.setPointSizeF( f.pointSizeF() * 0.85 );
    setFont( f );

    // ---- find row ----
    m_expandBtn = iconButton( ":/chevron-right.svg", tr("Toggle Replace"), true );

    m_findEdit  = new QLineEdit;
    m_findEdit->setPlaceholderText( tr("Find") );
    m_findEdit->setFixedWidth( cFieldWidth );   // fixed → typing never resizes the bar
    m_findEdit->setFrame( false );

    m_caseBtn  = iconButton( ":/case-sensitive.svg", tr("Match Case"),            true );
    m_wordBtn  = iconButton( ":/whole-word.svg",     tr("Match Whole Word"),      true );
    m_regexBtn = iconButton( ":/regex.svg",          tr("Use Regular Expression"),true );
    QFrame* findField = makeField( m_findEdit, { m_caseBtn, m_wordBtn, m_regexBtn }, "findField" );

    m_countLabel = new QLabel;
    m_countLabel->setObjectName( "findCount" );
    m_countLabel->setAlignment( Qt::AlignRight | Qt::AlignVCenter );
    m_countLabel->setFixedWidth( cCountWidth );   // fixed → count text can't shift the row

    m_prevBtn  = iconButton( ":/arrow-up.svg",   tr("Previous Match")+" (Shift+Enter)", false );
    m_nextBtn  = iconButton( ":/arrow-down.svg", tr("Next Match")+" (Enter)",           false );
    m_inSelBtn = iconButton( ":/align-left.svg", tr("Find in Selection"),               true );
    m_closeBtn = iconButton( ":/close.svg",      tr("Close")+" (Esc)",                   false );

    QHBoxLayout* findRow = new QHBoxLayout;
    findRow->setContentsMargins( 0, 0, 0, 0 );
    findRow->setSpacing( 2 );
    findRow->addWidget( findField );
    findRow->addWidget( m_countLabel );
    findRow->addWidget( m_prevBtn );
    findRow->addWidget( m_nextBtn );
    findRow->addWidget( m_inSelBtn );
    findRow->addWidget( m_closeBtn );

    // ---- replace row (hidden until expanded) ----
    m_replaceEdit = new QLineEdit;
    m_replaceEdit->setPlaceholderText( tr("Replace") );
    m_replaceEdit->setFixedWidth( cFieldWidth );
    m_replaceEdit->setFrame( false );

    m_preserveBtn = iconButton( ":/case-upper.svg", tr("Preserve Case"), true );
    QFrame* replaceField = makeField( m_replaceEdit, { m_preserveBtn }, "replaceField" );

    m_replaceBtn    = iconButton( ":/replace.svg",     tr("Replace"),     false );
    m_replaceAllBtn = iconButton( ":/replace-all.svg", tr("Replace All"), false );

    QHBoxLayout* replaceRow = new QHBoxLayout;
    replaceRow->setContentsMargins( 0, 0, 0, 0 );
    replaceRow->setSpacing( 2 );
    replaceRow->addWidget( replaceField );
    replaceRow->addWidget( m_replaceBtn );
    replaceRow->addWidget( m_replaceAllBtn );
    replaceRow->addStretch( 1 );   // narrower than the find row; keep it left-packed
    m_replaceRow = new QWidget;
    m_replaceRow->setLayout( replaceRow );
    m_replaceRow->hide();

    // The expand chevron sits in its own left column spanning both rows.
    QVBoxLayout* rows = new QVBoxLayout;
    rows->setContentsMargins( 0, 0, 0, 0 );
    rows->setSpacing( 3 );
    rows->addLayout( findRow );
    rows->addWidget( m_replaceRow );

    QHBoxLayout* root = new QHBoxLayout( this );
    root->setContentsMargins( 4, 3, 5, 3 );
    root->setSpacing( 3 );
    root->addWidget( m_expandBtn, 0, Qt::AlignVCenter );
    root->addLayout( rows );

    // Debounce live search-as-you-type: a burst of keystrokes recomputes once,
    // ~110 ms after the last one, so typing stays smooth on large files.
    m_searchTimer = new QTimer( this );
    m_searchTimer->setSingleShot( true );
    m_searchTimer->setInterval( 110 );
    connect( m_searchTimer, &QTimer::timeout, this, &FindBar::onFindChanged );

    // ---- wiring ----
    connect( m_findEdit, &QLineEdit::textChanged,    m_searchTimer, qOverload<>(&QTimer::start) );
    connect( m_findEdit, &QLineEdit::returnPressed,  this, &FindBar::gotoNext );
    connect( m_replaceEdit, &QLineEdit::returnPressed, this, &FindBar::replaceOne );

    connect( m_caseBtn,  &QToolButton::toggled, this, &FindBar::onFindChanged );
    connect( m_wordBtn,  &QToolButton::toggled, this, &FindBar::onFindChanged );
    connect( m_regexBtn, &QToolButton::toggled, this, &FindBar::onFindChanged );
    connect( m_inSelBtn, &QToolButton::toggled, this, &FindBar::onFindChanged );

    connect( m_prevBtn,  &QToolButton::clicked, this, &FindBar::gotoPrev );
    connect( m_nextBtn,  &QToolButton::clicked, this, &FindBar::gotoNext );
    connect( m_closeBtn, &QToolButton::clicked, this, &FindBar::closeBar );
    connect( m_expandBtn, &QToolButton::toggled, this, &FindBar::toggleReplaceRow );

    connect( m_replaceBtn,    &QToolButton::clicked, this, &FindBar::replaceOne );
    connect( m_replaceAllBtn, &QToolButton::clicked, this, &FindBar::replaceAll );

    hide();
}

QTextDocument::FindFlags FindBar::baseFlags() const
{
    QTextDocument::FindFlags f;
    if( m_caseBtn->isChecked() ) f |= QTextDocument::FindCaseSensitively;
    if( m_wordBtn->isChecked() ) f |= QTextDocument::FindWholeWords;
    return f;
}

void FindBar::computeMatches()
{
    m_matches.clear();
    if( !m_editor ) return;

    const QString pattern = m_findEdit->text();
    if( pattern.isEmpty() ) return;

    QTextDocument* doc = m_editor->document();
    const QTextDocument::FindFlags flags = baseFlags();

    QRegularExpression re;
    const bool useRe = m_regexBtn->isChecked();
    if( useRe )
    {
        re.setPattern( pattern );
        re.setPatternOptions( m_caseBtn->isChecked() ? QRegularExpression::NoPatternOption
                                                     : QRegularExpression::CaseInsensitiveOption );
        if( !re.isValid() ) return;   // partial/invalid pattern: no matches, no noise
    }

    // "Find in Selection": restrict the sweep to the range captured at open.
    const bool scoped = m_inSelBtn->isChecked() && m_selStart >= 0 && m_selEnd > m_selStart;

    QTextCursor c( doc );
    if( scoped ) c.setPosition( m_selStart );
    while( m_matches.size() < cMaxMatches )
    {
        c = useRe ? doc->find( re, c, flags ) : doc->find( pattern, c, flags );
        if( c.isNull() ) break;
        if( scoped && c.selectionEnd() > m_selEnd ) break;   // ran past the selection

        if( c.selectionStart() == c.selectionEnd() )   // zero-width (e.g. regex "a*")
        {
            const int next = c.position() + 1;         // step past it or we'd loop forever
            if( next > doc->characterCount() ) break;
            c.setPosition( next );
            continue;
        }
        m_matches.append( c );
    }
}

// If a debounced live search is still pending, run the recompute now so an
// explicit action (Enter / next / replace) never acts on a stale match set.
void FindBar::flushSearch()
{
    if( !m_searchTimer->isActive() ) return;
    m_searchTimer->stop();
    computeMatches();
    if( m_current >= m_matches.size() ) m_current = -1;
}

int FindBar::matchAtOrAfter( int pos ) const
{
    for( int i=0; i<m_matches.size(); ++i )
        if( m_matches.at(i).selectionStart() >= pos ) return i;
    return 0;   // wrap to the first match
}

void FindBar::refreshHighlights()
{
    QList<QTextEdit::ExtraSelection> sels;

    // Find/search match highlight (VS Code): findMatchHighlight grey-blue for all
    // matches; the current match keeps the editor selection colour so it stays
    // distinct (VS Code marks the current one with a border, which QTextEdit
    // ExtraSelection can't draw).
    const QColor matchBg   = Theme::isDark() ? QColor("#515c6a") : QColor("#a8ac94");
    const QColor currentBg = Theme::editorSelection();

    for( int i=0; i<m_matches.size(); ++i )
    {
        QTextEdit::ExtraSelection es;
        es.cursor = m_matches.at(i);
        es.format.setBackground( i == m_current ? currentBg : matchBg );
        sels.append( es );
    }
    m_editor->setFound( sels );   // CodeEditor merges these into its extraSelections
}

void FindBar::updateCount()
{
    if( m_findEdit->text().isEmpty() ) m_countLabel->setText( QString() );
    else if( m_matches.isEmpty() )     m_countLabel->setText( tr("No results") );
    else m_countLabel->setText( tr("%1 of %2").arg( m_current+1 ).arg( m_matches.size() ) );
}

void FindBar::selectMatch( int index, bool moveView )
{
    if( index < 0 || index >= m_matches.size() ) { m_current = -1; refreshHighlights(); updateCount(); return; }

    m_current = index;
    if( moveView )
    {
        // Collapse to the match start so the editor scrolls to it without
        // leaving a native selection that fights the match highlight.
        QTextCursor vis = m_matches.at( index );
        vis.clearSelection();
        m_editor->setTextCursor( vis );
        m_editor->ensureCursorVisible();
        keepMatchBelowBar();          // keep it from parking behind the floating bar
    }
    refreshHighlights();
    updateCount();
}

void FindBar::onFindChanged()
{
    computeMatches();
    if( m_matches.isEmpty() ) { selectMatch( -1, false ); return; }

    const int pos = m_editor->textCursor().selectionStart();
    selectMatch( matchAtOrAfter( pos ), true );
}

void FindBar::gotoNext()
{
    flushSearch();
    if( m_matches.isEmpty() ) { computeMatches(); if( m_matches.isEmpty() ){ updateCount(); return; } m_current = -1; }
    selectMatch( (m_current + 1) % m_matches.size(), true );
}

void FindBar::gotoPrev()
{
    flushSearch();
    if( m_matches.isEmpty() ) { computeMatches(); if( m_matches.isEmpty() ){ updateCount(); return; } m_current = 0; }
    selectMatch( (m_current - 1 + m_matches.size()) % m_matches.size(), true );
}

// Adapt `repl` to the case shape of the text it replaces (VS Code "Preserve
// Case"): ALL CAPS -> upper, all lower -> lower, Capitalized -> capitalize.
QString FindBar::applyCasePattern( const QString& repl, const QString& matched ) const
{
    if( repl.isEmpty() || matched.isEmpty() ) return repl;

    bool hasAlpha = false, allUpper = true, allLower = true;
    for( const QChar c : matched )
        if( c.isLetter() ){ hasAlpha = true; if( c.isLower() ) allUpper = false; if( c.isUpper() ) allLower = false; }
    if( !hasAlpha ) return repl;

    if( allUpper ) return repl.toUpper();
    if( allLower ) return repl.toLower();
    if( matched.at(0).isUpper() ){ QString r = repl.toLower(); r[0] = r.at(0).toUpper(); return r; }
    return repl;
}

void FindBar::replaceOne()
{
    if( m_editor->isReadOnly() ) return;
    flushSearch();
    if( m_current < 0 || m_current >= m_matches.size() ) { gotoNext(); return; }

    QTextCursor c = m_matches.at( m_current );
    const QString repl = m_preserveBtn->isChecked() ? applyCasePattern( m_replaceEdit->text(), c.selectedText() )
                                                     : m_replaceEdit->text();
    c.insertText( repl );   // QTextCursor edit = one undo step

    // Matches shifted; recompute and land on the next one at/after the caret.
    computeMatches();
    if( m_matches.isEmpty() ) { selectMatch( -1, false ); return; }
    selectMatch( matchAtOrAfter( m_editor->textCursor().position() ), true );
}

void FindBar::replaceAll()
{
    if( m_editor->isReadOnly() ) return;
    flushSearch();
    computeMatches();
    if( m_matches.isEmpty() ) return;

    const QString with = m_replaceEdit->text();
    const bool preserve = m_preserveBtn->isChecked();
    const int n = m_matches.size();

    QTextCursor group( m_editor->document() );
    group.beginEditBlock();                      // whole run = a single undo
    for( int i = n-1; i >= 0; --i )              // back-to-front keeps positions valid
    {
        QTextCursor mc = m_matches.at( i );
        mc.insertText( preserve ? applyCasePattern( with, mc.selectedText() ) : with );
    }
    group.endEditBlock();

    computeMatches();
    selectMatch( m_matches.isEmpty() ? -1 : matchAtOrAfter( m_editor->textCursor().position() ), false );
    m_editor->showMsg( tr("Replaced %n occurrence(s)", "", n) );
}

void FindBar::toggleReplaceRow()
{
    const bool show = m_expandBtn->isChecked();
    m_expandBtn->setIcon( Theme::icon( show ? ":/chevron-down.svg" : ":/chevron-right.svg" ) );
    m_replaceRow->setVisible( show );
    adjustSize();
    reposition();
}

void FindBar::openBar( const QString& seed, bool withReplace )
{
    // Capture the "find in selection" scope: a multi-line selection means the
    // user wants to search within it (VS Code auto-enables the toggle and does
    // not seed the field). A single-line selection is a search term instead.
    const QTextCursor cur = m_editor->textCursor();
    QTextDocument* doc = m_editor->document();
    const bool multiLine = cur.hasSelection()
                        && doc->findBlock( cur.selectionStart() ) != doc->findBlock( cur.selectionEnd() );
    if( multiLine ) { m_selStart = cur.selectionStart(); m_selEnd = cur.selectionEnd(); }
    else            { m_selStart = m_selEnd = -1; }
    m_inSelBtn->setChecked( multiLine );

    if( withReplace != m_expandBtn->isChecked() ) m_expandBtn->setChecked( withReplace );
    else                                          toggleReplaceRow();   // ensure geometry synced

    if( !seed.isEmpty() ) m_findEdit->setText( seed );   // triggers onFindChanged

    show();
    raise();
    adjustSize();
    reposition();

    m_findEdit->setFocus();
    m_findEdit->selectAll();
    m_searchTimer->stop();    // seeding queued a debounce; run the search once, now
    onFindChanged();          // (re)highlight for the current field contents
}

void FindBar::closeBar()
{
    m_searchTimer->stop();
    m_editor->setFound( QList<QTextEdit::ExtraSelection>() );   // clear match highlights
    m_matches.clear();
    m_current = -1;
    hide();
    m_editor->setFocus();
}

void FindBar::reposition()
{
    if( !m_editor ) return;
    // Anchor to the top-right of the visible text area. The bar is a child of
    // the editor, so we work in editor coords: the viewport's geometry already
    // accounts for the line-number gutter on the left and the scrollbar on the
    // right, keeping the bar clear of both.
    const QRect vp = m_editor->viewport()->geometry();
    const int x = qMax( vp.left() + 6, vp.right() - width() - 12 );
    move( x, vp.top() + 8 );
}

// After revealing a match, the caret can land in the vertical band the floating
// bar covers (top-right). Nudge the view down just enough that the active match
// clears the bar, so next/prev never parks a match behind the overlay.
void FindBar::keepMatchBelowBar()
{
    if( !isVisible() ) return;
    const QRect cur = m_editor->cursorRect();                    // viewport coords
    const int barBottom = geometry().bottom() - m_editor->viewport()->y() + 6;
    const int overlap = barBottom - cur.top();
    if( overlap <= 0 ) return;

    const int lh = qMax( 1, cur.height() );
    const int lines = ( overlap + lh - 1 ) / lh;                 // px overlap -> whole lines
    QScrollBar* vb = m_editor->verticalScrollBar();
    vb->setValue( qMax( vb->minimum(), vb->value() - lines ) );  // scroll the doc down a touch
}

void FindBar::keyPressEvent( QKeyEvent* e )
{
    if( e->key() == Qt::Key_Escape ) { closeBar(); return; }
    if( e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter )
    {
        ( e->modifiers() & Qt::ShiftModifier ) ? gotoPrev() : gotoNext();
        return;
    }
    QFrame::keyPressEvent( e );
}

bool FindBar::eventFilter( QObject* o, QEvent* e )
{
    // Focus ring: drive a "focused" property on the field wrapper so the box
    // border can light up in the accent colour while the inner edit has focus.
    if( e->type() == QEvent::FocusIn || e->type() == QEvent::FocusOut )
    {
        QWidget* edit = qobject_cast<QWidget*>( o );
        if( edit && edit->parentWidget() )
        {
            QWidget* field = edit->parentWidget();
            field->setProperty( "focused", e->type() == QEvent::FocusIn );
            field->style()->unpolish( field );
            field->style()->polish( field );
        }
    }
    if( e->type() == QEvent::KeyPress )
    {
        QKeyEvent* ke = static_cast<QKeyEvent*>( e );
        if( ke->key() == Qt::Key_Escape ) { closeBar(); return true; }
        if( ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter )
        {
            if( o == m_replaceEdit ) { replaceOne(); return true; }
            ( ke->modifiers() & Qt::ShiftModifier ) ? gotoPrev() : gotoNext();
            return true;
        }
    }
    return QFrame::eventFilter( o, e );
}

void FindBar::applyTheme()
{
    // The panel/field/button chrome is themed from the app-wide stylesheet
    // (resources/themes/*.qss, "#editorFindBar" rules), and the Lucide icons
    // recolour themselves via Theme::icon. Only the live match highlights are
    // QTextEdit selections, which QSS can't reach — re-tint them here while the
    // bar is open.
    if( isVisible() ) refreshHighlights();
}
