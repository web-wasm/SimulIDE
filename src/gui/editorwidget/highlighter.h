/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QRegularExpression>

class QTextDocument;

class Highlighter : public QSyntaxHighlighter
{
    Q_OBJECT

    public:
        Highlighter( QTextDocument* parent = 0);
        ~Highlighter();

        QStringList readSyntaxFile( QString fileName );

        void addObjects( QStringList patterns );
        void addMembers( QStringList patterns );
        void setMembers( QStringList patterns );
        void setExtraTypes( QStringList types );

        // Recolour every rule from the current Theme and rehighlight — used on a
        // live light/dark switch so open documents repaint without re-reading
        // the .syntax file (which would re-register keywords/completions).
        void applyTheme();

    protected:
        void highlightBlock( const QString &text );

    private:
        struct HighlightRule
        {
            QRegularExpression pattern;
            QTextCharFormat format;
            QString role;               // .syntax rule role → Theme::editorToken()
        };
        void addRule( QTextCharFormat, QString, QString role="" );
        void processRule( HighlightRule rule, QString lcText );

        bool m_multiline;
        
        QVector<HighlightRule> m_rules;
        QVector<HighlightRule> m_objectRules;
        QVector<HighlightRule> m_memberRules;
        QVector<HighlightRule> m_extraRules;

        QRegularExpression m_multiStart;
        QRegularExpression m_multiEnd;
        QTextCharFormat m_multiFormat;
};
