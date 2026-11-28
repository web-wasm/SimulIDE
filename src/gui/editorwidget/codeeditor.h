/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QPlainTextEdit>
#include <QModelIndex>
#include <QTextBlock>
#include <QTextCursor>

#include "compbase.h"

// Custom document layout so QPlainTextEdit gets real line spacing.
// QPlainTextEdit's stock QPlainTextDocumentLayout ignores the QTextBlockFormat
// line-height (that logic lives only in QTextEdit's QTextDocumentLayout), so the
// only way to add vertical breathing room is to report a taller bounding rect
// per block. QPlainTextEdit stacks/paints blocks and the gutter by accumulating
// blockBoundingRect() heights, so extending it here spaces every line uniformly.
class CodeLineLayout : public QPlainTextDocumentLayout
{
    public:
        explicit CodeLineLayout( QTextDocument* doc )
            : QPlainTextDocumentLayout( doc ) {}

        // Extra pixels appended below each line (0 disables, e.g. hex viewer).
        void setExtraSpacing( qreal extra )
        {
            if( qFuzzyCompare( m_extra + 1.0, extra + 1.0 ) ) return;
            m_extra = extra;
            emit documentSizeChanged( documentSize() );  // refresh scroll range
            emit update();                               // repaint at new metrics
        }
        qreal extraSpacing() const { return m_extra; }

        QRectF blockBoundingRect( const QTextBlock& block ) const override
        {
            QRectF r = QPlainTextDocumentLayout::blockBoundingRect( block );
            if( m_extra > 0.0 && r.height() > 0.0 ) r.setHeight( r.height() + m_extra );
            return r;
        }

    private:
        qreal m_extra = 0.0;
};

class BaseDebugger;
class LineNumberArea;
class HexHeaderArea;
class FindBar;
class Highlighter;
class OutPanelText;
class QCompleter;
class QTimer;
class QModelIndex;
class QDialog;
class QLabel;

class CodeEditor : public QPlainTextEdit, public CompBase
{
    Q_OBJECT

    public:
        CodeEditor( QWidget* parent, OutPanelText* outPane );
        ~CodeEditor();

        // One Arduino library entry in the #include autocompletion popup.
        // `header` is the actual file to put in #include <...> on select;
        // the rest is metadata shown in the card to disambiguate libraries
        // that share a (near-)identical name.
        struct IncludeLib {
            QString name;
            QString header;        // first provided include, or empty if the
                                   // index carried no provides_includes
            QStringList includes;  // all headers the library provides (may be
                                   // empty → resolve on select via the server)
            QString sentence;
            QString author;
            QString version;
            QString status;     // "installed" | "not_installed"
            QString link;       // arduinolibraries.info info page (clickable)
        };

        // Custom item-data roles carried by the #include popup model and read
        // back by IncludeItemDelegate when rendering the cards. DisplayRole
        // stays the library name (used to look up the header on selection).
        enum IncludeRole {
            HeaderRole = Qt::UserRole + 1,
            SentenceRole,
            AuthorRole,
            VersionRole,
            StatusRole,
            LinkRole
        };

        void dummySetter( QString ) {;}

        void setFile( QString filePath );
        QString getFile() { return m_file ; }

        // Read-only firmware viewer: render `content` (Intel HEX text or raw
        // bytes) as a formatted hex dump and lock the editor so the firmware
        // can be inspected but not edited or accidentally overwritten.
        void setHexContent( const QByteArray& content );      // stock raw Intel-HEX text view
        void setHexDumpContent( const QByteArray& content );  // polished hexdump (future use)
        // True for either firmware view (raw-text or hexdump): both are read-only
        // firmware tabs, so the save/close/no-compile guards treat them the same.
        bool isHexViewer() const { return m_hexViewer || m_hexText; }

        // Hex-viewer status-bar helpers. hexCursorOffset() maps the text cursor
        // (or the hovered byte) to a byte offset, or -1 when not on a byte.
        int hexByteCount()   const { return m_hexByteCount; }
        int hexCursorOffset() const;

        QString compName();
        void setCompName( QString n );

