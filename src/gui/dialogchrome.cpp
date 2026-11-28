/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDialog>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QFrame>
#include <QMouseEvent>
#include <QEvent>
#include <QHoverEvent>
#include <QChildEvent>
#include <QAbstractButton>

#include "dialogchrome.h"
#include "theme.h"

// Unified event filter to handle both dragging (via header/title) and resizing
// (via 8px outer edges and corners) on frameless dialogs.
class WindowResizeFilter : public QObject
{
    public:
        enum Edge {
            None = 0,
            Left = 1,
            Right = 2,
            Top = 4,
            Bottom = 8
        };

        WindowResizeFilter( QDialog* dlg )
            : QObject( dlg ), m_dlg( dlg )
        {
            m_border = 8;
            m_resizing = false;
            m_dragging = false;
            m_edge = None;

            m_dlg->setMouseTracking( true );
            m_dlg->setAttribute( Qt::WA_Hover, true );

            installRecursive( m_dlg );
        }

    protected:
        void installRecursive( QWidget* w )
        {
            if( !w ) return;
            w->installEventFilter( this );
            w->setMouseTracking( true );
            w->setAttribute( Qt::WA_Hover, true );
            for( QObject* child : w->children() )
            {
                QWidget* cw = qobject_cast<QWidget*>( child );
                if( cw ) installRecursive( cw );
            }
        }

        bool eventFilter( QObject* o, QEvent* e ) override
        {
            if( e->type() == QEvent::ChildAdded )
            {
                QChildEvent* ce = static_cast<QChildEvent*>( e );
                QWidget* cw = qobject_cast<QWidget*>( ce->child() );
                if( cw ) installRecursive( cw );
            }

            if( e->type() == QEvent::MouseMove )
            {
                QMouseEvent* me = static_cast<QMouseEvent*>( e );
                QPoint globalPos = me->globalPosition().toPoint();
                QPoint posInDialog = m_dlg->mapFromGlobal( globalPos );

                if( m_resizing )
                {
                    handleResize( globalPos );
                    me->accept();
                    return true;
                }
                else if( m_dragging )
                {
                    handleDrag( globalPos );
                    me->accept();
                    return true;
                }
                else
                {
                    Edge edge = getEdge( posInDialog );
                    updateCursor( o, edge );
                }
            }
            else if( e->type() == QEvent::MouseButtonPress )
            {
                QMouseEvent* me = static_cast<QMouseEvent*>( e );
                if( me->button() == Qt::LeftButton )
                {
                    QPoint globalPos = me->globalPosition().toPoint();
                    QPoint posInDialog = m_dlg->mapFromGlobal( globalPos );
                    Edge edge = getEdge( posInDialog );

                    if( edge != None )
                    {
                        m_resizing = true;
                        m_edge = edge;
                        m_pressPos = globalPos;
                        m_initialGeom = m_dlg->geometry();

                        m_dlg->setProperty( "userResized", true );
                        m_dlg->setMinimumSize( 200, 100 );
                        m_dlg->setMaximumSize( QWIDGETSIZE_MAX, QWIDGETSIZE_MAX );

                        me->accept();
                        return true;
                    }
                    else
                    {
                        QWidget* w = qobject_cast<QWidget*>( o );
                        bool isHeader = false;
                        bool isInteractive = false;
                        while( w && w != m_dlg )
                        {
                            if( qobject_cast<QAbstractButton*>( w ) )
                            {
                                isInteractive = true;
                            }
                            if( w->objectName() == "dialogHeader" )
                            {
                                isHeader = true;
                                break;
                            }
                            w = w->parentWidget();
                        }

                        if( isHeader && !isInteractive )
                        {
                            m_dragging = true;
                            m_dragPos = globalPos - m_dlg->frameGeometry().topLeft();
                            me->accept();
                            return true;
                        }
                    }
                }
            }
            else if( e->type() == QEvent::MouseButtonRelease )
            {
                if( m_resizing || m_dragging )
                {
                    m_resizing = false;
                    m_dragging = false;
                    m_edge = None;

                    QWidget* w = qobject_cast<QWidget*>( o );
                    if( w && w->property("hasResizeCursor").toBool() )
                    {
                        w->unsetCursor();
                        w->setProperty( "hasResizeCursor", QVariant() );
                    }
                    return true;
                }
            }
            else if( e->type() == QEvent::HoverMove )
            {
                QHoverEvent* he = static_cast<QHoverEvent*>( e );
                QWidget* w = qobject_cast<QWidget*>( o );
                if( w )
                {
                    QPoint globalPos = w->mapToGlobal( he->position().toPoint() );
                    QPoint posInDialog = m_dlg->mapFromGlobal( globalPos );
                    Edge edge = getEdge( posInDialog );
                    updateCursor( o, edge );
                }
            }
            else if( e->type() == QEvent::HoverLeave )
            {
                QWidget* w = qobject_cast<QWidget*>( o );
                if( w && w->property("hasResizeCursor").toBool() )
                {
                    w->unsetCursor();
                    w->setProperty( "hasResizeCursor", QVariant() );
                }
            }

            return QObject::eventFilter( o, e );
        }

