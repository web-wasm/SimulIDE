/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QWidget>
#include <QMenu>
#include <QMap>

#include "compbase.h"
#include "codeeditor.h"
#include "outpaneltext.h"

class QTabWidget;
class QToolBar;
class QToolButton;
class QCompleter;
class QTimer;
class QModelIndex;
class QProgressDialog;
class QComboBox;
class QLabel;
class QPushButton;
class CodeEditor;
class FindReplace;

class EditorWidget : public QWidget, public CompBase
{
    Q_OBJECT

    public:
        EditorWidget( QWidget* parent );
        ~EditorWidget();

        int  fontSize() { return m_fontSize; }
        void setFontSize( int size );

        int  tabSize() { return m_tabSize; }
        void setTabSize( int size );

        bool showSpaces() { return m_showSpaces; }
        void setShowSpaces( bool show );

        bool spaceTabs() { return m_spaceTabs; }
        void setSpaceTabs( bool on );

        bool closeParenthesis() { return m_autoClose & 1<<0; }
        void setCloseParenthesis( bool c );

        bool closeBraces() { return m_autoClose & 1<<1; }
        void setCloseBraces( bool c );

        bool closeBrackets() { return m_autoClose & 1<<2; }
        void setCloseBrackets( bool c );

        bool closeQuotes() { return m_autoClose & 1<<3; }
        void setCloseQuotes( bool c );

        bool closeSquotes() { return m_autoClose & 1<<4; }
        void setCloseSquotes( bool c );

        bool close();

       CodeEditor* getCodeEditor();

       QString tabString() { return m_tab; }

       QFont getFont() { return m_font; }
       void scaleFont( int s ) { m_fontSize += s;}

       QStringList getFiles() { return m_fileList.keys(); }
       QList<CodeEditor*> openEditors() { return getCodeEditors(); }
       void restoreFile( QString filePath );
       void flushToDisk();  // write all open documents to their files (no dialogs)
       void resetEditor();  // discard everything: close all tabs + MCU registrations (no prompts)

       QToolBar* editorToolBar()   const { return m_editorToolBar; }
       QToolBar* findToolBar()     const { return m_findToolBar; }
       QToolBar* compileToolBar()  const { return m_compileToolBar; }
       QToolBar* debuggerToolBar() const { return m_debuggerToolBar; }

       QAction* stepAction() const { return stepAct; }
       QAction* stepOverAction() const { return stepOverAct; }
       QAction* stepOutAction() const { return stepOutAct; }
       QAction* runAction() const { return runAct; }
       QAction* pauseAction() const { return pauseAct; }
       QAction* resetAction() const { return resetAct; }
       QAction* stopAction() const { return stopAct; }

       // Per-MCU source grouping. The circuit registers one entry per MCU it
       // creates; the header dropdown lets the user switch which MCU's source
       // files are shown, and which MCU is the "main" (compile/upload) target.
       struct McuInfo
       {
           QString uid;        // MCU component uid (also its source-folder name)
           QString label;      // text shown in the dropdown
           QString dir;        // folder holding this MCU's source files
           QString mainFile;   // primary/entry source file (made the active tab)
           QString compiler;   // compiler name to force on the main file
           QString device;     // MCU device, passed to the debugger
           QString boardName;  // board name (empty for raw MCUs)
           bool hexMode = false;     // false=CODE (compile), true=user HEX
           bool buildPending = false;// transient: queued for build at Start
       };
       void registerMcu( const McuInfo& info );
       void unregisterMcu( const QString& uid );
       void selectMcu( const QString& uid );

       // Sync the HEX/Code toggle (and McuInfo cache) from the MCU component's
       // persisted mode. Called when an MCU is selected or its mode changes
       // elsewhere (e.g. right-click Load firmware).
       void refreshMcuModeToggle( const QString& uid );

       // Project open: preload a bundled .hex (already inside the MCU's
       // folder) into the given MCU's flash; for a HEX-mode MCU also show
       // the read-only hex viewer tab. Targeted by uid — no dialogs, does
       // not switch the current-MCU selection.
       void restoreMcuHex( const QString& uid, const QString& hexPath );

    public slots:
       void loadFile( QString filePath );
       void closeFileTab( const QString& filePath );
       void updateStatusBar();
       bool save();
       virtual void pause(){;}
       virtual void stop(){;}
       virtual void run(){;}
       void findReplaceDialog();
       void reload();
       void updateDoc( int tab=0 );

    protected slots:
        void confEditor();
        void confFile();
        void confCompiler();
        void openRecentFile();
        void newFile();
        void open();
        bool saveAs();
        void closeTab(int);
        void documentWasModified();
        void mcuComboChanged( int index );
        void setCurrentMcuMode( bool hex );   // HEX/Code toggle clicked
        void loadHexForCurrentMcu();          // pick + upload a new .hex
        void showHexForCurrentMcu();          // HEX button: always open picker to load a user hex

        void cut()   { getCodeEditor()->cut(); }
        void copy()  { getCodeEditor()->copy(); }
        void paste() { getCodeEditor()->paste(); }
        void undo()  { getCodeEditor()->undo(); }
        void redo()  { getCodeEditor()->redo(); }

