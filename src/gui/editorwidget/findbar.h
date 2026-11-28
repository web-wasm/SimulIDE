/***************************************************************************
 *   Copyright (C) 2026 by SimulIDE authors                                *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QFrame>
#include <QList>
#include <QTextCursor>
#include <QTextDocument>

class CodeEditor;
class QLineEdit;
class QToolButton;
class QLabel;
class QFrame;
class QTimer;
class QKeyEvent;

// Inline VS Code-style find/replace overlay. A small floating panel pinned to
// the top-right of a CodeEditor's viewport (it stays put while the code
// scrolls). It highlights every match live, shows an "N of M" counter, and
// (when the chevron is expanded) offers replace / replace-all.
//
// Layout mirrors VS Code: the case / whole-word / regex toggles live *inside*
// the find field, preserve-case lives inside the replace field, and every
// glyph is a Lucide icon (src/icons/mainwindow/*.svg). The chrome is themed
// from resources/themes/*.qss ("#editorFindBar" rules); only the live match
// highlights are coloured here (QSS can't reach QTextEdit selections).
//
// The matching engine is QTextDocument::find with case / whole-word / regex
// options; matches are kept as QTextCursors, which Qt keeps position-correct
// across edits, so replace stays accurate without manual offset bookkeeping.
class FindBar : public QFrame
{
    Q_OBJECT

    public:
        FindBar( CodeEditor* editor );

        // Show the bar seeded with `seed` (usually the editor selection); expands
        // the replace row when `withReplace` (Ctrl+H). Re-focuses the find field.
        void openBar( const QString& seed, bool withReplace );
        void closeBar();          // hide, clear match highlights, focus the editor
        void reposition();        // re-anchor to the editor viewport's top-right
        void applyTheme();        // re-tint the live match highlights for the theme

    protected:
        void keyPressEvent( QKeyEvent* e ) override;         // Esc / Enter / Shift+Enter
        bool eventFilter( QObject* o, QEvent* e ) override;  // keys + field focus ring

    private slots:
        void onFindChanged();     // live: recompute, highlight, jump to first match
        void gotoNext();
        void gotoPrev();
        void replaceOne();
        void replaceAll();
        void toggleReplaceRow();

    private:
        // Build a themed icon tool button (Lucide glyph + tooltip), optionally
        // checkable. `iconRes` is a ":/name.svg" resource path.
        QToolButton* iconButton( const QString& iconRes, const QString& tip, bool checkable );
        // A field "box": a bordered frame wrapping a borderless line edit plus
        // any trailing in-field toggle buttons (VS Code puts Aa/ab/.* here).
        QFrame* makeField( QLineEdit* edit, const QList<QToolButton*>& trailing, const char* objName );

        void computeMatches();                          // fill m_matches from the document
        void flushSearch();                             // if a debounced search is pending, run it now
        void selectMatch( int index, bool moveView );   // make `index` the current match
        void keepMatchBelowBar();                        // nudge scroll so the match clears the overlay
        void refreshHighlights();                       // colour all matches via setFound()
        void updateCount();                             // "3 of 17" / "No results"
        int  matchAtOrAfter( int pos ) const;           // first match at/after doc pos (wraps)
        QString applyCasePattern( const QString& repl, const QString& matched ) const;
        QTextDocument::FindFlags baseFlags() const;     // case / whole-word (no direction)

        CodeEditor*  m_editor;

        // find row
        QToolButton* m_expandBtn;   // chevron: collapse/expand the replace row
        QLineEdit*   m_findEdit;
        QToolButton* m_caseBtn;     // in-field: match case      (Aa)
        QToolButton* m_wordBtn;     // in-field: match whole word (ab)
        QToolButton* m_regexBtn;    // in-field: use regex        (.*)
        QLabel*      m_countLabel;
        QToolButton* m_prevBtn;
        QToolButton* m_nextBtn;
        QToolButton* m_inSelBtn;    // scope search to the initial selection (≡)
        QToolButton* m_closeBtn;

        // replace row (collapsible)
        QWidget*     m_replaceRow;
        QLineEdit*   m_replaceEdit;
        QToolButton* m_preserveBtn; // in-field: preserve case on replace (AB)
        QToolButton* m_replaceBtn;
        QToolButton* m_replaceAllBtn;

        QTimer* m_searchTimer;      // debounces live search-as-you-type (smoothness)

        QList<QTextCursor> m_matches;
        int m_current = -1;

        // "Find in selection" scope, captured when the bar opens. Valid only
        // while m_inSelBtn is checked; matches outside [start,end] are dropped.
        int m_selStart = -1;
        int m_selEnd   = -1;
};
