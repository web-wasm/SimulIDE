/***************************************************************************
 *   Copyright (C) 2010 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QMenu>
#include <QToolBar>
#include <QVBoxLayout>

#include "circuitview.h"
#include "outpaneltext.h"

class QSplitter;
class QLabel;
class AboutDialog;
class AppDialog;
class InfoWidget;
class CurrentWidget;

class CircuitWidget : public QWidget
{
    Q_OBJECT

    public:
        CircuitWidget( QWidget *parent );
        ~CircuitWidget();

 static CircuitWidget* self() { return m_pSelf; }

        void clear();
        void hideGui();
        bool isHiddenGui() { return m_hideGui; }

        void setError( QString error );
        void setMsg(QString msg , int type);

        void powerCircOn();
        void powerCircOff();
        void powerCircDebug();
        void pauseDebug();
        void debugPaused();
        void resumeDebug();
        void updtAppDialog();
        void setDebugMode( bool debug );

        void simDebugMessage( QString msg ) { m_outPane.appendLine( msg.remove("\"") ); }

        QSplitter* splitter() { return m_mainSplitter; }
        QSplitter* panelSplitter() { return m_panelSplitter; }
        QToolBar*  circToolBar() { return &m_circToolBar; }
        QAction*   powerAction() { return powerCircAct; }
        // Exposed so MainWindow can relocate the sim + zoom controls and the
        // status badge into the floating top-center / top-right cards.
        QAction*   pauseAction()   { return pauseSimAct; }
        QAction*   zoomFitAction() { return zoomFitAct; }
        QAction*   zoomSelAction() { return zoomSelAct; }
        QAction*   zoomOneAction() { return zoomOneAct; }
        QLabel*    msgLabel()      { return m_msgLabel; }
        int        lastMsgType()   { return m_msgType; }   // last setMsg() type (0 run,1 pause,2 error,...)
        // File ops relocated into a floating card when the top bar is removed.
        // NOTE: newCircAct/openCircAct/saveCircAct are only created when
        // HIDE_SOME_ACTIONS is NOT defined (the WASM embed defines it), so use
        // the always-created PROJECT actions there instead.
        QAction*   openProjectAction() { return openProjAct; }
        QAction*   saveProjectAction() { return saveProjAct; }

        // Build the project archive (circuit .sim2 at the root + one folder per
        // MCU in the CURRENT circuit + project.json). Shared by saveProject()
        // (which offers it as a download) and the JS bridge getProjectZip()
        // (which hands the bytes to the web Share flow) so both stay in sync.
        QByteArray buildProjectZip();

    signals:
        // Emitted whenever the status badge text/visibility changes, so the
        // floating sim card can re-measure + re-centre around it.
        void msgChanged();

    public slots:
        bool newCircuit();
        void openRecentFile();
        void openCirc();
        void loadCirc( QString path );
        void saveCirc( QString file );
        void saveCirc();
        void saveCircAs();
        void openProject();
        void saveProject();
        void loadProject( QString zipPath );
        void powerCirc();
        void pauseCirc();
        void settApp();
        void openInfo();
        void about();

    signals:
        void dataAvailable( int uart, const QByteArray &data );
        
    private:
        void createActions();
        void createToolBars();
        void restoreProjectFirmware( const QByteArray& projJson );

 static CircuitWidget* m_pSelf;

        enum { MaxRecentFiles = 20 };
        void updateRecentFiles();
        void updateRecentFileActions();

        bool m_paused;
        bool m_hideGui;

        QVBoxLayout  m_verticalLayout;
        CircuitView  m_circView;
        OutPanelText m_outPane;
        
        QToolBar m_circToolBar;

        QLabel* m_msgLabel;
        int     m_msgType = 1;
        CurrentWidget* m_currentWidget;
        InfoWidget* m_infoWidget;

        QSplitter* m_mainSplitter;
        QSplitter* m_panelSplitter;

        QAction* recentFileActs[MaxRecentFiles];
        QAction* newCircAct;
        QAction* openCircAct;
        QAction* saveCircAct;
        QAction* saveCircAsAct;
        QAction* openProjAct;
        QAction* saveProjAct;
        QAction* zoomFitAct;
        QAction* zoomSelAct;
        QAction* zoomOneAct;
        QAction* powerCircAct;
        QAction* pauseSimAct;
        QAction* settAppAct;
        QAction* infoAct;
        QAction* aboutAct;
        QAction* aboutQtAct;
        
        QMenu m_fileMenu;
        QMenu m_infoMenu;
        
        QAction* m_msgSpacerAction;
        QAction* m_debuggerSeparator;
        QString m_curCirc;
        QString m_lastCircDir;

        AppDialog*   m_appPropW;
        AboutDialog* m_about;
};
