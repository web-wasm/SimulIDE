/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <QEvent>
#include "theme.h"
#include "dialogchrome.h"
#include <QWidget>
#include <QTabWidget>
#include <QTabBar>
#include <QToolBar>
#include <QFileDialog>
#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QMessageBox>
#include <QMimeData>
#include <QGridLayout>
#include <QFormLayout>
#include <QSplitter>
#include <QToolButton>
#include <QSettings>
#include <QDialog>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QLineEdit>
#include <QComboBox>
#include <QLabel>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QPainter>

#include "editorwidget.h"
#include "findreplace.h"
#include "propdialog.h"
#include "scrollbar.h"
#include "basedebugger.h"
#include "mainwindow.h"
#include "simulator.h"
#include "circuit.h"
#include "mcu.h"
#include "utils.h"

#include "intprop.h"
#include "boolprop.h"

EditorWidget::EditorWidget( QWidget* parent )
            : QWidget( parent )
            , CompBase( "Editor", "" )
            , m_outPane( this )
            , m_settingsMenu( this )
            , m_fileMenu( this )
{
    setAcceptDrops( true );

    createActions();
    createToolBars();
    createWidgets();
    updateRecentFileActions();
    readSettings();

    addPropGroup( { tr("Editor Settings"), {
        new IntProp <EditorWidget>("FontSize", tr("Font Size"),"_px"
                                  , this,&EditorWidget::fontSize, &EditorWidget::setFontSize, 0 ),

        new IntProp <EditorWidget>("TabSize", tr("Tab Size"),""
                                  , this, &EditorWidget::tabSize, &EditorWidget::setTabSize, 0 ),

        new BoolProp<EditorWidget>("SpaceTabs", tr("Tabs as spaces"),""
                                  , this, &EditorWidget::spaceTabs, &EditorWidget::setSpaceTabs ),

        new BoolProp<EditorWidget>("ShowSpaces", tr("Show Spaces and Tabs"),""
                                  , this, &EditorWidget::showSpaces, &EditorWidget::setShowSpaces ),

        new ComProperty("", tr("Auto close pairs:"),"","",0),

        new BoolProp<EditorWidget>("CloseParenthesis", tr("Auto close Parenthesis ( )"),""
                                  , this, &EditorWidget::closeParenthesis, &EditorWidget::setCloseParenthesis ),

        new BoolProp<EditorWidget>("CloseBraces", tr("Auto close Braces { }"),""
                                  , this, &EditorWidget::closeBraces, &EditorWidget::setCloseBraces ),

        new BoolProp<EditorWidget>("CloseBrackets", tr("Auto close Brackets [ ]"),""
                                  , this, &EditorWidget::closeBrackets, &EditorWidget::setCloseBrackets ),

        new BoolProp<EditorWidget>("CloseQuotes", tr("Auto close Quotes \" \""),""
                                  , this, &EditorWidget::closeQuotes, &EditorWidget::setCloseQuotes ),

        new BoolProp<EditorWidget>("CloseSquotes", tr("Auto close Single Quotes ' '"),""
                                  , this, &EditorWidget::closeSquotes, &EditorWidget::setCloseSquotes ),
    }, 0} );
}
EditorWidget::~EditorWidget(){}

void EditorWidget::setFontSize( int size )
{
    m_fontSize = size;
    m_font.setPixelSize( size );
    MainWindow::self()->settings()->setValue( "Editor_font_size", QString::number(m_fontSize) );

    // Re-derive line spacing from the new font metrics so the +25% stays
    // proportional after a font-size change (extra is otherwise fixed at
    // construction, drifting the ratio as the font grows/shrinks).
    for( CodeEditor* ce : getCodeEditors() ){ ce->setFont( m_font ); ce->applyLineSpacing(); }

    setTabSize( m_tabSize );
}

void EditorWidget::setTabSize( int size )
{
    m_tabSize = size;
    MainWindow::self()->settings()->setValue( "Editor_tab_size", QString::number(m_tabSize) );

    for( CodeEditor* ce : getCodeEditors() ) ce->setTabStopDistance( calcTabstopWidth() );
}

void EditorWidget::setShowSpaces( bool show )
{
    m_showSpaces = show;

    for( CodeEditor* ce : getCodeEditors() ) docShowSpaces( ce );

    QString showStr = m_showSpaces ? "true" : "false";
    MainWindow::self()->settings()->setValue( "Editor_show_spaces", showStr );
}

void EditorWidget::docShowSpaces( CodeEditor* ce )
{
    QTextOption option = ce->document()->defaultTextOption();

    // The firmware viewer stays plain: whitespace markers would clutter the
    // hex columns, so keep them off there even when "show spaces" is enabled.
    if( m_showSpaces && !ce->isHexViewer() )
                       option.setFlags( option.flags() | QTextOption::ShowTabsAndSpaces  );
    else               option.setFlags( option.flags() & ~QTextOption::ShowTabsAndSpaces );

    ce->document()->setDefaultTextOption( option );
}

void EditorWidget::setSpaceTabs( bool on )
{
    m_spaceTabs = on;

    if( on ) { m_tab = ""; for( int i=0; i<m_tabSize; i++) m_tab += " "; }
    else m_tab = "\t";

    if( m_spaceTabs )
         MainWindow::self()->settings()->setValue( "Editor_spaces_tabs", "true" );
    else MainWindow::self()->settings()->setValue( "Editor_spaces_tabs", "false" );
}

void EditorWidget::setCloseParenthesis( bool c )
{
    if( c ) m_autoClose |= 1<<0;
    else    m_autoClose &= ~(1<<0);

    for( CodeEditor* ce : getCodeEditors() ) ce->setAutoClose( m_autoClose );
}

void EditorWidget::setCloseBraces( bool c )
{
    if( c ) m_autoClose |= 1<<1;
    else    m_autoClose &= ~(1<<1);

    for( CodeEditor* ce : getCodeEditors() ) ce->setAutoClose( m_autoClose );
}

void EditorWidget::setCloseBrackets( bool c )
{
    if( c ) m_autoClose |= 1<<2;
    else    m_autoClose &= ~(1<<2);

    for( CodeEditor* ce : getCodeEditors() ) ce->setAutoClose( m_autoClose );
}

void EditorWidget::setCloseQuotes( bool c )
{
    if( c ) m_autoClose |= 1<<3;
    else    m_autoClose &= ~(1<<3);

    for( CodeEditor* ce : getCodeEditors() ) ce->setAutoClose( m_autoClose );
}

void EditorWidget::setCloseSquotes( bool c )
{
    if( c ) m_autoClose |= 1<<4;
    else    m_autoClose &= ~(1<<4);

    for( CodeEditor* ce : getCodeEditors() ) ce->setAutoClose( m_autoClose );
}

CodeEditor* EditorWidget::getCodeEditor()
{
    return (CodeEditor*)m_docWidget->currentWidget();
}

QList<CodeEditor*> EditorWidget::getCodeEditors()
{
    QList<CodeEditor*> list;
    for( QWidget* widget : m_fileList.values() ) list.append( (CodeEditor*)widget );
    return list;
}

bool EditorWidget::close()
{
    int count = m_docWidget->count();
    for( int i=0; i<count; i++ )
    {
        m_docWidget->setCurrentIndex( i );
        if( !maybeSave() ) return false;
    }
    while( m_docWidget->count() )
    {
        m_docWidget->setCurrentIndex( 0 );
        closeTab( 0 );
    }
    writeSettings();
    return true;
}

void EditorWidget::newFile()
{
    // When an MCU is selected, new files go into that MCU's folder so they
    // become extra source tabs for it; otherwise fall back to the config root.
    QString sourcepath = ( !m_currentMcu.isEmpty() && m_mcuMap.contains( m_currentMcu ) )
                       ? m_mcuMap.value( m_currentMcu ).dir + "/"
                       : MainWindow::self()->getConfigPath("") + "/";
    // Ask the user for a filename + extension up front so the new tab is
    // named meaningfully and so save() knows what extension to use later.
    QDialog dlg( this );
    dlg.setWindowTitle( tr("New File") );

    QLineEdit* nameEdit = new QLineEdit( &dlg );
    nameEdit->setPlaceholderText( tr("filename (no extension)") );
    // Reject characters that would make a bad filename on any platform.
    QRegularExpression rx( "[A-Za-z0-9_\\-]+" );
    nameEdit->setValidator( new QRegularExpressionValidator( rx, nameEdit ) );

    QComboBox* extCombo = new QComboBox( &dlg );
    extCombo->addItems( {".h", ".c", ".cpp", ".ino"} );

    QFormLayout* form = new QFormLayout;
    form->addRow( new QLabel(tr("Name:"), &dlg),      nameEdit );
    form->addRow( new QLabel(tr("Extension:"), &dlg), extCombo );

    QLabel* statusLabel = new QLabel( &dlg );
    statusLabel->setObjectName("validationError"); // themed in themes/*.qss
    statusLabel->setWordWrap( true );

    QDialogButtonBox* buttons = new QDialogButtonBox(
        QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg );
    QPushButton* okBtn = buttons->button( QDialogButtonBox::Ok );
    okBtn->setEnabled( false );
    connect( buttons, &QDialogButtonBox::accepted, &dlg, &QDialog::accept );
    connect( buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject );

    QVBoxLayout* root = new QVBoxLayout( &dlg );
    root->addLayout( form );
    root->addWidget( statusLabel );
    root->addWidget( buttons );

    DialogChrome::apply( &dlg );   // Card-style chrome (frameless header)

    // Live validation: empty → disable, exists in sourcepath → flag + disable.
    auto revalidate = [=]() {
        QString name = nameEdit->text().trimmed();
        if( name.isEmpty() ){
            statusLabel->clear();
            okBtn->setEnabled( false );
            return;
        }
        QString full = sourcepath + name + extCombo->currentText();
        if( QFileInfo::exists( full ) ){
            statusLabel->setText( tr("A file with this name already exists. Choose a different name.") );
            okBtn->setEnabled( false );
        }else{
            statusLabel->clear();
            okBtn->setEnabled( true );
        }
    };
    connect( nameEdit, &QLineEdit::textChanged,           &dlg, revalidate );
    connect( extCombo, &QComboBox::currentTextChanged,    &dlg, revalidate );

    nameEdit->setFocus();

    if( dlg.exec() != QDialog::Accepted ) return;

    QString name = nameEdit->text().trimmed();
    if( name.isEmpty() ) return;

    QString filepath = sourcepath + name + extCombo->currentText();

    QFileInfo fi( filepath );
    if( !fi.exists() ){
        QFile f( filepath );
        if( f.open( QIODevice::WriteOnly | QIODevice::Text ) ){
            f.write( "" );
            f.close();
        }
    }

    addDocument( filepath, true );
}