        bool saveAtClose() { return m_saveAtClose; }
        void setSaveAtClose( bool s ) { m_saveAtClose = s; }

        bool loadCompiler() { return m_loadCompiler; }
        void setLoadCompiler( bool l ) { m_loadCompiler = l; }

        bool loadBreakp() { return m_loadBreakp; }
        void setLoadBreakp( bool l ) { m_loadBreakp = l; }

        bool openFiles() { return m_openFiles; }
        void setOpenFiles( bool o ) { m_openFiles = o; }

        QString circuit();
        void setCircuit( QString c );

        QString breakpoints();
        void setBreakpoints( QString bp );

        QString fileList();
        void setFileList( QString fl );

        void setAutoClose( uint8_t ac ) { m_autoClose = ac; }

        void addKeyWords( QStringList words );
        void setFunctions( QStringList words );
        void setMemberWords( QMap<QString, QStringList> mb );
        void setExtraTypes( QStringList types );

        // Callback for the async Arduino library search: `libs` are the
        // libraries returned by the server for `forQuery`. Refreshes the
        // #include popup if the user is still typing that same prefix.
        void setIncludeLibraries( QList<IncludeLib> libs, QString forQuery );

        // Callback for the async header resolve kicked off when the user picks a
        // library whose index entry had no provides_includes. `headers` are the
        // library's real headers (empty on failure). Hides the "resolving" busy
        // indicator and inserts the chosen #include line(s) for `libName`.
        void setResolvedHeaders( const QString& libName, const QStringList& headers );

        void setSyntaxFile( QString file );

        void loadConfig();
        void saveConfig();

        void closing() { if( m_saveAtClose ) saveConfig(); }

        int debugLine() { return m_debugLine; }
        void setDebugLine( int line ) { m_debugLine = line; }

        void addBreakPoint( int line );
        // Register a compiler diagnostic on `line` (1-based). Besides the gutter
        // marker, a VS-Code-style wavy underline is drawn on the offending code
        // and `msg` is shown as a tooltip when hovering it. `col` (1-based, 0 =
        // unknown) anchors the underline at the offending token.
        void addError(   int line, const QString& msg = QString(), int col = 0 );
        void addWarning( int line, const QString& msg = QString(), int col = 0 );

        QList<int>* getBreakPoints() { return &m_brkPoints; }
        QList<int>* getErrors()      { return &m_errors; }
        QList<int>* getWarnings()    { return &m_warnings; }

        void startDebug();
        void stopDebug();

        void lineNumberAreaPaintEvent( QPaintEvent* event );
        int  lineNumberAreaWidth();

        // Sticky hex-viewer header (00..0F column labels) painted in a top
        // viewport margin so it stays pinned while the dump scrolls.
        void hexHeaderPaintEvent( QPaintEvent* event );
        int  hexHeaderHeight() const;   // 0 when not a hex viewer

        BaseDebugger* getCompiler() { return m_compiler; }
        //void setCompiler( BaseDebugger* comp );

        void fileProps();

        QList<int> getFound();
        void setFound( QList<QTextEdit::ExtraSelection> sel );

        void showMsg( QString msg );

        // Open the inline find/replace overlay (created lazily), seeded with the
        // current selection; `replace` expands the replace row (Ctrl+H vs Ctrl+F).
        void openFindBar( bool replace );

        void updateScreen();

        void toggleBreak() { m_brkAction = 3; }

        bool compile( bool debug=false );

        // Re-apply the editor palette + syntax colours from the current Theme.
        void applyTheme();
        // Roomier line spacing (VS Code feel): +25% line height for code and the
        // line-number gutter, driven by CodeLineLayout. Recomputed from the
        // current font metrics; safe to call any time (no-op in hex mode).
        void applyLineSpacing();
        static constexpr qreal cLineHeightExtra = 0.28;   // ~1.5 line-height (VS Code)
        // Live light/dark switch: re-theme every open document.
        static void updateTheme();

