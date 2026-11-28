/***************************************************************************
 *   Copyright (C) 2021 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <math.h>

#include "dspinbox.h"

asIScriptEngine* DSpinBox::m_aEngine = nullptr;

DSpinBox::DSpinBox( QWidget* parent )
        : QDoubleSpinBox( parent )
{
    if( !m_aEngine ) m_aEngine = asCreateScriptEngine();

    // Centre the value between the [-] and [+] stepper buttons (see the
    // QAbstractSpinBox stepper styling in theme.qss.template).
    setAlignment( Qt::AlignCenter );
    setButtonSymbols( QAbstractSpinBox::UpDownArrows );
}
DSpinBox::~DSpinBox(){;}


QString DSpinBox::textFromValue( double value ) const
{
    return QString::number( value );
}

QValidator::State DSpinBox::validate( QString& text, int& ) const
{
    // An empty field (the user deleted all digits) or a half-typed expression
    // (e.g. "1+") is Intermediate, not Invalid: Qt accepts the keystroke while
    // editing so the value can be cleared and retyped, and reverts to the last
    // valid value on focus-out if it never becomes a real number. Returning
    // Invalid here would make Qt refuse the keystroke and block the deletion.
    if( text.trimmed().isEmpty() ) return QValidator::Intermediate;

    QString exp = text;
    if( exp.indexOf("e") == exp.size()-1 ) exp.append("0");
    if( exp.indexOf("+") == exp.size()-1 ) exp.append("0");
    if( exp.indexOf("-") == exp.size()-1 ) exp.append("0");
    if( exp.indexOf("*") == exp.size()-1 ) exp.append("1");
    if( exp.indexOf("/") == exp.size()-1 ) exp.append("1");

    return isnan( evaluate( exp ) ) ? QValidator::Intermediate : QValidator::Acceptable;
}

double DSpinBox::valueFromText( const QString& text ) const
{
    QString exp = text;
    if( exp.indexOf("e") == exp.size()-1 ) exp.append("0");
    if( exp.indexOf("+") == exp.size()-1 ) exp.append("0");
    if( exp.indexOf("-") == exp.size()-1 ) exp.append("0");
    if( exp.indexOf("*") == exp.size()-1 ) exp.append("1");
    if( exp.indexOf("/") == exp.size()-1 ) exp.append("1");

    double val = evaluate( exp );
    if( isnan( val ) ) return value();
    return val;
}

double DSpinBox::evaluate( QString exp )
{
    exp = "return "+ exp;
    //const char* code = exp.toLocal8Bit().data();
    QByteArray ba = exp.toLocal8Bit();
    const char* code = ba.constData();
    double res = 0;
    int r = ExecuteString( m_aEngine, code, &res, asTYPEID_DOUBLE );
    //qDebug()<<"----\n" <<r<<code<<  "=" << res;
    if( r >= 0 ) return res;
    return NAN ;
}