void EditorWidget::addDocument(  QString file, bool main  )
{
    CodeEditor* ce = new CodeEditor( this, &m_outPane );
    ce->setVerticalScrollBar( new scrollWidget( ce, Qt::Vertical ) );
    ce->setTabStopDistance( calcTabstopWidth() );
    ce->setAutoClose( m_autoClose );
    docShowSpaces( ce );

    QString tabString = file.isEmpty() ? tr("NEW") : getFileName(file);
    int tabIdx = m_docWidget->addTab( ce, tabString );

    QString ext = QFileInfo( file ).suffix().toLower();
    QColor color = Theme::isDark() ? QColor("#8e9297") : QColor("#4f545c");
    QIcon tabIcon;
    // Small, unobtrusive file-type glyph — kept a couple px under the tab text
    // cap-height so it reads as an accent, not a button (VS Code tab feel).
    const QSize tabIconSize( 15, 15 );
    if( ext == "ino" || ext == "cpp" || ext == "c" || ext == "h" || ext == "hpp" ) {
        tabIcon = QIcon( Theme::coloredPixmap( ":/file-code.svg", color, tabIconSize ) );
    } else if( ext == "hex" ) {
        tabIcon = QIcon( Theme::coloredPixmap( ":/binary.svg", color, tabIconSize ) );
    } else {
        tabIcon = QIcon( Theme::coloredPixmap( ":/files.svg", color, tabIconSize ) );
    }
    m_docWidget->setTabIcon( tabIdx, tabIcon );
    installTabMenu( tabIdx, ce );   // per-tab ⋮ menu (Save / Delete)

    if( !file.isEmpty() ){
        // Only read content if the file actually exists on disk. newFile()
        // passes a chosen filename for a brand-new doc that hasn't been
        // written yet — record the name on the editor but skip the read.
        if( QFile::exists( file ) )
            ce->setPlainText( fileToString( file, "EditorWidget::addDocument" ) );
        ce->setFile( file );
    }
    connect( ce->document(), &QTextDocument::contentsChanged,
                       this, &EditorWidget::documentWasModified, Qt::UniqueConnection);

    m_fileList[file] = ce;
    if( main ){
        m_docWidget->setCurrentWidget( ce );
        if( file.isEmpty() ) ce->document()->setModified( true ); // New
        documentWasModified();
        enableFileActs( true );
        enableDebugActs( true );
        updateDoc();
    }
    updateTabCloseButtons();
}

int EditorWidget::calcTabstopWidth() 
{
    QFontMetrics fm( m_font );
    QString spaces( m_tabSize, QChar(' ') );
    return fm.horizontalAdvance( spaces );
}

void EditorWidget::open()
{
#ifdef __EMSCRIPTEN__
    // WASM: async picker. Cancel does not fire the callback.
    QFileDialog::getOpenFileContent(
        tr("All files")+" (*);;"
        +tr("C/C++")+" (*.c *.cc *.cpp *.h *.hpp);;"
        +tr("Asm")+" (*.asm);;"
        +tr("Arduino")+" (*.ino);;"
        +tr("GcBasic")+" (*.gcb)",
        [this]( const QString& fileName, const QByteArray& content )
        {
            // When an MCU is selected, new files go into that MCU's folder so they
            // become extra source tabs for it; otherwise fall back to the config root.
            QString sourcepath = ( !m_currentMcu.isEmpty() && m_mcuMap.contains( m_currentMcu ) )
                            ? m_mcuMap.value( m_currentMcu ).dir + "/"
                            : MainWindow::self()->getConfigPath("") + "/";
            if( fileName.isEmpty() ) return;
            // QString tmp = "/tmp/" + QFileInfo( fileName ).fileName();
            // QString tmp = MainWindow::self()->getConfigPath( QFileInfo( fileName ).fileName() );
            QString tmp = sourcepath + QFileInfo( fileName ).fileName();
            QFile f( tmp );
            if( !f.open( QIODevice::WriteOnly ) ){
                qDebug() << "EditorWidget::open: cannot stage" << tmp;
                return;
            }
            f.write( content );
            f.close();
            loadFile( tmp );
        });
#else
    QString dir = m_lastDir;
    QString fileName = QFileDialog::getOpenFileName( this, tr("Load File"), dir,
                       tr("All files")+" (*);;"
                       +tr("Arduino")+" (*.ino);;"
                       +tr("C/C++")+" (*.c *.cc *.cpp *.h *.hpp);;"
                       +tr("Asm")+" (*.asm);;"
                       +tr("GcBasic")+" (*.gcb)" );

    if( !fileName.isEmpty() ) loadFile( fileName );
#endif
}

void EditorWidget::openRecentFile()
{
    QAction* action = qobject_cast<QAction*>( sender() );
    if( action )
    {
        QString file = action->data().toString();
        QFile pfile( file );
        if( pfile.exists() ) loadFile( file );
        else{
            QMessageBox::StandardButton ret
            = DialogChrome::messageBox( this, tr("File Not Found"),
                                   tr("Can't find file:\n")+
                                   file+"\n\n"+
                                   tr("Do you want to remove it from Recent Files?"),
              QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes );

            if( ret == QMessageBox::Yes )
            {
                QSettings* settings = MainWindow::self()->settings();
                QStringList files = settings->value("recentFileList").toStringList();
                files.removeAll( file );
                settings->setValue("recentFileList", files );
                updateRecentFileActions();
            }
        }
    }
}

void EditorWidget::dragEnterEvent( QDragEnterEvent* event)
{
    event->accept();
}

void EditorWidget::dropEvent( QDropEvent* event )
{
    QString id = event->mimeData()->text();

    QString file = "file://";
    if( id.startsWith( file ) )
    {
        id.replace( file, "" ).replace("\r\n", "" ).replace("%20", " ");
#ifdef _WIN32
        if( id.startsWith( "/" )) id.remove( 0, 1 );
#endif
        loadFile( id );
    }
}

void EditorWidget::keyPressEvent( QKeyEvent* event )
{
    if( event->modifiers() & Qt::ControlModifier )
    {
        if     ( event->key() == Qt::Key_N ) newFile();
        else if( event->key() == Qt::Key_O ) open();
        else if( event->key() == Qt::Key_R ) reload();
        else if( event->key() == Qt::Key_S )
        {
            if( event->modifiers() & Qt::ShiftModifier) saveAs();
            else                                        save();
        }
    }
}

bool EditorWidget::eventFilter( QObject* watched, QEvent* event )
{
    if ( QAbstractButton* closeBtn = qobject_cast<QAbstractButton*>( watched ) ) {
        int tabIdx = -1;
        QTabBar* bar = m_docWidget->tabBar();
        if ( bar ) {
            for ( int i = 0; i < m_docWidget->count(); ++i ) {
                if ( bar->tabButton( i, QTabBar::RightSide ) == closeBtn ) {
                    tabIdx = i;
                    break;
                }
            }
        }
        if ( tabIdx >= 0 ) {
            CodeEditor* ce = qobject_cast<CodeEditor*>( m_docWidget->widget( tabIdx ) );
            if ( ce && ce->document()->isModified() ) {
                if ( event->type() == QEvent::Enter ) {
                    closeBtn->setIcon( Theme::icon(":/close.svg") );
                } else if ( event->type() == QEvent::Leave ) {
                    QColor brandColor = QColor("#0a626f"); // brand teal
                    QPixmap pix(12, 12);
                    pix.fill(Qt::transparent);
                    QPainter painter(&pix);
                    painter.setRenderHint(QPainter::Antialiasing);
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(brandColor);
                    painter.drawEllipse(3, 3, 6, 6);
                    closeBtn->setIcon( QIcon(pix) );
                }
            }
        }
    }
    return QWidget::eventFilter( watched, event );
}

bool EditorWidget::isTabDeletable( CodeEditor* ce )
{
    if( !ce || ce->isHexViewer() ) return false;   // firmware viewer can't be closed
    QString mainFile;
    if( !m_currentMcu.isEmpty() && m_mcuMap.contains( m_currentMcu ) )
        mainFile = m_mcuMap.value( m_currentMcu ).mainFile;
    return mainFile.isEmpty() || ce->getFile() != mainFile;   // main sketch stays open
}

// Per-tab "⋮" menu button (Save / Delete) on the tab's right side. Replaces the
// stock close X. `ce` is captured (stable across tab reordering); the Save/Delete
// enabled state is refreshed each time the menu opens.
void EditorWidget::installTabMenu( int tabIdx, CodeEditor* ce )
{
    QTabBar* bar = m_docWidget->tabBar();
    if( !bar ) return;

    QToolButton* btn = new QToolButton();
    btn->setObjectName( "tabMenuBtn" );
    btn->setIcon( Theme::icon(":/more-vertical.svg") );
    btn->setIconSize( QSize( 14, 14 ) );
    btn->setAutoRaise( true );
    btn->setCursor( Qt::PointingHandCursor );
    btn->setPopupMode( QToolButton::InstantPopup );
    btn->setToolTip( tr("File actions") );

    QMenu* menu = new QMenu( btn );
    QAction* saveA = menu->addAction( Theme::icon(":/save.svg"),   tr("Save") );
    QAction* delA  = menu->addAction( Theme::icon(":/remove.svg"), tr("Delete") );
    btn->setMenu( menu );

    connect( saveA, &QAction::triggered, this, [this, ce](){
        const int i = m_docWidget->indexOf( ce );
        if( i < 0 ) return;
        m_docWidget->setCurrentIndex( i );
        save();
    });
    connect( delA, &QAction::triggered, this, [this, ce](){
        const int i = m_docWidget->indexOf( ce );
        if( i < 0 ) return;

        // Deleting, so unsaved edits are irrelevant: clear the modified flag
        // to skip the save prompt in closeTab(). Remove the file after the
        // tab is gone (ce is deleted by closeTab; use the captured path).
        const QString file = ce->getFile();
        ce->document()->setModified( false );
        closeTab( i );
        if( !file.isEmpty() ) QFile::remove( file );
    });
    connect( menu, &QMenu::aboutToShow, this, [this, ce, saveA, delA](){
        saveA->setEnabled( !ce->isHexViewer() );   // firmware is read-only
        delA->setVisible( isTabDeletable( ce ) );
    });

    bar->setTabButton( tabIdx, QTabBar::RightSide, btn );
}

void EditorWidget::updateTabCloseButtons()
{
    // The ⋮ menu button is installed once per tab (installTabMenu); here we only
    // refresh the "modified" indicator — a leading dot on the tab label, VS Code
    // style — and the HEX/Code tab visibility.
    for( int i=0; i<m_docWidget->count(); ++i )
    {
        CodeEditor* ce = qobject_cast<CodeEditor*>( m_docWidget->widget( i ) );
        if( !ce ) continue;

        QString name = getFileName( ce->getFile() );
        if( name.isEmpty() ) name = tr("NEW");
        const bool modified = ce->document()->isModified() && !ce->isHexViewer();
        m_docWidget->setTabText( i, modified ? QStringLiteral("● ")+name : name );
    }
    updateTabVisibilityForMode();
}

