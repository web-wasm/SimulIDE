/***************************************************************************
 *   Copyright (C) 2025 by santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "installinfo.h"

#include <QLabel>
#include <QIcon>
#include <QPixmap>
InstallInfo::InstallInfo( InstallItem* parent , QString tittle, QString author, QStringList items )
           : QDialog( (QWidget*)parent )
{
    setupUi( this );

    setWindowFlags( Qt::Dialog | Qt::CustomizeWindowHint | Qt::WindowTitleHint | Qt::WindowCloseButtonHint );

    QPixmap emptyPix( 1, 1 );
    emptyPix.fill( Qt::transparent );
    setWindowIcon( QIcon( emptyPix ) );

    tittleLabel->setText("**"+tittle+"**");
    authorLabel->setText("**By:** "+author);

    QString list;
    for( QString item : items )
    {
        list += item + "\n";
    }
    listEdit->setText( list );
}