        // Getters used by IncludeItemDelegate to fetch current hover status on the
        // "Add to Code" button (so it brightens under the pointer).
        QModelIndex hoveredIndex() const { return m_hoveredIndex; }
        bool hoveredOnAdd() const { return m_hoveredOnAdd; }

    public slots:
        void slotAddBreak() { m_brkAction = 1; }
        void slotRemBreak() { m_brkAction = 2; }
        void slotClearBreak() { m_brkPoints.clear(); }
        void insertCompletion( QString text );

    private slots:
        void updateLineNumberAreaWidth(int) { setViewportMargins( lineNumberAreaWidth(), hexHeaderHeight(), 0, 0 ); }
        void updateLineNumberArea( const QRect &, int );
        void highlightCurrentLine();
        void onCursorPositionChanged();
        void deleteSelected();
        void requestIncludeLibraries();   // debounce-timer driven server query

    protected:
        void resizeEvent( QResizeEvent* event );
        void keyPressEvent( QKeyEvent* event );
        void contextMenuEvent( QContextMenuEvent* event );
        void paintEvent( QPaintEvent* event );   // base text + indent guides + extra carets
        void mousePressEvent( QMouseEvent* event ) override;  // Alt+Click multi-cursor
        void mouseMoveEvent( QMouseEvent* event ) override;   // hex hover sync
        void leaveEvent( QEvent* event ) override;            // clear hex hover
        // QEvent::ToolTip on the text canvas: show the compiler error/warning
        // message when hovering a squiggled range (VS Code style).
        bool viewportEvent( QEvent* event ) override;
        // Intercept clicks on the #include popup's "docs" pill to open the
        // library's info page instead of selecting/inserting the item.
        bool eventFilter( QObject* obj, QEvent* event ) override;

    private:
        int  getSyntaxCoincidences();
        void remBreakPoint( int line );
        void indentSelection( bool unIndent );

        // ---- VS Code line-editing commands (single-cursor) ----
        // Duplicate the selected line(s) (or the caret line) above/below,
        // leaving the selection on the fresh copy. Shift+Alt+Up/Down.
        void duplicateLines( bool up );
        // Move the selected line(s) (or the caret line) up/down by one,
        // preserving the selection and caret column. Alt+Up/Down.
        void moveLines( bool up );
        // Toggle a line comment on the selected line(s) (or the caret line):
        // uncomment when every non-blank line is already commented, else
        // comment. Ctrl+/. No-op for languages without a line-comment token.
        void toggleLineComment();
        // Line-comment token for the current file's language ("//", ";", …);
        // empty when the language has no single-line comment.
        QString commentToken() const;
        // Whole-line span [firstBlock .. lastBlock] the current selection
        // touches, dropping a block the selection only reaches at column 0.
        void selectedLineRange( QTextBlock& first, QTextBlock& last ) const;
        void complete( QKeyEvent* e );
        // Returns true and fills `query` with the partial library name when
        // the cursor sits inside an #include <...> / "..." token.
        bool includeContext( QString& query );
        void showIncludePopup();   // populate + show the library card popup
        // Entry point when a library is chosen from the popup. Looks up the
        // library's headers (from m_includeLibs); inserts them directly when
        // known, or resolves them from the server (with a busy indicator) when
        // the index carried none.
        void insertIncludeHeader( const QString& libName );
        // Captures the #include line the cursor sits on (block, indentation,
        // bracket style) so an async resolve can rewrite it after the popup is
        // gone and the user may have moved focus.
        void captureIncludeLineContext();
        // Decides between inserting a single header, or prompting with a
        // pre-checked picker for multi-header libraries, then writes the lines.
        void chooseAndInsertHeaders( const QString& libName, const QStringList& headers );
        // Pre-checked checklist of `headers`; returns the chosen subset (empty
        // if cancelled).
        QStringList pickHeaders( const QString& libName, const QStringList& headers );
        // Rewrites the captured include line into one `#include` per header.
        void writeIncludeLines( const QStringList& headers );
        void resetIncludeMode();   // hide popup, clear flags, restore completer
        QString wordUnderCursor();
        void matchBrackets();   // fills m_bracketPos (drawn as outline in paintEvent)
        void wordOccurrences( QList<QTextEdit::ExtraSelection>& sels );

