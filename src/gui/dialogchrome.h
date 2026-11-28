/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef DIALOGCHROME_H
#define DIALOGCHROME_H

#include <QMessageBox>

class QDialog;
class QString;
class QWidget;

// Shared card-style chrome for app dialogs: turns a native-framed QDialog
// into the frameless rounded card with a tinted header (title + close) and
// header drag-to-move — the same language as PropDialog. Keeps each dialog's
// existing content/layout intact (the header is inserted above a QVBoxLayout
// root). Also provides a themed replacement for QMessageBox.
namespace DialogChrome
{
    // Make a QVBoxLayout-rooted dialog frameless and prepend the card header.
    void apply( QDialog* dlg, const QString& title = QString() );

    // Installs the window resizing & title dragging filter on a dialog
    void makeResizable( QDialog* dlg );

    // Drop-in themed replacement for QMessageBox::warning/question: same return
    // type so call sites swap with no logic change.
    QMessageBox::StandardButton messageBox( QWidget* parent,
                 const QString& title, const QString& text,
                 QMessageBox::StandardButtons buttons,
                 QMessageBox::StandardButton defaultButton = QMessageBox::NoButton );
}

#endif