// HEX vs CODE view: a HEX-mode MCU shows ONLY its read-only firmware viewer —
// the source tabs (.c/.cpp/.ino/…) are hidden so the hex is the whole story.
// CODE mode reveals the source tabs again (there is no hex tab in CODE mode: it
// is discarded when the user clicks Code). Tabs are hidden, not closed, so the
// documents stay in m_fileList and switching back is instant. Keyed off the
// current MCU's mode; safe to call any time (no-op without a current MCU).
void EditorWidget::updateTabVisibilityForMode()
{
    bool hexMode = false;
    if( !m_currentMcu.isEmpty() && m_mcuMap.contains( m_currentMcu ) )
        hexMode = m_mcuMap.value( m_currentMcu ).hexMode;

    // Guard: if a HEX-mode MCU has no firmware viewer tab open yet (e.g. the
    // .hex failed to load), hiding the source would leave a blank editor. Fall
    // back to showing the source until the hex tab actually exists.
    if( hexMode )
    {
        bool hasHexTab = false;
        for( int i=0; i<m_docWidget->count(); ++i ){
            CodeEditor* ce = qobject_cast<CodeEditor*>( m_docWidget->widget( i ) );
            if( ce && ce->isHexViewer() ){ hasHexTab = true; break; }
        }
        if( !hasHexTab ) hexMode = false;
    }

    for( int i=0; i<m_docWidget->count(); ++i )
    {
        CodeEditor* ce = qobject_cast<CodeEditor*>( m_docWidget->widget( i ) );
        if( !ce ) continue;
        const bool hexTab = ce->isHexViewer();
        // HEX mode: show only hex tabs. CODE mode: show only non-hex tabs.
        m_docWidget->setTabVisible( i, hexMode ? hexTab : !hexTab );
    }
}

void EditorWidget::restoreFile( QString filePath )
{
    if( !QFileInfo::exists( filePath ) )
    {
        m_outPane.appendLine( tr("File doesn't exist")+":\n"+filePath );
        return;
    }
    if( m_fileList.contains( filePath ) ) return;

    addDocument( filePath, false );
}

void EditorWidget::loadFile( QString filePath )
{
    if( !QFileInfo::exists( filePath ) )
    {
        m_outPane.appendLine( tr("File doesn't exist")+":\n"+filePath );
        return;
    }
    if( m_fileList.contains( filePath ) )
    {
        m_docWidget->setCurrentWidget( m_fileList.value( filePath ) );
        return;
    }
    QApplication::setOverrideCursor( Qt::WaitCursor );

    m_lastDir = filePath;
    addDocument( filePath, true );
    enableFileActs( true );
    enableDebugActs( true );
    addRecentFile( filePath );

    QApplication::restoreOverrideCursor();
}

void EditorWidget::reload()
{
    CodeEditor* ce = getCodeEditor();
    QString file = m_fileList.key( m_docWidget->currentWidget() );

    // Firmware viewer: re-render the hex dump from the file, keep it read-only.
    if( ce->isHexViewer() ){
        QFile f( file );
        if( f.open( QIODevice::ReadOnly ) ){
            QByteArray content = f.readAll();
            f.close();
            ce->setHexContent( content );
        }
        return;
    }
    ce->setPlainText( fileToString( file, "EditorWidget::reload" ) );
    ce->document()->setModified( false );
    documentWasModified();
}

bool EditorWidget::save()
{
    // The firmware viewer holds a rendered hex dump, not the file's real bytes —
    // saving it would corrupt the .hex. It is read-only and, in HEX mode, the
    // active tab, so a stray Ctrl+S must be a no-op (same rule as saveMcuSources).
    CodeEditor* cur = getCodeEditor();
    if( cur && cur->isHexViewer() ) return true;
#ifdef __EMSCRIPTEN__
    // WASM has no writable host path; always route through the browser
    // download flow in saveAs().
    return saveAs();
#else
    QString file = getCodeEditor()->getFile();
    if( file.isEmpty() ) return saveAs();
    else                 return saveFile( file );
#endif
}

bool EditorWidget::saveAs()
{
    CodeEditor* ce = getCodeEditor();
    if( ce && ce->isHexViewer() ) return true;   // read-only firmware dump — never write back

#ifdef __EMSCRIPTEN__
    // WASM: no Save dialog. Push the document to the browser as a download
    // named after the current file (or a default).
    QString defName = QFileInfo( ce->getFile() ).fileName();
    if( defName.isEmpty() ) defName = "untitled.txt";

    QFileDialog::saveFileContent( ce->toPlainText().toUtf8(), defName );

    ce->document()->setModified( false );
    documentWasModified();
    return true;
#else
    QFileInfo fi = QFileInfo( ce->getFile() );
    QString ext  = fi.suffix();
    QString path = fi.absolutePath();
    if( path == "" ) path = m_lastDir;

    QString extensions = "";
    if( ext == "" ) extensions = tr("All files")+" (*);;Arduino (*.ino);;Asm (*.asm);;GcBasic (*.gcb)";
    else            extensions = "."+ext+"(*."+ext+");;"+tr("All files")+" (*.*)";

    QString fileName = QFileDialog::getSaveFileName( MainWindow::self(), tr("Save Document As"), path, extensions );
    if( fileName.isEmpty() ) return false;

    m_fileList.remove( ce->getFile() );
    m_fileList[fileName] = ce;

    return saveFile( fileName );
#endif
}

bool EditorWidget::saveFile( QString fileName )
{
    QFile file( fileName );
    if( !file.open( QFile::WriteOnly | QFile::Text) )
    {
        DialogChrome::messageBox(this, tr("Save Failed"),
                             tr("Cannot write file %1:\n%2.")
                             .arg(fileName)
                             .arg(file.errorString()),
                             QMessageBox::Ok, QMessageBox::Ok );
        return false;
    }
    QApplication::setOverrideCursor( Qt::WaitCursor );

    QTextStream out( &file );
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    out.setCodec("UTF-8");
#else
    out.setEncoding(QStringConverter::Utf8);
#endif

    CodeEditor* ce = getCodeEditor();
    out << ce->toPlainText();
    file.close();

    //ce->saveConfig();
    ce->document()->setModified( false );
    documentWasModified();

    m_docWidget->setTabText( m_docWidget->currentIndex(), getFileName(fileName) );
    ce->setFile( fileName );

    QApplication::restoreOverrideCursor();
    return true;
}

// Write every open document straight to its file path. Used by Save Project
// so the zipped sources match exactly what the user sees in the editor.
// Unlike save()/saveFile() this is not tied to the current tab, shows no
// dialogs, and doesn't rename tabs.
void EditorWidget::flushToDisk()
{
    for( auto it = m_fileList.constBegin(); it != m_fileList.constEnd(); ++it )
    {
        CodeEditor* ce = (CodeEditor*)it.value();
        if( !ce ) continue;
        // Hex viewers hold a rendered hex dump, not the file's real bytes —
        // writing them back would corrupt the .hex (same rule as showMcuFiles).
        if( ce->isHexViewer() ) continue;
        // Read-only tabs (library sources, hex-mode MCU sketches) carry no
        // user edits; leave their files untouched.
        if( ce->isReadOnly() ) continue;

        // Write unconditionally — do NOT gate on isModified(): on WASM both
        // compile/upload and Ctrl+S (browser download) clear the modified
        // flag WITHOUT writing the buffer to MEMFS (see showMcuFiles), so a
        // modified-only check skips exactly the files with the user's code
        // and the project zip ships stale/empty sources.
        QFile file( it.key() );
        if( !file.open( QFile::WriteOnly | QFile::Text ) ) continue;

        QTextStream out( &file );
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
        out.setCodec("UTF-8");
#else
        out.setEncoding( QStringConverter::Utf8 );
#endif
        out << ce->toPlainText();
        file.close();
        ce->document()->setModified( false );
    }
    documentWasModified(); // resync the modified-state UI
}

// Full editor reset used when a different circuit/project replaces the
// current one: every tab is closed SILENTLY (the new project supersedes old
// work — the circuit-level unsaved prompt already ran) and all MCU
// registrations are dropped, so nothing from the previous project remains.
void EditorWidget::resetEditor()
{
    if( m_debuggerToolBar->isVisible() ) stop();

    for( QWidget* w : m_fileList.values() )
    {
        CodeEditor* ce = (CodeEditor*)w;
        if( !ce ) continue;
        ce->document()->setModified( false ); // silent: no per-tab save prompt
        ce->closing();
        int idx = m_docWidget->indexOf( ce );
        if( idx >= 0 ) m_docWidget->removeTab( idx );
        delete ce;
    }
    m_fileList.clear();

    // Delete each MCU's on-disk source/build folder as we unregister it.
    // These folders (sketch + downloaded build + uploaded hex) are per-circuit
    // scratch under AppDataLocation/<uid>/. Leaving them behind is the bug the
    // tab-close alone didn't cover: after closing a project, a newly-placed MCU
    // that reuses the uid (the uid sequence restarts per circuit) would find
    // the previous project's stale source and open THAT instead of a fresh
    // template. Guard on fileName()==uid so a malformed/empty uid can never
    // escalate to wiping the whole config directory.
    for( const McuInfo& info : m_mcuMap )
    {
        if( info.uid.isEmpty() || info.dir.isEmpty() ) continue;
        if( QFileInfo( info.dir ).fileName() != info.uid ) continue;
        QDir( info.dir ).removeRecursively();
    }

    m_mcuCombo->blockSignals( true );
    m_mcuCombo->clear();
    m_mcuCombo->blockSignals( false );
    m_mcuMap.clear();
    m_currentMcu.clear();

    m_mcuLabel->setVisible( false );
    m_mcuCombo->setVisible( false );
    m_toggleContainer->setVisible( false );

    enableFileActs( false );
    enableDebugActs( false );
#ifndef HIDE_SOME_ACTIONS
    m_findRepDialog->hide();
    confFileAct->setVisible( false );
    confCompAct->setVisible( false );
#endif
    m_outPane.clearPanel(); // drop compile/upload logs from the previous project

    updateTabCloseButtons();
    updateStatusBar();
}

bool EditorWidget::maybeSave()
{
    if( m_fileList.isEmpty() ) return true;
    if( getCodeEditor()->document()->isModified() )
    {
        QMessageBox::StandardButton ret = DialogChrome::messageBox( this,
              tr("Unsaved Changes"),
              tr("The document has been modified.\nDo you want to save your changes?"),
              QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
              QMessageBox::Save );

        if     ( ret == QMessageBox::Save )   return save();
        else if( ret == QMessageBox::Cancel ) return false;
    }
    return true;
}

