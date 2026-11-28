/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QPlainTextEdit>
#include <QSyntaxHighlighter>
#include <QRegularExpression>
#include <QColor>
#include <QObject>

#include "updatable.h"

class OutHighlighter;

class OutPanelText : public QPlainTextEdit, public Updatable
{
    Q_OBJECT
    public:
        OutPanelText( QWidget* parent=0 );
        ~OutPanelText();

        void updateStep() override;

        void appendText( const QString text ) { m_textBuffer.append( text ); }
        void appendLine( const QString text );

        // Drop both the displayed log and any not-yet-flushed buffered text
        // (m_textBuffer would otherwise resurface old lines on the next
        // updateStep after a clear).
        void clearPanel() { m_textBuffer.clear(); clear(); }

        void applyTheme();

    protected:
        void changeEvent( QEvent* event ) override;

    private:
        QString m_textBuffer;

        OutHighlighter* m_highlighter;
};

// CLASS OutHighlighter ****************************************

class OutHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT

    public:
        OutHighlighter( QTextDocument* parent = 0 );
        ~OutHighlighter();

        void applyTheme();

    protected:
        void highlightBlock( const QString &text );

    private:
        // Whole-line severity colours, resolved from the active theme.
        QColor m_timestamp;
        QColor m_error;      // red
        QColor m_warning;    // orange
        QColor m_success;    // green
        QColor m_info;       // blue

        // Severity keyword sets (upper-cased), matched in priority order:
        // error > warning > success > info. First hit colours the whole line.
        QRegularExpression m_errorRe;
        QRegularExpression m_warnRe;
        QRegularExpression m_successRe;
        QRegularExpression m_infoRe;
        QRegularExpression m_timeRe;
};
