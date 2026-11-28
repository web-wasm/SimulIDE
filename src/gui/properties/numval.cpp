/***************************************************************************
 *   Copyright (C) 2021 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QLineEdit>

#include "numval.h"
#include "component.h"
#include "propdialog.h"
#include "comproperty.h"
#include "mainwindow.h"
#include "utils.h"

NumVal::NumVal( PropDialog* parent, CompBase* comp, ComProperty* prop )
      : PropVal( parent, comp, prop )
{
    setupUi(this);

    // Apply typed values live (like the mouse wheel and +/- steppers do).
    // keyboardTracking proved unreliable for this: a value typed after the
    // field was cleared wasn't committed until Enter/focus-out. So we drive
    // live updates from the line edit's textEdited signal, which fires on
    // every keystroke, and keep valueChanged for the steppers/wheel/Enter.
    valueBox->setKeyboardTracking( false );
    if( QLineEdit* edit = valueBox->findChild<QLineEdit*>() )
        connect( edit, &QLineEdit::textEdited, this, &NumVal::onValueTextEdited );

    m_type = prop->type();
    if     ( m_type == "double" ) return;
    else if( m_type == "uint" )   valueBox->setMinimum( 0 );
    valueBox->setDecimals( 0 );
}
NumVal::~NumVal() {}

void NumVal::setup( bool isComp )
{
    valLabel->setText( m_property->capt() );
    m_blocked = true;

    if( !isComp ) showVal->setVisible( false );

    //QFont font = valueBox->font();
    QFontMetrics fm( valLabel->font() );
    float scale = fm.horizontalAdvance(" ")/2;
    //font.setPixelSize( 11.0*scale );
    //unitBox->setFont( font );
    //valueBox->setFont( font );
    //valLabel->setFont( font );

    //float scale = MainWindow::self()->fontScale();
    unitBox->setFixedWidth( 65.0*scale );
    unitSpace->setFixedWidth( 65.0*scale );
    valueBox->setFixedWidth( 100.0*scale );

    unitSpace->setVisible( false );
    QString unit = m_property->unit();

    //unitBox->setStyleSheet( "QComboBox::drop-down { width: 5px; min-width: 5px; max-width: 5px; icon-size: 1px}");

    if( unit.isEmpty() || unit.startsWith("_") )
    {
        m_useMult = false;

        if( unit.isEmpty() )
        {
            unitBox->setVisible( false );
            unitSpace->setVisible( true );
        }
        else if( unit.startsWith("_") ) unitBox->addItem( unit.remove("_") ); // No multiplier
    }else{
        m_useMult = true;
        QString un = unit;
        QRegularExpression r = QRegularExpression("^([pnµumkMGT])");

        QRegularExpressionMatch match = r.match(unit);
        if( match.hasMatch() && match.capturedStart() == 0 ) un.remove(0, 1); // Remove multiplier

        if( m_type == "double") addDividers( unitBox, un );
        addMultipliers( unitBox, un );

        unitBox->setCurrentText( unit );
    }
    m_blocked = false;
    updtValues();
}

void NumVal::on_showVal_toggled( bool checked )
{
    if( m_blocked ) return;
    m_blocked = true;

    if( checked ){
        m_component->setPropStr("ShowProp", m_propName );
        m_component->setPropStr("ValLabelText", getValWithUnit() );
    }
    else m_component->setPropStr("ShowProp", "" );
    m_propDialog->updtValues();
    m_propDialog->changed();
    m_blocked = false;
}

void NumVal::on_valueBox_valueChanged( double val )
{
    if( m_blocked ) return;
    applyVal( val );
}

void NumVal::onValueTextEdited( const QString& text )
{
    if( m_blocked ) return;

    // Empty field or a half-typed expression (e.g. "1+") is Intermediate:
    // nothing to commit yet, so wait until the user types a valid number.
    int pos = 0;
    QString str = text;
    if( valueBox->validate( str, pos ) != QValidator::Acceptable ) return;

    applyVal( valueBox->valueFromText( text ) );
}

void NumVal::applyVal( double val )
{
    m_blocked = true;

    prepareChange();
    if( m_useMult ) m_property->setValStr( getValWithUnit( val ) );
    else            m_property->setValStr( QString::number( val ) );
    m_blocked = false;
    m_propDialog->updtValues(); // re-syncs valueBox to the committed value
    saveChanges();
}

void NumVal::on_unitBox_currentTextChanged( QString unit )
{
    if( m_blocked ) return;
    m_blocked = true;

    m_property->setValStr( getValWithUnit() );
    m_blocked = false;
    m_propDialog->updtValues();
    m_propDialog->changed();
}

void NumVal::updtValues()
{
    if( m_blocked ) return;
    m_blocked = true;

    showVal->setChecked( m_component->getPropStr("ShowProp") == m_propName );

    double multiplier = 1;
    if( m_useMult ) multiplier = getMultiplier( unitBox->currentText() );
    double val = m_property->getValue()/multiplier;
    valueBox->setValue( val );

    m_blocked = false;
}

QString NumVal::getValWithUnit()
{
    return getValWithUnit( valueBox->value() );
}

QString NumVal::getValWithUnit( double val )
{
    QString valStr = QString::number( val );
    QString unit = unitBox->currentText();
    if( !unit.isEmpty() ) valStr.append(" "+unit );
    return valStr;
}

