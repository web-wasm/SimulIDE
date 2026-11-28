/***************************************************************************
 *   Copyright (C) 2021 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QVBoxLayout>
#include <QMouseEvent>

#include "propdialog.h"
#include "component.h"
#include "circuit.h"

#include "labelval.h"
#include "numval.h"
#include "pathval.h"
#include "strval.h"
#include "textval.h"
#include "enumval.h"
#include "boolval.h"
#include "colorval.h"
#include "buttonval.h"
#include "widgetval.h"
#include "mainwindow.h"
#include "theme.h"

#include "comproperty.h"
#include "dialogchrome.h"

PropDialog::PropDialog( QWidget* parent, QString help )
          : QDialog( parent )
{
    setupUi( this );

    dialogHeader->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );
    dialogFooter->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Fixed );

    // Frameless card — the in-dialog header (icon/title/help/close) replaces
    // the native title bar; dragging is handled on the header band below.
    setWindowFlags( Qt::Tool | Qt::FramelessWindowHint );

    m_component = nullptr;
    m_isComp    = true;
    m_helpExpanded = false;
    // Commented out because dragging state is now managed globally
    // by WindowResizeFilter in dialogchrome.cpp.
    // m_dragging  = false;

    // Shared object styles (see theme.qss.template). Set after setupUi so the
    // auto-connected slots (matched by the original objectName) stay wired.
    helpButton->setObjectName("dialogIconBtn");
    closeButton->setObjectName("dialogIconBtn");
    showButton->setObjectName("toggleSwitch");

    helpButton->setIcon(  Theme::icon(":/help.svg")  );
    closeButton->setIcon( Theme::icon(":/close.svg") );
    helpButton->setIconSize(  QSize(16,16) );
    closeButton->setIconSize( QSize(16,16) );
    helpButton->setCursor(  Qt::PointingHandCursor );
    closeButton->setCursor( Qt::PointingHandCursor );

    iconLabel->setPixmap( Theme::icon(":/properties.svg").pixmap(20,20) );

    mainLayout->removeWidget( helpText );
    helpText->document()->setDocumentMargin( 10 );
    helpText->setMarkdown( help.replace("<br>", "<br/>") );
    helpText->adjustSize();
    helpText->setVisible( false );

    DialogChrome::makeResizable( this );
}

void PropDialog::setComponent( CompBase* comp, bool isComp )
{
    QFontMetrics fm( dialogTitle->font() );
    m_scale = fm.horizontalAdvance(" ")/2.0;
    m_minW  = 300*m_scale;
    if( m_minW < 340 ) m_minW = 340;
    m_minH  = 120*m_scale;

    m_component = comp;
    m_isComp    = isComp;

    this->setWindowTitle( comp->getUid() );
    dialogTitle->setText( comp->getUid() );
    dialogSubtitle->setText( "Type: "+comp->itemType() );

    if( isComp ){
        labelBox->setText( comp->getPropStr("label") );
        showButton->setChecked( comp->getPropStr("Show_id") == "true" );
    }else{
        labelLabel->setVisible( false );
        labelBox->setVisible( false );
        showButton->setVisible( false );
        labelShow->setVisible( false );
    }

    tabList->clear();
    m_propList.clear();
    m_original.clear();

    QList<propGroup>* groups = comp->properties();

    for( propGroup group : *groups )
    {
        if( group.flags & groupHidden ) continue;

        bool groupEnabled = true;
        bool isMaincomp = comp->isHidden() && (comp->getPropStr("mainComp") == "true"); // main Component & is in subcircuit
        if( isMaincomp && (group.flags & groupNoCopy) ) groupEnabled = false;

        QList<ComProperty*> propList = group.propList;
        if( propList.isEmpty() ) continue;

        QWidget* groupWidget = new QWidget( tabList );
        groupWidget->setLayout( new QVBoxLayout( groupWidget ) );
        groupWidget->layout()->setSpacing( 9 );
        groupWidget->setSizePolicy( QSizePolicy::Preferred, QSizePolicy::Preferred );
        groupWidget->setObjectName( group.name );

        for( ComProperty* prop : propList )
        {
            if( prop->flags() & propHidden ) continue; // Property hidden

            if( prop->name() == "" ) // Just a label
            {
                QString text = prop->capt();
                if( text == "separator" )
                {
                    QFrame* line = new QFrame;
                    line->setFrameShape( QFrame::HLine );
                    line->setFrameShadow( QFrame::Sunken );
                    groupWidget->layout()->addWidget( line );
                }else{
                    LabelVal* mp = new LabelVal( this );
                    mp->setLabelVal( text );
                    groupWidget->layout()->addWidget( mp );
                }
                continue;
            }
            QString type = prop->type();
            PropVal* mp = nullptr;

            if     ( type == "double"  ) mp = new NumVal( this, comp, prop );
            else if( type == "color"   ) mp = new ColorVal( this, comp, prop );
            else if( type == "uint"    ) mp = new NumVal( this, comp, prop );
            else if( type == "int"     ) mp = new NumVal( this, comp, prop );
            else if( type == "string"  ) mp = new StrVal( this, comp, prop );
            else if( type == "path"    ) mp = new PathVal( this, comp, prop, false );
            else if( type == "file"    ) mp = new PathVal( this, comp, prop, true );
            else if( type == "textEdit") mp = new TextVal( this, comp, prop );
            else if( type == "enum"    ) mp = new EnumVal( this, comp, prop );
            else if( type == "bool"    ) mp = new BoolVal( this, comp, prop );
            else if( type == "action"  ) mp = new ButtonVal( this, comp, prop );
            else if( type == "widget"  ) mp = new WidgetVal( this, comp, prop );

            if( !mp ) continue;

            mp->setup( isComp );
            m_propList.append( mp );
            groupWidget->layout()->addWidget( mp );

            bool propEnabled = true;
            if( isMaincomp && (prop->flags() & propNoCopy) ) propEnabled = false;

            mp->setEnabled( groupEnabled && propEnabled );
        }
        tabList->addTab( groupWidget, group.name );
    }
    if( tabList->count() == 0 )
    {
        tabList->setVisible( false ); // Hide tab widget if empty
        m_minH = isComp ? 40*m_scale : 0;
    }

    // Snapshot current values so Reset can revert (changes apply live).
    for( PropVal* prop : m_propList )
        m_original[ prop->propName() ] = comp->getPropStr( prop->propName() );
    if( isComp ){
        m_original["label"]   = comp->getPropStr("label");
        m_original["Show_id"] = comp->getPropStr("Show_id");
    }
}

PropVal* PropDialog::getPropWidget( QString propName )
{
    for( PropVal* widget : m_propList )
        if( widget->propName() == propName ) return widget;

    return nullptr;
}

void PropDialog::showProp( QString name, bool show )
{
    for( PropVal* prop : m_propList )
    {
        if( prop->propName() != name ) continue;
        prop->setHidden( !show );
        if( show ) this->adjustSize();
        break;
    }
}

void PropDialog::enableProp( QString name, bool en )
{
    for( PropVal* prop : m_propList )
    {
        if( prop->propName() != name ) continue;
        prop->setEnabled( en );
        break;
    }
}

void PropDialog::on_labelBox_editingFinished()
{
    m_component->setPropStr("label", labelBox->text() );
}

void PropDialog::on_showButton_toggled( bool checked )
{
    if( !m_component ) return;
    QString show = checked ? "true" : "false";
    m_component->setPropStr("Show_id", show );
}

void PropDialog::on_tabList_currentChanged( int )
{
    if( !m_component ) return;
    updtValues();
    adjustWidgets();
}

void PropDialog::on_helpButton_clicked()
{
    m_helpExpanded = !m_helpExpanded;
    if( m_helpExpanded ) mainLayout->addWidget( helpText );
    else                 mainLayout->removeWidget( helpText );
    helpText->setVisible( m_helpExpanded );

    adjustWidgets();
}

void PropDialog::on_closeButton_clicked()
{
    close();
}

void PropDialog::on_resetButton_clicked()
{
    if( !m_component ) return;

    for( auto it = m_original.cbegin(); it != m_original.cend(); ++it )
        m_component->setPropStr( it.key(), it.value() );
    m_component->setup();

    if( m_isComp ){
        labelBox->setText( m_component->getPropStr("label") );
        showButton->setChecked( m_component->getPropStr("Show_id") == "true" );
    }
    for( PropVal* prop : m_propList ) prop->updtValues();
    changed();
}

void PropDialog::adjustWidgets()
{
    if( property("userResized").toBool() )
    {
        setMinimumSize( m_minW, m_minH );
        setMaximumSize( QWIDGETSIZE_MAX, QWIDGETSIZE_MAX );
        return;
    }

    int h = 0;
    int w = m_minW;
    if( helpText->isVisible() ) w += helpText->width()+6;

    QWidget* widget = tabList->currentWidget();
    if( widget )
    {
        int count = 0;
        for( int i=0; i<widget->layout()->count(); ++i )
            if( !widget->layout()->itemAt(i)->widget()->isHidden() )
                count++;

        h = count*26*m_scale + 96*m_scale;
    }
    if( h < m_minH ) h = m_minH;

    // Add the header + footer band heights to the body estimate.
    h += dialogHeader->sizeHint().height() + dialogFooter->sizeHint().height();

    this->setMaximumWidth( w+100*m_scale );
    this->adjustSize();
    this->setFixedHeight( h );
    this->setMaximumHeight( h+70*m_scale );
}

void PropDialog::updtValues()
{
    for( PropVal* prop : m_propList ) prop->updtValues();
    m_component->setup();
}

void PropDialog::changed()
{
    Circuit::self()->setChanged();
}

// ---------- Commented out obsolete mouse handlers ----------
/* Commented out because dragging and resizing are now handled globally
   by WindowResizeFilter in dialogchrome.cpp.

void PropDialog::mousePressEvent( QMouseEvent* event )
{
    if( event->button() == Qt::LeftButton
     && dialogHeader->geometry().contains( event->pos() ) )
    {
        m_dragging = true;
        m_dragPos  = event->globalPosition().toPoint() - frameGeometry().topLeft();
        event->accept();
        return;
    }
    QDialog::mousePressEvent( event );
}

void PropDialog::mouseMoveEvent( QMouseEvent* event )
{
    if( m_dragging && (event->buttons() & Qt::LeftButton) )
    {
        move( event->globalPosition().toPoint() - m_dragPos );
        event->accept();
        return;
    }
    QDialog::mouseMoveEvent( event );
}

void PropDialog::mouseReleaseEvent( QMouseEvent* event )
{
    m_dragging = false;
    QDialog::mouseReleaseEvent( event );
}
*/
