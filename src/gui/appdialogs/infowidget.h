/***************************************************************************
 *   Copyright (C) 2023 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QWidget>

class QLabel;

class InfoWidget : public QWidget
{
    Q_OBJECT

    public:
        InfoWidget( QWidget* parent=0 );

        static InfoWidget* self() { return m_pSelf; }

        void setRate( double rate=0, double simLoad=0, double guiLoad=0, int fps=0 );
        void setCircTime( uint64_t tStep );
        void setTargetSpeed( double s );
        void updtMcu();
        void updateTheme();

        // Anchor the overlay just below the floating zoom card (right-aligned,
        // 4px gap). Falls back to the top-right corner before the zoom card
        // exists. Safe to call any time.
        void reposition();

    protected:
        virtual void resizeEvent( QResizeEvent* event ) override;
        virtual void showEvent( QShowEvent* event ) override;

    private:
        static InfoWidget* m_pSelf;

        QLabel* m_timeIconLabel;
        QLabel* m_timeLabel;
        QLabel* m_speedIconLabel;
        QLabel* m_speedLabel;

        uint64_t m_lastTimeMs = ~0ULL; // last displayed sim time (ms resolution)
        QString  m_lastRateStr;        // last displayed speed text
};