void EditorWidget::documentWasModified()
{
    CodeEditor* ce = getCodeEditor();
    QTextDocument *doc = ce->document();

    // Modified marker: a leading dot on the current tab's label (VS Code style).
    // The per-tab ⋮ menu button is left untouched.
    const int index = m_docWidget->currentIndex();
    if( index >= 0 )
    {
        QString name = getFileName( ce->getFile() );
        if( name.isEmpty() ) name = tr("NEW");
        const bool modified = doc->isModified() && !ce->isHexViewer();
        m_docWidget->setTabText( index, modified ? QStringLiteral("● ")+name : name );
    }

    redoAct->setEnabled( false );
    undoAct->setEnabled( false );
    if( doc->isRedoAvailable() ) redoAct->setEnabled( true );
    if( doc->isUndoAvailable() ) undoAct->setEnabled( true );
}

void EditorWidget::updateDoc( int )
{
    CodeEditor* ce = getCodeEditor();
#ifndef HIDE_SOME_ACTIONS
    m_findRepDialog->setEditor( ce );
#endif
    if( !ce ) { updateStatusBar(); return; }
#ifndef HIDE_SOME_ACTIONS
    bool show = ce->compName() == "None" ? false : true;
    confCompAct->setVisible( show );
    confFileAct->setVisible( true );
#endif
    connect( ce, &QPlainTextEdit::cursorPositionChanged,
             this, &EditorWidget::updateStatusBar, Qt::UniqueConnection );
    updateStatusBar();
    updateTabCloseButtons();
}

void EditorWidget::updateStatusBar()
{
    if( MainWindow::self() && MainWindow::self()->statusChip() )
    {
        StatusChip::State s = MainWindow::self()->statusChip()->state();
        QString badgeStr = tr("Idle");
        if( s == StatusChip::Compiling )    badgeStr = tr("Compiling...");
        else if( s == StatusChip::Running ) badgeStr = tr("Running");
        else if( s == StatusChip::Error )   badgeStr = tr("Error");
        else if( s == StatusChip::Paused )  badgeStr = tr("Paused");
        
        m_statusBadge->setText( badgeStr );
    }
    
    m_statusTheme->setText( Theme::isDark() ? tr("system (dark)") : tr("light") );

    CodeEditor* ce = getCodeEditor();
    if( !ce ){
        m_statusPos->setText( "" );
        m_statusLang->setText( "" );
        m_statusTab->setText( "" );
        return;
    }

    // Firmware viewer: the Ln/Col/indent metrics are meaningless — show the byte
    // offset (hex + decimal) and the image size instead, like a real hex editor.
    if( ce->isHexViewer() ){
        const int off = ce->hexCursorOffset();
        m_statusPos->setText( off >= 0
            ? tr("Offset 0x%1  (%2)").arg( off, 8, 16, QChar('0') ).arg( off )
            : QString() );
        m_statusLang->setText( tr("HEX") );
        m_statusTab->setText( tr("%L1 bytes").arg( ce->hexByteCount() ) );
        return;
    }

    QTextCursor c = ce->textCursor();
    m_statusPos->setText( tr("Ln %1, Col %2")
                          .arg( c.blockNumber()+1 ).arg( c.positionInBlock()+1 ) );

    QString lang = ce->compName();
    if( lang.isEmpty() || lang == "None" ) lang = tr("Plain Text");
    m_statusLang->setText( lang );

    m_statusTab->setText( ( m_spaceTabs ? tr("Spaces: %1") : tr("Tab Size: %1") )
                          .arg( m_tabSize ) );
}

void EditorWidget::closeFileTab( const QString& filePath )
{
    if( !m_fileList.contains( filePath ) ) return;
    QWidget* w = m_fileList.value( filePath );
    int idx = m_docWidget->indexOf( w );
    if( idx >= 0 ) closeTab( idx );
}

void EditorWidget::registerMcu( const McuInfo& info )
{
    const bool isNew = !m_mcuMap.contains( info.uid );
    m_mcuMap.insert( info.uid, info );

    if( isNew ){
        m_mcuCombo->blockSignals( true );
        m_mcuCombo->addItem( info.label, info.uid );
        m_mcuCombo->blockSignals( false );
    }else{
        int idx = m_mcuCombo->findData( info.uid );
        if( idx >= 0 ) m_mcuCombo->setItemText( idx, info.label );
    }

    const bool hasMcu = !m_mcuMap.isEmpty();
    m_mcuLabel->setVisible( hasMcu );
    m_mcuCombo->setVisible( hasMcu );
    m_toggleContainer->setVisible( hasMcu );

    // The first MCU registered becomes the selected/main one and gets its
    // files shown. Later MCUs only join the dropdown (replace-on-switch).
    if( m_currentMcu.isEmpty() ) selectMcu( info.uid );
}

void EditorWidget::unregisterMcu( const QString& uid )
{
    if( !m_mcuMap.contains( uid ) ) return;
    const QString dir = m_mcuMap.value( uid ).dir;

    // Close any open tabs that belong to this MCU's folder.
    for( const QString& file : m_fileList.keys() )
        if( file.startsWith( dir + "/" ) ) closeFileTab( file );

    int idx = m_mcuCombo->findData( uid );
    if( idx >= 0 ){
        m_mcuCombo->blockSignals( true );
        m_mcuCombo->removeItem( idx );
        m_mcuCombo->blockSignals( false );
    }
    m_mcuMap.remove( uid );

    if( m_currentMcu == uid ){
        m_currentMcu.clear();
        if( m_mcuCombo->count() > 0 )
            selectMcu( m_mcuCombo->itemData( m_mcuCombo->currentIndex() ).toString() );
    }
    const bool hasMcu = !m_mcuMap.isEmpty();
    m_mcuLabel->setVisible( hasMcu );
    m_mcuCombo->setVisible( hasMcu );
    m_toggleContainer->setVisible( hasMcu );

    if( !hasMcu ) enableDebugActs( false );
}

void EditorWidget::selectMcu( const QString& uid )
{
    if( !m_mcuMap.contains( uid ) ) return;

    int idx = m_mcuCombo->findData( uid );
    if( idx >= 0 && m_mcuCombo->currentIndex() != idx ){
        m_mcuCombo->blockSignals( true );
        m_mcuCombo->setCurrentIndex( idx );
        m_mcuCombo->blockSignals( false );
    }
    showMcuFiles( uid );
}

void EditorWidget::mcuComboChanged( int index )
{
    if( index < 0 ) return;
    showMcuFiles( m_mcuCombo->itemData( index ).toString() );
}

void EditorWidget::showMcuFiles( const QString& uid )
{
    if( !m_mcuMap.contains( uid ) ) return;

    // Replace-on-switch: close the previously-selected MCU's tabs before
    // opening the new MCU's files, so the editor only shows the active MCU.
    // Tabs are destroyed and re-read from disk on return, so the buffer must
    // be flushed to disk first — otherwise switching away would silently lose
    // the typed code. Write unconditionally (do NOT gate on isModified): on
    // WASM, compile()/upload clears the modified flag without writing the
    // buffer to disk, so a modified-only check would skip the save after an
    // upload and the edits would be lost. Clear the flag so closeTab() also
    // won't prompt.
    if( !m_currentMcu.isEmpty() && m_currentMcu != uid
        && m_mcuMap.contains( m_currentMcu ) )
    {
        const QString oldDir = m_mcuMap.value( m_currentMcu ).dir;
        for( const QString& file : m_fileList.keys() ){
            if( !file.startsWith( oldDir + "/" ) ) continue;
            CodeEditor* ce = (CodeEditor*)m_fileList.value( file );
            // Read-only firmware viewers hold a hex dump, not the file's real
            // bytes: never write them back or the .hex would be corrupted.
            if( ce && !ce->isHexViewer() ){
                QFile f( file );
                if( f.open( QFile::WriteOnly | QFile::Text ) ){
                    f.write( ce->toPlainText().toUtf8() );
                    f.close();
                    ce->document()->setModified( false );
                }
            }
            closeFileTab( file );
        }
    }
    m_currentMcu = uid;

    const McuInfo info = m_mcuMap.value( uid );

    // Open every source file in the MCU's folder; the main file is opened
    // last so it ends up the active tab. CodeEditor side-cars (.cfg/.brk)
    // and other non-source files are skipped.
    static const QStringList srcExt = { "ino","c","cc","cpp","cxx","h","hpp","hh",
                                        "asm","s","gcb" };
    QDir dir( info.dir );
    QStringList toOpen;
    for( const QString& f : dir.entryList( QDir::Files, QDir::Name ) ){
        const QString full = dir.absoluteFilePath( f );
        if( full == info.mainFile ) continue;
        if( srcExt.contains( QFileInfo( full ).suffix().toLower() ) )
            toOpen.append( full );
    }
    toOpen.append( info.mainFile );   // main last → becomes current tab

    for( const QString& full : toOpen ){
        const bool isMain = ( full == info.mainFile );
        if( m_fileList.contains( full ) ){
            if( isMain ) m_docWidget->setCurrentWidget( m_fileList.value( full ) );
        }else if( QFileInfo::exists( full ) ){
            addDocument( full, isMain );
        }
    }

    // Force the MCU's compiler + device/board on the main file so compile and
    // upload target this MCU regardless of what the extension auto-detected.
    if( CodeEditor* ce = (CodeEditor*)m_fileList.value( info.mainFile ) ){
        if( !info.compiler.isEmpty() ) ce->setCompName( info.compiler );
        if( BaseDebugger* dbg = ce->getCompiler() ){
            dbg->setDevice(    info.device );
            dbg->setBoardName( info.boardName );
        }
    }

    // The MCU shown in the dropdown is the "main" MCU: make it so via the
    // same mechanism as the right-click "Main Mcu" action, so compile/upload
    // (which target Mcu::self()) hit the MCU selected here. Doesn't alter the
    // right-click path — both converge on Mcu::setMainMcu()/slotmain().
    if( Circuit::self() ){
        if( Mcu* mcu = Circuit::self()->mcuByUid( uid ) ) mcu->setMainMcu( true );
    }
    refreshMcuModeToggle( uid );   // reflect this MCU's CODE/HEX mode

    // Retain the user-uploaded firmware per MCU: ONLY a HEX-mode MCU (one whose
    // firmware the user supplied) re-opens its .hex as a read-only viewer and
    // brings it to the front, so the tab matches the toggle. In CODE mode we
    // never surface a hex viewer — that firmware is compiled from the sketch,
    // not a user hex, and must not be shown as a loadable hex file.
    Mcu* selMcu = Circuit::self() ? Circuit::self()->mcuByUid( uid ) : nullptr;
    if( selMcu && selMcu->hexMode() ){
        QString hexPath = openMcuHexTab( uid );
        if( !hexPath.isEmpty() && m_fileList.contains( hexPath ) )
            m_docWidget->setCurrentWidget( m_fileList.value( hexPath ) );
    }

    updateTabCloseButtons();
}