    private:
        Edge getEdge( const QPoint& p )
        {
            int x = p.x();
            int y = p.y();
            int w = m_dlg->width();
            int h = m_dlg->height();

            int edge = None;

            if( x >= 0 && x < m_border )      edge |= Left;
            if( x >= w - m_border && x < w )  edge |= Right;
            if( y >= 0 && y < m_border )      edge |= Top;
            if( y >= h - m_border && y < h )  edge |= Bottom;

            return (Edge)edge;
        }

        void updateCursor( QObject* o, Edge edge )
        {
            QWidget* w = qobject_cast<QWidget*>( o );
            if( !w ) return;

            Qt::CursorShape target;
            if( (edge & Left && edge & Top) || (edge & Right && edge & Bottom) )
                target = Qt::SizeFDiagCursor;
            else if( (edge & Right && edge & Top) || (edge & Left && edge & Bottom) )
                target = Qt::SizeBDiagCursor;
            else if( edge & Left || edge & Right )
                target = Qt::SizeHorCursor;
            else if( edge & Top || edge & Bottom )
                target = Qt::SizeVerCursor;
            else
                target = Qt::ArrowCursor;

            if( target != Qt::ArrowCursor )
            {
                if( w->cursor().shape() != target )
                {
                    w->setCursor( target );
                    w->setProperty( "hasResizeCursor", true );
                }
            }
            else
            {
                if( w->property("hasResizeCursor").toBool() )
                {
                    w->unsetCursor();
                    w->setProperty( "hasResizeCursor", QVariant() );
                }
            }
        }

        void handleResize( const QPoint& globalPos )
        {
            QPoint delta = globalPos - m_pressPos;
            QRect newGeom = m_initialGeom;

            QSize minSize = m_dlg->minimumSize();
            if( minSize.width() < 200 ) minSize.setWidth( 200 );
            if( minSize.height() < 100 ) minSize.setHeight( 100 );

            if( m_edge & Left )
            {
                int newW = m_initialGeom.width() - delta.x();
                if( newW < minSize.width() ) newW = minSize.width();
                newGeom.setLeft( m_initialGeom.right() - newW );
            }
            if( m_edge & Right )
            {
                int newW = m_initialGeom.width() + delta.x();
                if( newW < minSize.width() ) newW = minSize.width();
                newGeom.setWidth( newW );
            }
            if( m_edge & Top )
            {
                int newH = m_initialGeom.height() - delta.y();
                if( newH < minSize.height() ) newH = minSize.height();
                newGeom.setTop( m_initialGeom.bottom() - newH );
            }
            if( m_edge & Bottom )
            {
                int newH = m_initialGeom.height() + delta.y();
                if( newH < minSize.height() ) newH = minSize.height();
                newGeom.setHeight( newH );
            }

            m_dlg->setGeometry( newGeom );
        }

        void handleDrag( const QPoint& globalPos )
        {
            m_dlg->move( globalPos - m_dragPos );
        }

        QDialog* m_dlg;
        int      m_border;
        bool     m_resizing;
        bool     m_dragging;
        Edge     m_edge;
        QPoint   m_pressPos;
        QPoint   m_dragPos;
        QRect    m_initialGeom;
};

/* Commented out because dragging and resizing are now handled globally
   by WindowResizeFilter.
// Drags the dialog when the header band is dragged (frameless windows have no
// native title bar to grab). Installed as an event filter on the header.
class HeaderDrag : public QObject
{
    public:
        HeaderDrag( QDialog* dlg, QWidget* header )
            : QObject( header ), m_dlg( dlg ) { header->installEventFilter( this ); }

    protected:
        bool eventFilter( QObject* o, QEvent* e ) override
        {
            if( e->type() == QEvent::MouseButtonPress ){
                QMouseEvent* me = static_cast<QMouseEvent*>(e);
                if( me->button() == Qt::LeftButton ){
                    m_drag = true;
                    m_pos = me->globalPosition().toPoint() - m_dlg->frameGeometry().topLeft();
                }
            }
            else if( e->type() == QEvent::MouseMove ){
                QMouseEvent* me = static_cast<QMouseEvent*>(e);
                if( m_drag && (me->buttons() & Qt::LeftButton) ){
                    m_dlg->move( me->globalPosition().toPoint() - m_pos );
                }
            }
            else if( e->type() == QEvent::MouseButtonRelease ) m_drag = false;

            return QObject::eventFilter( o, e );
        }

    private:
        QDialog* m_dlg;
        bool     m_drag = false;
        QPoint   m_pos;
};
*/

