/***************************************************************************
 *   Copyright (C) 2021 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QPointer>
#include <QDebug>

#include "pathval.h"
#include "component.h"
#include "comproperty.h"
#include "propdialog.h"
#include "mainwindow.h"
#include "utils.h"

PathVal::PathVal( PropDialog* parent, CompBase* comp, ComProperty* prop, bool isFile )
       : PropVal( parent, comp, prop )
{
    setupUi(this);

    m_isFile = isFile;
}
PathVal::~PathVal() {}

void PathVal::setup( bool )
{
    valLabel->setText( m_property->capt() );
#ifdef __EMSCRIPTEN__
    // The browser has no directory picker, so the button can't do anything
    // for directory properties (see getDirDialog()).
    if( !m_isFile ) setPathButton->setEnabled( false );
#endif
    updtValues();
    this->adjustSize();
}

void PathVal::on_value_editingFinished()
{
    QString path = value->text();

    if( !m_isFile && !path.isEmpty() && !path.endsWith("/") && !path.endsWith("\\") ) path.append("/");
    m_property->setValStr( path );
    updtValues();
    m_propDialog->changed();
}

void PathVal::on_setPathButton_clicked()
{
#ifdef __EMSCRIPTEN__
    if( !m_isFile ) return;   // No directory picker in the browser

    // WASM: the synchronous getOpenFileName() hangs ASYNCIFY on cancel, and the
    // picked file lives in the browser, not in the filesystem. Take the content
    // and stage it in the temp dir, then point the property at that copy.
    QPointer<PathVal> alive( this );
    QFileDialog::getOpenFileContent( tr("All files (*.*)"),
        [alive]( const QString& fileName, const QByteArray& content )
        {
            if( fileName.isEmpty() ) return;  // user cancelled
            if( !alive ) return;              // property dialog closed meanwhile

            QString tmp = MainWindow::self()->getTempPath( QFileInfo( fileName ).fileName() );
            QFile f( tmp );
            if( !f.open( QIODevice::WriteOnly ) ){
                qDebug() << "PathVal::on_setPathButton_clicked: cannot stage" << tmp;
                return;
            }
            f.write( content );
            f.close();

            alive->value->setText( tmp );
            alive->on_value_editingFinished();
        });
#else
    QString path;
    if( m_isFile ) path = QFileDialog::getOpenFileName( 0l, tr("Select file"), value->text() );
    else           path = getDirDialog( tr("Select directory"), value->text() );

    if( path.isEmpty() ) return;   // User cancelled: keep current value

    value->setText( path );
    on_value_editingFinished();
#endif
}

void PathVal::updtValues()
{
    QString text = m_property->getValStr();
    value->setText( text );
}
