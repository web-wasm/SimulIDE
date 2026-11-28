/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QMainWindow>
#include <QWidget>
#include <QDir>
#include <QRect>
#include <QSize>
#include <QString>
#include <functional>

class ComponentList;
class ComponentPanel;
class CircuitWidget;
class EditorWindow;
class FileWidget;
class Installer;
class QVBoxLayout;
class QLineEdit;
class QLabel;
class QPushButton;
class QSplitter;
class QSettings;
class QPropertyAnimation;
class QToolButton;
class QTimer;
class QPaintEvent;
class QMouseEvent;

// Compact animated run-state indicator that lives in the floating sim card in
// place of the old wide text pill. A single frame timer drives a per-state
// micro-animation drawn with QPainter (no QSS animation exists):
//   Running -> green radar/ripple pulse
//   Paused  -> amber pause bars, slow fade
//   Error   -> red "!" with a one-shot shake, then steady
// Running/Paused show their label for 2s then collapse to just the dot (B);
// Error is chip-only with the full text on hover and click-to-expand inline (C).
// No Q_OBJECT: it uses only lambda-connected timers and event overrides.
class StatusChip : public QWidget
{
    public:
        enum State { Idle, Running, Paused, Compiling, Error };
        explicit StatusChip( QWidget* parent = nullptr );

        void  setState( State s, const QString& text = QString() );
        State state() const { return m_state; }

        // Invoked whenever the preferred width changes (state / collapse /
        // expand) so the host can re-animate the card that contains the chip.
        void  setOnResize( std::function<void()> cb ) { m_onResize = cb; }

        QSize sizeHint() const override;

    protected:
        void paintEvent( QPaintEvent* ) override;
        void mousePressEvent( QMouseEvent* ) override;

    private:
        int  textWidth() const;
        void notifyResize();

        State   m_state      = Idle;
        QString m_text;
        bool    m_showText   = false;   // running/paused: 2s then false; error: click-toggled
        double  m_phase      = 0.0;     // free-running seconds counter driving the anims
        double  m_shakeStart = -1.0;    // m_phase at which the error shake began
        QTimer* m_anim       = nullptr; // ~33fps repaint while active
        QTimer* m_collapse   = nullptr; // one-shot 2s auto-collapse (running/paused)
        std::function<void()> m_onResize;
};

enum Langs {
    English = 0,
    Chinese,
    Traditional_Chinese,
    Czech,
//    Dutch,
//    French,
    German,
//    Italian,
//    Russian,
    Spanish,
//    Portuguese,
    Pt_Brasil,
//    Slovak,
//    Turkish
};

class MainWindow : public QMainWindow
{
    Q_OBJECT

    public:
        MainWindow();
        ~MainWindow();

        QSettings* settings();
        QSettings* compSettings();

        void hideGui();

        // Full-window busy overlay (e.g. "Loading Project..." while the
        // jsbridge downloads a project zip). Blocks input while visible.
        void showLoadingOverlay( const QString& msg );
        void hideLoadingOverlay();

        void readSettings();
        
        void setFile( QString file );
        void setState( QString state );

        QString loc();
        void setLoc( QString loc );

        Langs lang() { return m_lang; }
        void setLang( Langs lang );

        void setDefaultFontName( const QString& fontName );
        QString defaultFontName() { return m_fontName; }
        
        float fontScale() { return m_fontScale; }
        void setFontScale( float scale ) { m_fontScale = scale; }

        int autoBck() { return m_autoBck; }
        void setAutoBck( int secs ) { m_autoBck = secs; }

        int autoupdate() { return m_autoUpdt; }
        void setAutoUpdate( int a ) { m_autoUpdt = a; }

        int revision() { return m_revision; }

        QString getHelp( QString name, bool save=true );