// Keeps the header title label in sync with the dialog's windowTitle (which
// many dialogs set after construction). Installed as a filter on the dialog.
class TitleSync : public QObject
{
    public:
        TitleSync( QDialog* dlg, QLabel* label )
            : QObject( label ), m_dlg( dlg ), m_label( label )
        { dlg->installEventFilter( this ); }
    protected:
        bool eventFilter( QObject* o, QEvent* e ) override
        {
            if( e->type() == QEvent::WindowTitleChange )
                m_label->setText( m_dlg->windowTitle() );
            return QObject::eventFilter( o, e );
        }
    private:
        QDialog* m_dlg;
        QLabel*  m_label;
};

static QFrame* makeHeader( QDialog* dlg, const QString& title )
{
    QFrame* header = new QFrame( dlg );
    header->setObjectName("dialogHeader");

    QHBoxLayout* h = new QHBoxLayout( header );
    h->setContentsMargins( 14, 8, 8, 8 );
    h->setSpacing( 8 );

    QLabel* t = new QLabel( title, header );
    t->setObjectName("dialogTitle");
    new TitleSync( dlg, t );

    QToolButton* close = new QToolButton( header );
    close->setObjectName("dialogIconBtn");
    close->setIcon( Theme::icon(":/close.svg") );
    close->setIconSize( QSize(16,16) );
    close->setCursor( Qt::PointingHandCursor );
    close->setAutoRaise( true );
    QObject::connect( close, &QToolButton::clicked, dlg, &QDialog::close );

    h->addWidget( t );
    h->addStretch();
    h->addWidget( close );

    /* Commented out because dragging and resizing are now handled globally
       by WindowResizeFilter (instantiated in DialogChrome::apply).
    new HeaderDrag( dlg, header );
    */
    return header;
}

void DialogChrome::apply( QDialog* dlg, const QString& title )
{
    if( !dlg || dlg->property("ewChrome").toBool() ) return;
    dlg->setProperty( "ewChrome", true );

    dlg->setWindowFlags( Qt::Tool | Qt::FramelessWindowHint );

    const QString t = title.isEmpty() ? dlg->windowTitle() : title;
    QFrame* header = makeHeader( dlg, t );

    // setMenuBar() spans the header full-width at the very top of ANY layout
    // type (vbox/hbox/grid), above the content margins — exactly a title bar.
    if( dlg->layout() ) dlg->layout()->setMenuBar( header );

    makeResizable( dlg );
}

void DialogChrome::makeResizable( QDialog* dlg )
{
    if( !dlg ) return;
    new WindowResizeFilter( dlg );
}

QMessageBox::StandardButton DialogChrome::messageBox( QWidget* parent,
             const QString& title, const QString& text,
             QMessageBox::StandardButtons buttons,
             QMessageBox::StandardButton defaultButton )
{
    QDialog dlg( parent );
    dlg.setWindowFlags( Qt::Dialog | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint );
    dlg.setWindowTitle( title );

    QVBoxLayout* root = new QVBoxLayout( &dlg );
    root->setContentsMargins( 0, 0, 0, 0 );
    root->setSpacing( 0 );
    root->setMenuBar( makeHeader( &dlg, title ) );

    QWidget* body = new QWidget( &dlg );
    QHBoxLayout* bl = new QHBoxLayout( body );
    bl->setContentsMargins( 18, 16, 18, 14 );
    QLabel* msg = new QLabel( text, body );
    msg->setWordWrap( true );
    msg->setMinimumWidth( 280 );
    bl->addWidget( msg, 1 );
    root->addWidget( body );

    QFrame* footer = new QFrame( &dlg );
    footer->setObjectName("dialogFooter");
    QHBoxLayout* fl = new QHBoxLayout( footer );
    fl->setContentsMargins( 14, 10, 14, 10 );
    fl->setSpacing( 8 );
    fl->addStretch();

    QMessageBox::StandardButton result =
        ( defaultButton != QMessageBox::NoButton ) ? defaultButton
      : ( buttons & QMessageBox::Cancel )          ? QMessageBox::Cancel
                                                   : QMessageBox::NoButton;

    struct Btn { QMessageBox::StandardButton b; const char* txt; };
    const Btn order[] = {
        { QMessageBox::Save,    QT_TR_NOOP("Save")    },
        { QMessageBox::Open,    QT_TR_NOOP("Open")    },
        { QMessageBox::Yes,     QT_TR_NOOP("Yes")     },
        { QMessageBox::Ok,      QT_TR_NOOP("OK")      },
        { QMessageBox::Discard, QT_TR_NOOP("Discard") },
        { QMessageBox::No,      QT_TR_NOOP("No")      },
        { QMessageBox::Cancel,  QT_TR_NOOP("Cancel")  },
    };
    for( const Btn& item : order )
    {
        if( !(buttons & item.b) ) continue;
        QPushButton* pb = new QPushButton( QObject::tr(item.txt), footer );
        if( item.b == defaultButton ) pb->setDefault( true );
        QObject::connect( pb, &QPushButton::clicked, &dlg,
                          [&dlg, &result, b=item.b](){ result = b; dlg.accept(); } );
        fl->addWidget( pb );
    }
    root->addWidget( footer );

    dlg.exec();
    return result;
}
