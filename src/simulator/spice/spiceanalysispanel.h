/***************************************************************************
 *   Left-rail "Analysis" panel: a grid of SPICE analyses (Engine B).
 *
 *   See planning/ANALOG_ENGINE_PLAN.md — Phase 2b.
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QWidget>
#include <QString>
#include <QList>

class QVBoxLayout;
class QPlainTextEdit;
class QToolButton;
class QScrollArea;
class QPropertyAnimation;

// Mirrors ComponentPanel's contract on purpose — same overlay geometry, same
// slide animation, same QSS object names — so MainWindow can drive it with the
// code that already drives the component panel and it looks native without a
// new stylesheet.
//
// Clicking a card runs that analysis immediately, with parameters derived from
// the circuit itself (the netlister's source/net inventory), and shows the
// result in SpicePlotWindow. No dialog to fill in first: an analysis the user
// cannot run in one click is one they will not explore.
class SpiceAnalysisPanel : public QWidget
{
    Q_OBJECT

    public:
        SpiceAnalysisPanel( QWidget* parent );

 static SpiceAnalysisPanel* self() { return m_pSelf; }

        void setAvailableGeometry( int top, int height );
        void setPanelShown( bool shown );

    signals:
        void slid();   // per-frame, so the host can track the canvas inset

    private:
        struct Item
        {
            QString id;       // "op", "ac", "dc", "tran", "tf", "noise", "four"
            QString label;
            QString icon;
            QString hint;
        };

        void build();
        void syncModels();
        void run( const QString& id );
        // Runs `cmd` verbatim (one ngspice command per line) and shows the
        // result exactly as a card would.
        void runCommand( const QString& cmd, const QString& title );

        // Reads the circuit's sources and nets so a card can build a runnable
        // command. Returns false (with `err` set) when the circuit cannot be
        // netlisted at all — most often "the simulation was never started".
        bool inventory( QString& srcRef, double& srcFreq, QString& outNet, QString& err );

        void applyGeometry();
        int  effectiveWidth() const;

 static SpiceAnalysisPanel* m_pSelf;

        QPlainTextEdit* m_custom = nullptr;
        QPlainTextEdit* m_models = nullptr;
        QToolButton*    m_modelHdr = nullptr;
        QScrollArea* m_scroll  = nullptr;
        QWidget*     m_content = nullptr;
        QVBoxLayout* m_contentLay = nullptr;
        QPropertyAnimation* m_anim = nullptr;

        int  m_top = 0, m_availH = 0;
        int  m_panelWidth = 268;
        bool m_hideOnAnimEnd = false;
};