        virtual void debug(){;}
        virtual void step(){;}
        virtual void stepOver(){;}
        virtual void stepOut(){;}
        virtual void reset() {;}
        void compile() { getCodeEditor()->compile(); } /// m_compiler.compile( getCodeEditor()->getFilePath() );

        virtual bool upload() {return false;}

    protected:
        void docShowSpaces( CodeEditor* ce );

        void setAutoClose( int ac ) { m_autoClose = ac; }

        QList<CodeEditor*> getCodeEditors();

        void dropEvent( QDropEvent* event );
        void dragEnterEvent( QDragEnterEvent* event);
        void keyPressEvent( QKeyEvent* event );
        bool eventFilter( QObject* watched, QEvent* event ) override;
        void updateTabCloseButtons();
        void updateTabVisibilityForMode();   // HEX: only hex tab; CODE: only source tabs
        // Per-tab "⋮" menu button (Save / Delete), installed on the tab's right
        // side. `ce` is captured so it survives tab reordering.
        void installTabMenu( int tabIdx, CodeEditor* ce );
        // False for the main sketch tab and read-only firmware tabs (they can't
        // be closed), so the "Delete" action is disabled for them.
        bool isTabDeletable( CodeEditor* ce );

        void createWidgets();
        void createActions();
        void createToolBars();

        void readSettings();
        void writeSettings();

        void enableFileActs( bool enable );
        void enableDebugActs( bool enable );
        void setStepActs( bool s );
        // True when at least one MCU is in CODE mode (compilable .c/.cpp/.ino
        // source) — i.e. there is something to debug. HEX-mode MCUs don't count.
        bool hasDebuggableMcu() const;

        enum { MaxRecentFiles = 10 };
        void addRecentFile( QString filePath );
        void updateRecentFileActions();

        bool maybeSave();
        bool saveFile( QString fileName );

        void addDocument( QString file, bool main );
        int calcTabstopWidth();

        void showMcuFiles( const QString& uid );

        // Bring the selected MCU's main source file to the front tab.
        void showCodeTab();

        // Open (or focus, if already open) the given MCU's loaded .hex as a
        // read-only viewer. Returns the tab's file path, or empty if that MCU
        // has no .hex firmware on disk.
        QString openMcuHexTab( const QString& uid );

        // Stage a user-chosen .hex into the current MCU's source folder, upload
        // it into that MCU's flash, and open its text in a "<name>.hex" tab.
        void displayLoadedHex( class Mcu* mcu, const QString& baseName,
                               const QByteArray& content );

        // Make this MCU's open source tabs (.ino/.cpp/… — never the hex-dump
        // viewer) read-only or editable. HEX mode => read-only (the sketch isn't
        // compiled), CODE mode => editable. Per-MCU, so MCUs stay independent.
        void setMcuSourcesReadOnly( const QString& uid, bool readOnly );

        // Discard a user-uploaded .hex when the MCU is switched back to CODE:
        // forget the firmware, close its read-only hex tab, and delete the
        // staged file so Start compiles the sketch from scratch.
        void discardMcuHex( const QString& uid );

        QFont m_font;
        int m_fontSize;
        int m_tabSize;

        QString m_tab;

        bool m_showSpaces;
        bool m_spaceTabs;
        uint8_t m_autoClose;

        OutPanelText m_outPane;

        QString     m_lastDir;
        QHash<QString, QWidget*> m_fileList;

        QTabWidget*  m_docWidget;
        FindReplace* m_findRepDialog;

        QComboBox* m_mcuCombo;
        QLabel*    m_mcuLabel;
        QWidget*   m_toggleContainer;
        QPushButton* m_hexBtn;   // HEX/Code toggle (per selected MCU)
        QPushButton* m_codeBtn;

        QLabel* m_statusPos;    // Ln x, Col y
        QLabel* m_statusLang;   // language / compiler
        QLabel* m_statusTab;    // Spaces:N / Tab Size:N
        QLabel* m_statusEnc;    // UTF-8
        QLabel* m_statusBadge;  // Idle / Compiling / Running / Error
        QLabel* m_statusTheme;  // system (dark) / light
        QMap<QString, McuInfo> m_mcuMap;   // uid -> info
        QString    m_currentMcu;           // uid of the selected (main) MCU

        QMenu m_settingsMenu;
        QMenu m_fileMenu;
        QMenu m_moreMenu;
        QToolButton* m_moreButton;

        QToolBar* m_editorToolBar;
        QToolBar* m_findToolBar;
        QToolBar* m_compileToolBar;
        QToolBar* m_debuggerToolBar;

        QAction* confEditAct;
        QAction* confFileAct;
        QAction* confCompAct;

        QAction* recentFileActs[MaxRecentFiles];
        QAction* newAct;
        QAction* openAct;
        QAction* saveAct;
        QAction* saveAsAct;
        QAction* aboutAct;
        QAction* aboutQtAct;
        QAction* undoAct;
        QAction* redoAct;

        QAction* cutAct;
        QAction* copyAct;
        QAction* pasteAct;
        
        QAction* debugAct;
        
        QAction* stepAct;
        QAction* stepOverAct;
        QAction* stepOutAct;
        QAction* runAct;
        QAction* pauseAct;
        QAction* resetAct;
        QAction* stopAct;
        QAction* compileAct;
        QAction* loadAct;
        QAction* findQtAct;
};