        QString getTempPath( QString file );            // Get file path in tmp folder
        QString getConfigPath( QString file );            // Get file path in config folder
        QString getDataFilePath( QString file );          // Get file path in data folder, first user folder, if not SimulIDE folder
        QString getCircFilePath( QString file );          // Get file path in circuit folder
        QString getUserFilePath( QString f );             // Get file path in user folder
        QString userPath() { return m_userDir; }          // User folder path
        void setUserPath( QString p );
        void getUserPath();                               // File open Dialog
        
        void showEditor();
        void hideEditor();

        // Apply a theme ("light" | "dark") live: reloads the QSS, switches the
        // canvas/icon colours, and repaints — no restart. Called at startup and
        // by the WASM jsbridge setTheme() so the embedding shell can drive it.
        void applyTheme( const QString& name );

        QLineEdit* searchBar() const { return m_searchComponent; }
        StatusChip* statusChip() const { return m_statusChip; }

        // Geometry of the floating zoom card (centralWidget coords), so the
        // sim-info overlay can anchor itself just below it. Empty until the
        // floating bars are built.
        QRect zoomCardGeometry() const;

        Installer* installer() { return m_installer; }
        QToolButton* debugButton() const { return m_debugBtn; }

        // Show/hide the top-middle debugger-controls card (called by
        // CircuitWidget::setDebugMode as debugging starts/stops).
        void setDebugCardVisible( bool on );

 static MainWindow* self() { return m_pSelf; }

    protected:
        void closeEvent( QCloseEvent* event );
        void keyPressEvent( QKeyEvent* event );
        bool eventFilter( QObject* obj, QEvent* event ) override;
        void resizeEvent( QResizeEvent* event ) override;

    private slots:
        void searchChanged();
        void clearSearch();

    private:
        void createWidgets();
        void writeSettings();
        QString getFilePath( QString filename, QString directory );

        // Drawer geometry: lays out m_editor + the drag/close handle based on
        // m_drawerOpen and m_drawerWidth. Safe to call before m_editor exists.
        void layoutDrawer();

        // Anchors the floating component panel into the area between the top
        // toolbar and the footer, on the left edge. Mirrors layoutDrawer().
        void layoutComponentPanel();

        // Available (top, height) band for the component panel — between the top
        // toolbar and the footer. Shared by layoutComponentPanel and the
        // animated open path (which must set the band while the panel is hidden).
        void componentPanelBand( int& top, int& availH ) const;
        // Animated show/hide of the component panel (slides + shifts the canvas).
        void openComponentPanel();
        void closeComponentPanel();

        // SPICE Analysis panel (Engine B). Same overlay band as the component
        // panel and mutually exclusive with it — both anchor at x=0.
        void openAnalysisPanel();
        void closeAnalysisPanel();

        // Pixels currently occluding the canvas' left edge (the visible right
        // edge of the code drawer or the component panel, whichever reaches
        // further right; 0 when neither is open).
        int  canvasLeftInset() const;
        // Push canvasLeftInset() into the circuit view (so the visible canvas
        // shifts right of the overlay) and re-centre the floating sim card in
        // the remaining visible canvas. Called whenever the drawer/panel opens,
        // closes, resizes, or the window is resized.
        void updateCanvasInset();

        // Y of the footer (CircuitWidget::panelSplitter) top, in centralWidget
        // coords. Falls back to centralWidget bottom when the footer is hidden.
        int footerTopY() const;

        Langs m_lang;

        bool m_blocked;

        QString m_fontName;
        float m_fontScale;
        int m_autoBck;
        int m_autoUpdt;

        QDir m_configDir;
        QDir m_tempDir;

        QSettings* m_settings;
        QSettings* m_compSettings;
        
        int m_revision;
        QString m_version;
        QString m_styleSheet;
        QString m_state;
        QString m_file;
        QString m_userDir;

        QHash<QString, QString> m_help;