        // ---- Multi-cursor (VS Code style) ----
        // QPlainTextEdit has one native cursor (textCursor()); m_extraCursors
        // holds the additional carets. Edits/moves fan out to all of them, the
        // extra carets blink via m_caretTimer, and their carets are painted in
        // paintEvent (Qt only draws the native one).
        void addNextOccurrence();               // Ctrl/Cmd+D: add next match of the selection/word
        void selectAllOccurrences();            // Ctrl/Cmd+Shift+L: a cursor on every occurrence
        void addCursorVertical( bool up );      // Ctrl+Alt+Up/Down: add caret on the line above/below
        void toggleCursorAt( const QTextCursor& c );  // Alt+Click: add/remove a caret at a point
        // Route an editing/movement key to every cursor while multi-cursor is
        // active. Returns true if consumed; false collapses to a single cursor
        // and lets normal handling proceed.
        bool handleMultiCursorKey( QKeyEvent* e );
        void moveAllCursors( QTextCursor::MoveOperation op, bool keepAnchor );
        void insertAtAllCursors( const QString& text );
        void deleteAtAllCursors( bool forward );      // false=Backspace, true=Delete
        void collapseCursors();                 // drop extras, back to one cursor
        void refreshCursors();                  // de-dupe, re-highlight, drive the blink timer
        void blinkCarets();                     // timer tick: toggle extra-caret visibility
        void resetCaretBlink();                 // show carets now + restart the blink phase

        // ---- hex viewer internals ----
        void applyHexFormats();                    // static address/ASCII colouring
        void hexHighlight();                       // row + byte↔ASCII sync selections
        int  hexHexStart( int byteCol ) const;     // char index of a byte's hex pair
        int  hexAsciiStart() const { return m_hexOffW + 55; } // ASCII col 0 (past the '|')
        int  hexColAtPos( const QString& line, int posInBlock ) const; // pos → byte col
        bool hexActiveByte( int& blockNo, int& byteCol ) const;        // hover, else cursor

        BaseDebugger* m_compiler;
        OutPanelText* m_outPane;

        LineNumberArea* m_lNumArea;
        CodeLineLayout* m_lineLayout = nullptr;  // taller-line layout (spacing)
        HexHeaderArea*  m_hexHeader = nullptr;   // sticky 00..0F header (hex mode)
        QString         m_hexHeaderText;         // the pinned header row's text
        FindBar*        m_findBar = nullptr;     // inline find/replace overlay (lazy)
        Highlighter*    m_hlighter;

        //QString m_prevWord;
        QString m_object;
        QStringList m_objects;
        QStringList m_keyWords;
        QMap<QString, QStringList> m_memberWords;
        QCompleter* m_completer;

        // ---- Arduino #include <...> library autocompletion ----
        bool m_includeMode = false;     // popup is currently in #include context
        QString m_includeQuery;         // partial library name last typed
        QList<IncludeLib> m_includeLibs;// latest server-provided suggestions
        QTimer* m_includeTimer;         // debounces the per-keystroke server query
        QModelIndex m_hoveredIndex;     // Index of library card currently hovered/selected
        bool m_hoveredOnAdd = false;    // True if hover is specifically over the "Add to Code" button

        // ---- async header resolve (for libraries with no provides_includes) ----
        QString m_pendingIncludeLib;    // library awaiting a server header reply
        int     m_inclBlock = -1;       // block number of the captured #include line
        QString m_inclLead;             // leading indentation of that line
        QChar   m_inclOpen  = '<';      // bracket style the user opened with
        QChar   m_inclClose = '>';
        QDialog* m_headerResolveDlg   = nullptr;   // "Resolving headers" busy modal (lazy)
        QLabel*  m_headerResolveLabel = nullptr;   // its body line (per-library text)

        QList<QTextEdit::ExtraSelection> m_found;
        QList<int> m_bracketPos;   // positions of the matched bracket pair (or empty)

