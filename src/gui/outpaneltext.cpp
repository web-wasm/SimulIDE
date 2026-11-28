/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "outpaneltext.h"
#include "mainwindow.h"
#include "simulator.h"

#include "theme.h"
#include <QEvent>
#include <QPainter>
#include <QTextBlock>

OutPanelText::OutPanelText( QWidget* parent )
            : QPlainTextEdit( parent )
            , Updatable()
{
    m_textBuffer = "";

    m_highlighter = new OutHighlighter( document() );

    // Full-bleed console: drop Qt's sunken QFrame panel (the QSS also opts out
    // of the global border/radius rule) so no box is drawn around the log.
    setFrameShape( QFrame::NoFrame );

    applyTheme();

    this->document()->setDocumentMargin( 9 );

    setMaximumBlockCount( 1000 );
}

void OutPanelText::applyTheme()
{
    QPalette p;
    p.setColor( QPalette::Base, Theme::isDark() ? QColor("#08090a") : QColor("#f3f4f6") );
    p.setColor( QPalette::Text, Theme::isDark() ? QColor("#d1d2d3") : QColor("#1e1e1e") );
    setPalette( p );
    
    QFont font;
    font.setFamilies({ Theme::monoFamily(), "monospace" } );   // Fira Code
    font.setStyleHint( QFont::Monospace );
    font.setWeight( QFont::Normal );
    font.setFixedPitch( true );
    font.setPixelSize( 13 * MainWindow::self()->fontScale() );
    setFont( font );

    if( m_highlighter ) {
        m_highlighter->applyTheme();
        m_highlighter->rehighlight();
    }
}

void OutPanelText::changeEvent( QEvent* event )
{
    if( event->type() == QEvent::StyleChange || event->type() == QEvent::PaletteChange ) {
        applyTheme();
    }
    QPlainTextEdit::changeEvent( event );
}
OutPanelText::~OutPanelText(){}

void OutPanelText::appendLine( const QString text )
{
    m_textBuffer.append( text+"\n" );
    if( !Simulator::self() || !Simulator::self()->isRunning() )
    {
        updateStep();
        repaint();
    }
}

void OutPanelText::updateStep()
{
    if( m_textBuffer.isEmpty() ) return;

    moveCursor( QTextCursor::End );
    insertPlainText( m_textBuffer );
    m_textBuffer.clear();

    if( this->document()->characterCount() > 100000 )
        setPlainText( this->toPlainText().right( 90000 ) );

    moveCursor( QTextCursor::End );
}

// CLASS OutHighlighter ***********************************************

OutHighlighter::OutHighlighter( QTextDocument* parent )
              : QSyntaxHighlighter( parent )
{
    applyTheme();
}

void OutHighlighter::applyTheme()
{
    // The output console is ALWAYS dark (see themes/*.qss OutPanelText), so the
    // severity colours are fixed to the vivid dark-background variants in both
    // app themes — error=red, warning=orange, success=green, info=blue.
    m_timestamp = QColor("#7d828c");   // muted grey
    m_error     = QColor("#f14c4c");   // red
    m_warning   = QColor("#f5a623");   // orange
    m_success   = QColor("#89d185");   // green
    m_info      = QColor("#4fc1ff");   // blue

    // Severity keyword sets (matched case-insensitively, in priority order).
    // Word/phrase boundaries keep matches from firing inside longer words.
    m_errorRe   = QRegularExpression(
        "\\b(error|errors|failed|failure|fatal|cannot|can't|unable|undefined|"
        "not found|no such|doesn't exist|does not exist|invalid|denied|abort(ed)?)\\b",
        QRegularExpression::CaseInsensitiveOption );
    m_warnRe    = QRegularExpression(
        "\\b(warning|warnings|deprecated|caution)\\b",
        QRegularExpression::CaseInsensitiveOption );
    m_successRe = QRegularExpression(
        "\\b(success(ful)?|saved|compiled|uploaded|done|complete(d)?|ready|"
        "loaded|built|sent)\\b",
        QRegularExpression::CaseInsensitiveOption );
    m_infoRe    = QRegularExpression(
        "\\b(info|note|loading|compiling|linking|building|received|preloaded)\\b",
        QRegularExpression::CaseInsensitiveOption );

    // Leading timestamp: "[HH:MM:SS]" or a bare "HH:MM:SS".
    m_timeRe    = QRegularExpression( "^\\s*\\[?\\d{2}:\\d{2}:\\d{2}\\]?" );
}
OutHighlighter::~OutHighlighter(){}

void OutHighlighter::highlightBlock( const QString &text )
{
    if( text.isEmpty() ) return;

    // 1) Leading timestamp painted muted grey; the severity colour below only
    //    covers the message body so the time prefix stays neutral.
    int bodyStart = 0;
    const QRegularExpressionMatch tsMatch = m_timeRe.match( text );
    if( tsMatch.hasMatch() )
    {
        QTextCharFormat tsFmt; tsFmt.setForeground( m_timestamp );
        setFormat( tsMatch.capturedStart(), tsMatch.capturedLength(), tsFmt );
        bodyStart = tsMatch.capturedEnd();
    }

    // 2) Whole-line severity colour, resolved by priority (error wins over
    //    warning wins over success wins over info). A line with no severity
    //    keyword keeps the default editor foreground — clean and uncluttered.
    QColor colour;
    QFont::Weight weight = QFont::Normal;
    if(      m_errorRe  .match( text ).hasMatch() ){ colour = m_error;   weight = QFont::Bold; }
    else if( m_warnRe   .match( text ).hasMatch() ){ colour = m_warning; weight = QFont::Bold; }
    else if( m_successRe.match( text ).hasMatch() ){ colour = m_success; weight = QFont::Medium; }
    else if( m_infoRe   .match( text ).hasMatch() ){ colour = m_info;    weight = QFont::Normal; }
    else return;

    QTextCharFormat fmt;
    fmt.setForeground( colour );
    fmt.setFontWeight( weight );
    setFormat( bodyStart, text.length() - bodyStart, fmt );
}

#include "moc_outpaneltext.cpp"