        Installer*     m_installer;
        CircuitWidget* m_circuitW;
        ComponentList* m_components;
        ComponentPanel* m_componentPanel;
        class SpiceAnalysisPanel* m_analysisPanel = nullptr;
        QWidget*       m_listWidget;
        QLineEdit*     m_searchComponent;
        QPushButton*   m_clearButton;
        QWidget*       m_searchBarContainer;
        FileWidget*    m_fileTree;
        EditorWindow*  m_editor;
        QTabWidget*    m_sidepanel;
        
        QSplitter*  m_mainSplitter;

        // Left activity rail (VS Code-style): a vertical QToolBar in the
        // QMainWindow LeftToolBarArea. Because m_topToolBar lives inside the
        // central widget (not a QMainWindow toolbar), the left area is free and
        // Qt insets centralWidget to the rail's right — so the floating panel /
        // editor overlays need no offset. buildActivityBar() populates it.
        QToolBar*   m_activityBar = nullptr;   // nullptr until buildActivityBar()
        void buildActivityBar();

        // Floating control cards over the canvas: sim controls (top-centre) and
        // zoom (top-right). Built by relocating CircuitWidget's shared actions;
        // positioned by layoutFloatingBars() on resize / view changes.
        // Floating sim card: a manually-laid-out widget so the Start/Stop button
        // stays PINNED while Pause + the status badge extend to the right with an
        // animated width change — no layout shift of the power button. Stopped =
        // just the button (no badge).
        QWidget*     m_simCard  = nullptr;
        QToolButton* m_debugCardBtn = nullptr;   // debug, pinned left of the power button
        QToolButton* m_powerBtn = nullptr;
        QToolButton* m_pauseBtn = nullptr;
        StatusChip*  m_statusChip = nullptr;   // animated run-state indicator
        QPropertyAnimation* m_simCardAnim = nullptr;
        QToolBar*    m_zoomCard = nullptr;
        QToolBar*    m_fileCard = nullptr;   // new/open/save (top bar removed)
        // Debug control card: the full debugger toolbar (step/over/out/run/pause/
        // reset/stop) shown top-middle in place of the sim card while debugging.
        // Auto-sizes to its contents. Built lazily on first debug.
        QWidget*     m_debugCard = nullptr;
        void buildDebugCard();
        void buildFloatingBars();
        void layoutFloatingBars();           // position both cards (instant)
        void updateSimCard( bool animate );  // size/animate the sim card to state
        // Rail mode actions (exclusive). Kept as members so showEditor/hideEditor
        // can re-sync the rail highlight and mirror m_debugBtn's enabled state.
        QAction*    m_actCircuit = nullptr;
        QAction*    m_actCode    = nullptr;
        QAction*    m_actAnalysis = nullptr;
        // The debug control lives on the floating sim card (left of Start), not
        // the rail. It stays enabled (so it receives hover → tooltip) but is
        // dimmed + no-op when debugging is unavailable, so the spec's "Add an MCU
        // and code..." hint can show (Qt suppresses tooltips on disabled widgets).
        void setDebugAvailable( bool avail );

        // Unified top toolbar row: hosts the launcher button and the
        // circuit toolbar side-by-side at the top of the central widget.
        QWidget*    m_topToolBar;

        // Editor drawer: m_editor is reparented to centralWidget and floats
        // over the circuit. m_drawerHandle is the thin vertical strip on the
        // drawer's right edge — click to close, drag to resize.
        QToolButton*        m_openEditorBtn;
        QToolButton*        m_debugBtn;
        QWidget*            m_drawerHandle;

        QWidget* m_loadingOverlay = nullptr; // see showLoadingOverlay()
        class QLabel* m_loadingLabel = nullptr;
        QPropertyAnimation* m_editorAnim;
        int                 m_drawerWidth;
        bool                m_drawerOpen;
        bool                m_drawerDragging;
        int                 m_drawerDragStartX;
        int                 m_drawerDragStartW;

 static MainWindow* m_pSelf;
};