        // ---- Multi-cursor state ----
        QList<QTextCursor> m_extraCursors; // secondary carets (primary is textCursor())
        QTimer* m_caretTimer = nullptr;    // blinks ALL carets in one phase (multi-cursor)
        bool    m_caretOn = true;          // current blink phase (carets visible)
        int     m_baseCaretW = 1;          // native caret width, restored on collapse
                                           // (set to 0 in multi-cursor so we draw all carets)

        // ---- Compiler diagnostics (VS Code style squiggles + hover tooltip) ----
        // Each diagnostic keeps a position-anchored QTextCursor selecting the
        // squiggled range, so it follows the text automatically as the user
        // edits (no line remapping needed, unlike the gutter m_errors list).
        struct Diagnostic {
            QTextCursor cursor;   // selection spanning the underlined range
            QString     msg;      // compiler message (tooltip body)
            bool        error;    // true = error (red), false = warning (orange)
        };
        // Anchor a diagnostic on `line`/`col` (1-based; col 0 = whole line) and
        // repaint the squiggles. Called from addError()/addWarning().
        void addDiagnostic( int line, int col, const QString& msg, bool error );
        // Append one wavy-underline ExtraSelection per diagnostic.
        void diagnosticSelections( QList<QTextEdit::ExtraSelection>& sels );

        QList<Diagnostic> m_diagnostics;

        QString m_file;
        QString m_help;

        QList<int> m_brkPoints;
        QList<int> m_errors;
        QList<int> m_warnings;

        int m_brkAction;    // 0 = no action, 1 = add brkpoint, 2 = rem brkpoint
        int m_debugLine;
        int m_numLines;

        uint8_t m_autoClose;

        bool m_hexViewer = false;   // custom hexdump rendering (see setHexDumpContent)
        bool m_hexText   = false;   // stock raw-text firmware view (see setHexContent)
        // ---- hex viewer layout + interactive state (all -1/0 when not hex) ----
        int m_hexOffW      = 8;     // address-column width in chars (set per file)
        int m_hexByteCount = 0;     // total bytes in the dump (status bar / bounds)
        int m_hexHoverBlock = -1;   // block under the mouse (>=1; block 0 = header)
        int m_hexHoverCol   = -1;   // byte column 0..15 under the mouse, or -1
        bool m_saveAtClose;
        bool m_openFiles;
        bool m_openCircuit;
        bool m_loadCompiler;
        bool m_loadBreakp;

        QString m_tab;
        QFont m_font;

 static QStringList m_picInstr;
 static QStringList m_avrInstr;
 static QStringList m_i51Instr;

 static QList<CodeEditor*> m_documents;
};


// ********************* CLASS LineNumberArea **********************************

class LineNumberArea : public QWidget
{
    Q_OBJECT
    
    public:
        LineNumberArea( CodeEditor* editor );
        ~LineNumberArea();

        QSize sizeHint() const { return QSize( m_codeEditor->lineNumberAreaWidth(), 0 ); }

        int lastPos;

    protected:
        void contextMenuEvent( QContextMenuEvent* event);
        void mousePressEvent( QMouseEvent* event );
        void paintEvent( QPaintEvent* event ) { m_codeEditor->lineNumberAreaPaintEvent( event ); }

    private:
        CodeEditor* m_codeEditor;
};


// ********************* CLASS HexHeaderArea **********************************
// The pinned column header for the firmware hex viewer. A thin child widget
// living in the editor's top viewport margin; paints the 00..0F labels aligned
// with the byte columns below and stays put while the dump scrolls vertically.

class HexHeaderArea : public QWidget
{
    Q_OBJECT

    public:
        HexHeaderArea( CodeEditor* editor );

        QSize sizeHint() const override;

    protected:
        void paintEvent( QPaintEvent* event ) override { m_codeEditor->hexHeaderPaintEvent( event ); }

    private:
        CodeEditor* m_codeEditor;
};

/*#include <QTextBlockUserData>
class UserData : public QTextBlockUserData
{
    public:
        UserData()
        {
            breakp = false;
            error   = false;
            warning = false;
        }
        ~UserData(){;}

        bool breakp;
        bool error;
        bool warning;

};*/