void EditorWidget::refreshMcuModeToggle( const QString& uid )
{
    if( !m_mcuMap.contains( uid ) ) return;
    Mcu* mcu = Circuit::self() ? Circuit::self()->mcuByUid( uid ) : nullptr;
    const bool hex = mcu ? mcu->hexMode() : m_mcuMap[uid].hexMode;
    m_mcuMap[uid].hexMode = hex;        // keep the editor cache in sync

    if( uid == m_currentMcu )
    {
        m_hexBtn->blockSignals( true );
        m_codeBtn->blockSignals( true );
        m_hexBtn->setChecked( hex );
        m_codeBtn->setChecked( !hex );
        m_hexBtn->blockSignals( false );
        m_codeBtn->blockSignals( false );
    }

    // Editability follows the mode: a HEX-mode MCU (user-supplied firmware) has
    // read-only source — the sketch is not compiled, so it must not look
    // editable — while a CODE-mode MCU is fully editable. setMcuSourcesReadOnly
    // only touches this MCU's own open tabs, so an MCU without an uploaded hex
    // stays editable regardless of what other MCUs are doing.
    setMcuSourcesReadOnly( uid, hex );

    // Mode drives which tabs are visible too: HEX shows only the firmware
    // viewer, CODE only the source tabs. Central sync point so the toggle,
    // upload, MCU switch and project restore all converge here.
    if( uid == m_currentMcu ) updateTabVisibilityForMode();

    // A mode change can flip debug availability (HEX has no source to step),
    // so re-evaluate the Debug button here — this is the shared point every
    // mode transition (toggle, upload, MCU switch, project restore) passes.
    enableDebugActs( !m_fileList.isEmpty() );
}

void EditorWidget::setCurrentMcuMode( bool hex )
{
    if( m_currentMcu.isEmpty() || !m_mcuMap.contains( m_currentMcu ) ) return;

    const bool wasHex = m_mcuMap.value( m_currentMcu ).hexMode;

    m_mcuMap[m_currentMcu].hexMode = hex;              // editor cache
    if( Circuit::self() )                              // persisted source of truth
        if( Mcu* mcu = Circuit::self()->mcuByUid( m_currentMcu ) ) mcu->setHexMode( hex );

    if( !hex && wasHex )
    {
        // Explicit switch to CODE from HEX: discard the uploaded .hex for this
        // MCU so Start compiles the sketch instead of reloading the old
        // firmware, and tell the user editing is back on. This also closes the
        // hex viewer tab. A redundant Code click (already in CODE) skips this.
        discardMcuHex( m_currentMcu );
        m_outPane.appendLine( tr("HEX firmware removed for this MCU — you can now edit and compile the code.") );
    }

    // Re-assert the toggle highlight, the editability (CODE => source editable,
    // HEX => read-only) AND the tab visibility (CODE reveals the source tabs
    // that HEX had hidden). Centralised in refreshMcuModeToggle() so every entry
    // point (toggle, upload, MCU switch) stays consistent.
    refreshMcuModeToggle( m_currentMcu );

    // Select main AFTER the source tabs are revealed above — setCurrentWidget on
    // a still-hidden tab would not stick — so the sketch lands front + editable.
    if( !hex ) showCodeTab();
}

void EditorWidget::showCodeTab()
{
    if( m_currentMcu.isEmpty() || !m_mcuMap.contains( m_currentMcu ) ) return;
    const QString mainFile = m_mcuMap.value( m_currentMcu ).mainFile;
    if( m_fileList.contains( mainFile ) )
        m_docWidget->setCurrentWidget( m_fileList.value( mainFile ) );
}

void EditorWidget::setMcuSourcesReadOnly( const QString& uid, bool readOnly )
{
    if( !m_mcuMap.contains( uid ) ) return;
    const QString dir = m_mcuMap.value( uid ).dir;

    for( const QString& file : m_fileList.keys() )
    {
        if( !file.startsWith( dir + "/" ) ) continue;   // this MCU's files only
        if( file.contains( "/build/" ) ) continue;      // shipped debug/lib sources
        CodeEditor* ce = (CodeEditor*)m_fileList.value( file );
        if( !ce || ce->isHexViewer() ) continue;        // never the hex-dump tab
        ce->setReadOnly( readOnly );
    }
}

void EditorWidget::discardMcuHex( const QString& uid )
{
    if( !m_mcuMap.contains( uid ) ) return;
    Mcu* mcu = Circuit::self() ? Circuit::self()->mcuByUid( uid ) : nullptr;

    // Resolve the uploaded hex's absolute path (mcu->program() is stored
    // relative to the circuit dir) so we can delete the staged file even when
    // its viewer tab isn't open, then forget it: Start now compiles the sketch.
    QString hexPath;
    if( mcu )
    {
        const QString fw = mcu->program();
        if( fw.endsWith( ".hex", Qt::CaseInsensitive ) && Circuit::self() )
        {
            QDir circuitDir = QFileInfo( Circuit::self()->getFilePath() ).absoluteDir();
            hexPath = circuitDir.cleanPath( circuitDir.absoluteFilePath( fw ) );
        }
        mcu->clearFirmware();
    }

    // Close any open read-only hex-dump tab for this MCU and delete the backing
    // file, plus the resolved firmware path as a fallback. QFile::remove() on a
    // missing path is a harmless no-op.
    const QString dir = m_mcuMap.value( uid ).dir;
    QStringList toClose;
    for( const QString& file : m_fileList.keys() )
    {
        if( !file.startsWith( dir + "/" ) ) continue;
        CodeEditor* ce = (CodeEditor*)m_fileList.value( file );
        if( ce && ce->isHexViewer() ) toClose.append( file );
    }
    for( const QString& file : toClose ){ closeFileTab( file ); QFile::remove( file ); }
    if( !hexPath.isEmpty() ) QFile::remove( hexPath );
}

QString EditorWidget::openMcuHexTab( const QString& uid )
{
    Mcu* mcu = Circuit::self() ? Circuit::self()->mcuByUid( uid ) : nullptr;
    if( !mcu ) return QString();

    QString fw = mcu->program();   // path stored relative to the circuit dir
    if( !fw.endsWith( ".hex", Qt::CaseInsensitive ) ) return QString();

    QDir circuitDir = QFileInfo( Circuit::self()->getFilePath() ).absoluteDir();
    QString hexPath = circuitDir.cleanPath( circuitDir.absoluteFilePath( fw ) );
    if( !QFileInfo::exists( hexPath ) ) return QString();

    if( !m_fileList.contains( hexPath ) ){
        QFile f( hexPath );
        if( !f.open( QIODevice::ReadOnly ) ) return QString();
        QByteArray content = f.readAll();
        f.close();
        addDocument( hexPath, false );   // extra tab; the sketch stays "main"
        if( CodeEditor* ce = (CodeEditor*)m_fileList.value( hexPath ) )
            ce->setHexContent( content );
    }
    return m_fileList.contains( hexPath ) ? hexPath : QString();
}

void EditorWidget::showHexForCurrentMcu()
{
    // HEX toggle: ALWAYS open the file browser so the user explicitly picks the
    // .hex to load into this MCU. We deliberately never reuse a previously
    // loaded firmware and never surface a hex compiled from the code editor —
    // HEX mode is strictly for user-supplied firmware, and clicking HEX must
    // not generate a hex from the sketch.
    //
    // Keep the toggle on its real mode until a hex is actually loaded: Code is
    // the default highlight and an MCU already in HEX mode stays on HEX. The
    // click itself must NOT leave HEX lit, because the WASM file picker fires no
    // callback on cancel — that would strand the toggle on HEX. Re-assert the
    // hexMode-driven state now; HEX lights up only after displayLoadedHex() ->
    // setHexModeFromUser() confirms a successful upload.
    refreshMcuModeToggle( m_currentMcu );
    loadHexForCurrentMcu();
}

void EditorWidget::loadHexForCurrentMcu()
{
    // The HEX button targets the MCU currently shown in the dropdown. Without
    // one there's nothing to upload into; restore the toggle and bail.
    if( m_currentMcu.isEmpty() || !m_mcuMap.contains( m_currentMcu ) ){
        refreshMcuModeToggle( m_currentMcu );
        return;
    }
    Mcu* mcu = Circuit::self() ? Circuit::self()->mcuByUid( m_currentMcu ) : nullptr;
    if( !mcu ){
        refreshMcuModeToggle( m_currentMcu );
        return;
    }

#ifdef __EMSCRIPTEN__
    // WASM: async picker (cancel does not fire the callback). See open().
    QFileDialog::getOpenFileContent(
        tr("Hex Files")+" (*.hex);;"+tr("All files")+" (*.*)",
        [this, mcu]( const QString& fileName, const QByteArray& content )
        {
            if( fileName.isEmpty() ){                 // user cancelled
                refreshMcuModeToggle( m_currentMcu ); // revert HEX/Code toggle
                return;
            }
            displayLoadedHex( mcu, QFileInfo( fileName ).fileName(), content );
        });
#else
    QString dir = m_mcuMap.value( m_currentMcu ).dir;
    if( dir.isEmpty() || !QDir( dir ).exists() ) dir = m_lastDir;

    QString fileName = QFileDialog::getOpenFileName( this, tr("Load Firmware"), dir,
                       tr("Hex Files")+" (*.hex);;"+tr("All files")+" (*.*)" );

    if( fileName.isEmpty() ){                          // user cancelled
        refreshMcuModeToggle( m_currentMcu );          // revert HEX/Code toggle
        return;
    }
    QFile src( fileName );
    if( !src.open( QIODevice::ReadOnly ) ){
        m_outPane.appendLine( tr("Can't read file")+":\n"+fileName );
        refreshMcuModeToggle( m_currentMcu );
        return;
    }
    QByteArray content = src.readAll();
    src.close();
    displayLoadedHex( mcu, QFileInfo( fileName ).fileName(), content );
#endif
}

void EditorWidget::displayLoadedHex( Mcu* mcu, const QString& baseName,
                                     const QByteArray& content )
{
    if( !mcu || m_currentMcu.isEmpty() || !m_mcuMap.contains( m_currentMcu ) ) return;

    // Stage the .hex inside the MCU's source folder under its original name so
    // it lives next to the sketch and Mcu::load() can resolve it like any file.
    QString destDir = m_mcuMap.value( m_currentMcu ).dir;
    QDir().mkpath( destDir );
    QString destPath = destDir + "/" + baseName;

    QFile f( destPath );
    if( !f.open( QIODevice::WriteOnly ) ){
        m_outPane.appendLine( tr("Can't stage firmware")+":\n"+destPath );
        refreshMcuModeToggle( m_currentMcu );
        return;
    }
    f.write( content );
    f.close();

    // Upload into this MCU's flash (Load Firmware) and switch it to HEX mode.
    // setHexModeFromUser() -> refreshMcuModeToggle() also makes this MCU's source
    // read-only, so notify the user why the code can no longer be edited.
    if( mcu->load( destPath ) ){
        mcu->setHexModeFromUser();   // HEX mode + refresh toggle + read-only source
        m_outPane.appendLine( tr("Firmware loaded")+": "+baseName );
        m_outPane.appendLine( tr("This MCU is now in HEX mode: its code is read-only and will not be compiled. Click the Code tab to remove the hex and edit/compile the source instead.") );
    }else{
        m_outPane.appendLine( tr("Failed to load firmware")+": "+baseName );
        refreshMcuModeToggle( m_currentMcu );
    }

    // Show the firmware in a read-only hex-dump viewer, named after the chosen
    // file. The sketch tab stays "main"; this is an extra, non-editable tab.
    if( !m_fileList.contains( destPath ) )
        addDocument( destPath, false );

    if( CodeEditor* ce = (CodeEditor*)m_fileList.value( destPath ) ){
        ce->setHexContent( content );
        m_docWidget->setCurrentWidget( ce );
    }
    updateTabCloseButtons();
    updateStatusBar();
}

void EditorWidget::restoreMcuHex( const QString& uid, const QString& hexPath )
{
    Mcu* mcu = Circuit::self() ? Circuit::self()->mcuByUid( uid ) : nullptr;
    if( !mcu ) return;

    QFile f( hexPath );
    if( !f.open( QIODevice::ReadOnly ) ) return;
    const QByteArray content = f.readAll();
    f.close();

    // Preload flash regardless of mode: a CODE-mode MCU can run immediately
    // from the bundled build, and Start still compiles + replaces it; a
    // HEX-mode MCU has no compilable source, so this IS its firmware.
    if( !mcu->load( hexPath ) ){
        m_outPane.appendLine( tr("Failed to preload firmware")+": "+hexPath );
        return;
    }
    m_outPane.appendLine( tr("Firmware preloaded")+": "
                          +QFileInfo( hexPath ).fileName()+" -> "+uid );

    if( !mcu->hexMode() ) return;

    // HEX-mode MCU: show the firmware in the read-only hex viewer tab (like a
    // user upload does) and resync the HEX/Code toggle + read-only source
    // state. The mode itself comes from the circuit/project, not from here.
    // The hex tab becomes the current tab: for a HEX MCU the hex IS the
    // firmware, so landing on the (possibly empty) source tab is misleading.
    if( !m_fileList.contains( hexPath ) ) addDocument( hexPath, false );
    if( CodeEditor* ce = (CodeEditor*)m_fileList.value( hexPath ) ){
        ce->setHexContent( content );
        m_docWidget->setCurrentWidget( ce );
    }
    refreshMcuModeToggle( uid );
    updateTabCloseButtons();
    updateStatusBar();
}

void EditorWidget::closeTab( int index )
{
    if( m_debuggerToolBar->isVisible() ) stop();

    m_docWidget->setCurrentIndex( index );
    if( !maybeSave() ) return;

    CodeEditor* ce = getCodeEditor();
    ce->closing();
    m_fileList.remove( m_fileList.key( ce ) );
    m_docWidget->removeTab( index );
    delete ce;

    if( m_fileList.isEmpty() )  // disable file actions
    {
        enableFileActs( false );
        enableDebugActs( false );
#ifndef HIDE_SOME_ACTIONS
        m_findRepDialog->hide();
        confFileAct->setVisible( false );
        confCompAct->setVisible( false );
#endif
    }

    int last = m_docWidget->count()-1;
    if( index > last ) index = last;
    m_docWidget->setCurrentIndex( index );

#ifndef HIDE_SOME_ACTIONS
    m_findRepDialog->setEditor( getCodeEditor() );
#endif
}

void EditorWidget::confEditor()
{
    if( !m_propDialog )
    {
        if( m_help == "" ) m_help = MainWindow::self()->getHelp( "editor" );

        m_propDialog = new PropDialog( this, m_help );
        m_propDialog->setComponent( this, false );
    }
    m_propDialog->show();
}

void EditorWidget::confFile()
{
    CodeEditor* ce = getCodeEditor();
    if( ce ) ce->fileProps();
}

void EditorWidget::confCompiler()
{
    CodeEditor* ce = getCodeEditor();
    if( !ce ) return;
    Compiler* c = ce->getCompiler();
    if( !c || c->compName() == "None" ) return;
    c->compilerProps();
}

void EditorWidget::addRecentFile( QString filePath )
{
    QSettings* settings = MainWindow::self()->settings();
    QStringList files = settings->value("recentFileList").toStringList();
    files.removeAll( filePath );
    files.prepend( filePath );
    while( files.size() > MaxRecentFiles ) files.removeLast();
    settings->setValue("recentFileList", files );
    updateRecentFileActions();
}

void EditorWidget::updateRecentFileActions()
{
    QSettings* settings = MainWindow::self()->settings();
    QStringList files = settings->value("recentFileList").toStringList();

    int numRecentFiles = qMin( files.size(), (int)MaxRecentFiles );

#ifndef HIDE_SOME_ACTIONS
    for( int i=0; i<numRecentFiles; i++ )
    {
        QString text = QString::number(i + 1)+" "+getFileName( files[i] );
        recentFileActs[i]->setText(text);
        recentFileActs[i]->setData( files[i] );
        recentFileActs[i]->setVisible( true );
    }
    for( int i=numRecentFiles; i<MaxRecentFiles; i++ ) recentFileActs[i]->setVisible(false);
#endif
}

void EditorWidget::readSettings()
{
    QSettings* settings = MainWindow::self()->settings();

    m_showSpaces = false;
    m_spaceTabs  = false;
    m_autoClose = 0;
    m_fontSize = 14;
    m_tabSize = 4;

    // Editor typeface = the bundled Fira Code, named by its REAL registered
    // family (Theme::monoFamily(), captured at startup). It MUST be the first
    // family: listing an unavailable face first makes the Qt-WASM matcher fall
    // back to the proportional app font, which drifts the hex viewer's columns.
    // StyleHint + fixed pitch are the last-resort guard.
    m_font.setFamilies({ Theme::monoFamily(), "monospace" });
    m_font.setStyleHint( QFont::Monospace );
    m_font.setFixedPitch( true );
    m_font.setWeight( QFont::Normal );
    m_font.setPixelSize( m_fontSize );

    if( settings->contains( "Editor_show_spaces" ) )
        setShowSpaces( settings->value( "Editor_show_spaces" ).toBool() );

    if( settings->contains( "Editor_tab_size" ) )
        setTabSize( settings->value( "Editor_tab_size" ).toInt() );
    else setTabSize( 4 );

    if( settings->contains( "Editor_font_size" ) )
        setFontSize( settings->value( "Editor_font_size" ).toInt() );

    bool spacesTab = false;
    if( settings->contains( "Editor_spaces_tabs" ) )
        spacesTab = settings->value( "Editor_spaces_tabs" ).toBool();

    if( settings->contains( "Editor_autoclose" ) )
        setAutoClose( settings->value( "Editor_autoclose" ).toInt() );

    setSpaceTabs( spacesTab );

    restoreGeometry( settings->value("geometry").toByteArray() );
    m_docWidget->restoreGeometry( settings->value("docWidget/geometry").toByteArray() );
    m_lastDir = settings->value("lastDir").toString();
}

void EditorWidget::writeSettings()
{
    QSettings* settings = MainWindow::self()->settings();
    settings->setValue( "geometry", saveGeometry() );
    settings->setValue( "docWidget/geometry", m_docWidget->saveGeometry() );
    settings->setValue( "lastDir", m_lastDir );
    settings->setValue( "Editor_autoclose", QString::number( m_autoClose ) );
}

void EditorWidget::findReplaceDialog()
{
#ifndef HIDE_SOME_ACTIONS
    CodeEditor* ce = getCodeEditor();

    m_findRepDialog->setEditor( ce );

    QString text =ce->textCursor().selectedText();
    if( text != "" ) m_findRepDialog->setTextToFind( text );

    m_findRepDialog->show();
#endif
}

void EditorWidget::enableFileActs( bool enable )
{
    saveAct->setEnabled( enable );
#ifndef HIDE_SOME_ACTIONS
    saveAsAct->setEnabled( enable );
    findQtAct->setEnabled( enable );
#endif
    cutAct->setEnabled( enable );
    copyAct->setEnabled( enable );
    pasteAct->setEnabled( enable );
    undoAct->setEnabled( enable );
    redoAct->setEnabled( enable );
}

bool EditorWidget::hasDebuggableMcu() const
{
    // A CODE-mode MCU has compilable source (.c/.cpp/.ino…); a HEX-mode MCU
    // only carries an uploaded firmware dump with nothing to step through.
    // Prefer the live Mcu's mode; fall back to the editor's cached flag.
    for( auto it = m_mcuMap.constBegin(); it != m_mcuMap.constEnd(); ++it )
    {
        Mcu* mcu = Circuit::self() ? Circuit::self()->mcuByUid( it.key() ) : nullptr;
        const bool hex = mcu ? mcu->hexMode() : it.value().hexMode;
        if( !hex ) return true;
    }
    return false;
}

void EditorWidget::enableDebugActs( bool enable )
{
    // Debugging needs an MCU AND actual source to step through: enabled only
    // when at least one MCU is in CODE mode (not HEX-only firmware).
    bool canDebug = enable && !m_mcuMap.isEmpty() && hasDebuggableMcu();

    debugAct->setEnabled( canDebug );
    runAct->setEnabled( canDebug );
    stepAct->setEnabled( canDebug );
    stepOverAct->setEnabled( canDebug );
    stepOutAct->setEnabled( canDebug );
    pauseAct->setEnabled( canDebug );
    resetAct->setEnabled( canDebug );
    stopAct->setEnabled( canDebug );
#ifndef HIDE_SOME_ACTIONS
    compileAct->setEnabled( enable );
    loadAct->setEnabled( canDebug );
#endif

    if( MainWindow::self() && MainWindow::self()->debugButton() )
        MainWindow::self()->debugButton()->setEnabled( canDebug );
}

void EditorWidget::setStepActs( bool s )
{
    runAct->setEnabled( s );
    stepAct->setEnabled( s );
    stepOverAct->setEnabled( s );
    stepOutAct->setEnabled( s );
    resetAct->setEnabled( s );
    pauseAct->setEnabled( !s );
}

void EditorWidget::createWidgets()
{
    // Explorer/Libraries sidebar removed: the editor tabs span the full width.
    QWidget* editorPaneContainer = new QWidget( this );
    editorPaneContainer->setObjectName("editorPaneContainer");
    QVBoxLayout* paneLayout = new QVBoxLayout( editorPaneContainer );
    paneLayout->setSpacing(0);
    paneLayout->setContentsMargins(0, 0, 0, 0);

    QVBoxLayout* vLayout = new QVBoxLayout( this );
    vLayout->setSpacing(0);
    vLayout->setContentsMargins(0, 0, 0, 0);
    vLayout->addWidget( editorPaneContainer );

    QHBoxLayout* hLayout = new QHBoxLayout();
    hLayout->setSpacing(8);
    hLayout->setContentsMargins(12, 2, 12, 2);

    // MCU selector: lists the MCUs present in the circuit. The selected entry
    // is the "main" MCU — its source files are the ones shown in the tabs and
    // the compile/upload target. Hidden until the circuit registers an MCU.
    m_mcuLabel = new QLabel( tr("MCU:"), this );
    m_mcuLabel->setVisible( false );
    m_mcuCombo = new QComboBox( this );
    m_mcuCombo->setObjectName("mcuCombo");
    m_mcuCombo->setMinimumWidth( 220 );
    m_mcuCombo->setVisible( false );
    m_mcuCombo->setToolTip( tr("Select the target MCU — its source files fill the editor tabs and are compiled/uploaded when you run") );
    hLayout->addWidget( m_mcuLabel, 0, Qt::AlignVCenter );
    hLayout->addWidget( m_mcuCombo, 0, Qt::AlignVCenter );
    hLayout->addWidget( m_debuggerToolBar, 0, Qt::AlignVCenter );
    hLayout->addStretch();

    // Compile toolbar (contains upload button) on the right side
    hLayout->addWidget( m_compileToolBar, 0, Qt::AlignVCenter );

    // HEX / Code toggle container
    m_toggleContainer = new QWidget( this );
    m_toggleContainer->setObjectName( "hexCodeToggleContainer" );
    m_toggleContainer->setVisible( false );
    QHBoxLayout* toggleLayout = new QHBoxLayout( m_toggleContainer );
    toggleLayout->setContentsMargins( 0, 0, 0, 0 );
    toggleLayout->setSpacing( 0 ); // Zero spacing for unified look

    m_hexBtn = new QPushButton( tr("HEX"), m_toggleContainer );
    m_hexBtn->setObjectName( "toggleHexBtn" );
    m_hexBtn->setCheckable( true );
    m_hexBtn->setAutoExclusive( true );
    m_hexBtn->setCursor( Qt::PointingHandCursor );
    m_hexBtn->setToolTip( tr("HEX mode — load user-supplied firmware (.hex); the source becomes read-only") );

    m_codeBtn = new QPushButton( tr("Code"), m_toggleContainer );
    m_codeBtn->setObjectName( "toggleCodeBtn" );
    m_codeBtn->setCheckable( true );
    m_codeBtn->setAutoExclusive( true );
    m_codeBtn->setChecked( true );
    m_codeBtn->setCursor( Qt::PointingHandCursor );
    m_codeBtn->setToolTip( tr("Code mode — edit and compile the sketch source") );

    toggleLayout->addWidget( m_hexBtn );
    toggleLayout->addWidget( m_codeBtn );

    // HEX → always open a file browser to upload a user .hex (never generated
    // from the sketch). Code → show the sketch. The highlight follows hexMode,
    // so Code stays the default until a hex is actually loaded.
    connect( m_hexBtn, &QPushButton::clicked,
             [this](){ showHexForCurrentMcu(); } );
    connect( m_codeBtn, &QPushButton::clicked,
             [this](){ setCurrentMcuMode( false ); } );

    hLayout->addWidget( m_toggleContainer, 0, Qt::AlignVCenter );

    connect( m_mcuCombo, SIGNAL(currentIndexChanged(int)),
             this,       SLOT(mcuComboChanged(int)), Qt::UniqueConnection );

    // Editor + find toolbars mount as the tab-widget's top-right corner widget
    // so they sit on the same row as the document tabs, aligned to the right.
    QWidget* tabCornerWidget = new QWidget( this );
    QHBoxLayout* cornerLayout = new QHBoxLayout( tabCornerWidget );
    cornerLayout->setSpacing(0);
    cornerLayout->setContentsMargins(0, 0, 0, 0);
    cornerLayout->addWidget( m_editorToolBar );
#ifndef HIDE_SOME_ACTIONS
    cornerLayout->addWidget( m_findToolBar );
#endif

    // double fs = MainWindow::self()->fontScale()*20;
    // QToolButton* closeEditorBtn = new QToolButton( this );
    // closeEditorBtn->setIcon( Theme::icon(":/remove.svg") );
    // closeEditorBtn->setIconSize( QSize( fs*0.9, fs*0.9 ) );
    // closeEditorBtn->setToolTip( tr("Close Editor") );
    // closeEditorBtn->setAutoRaise( true );
    // connect( closeEditorBtn, &QToolButton::clicked,
    //          [](){ MainWindow::self()->hideEditor(); } );
    // hLayout->addWidget( closeEditorBtn );

    // Wrap the MCU/toggle toolbar row in a widget so it can carry a soft bottom
    // divider that separates the top bar from the editor below (both themes).
    QWidget* topRow = new QWidget( this );
    topRow->setObjectName( "editorTopRow" );
    topRow->setLayout( hLayout );
    paneLayout->addWidget( topRow );

    QSplitter* splitter0 = new QSplitter( this );
    splitter0->setObjectName("splitter0");
    splitter0->setOrientation( Qt::Vertical );
    paneLayout->addWidget( splitter0 );

    m_docWidget = new QTabWidget( this );
    m_docWidget->setObjectName("docWidget");
    m_docWidget->setTabPosition( QTabWidget::North );
    m_docWidget->setTabsClosable ( false );   // per-tab ⋮ menu replaces the close X
    m_docWidget->setContextMenuPolicy( Qt::CustomContextMenu );
    m_docWidget->setCornerWidget( tabCornerWidget, Qt::TopRightCorner );

    double fontScale = MainWindow::self()->fontScale();
    QString fontSize = QString::number( int(10*fontScale) );
    m_docWidget->tabBar()->setStyleSheet("QTabBar { font-size:"+fontSize+"px; }");
    m_docWidget->setIconSize( QSize( 15, 15 ) );   // clearly-visible file-type glyphs on tabs
    m_docWidget->setMovable( true );

    splitter0->addWidget( m_docWidget );
    splitter0->addWidget( &m_outPane );
    // Commented out the original splitter sizes to increase the initial height of the compile output window from 100 to 150.
    // splitter0->setSizes( {500, 100} );
    splitter0->setSizes( {500, 150} );

    // VS Code-style status bar: status/badge (left), language (left) · Ln/Col · indent · encoding · theme.
    QFrame* statusBar = new QFrame( this );
    statusBar->setObjectName("editorStatusBar");
    QHBoxLayout* statusLayout = new QHBoxLayout( statusBar );
    statusLayout->setContentsMargins( 10, 2, 10, 2 );
    statusLayout->setSpacing( 16 );
    m_statusBadge = new QLabel( "Idle", statusBar );
    m_statusBadge->setObjectName( "statusBadge" );
    m_statusLang = new QLabel( "", statusBar );
    m_statusPos  = new QLabel( "Ln 1, Col 1", statusBar );
    m_statusTab  = new QLabel( "", statusBar );
    m_statusEnc  = new QLabel( "UTF-8", statusBar );
    m_statusTheme = new QLabel( "system (dark)", statusBar );
    m_statusTheme->setObjectName( "statusTheme" );

    statusLayout->addWidget( m_statusBadge );
    statusLayout->addWidget( m_statusLang );
    statusLayout->addStretch();
    statusLayout->addWidget( m_statusPos );
    statusLayout->addWidget( m_statusTab );
    statusLayout->addWidget( m_statusEnc );
    statusLayout->addWidget( m_statusTheme );
    paneLayout->addWidget( statusBar );

    connect( m_docWidget, SIGNAL( tabCloseRequested(int)),
             this,        SLOT(   closeTab(int)), Qt::UniqueConnection);

    connect( m_docWidget, SIGNAL(currentChanged(int)), this, SLOT(updateDoc(int)), Qt::UniqueConnection);

#ifndef HIDE_SOME_ACTIONS
    m_findRepDialog = new FindReplace( this );
    m_findRepDialog->setModal( false );
#endif
}

void EditorWidget::createActions()
{
#ifndef HIDE_SOME_ACTIONS
    confEditAct = new QAction(QIcon(":/blank.png"), tr("Editor Settings"), this);
    confEditAct->setStatusTip(tr("Editor Settings"));
    connect( confEditAct, SIGNAL(triggered()), this, SLOT(confEditor()), Qt::UniqueConnection);

    confFileAct = new QAction(QIcon(":/blank.png"), tr("File Settings"), this);
    confFileAct->setStatusTip(tr("Compiler Settings"));
    connect( confFileAct, SIGNAL(triggered()), this, SLOT(confFile()), Qt::UniqueConnection);
    confFileAct->setVisible( false );

    confCompAct = new QAction(QIcon(":/blank.png"), tr("Compiler Settings"), this);
    confCompAct->setStatusTip(tr("Compiler Settings"));
    connect( confCompAct, SIGNAL(triggered()), this, SLOT(confCompiler()), Qt::UniqueConnection);
    confCompAct->setVisible( false );

    for( int i=0; i<MaxRecentFiles; i++ )
    {
        recentFileActs[i] = new QAction( this );
        recentFileActs[i]->setVisible( false );
        connect( recentFileActs[i], SIGNAL( triggered() ),
                 this,              SLOT( openRecentFile() ), Qt::UniqueConnection);
    }
#endif

    newAct = new QAction(Theme::icon(":/new.svg"), tr("&New\tCtrl+N"), this);
    newAct->setStatusTip(tr("Create a new file"));
    connect( newAct, SIGNAL(triggered()), this, SLOT(newFile()), Qt::UniqueConnection);

    openAct = new QAction(Theme::icon(":/open.svg"), tr("&Open...\tCtrl+O"), this);
    openAct->setStatusTip(tr("Open an existing file"));
    connect(openAct, SIGNAL(triggered()), this, SLOT(open()), Qt::UniqueConnection);

    saveAct = new QAction(Theme::icon(":/save.svg"), tr("&Save\tCtrl+S"), this);
    saveAct->setStatusTip(tr("Save the document to disk"));
    saveAct->setEnabled(false);
    connect(saveAct, SIGNAL(triggered()), this, SLOT(save()), Qt::UniqueConnection);

#ifndef HIDE_SOME_ACTIONS
    saveAsAct = new QAction(Theme::icon(":/saveas.svg"),tr("Save &As...\tCtrl+Shift+S"), this);
    saveAsAct->setStatusTip(tr("Save the document under a new name"));
    saveAsAct->setEnabled(false);
    connect(saveAsAct, SIGNAL(triggered()), this, SLOT(saveAs()), Qt::UniqueConnection);
#endif

    cutAct = new QAction(Theme::icon(":/cut.svg"), tr("Cu&t\tCtrl+X"), this);
    cutAct->setStatusTip(tr("Cut the current selection's contents to the clipboard"));
    cutAct->setEnabled(false);
    connect(cutAct, SIGNAL(triggered()), this, SLOT(cut()), Qt::UniqueConnection);

    copyAct = new QAction(Theme::icon(":/copy.svg"), tr("&Copy\tCtrl+C"), this);
    copyAct->setStatusTip(tr("Copy the current selection's contents to the clipboard"));
    copyAct->setEnabled(false);
    connect(copyAct, SIGNAL(triggered()), this, SLOT(copy()), Qt::UniqueConnection);

    pasteAct = new QAction(Theme::icon(":/paste.svg"), tr("&Paste\tCtrl+V"), this);
    pasteAct->setStatusTip(tr("Paste the clipboard's contents into the current selection"));
    pasteAct->setEnabled(false);
    connect(pasteAct, SIGNAL(triggered()), this, SLOT(paste()), Qt::UniqueConnection);

    undoAct = new QAction(Theme::icon(":/undo.svg"), tr("Undo\tCtrl+Z"), this);
    undoAct->setStatusTip(tr("Undo the last action"));
    undoAct->setEnabled(false);
    connect(undoAct, SIGNAL(triggered()), this, SLOT(undo()), Qt::UniqueConnection);

    redoAct = new QAction(Theme::icon(":/redo.svg"), tr("Redo\tCtrl+Shift+Z"), this);
    redoAct->setStatusTip(tr("Redo the last action"));
    redoAct->setEnabled(false);
    connect(redoAct, SIGNAL(triggered()), this, SLOT(redo()));

    runAct =  new QAction(Theme::icon(":/runtobk.svg"),tr("Run To Breakpoint"), this);
    runAct->setStatusTip(tr("Run to next breakpoint"));
    runAct->setToolTip(tr("Run To Breakpoint"));
    runAct->setEnabled(false);
    connect(runAct, SIGNAL(triggered()), this, SLOT(run()), Qt::UniqueConnection);

    stepOverAct = new QAction(Theme::icon(":/stepover.svg"),tr("StepOver"), this);
    stepOverAct->setStatusTip(tr("Step Over"));
    stepOverAct->setToolTip(tr("Step Over"));
    stepOverAct->setEnabled(false);
    stepOverAct->setVisible(true);
    connect( stepOverAct, SIGNAL(triggered()), this, SLOT(stepOver()), Qt::UniqueConnection );

    stepAct = new QAction(Theme::icon(":/step.svg"),tr("Step"), this);
    stepAct->setStatusTip(tr("Step debugger"));
    stepAct->setToolTip(tr("Step In"));
    stepAct->setEnabled(false);
    connect( stepAct, SIGNAL(triggered()), this, SLOT(step()), Qt::UniqueConnection );

    // Step Out: run until the current function returns (escape deep/library
    // code in one click).
    stepOutAct = new QAction(Theme::icon(":/stepout.svg"),tr("StepOut"), this);
    stepOutAct->setStatusTip(tr("Step Out (run until the current function returns)"));
    stepOutAct->setToolTip(tr("Step Out"));
    stepOutAct->setEnabled(false);
    stepOutAct->setVisible(false);
    connect( stepOutAct, SIGNAL(triggered()), this, SLOT(stepOut()), Qt::UniqueConnection );

    pauseAct = new QAction(Theme::icon(":/pause.svg"),tr("Pause"), this);
    pauseAct->setStatusTip(tr("Pause debugger"));
    pauseAct->setToolTip(tr("Pause"));
    pauseAct->setEnabled(false);
    connect( pauseAct, SIGNAL(triggered()), this, SLOT(pause()), Qt::UniqueConnection );

    resetAct = new QAction(Theme::icon(":/reset.svg"),tr("Reset"), this);
    resetAct->setStatusTip(tr("Reset debugger"));
    resetAct->setToolTip(tr("Reset"));
    resetAct->setEnabled(false);
    connect( resetAct, SIGNAL(triggered()), this, SLOT(reset()), Qt::UniqueConnection );

    stopAct = new QAction(Theme::icon(":/stop.svg"),tr("Stop Debugger"), this);
    stopAct->setStatusTip(tr("Stop debugger"));
    stopAct->setToolTip(tr("Stop Debugger"));
    stopAct->setEnabled(false);
    connect( stopAct, SIGNAL(triggered()), this, SLOT(stop()), Qt::UniqueConnection );

#ifndef HIDE_SOME_ACTIONS
    compileAct = new QAction(Theme::icon(":/verify.svg"),tr("Compile"), this);
    compileAct->setStatusTip(tr("Compile Source"));
    compileAct->setToolTip(tr("Compile"));
    compileAct->setEnabled(false);
    connect( compileAct, SIGNAL(triggered()), this, SLOT(compile()), Qt::UniqueConnection );

    loadAct = new QAction(Theme::icon(":/upload.svg"),tr("UpLoad"), this);
    loadAct->setStatusTip(tr("Load Firmware"));
    loadAct->setToolTip(tr("Upload Firmware"));
    loadAct->setEnabled(false);
    connect( loadAct, SIGNAL(triggered()), this, SLOT(upload()), Qt::UniqueConnection );
#endif
#ifndef HIDE_SOME_ACTIONS
    findQtAct = new QAction(Theme::icon(":/find.svg"),tr("Find Replace"), this);
    findQtAct->setStatusTip(tr("Find Replace"));
    findQtAct->setToolTip(tr("Find Replace"));
    findQtAct->setEnabled(false);
    connect(findQtAct, SIGNAL(triggered()), this, SLOT(findReplaceDialog()), Qt::UniqueConnection);
#endif

    debugAct =  new QAction(Theme::icon(":/debug.svg"),tr("Debug"), this);
    debugAct->setStatusTip(tr("Start Debugger"));
    debugAct->setToolTip(tr("Start Debugger"));
    debugAct->setEnabled(false);
    connect(debugAct, SIGNAL(triggered()), this, SLOT(debug()), Qt::UniqueConnection);
}

void EditorWidget::createToolBars()
{
    double fs = MainWindow::self()->fontScale()*22;

    m_editorToolBar = new QToolBar( this );
    m_editorToolBar->setObjectName("editorTopBar");
    m_editorToolBar->setIconSize( QSize( fs, fs ) );
    m_editorToolBar->addSeparator(); // visual divider against the MCU combo on the left
#ifndef HIDE_SOME_ACTIONS
    m_settingsMenu.addAction( confEditAct );
    m_settingsMenu.addAction( confFileAct );
    m_settingsMenu.addAction( confCompAct );

    QToolButton* settingsButton = new QToolButton( this );
    settingsButton->setToolTip( tr("Settings") );
    settingsButton->setMenu( &m_settingsMenu );
    settingsButton->setIcon( Theme::icon(":/config.svg") );
    settingsButton->setPopupMode( QToolButton::InstantPopup );

    m_editorToolBar->addWidget( settingsButton );
    QWidget* spacer = new QWidget();
    spacer->setFixedWidth( 15 );
    m_editorToolBar->addWidget( spacer );
    m_editorToolBar->addSeparator();//..........................

    for( int i=0; i<MaxRecentFiles; i++ ) m_fileMenu.addAction( recentFileActs[i] );
    QToolButton* fileButton = new QToolButton( this );
    fileButton->setToolTip( tr("Last Files") );
    fileButton->setMenu( &m_fileMenu );
    fileButton->setIcon( Theme::icon(":/lastfiles.svg") );
    fileButton->setPopupMode( QToolButton::InstantPopup );

    m_editorToolBar->addWidget( fileButton );

    m_findToolBar = new QToolBar( this );
    m_findToolBar->setObjectName("editorTopBar");
    m_findToolBar->setIconSize( QSize( fs, fs ) );
    m_findToolBar->addAction(findQtAct);
    m_findToolBar->addSeparator();
#endif
    // The end-of-tab-row button is a "+" (New / Open File) with file-type icons.
    m_moreMenu.addAction( newAct );    // :/new.svg  — New File
    m_moreMenu.addAction( openAct );   // :/open.svg — Open File

    m_moreButton = new QToolButton( this );
    m_moreButton->setObjectName( "addFileBtn" );
    m_moreButton->setToolTip( tr("New / Open File") );
    m_moreButton->setMenu( &m_moreMenu );
    m_moreButton->setIcon( Theme::icon(":/add.svg") );
    m_moreButton->setPopupMode( QToolButton::InstantPopup );
    m_moreButton->setCursor( Qt::PointingHandCursor );
    // Commented out to remove the hover/pressed background color on the 3-dot actions button.
    // m_moreButton->setStyleSheet( "QToolButton { background: transparent; border: none; border-radius: 6px; }"
    //                              "QToolButton:hover, QToolButton:pressed { background-color: rgba(128, 128, 128, 0.5); }" );
    // Commented out because we no longer want the event filter to intercept mouse enter/hover events
    // to trigger the menu popup; it should open only when the button is clicked.
    // m_moreButton->installEventFilter( this );

    m_editorToolBar->addWidget( m_moreButton );

    addAction(newAct);
    addAction(openAct);
    addAction(saveAct);
#ifndef HIDE_SOME_ACTIONS
    addAction(saveAsAct);
#endif

    m_compileToolBar = new QToolBar( this );
    m_compileToolBar->setObjectName("editorTopBar");
    m_compileToolBar->setIconSize( QSize( fs, fs ) );
#ifndef HIDE_SOME_ACTIONS
    m_compileToolBar->addAction(compileAct);
    m_compileToolBar->addAction(loadAct);
#endif
    // m_compileToolBar->addSeparator();
    // Commented out to prevent displaying the debug button in the editor toolbar,
    // as debugging is initiated from the main toolbar instead.
    // m_compileToolBar->addAction(debugAct);

    m_debuggerToolBar = new QToolBar( this );
    m_debuggerToolBar->setObjectName("editorTopBar");
    m_debuggerToolBar->setIconSize( QSize( fs, fs ) );
    m_debuggerToolBar->addAction(stepOverAct);
    m_debuggerToolBar->addAction(stepAct);
    m_debuggerToolBar->addAction(stepOutAct);
    m_debuggerToolBar->addAction(runAct);
    m_debuggerToolBar->addAction(pauseAct);
    m_debuggerToolBar->addAction(resetAct);
    m_debuggerToolBar->addSeparator();
    m_debuggerToolBar->addAction(stopAct);
    m_debuggerToolBar->setVisible( false );
}

#include  "moc_editorwidget.cpp"
