/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <math.h>

#include <QApplication>
#include <QPainter>

#include "pin.h"
#include "bus.h"
#include "node.h"
#include "lachannel.h"
#include "connector.h"
#include "connectorline.h"
#include "circuit.h"
#include "simulator.h"
#include "utils.h"

PinTip::PinTip()
      : QGraphicsItem( nullptr )
{
    setZValue( 5000 );    // Above Connectors, Nodes, Probes and Labels
    setAcceptedMouseButtons( Qt::NoButton );
    setFlag( QGraphicsItem::ItemIsSelectable, false );
    setFlag( QGraphicsItem::ItemIsMovable, false );
}

void PinTip::setTip( QRectF rect, QString text, QFont font )
{
    prepareGeometryChange();
    m_rect = rect;
    m_text = text;
    m_font = font;
    update();
}

void PinTip::paint( QPainter* p, const QStyleOptionGraphicsItem*, QWidget* )
{
    if( m_rect.isEmpty() ) return;

    p->setRenderHint( QPainter::Antialiasing, true );
    p->setOpacity( 1 );

    p->setPen( QPen( QColor( 20, 195, 220, 235 ), 0.5 ) );
    p->setBrush( QColor( 18, 26, 30, 235 ) );
    p->drawRoundedRect( m_rect, 2, 2 );

    p->setFont( m_font );
    p->setPen( QColor( 240, 248, 250 ) );
    p->drawText( m_rect, Qt::AlignCenter, m_text );
}

Pin::Pin( int angle, const QPoint pos, QString id, int index, Component* parent, int length )
   : QGraphicsItem( parent )
   , ePin( id, index )
   , m_label( parent )
{
    m_area = QRect(-3, -3, 11, 6);

    m_component = parent;
    m_pinState = undef_state;
    m_lastPinState = undef_state;
    m_pinType  = pinNormal;

    m_blocked = false;
    m_isBus   = false;
    m_unused  = false;
    m_animate = false;
    m_warning = false;
    m_isHovered = false;
    
    m_dataCannel = nullptr;
    my_connector = nullptr;
    m_conPin     = nullptr;
    m_angle      = angle;
    m_space = 0;
    m_Hflip = 1;
    m_Vflip = 1;
    m_overScore = -1;
    m_circuitPin = this;
    m_tipItem = nullptr;

    m_color[undef_state] = Qt::black;
    m_color[driven_low ] = QColor( 100, 100, 250 );
    m_color[open_low   ] = QColor( 0, 0, 180 );;
    m_color[open_high  ] = QColor( 60, 120, 60 );
    m_color[out_low    ] = QColor( 0, 0, 180 );
    m_color[out_high   ] = QColor( 180, 0, 0 );
    m_color[input_low  ] = QColor( 100, 100, 250 );
    m_color[input_high ] = QColor( 250, 120, 0 );

    QFont font;
    font.setFamily("Roboto");
    font.setPixelSize(7);
    font.setStretch( 100 );
    font.setLetterSpacing( QFont::PercentageSpacing, 100 );
#ifndef Q_OS_UNIX
    font.setLetterSpacing( QFont::PercentageSpacing, 87 );
    //font.setStretch( 99 );
#endif
    m_label.setFont( font );
    m_label.setText("");
    m_label.setBrush( QColor( 255, 255, 255 ) );

    /// setObjectName( id );
    setConnector( NULL );
    setPos( pos );
    setRotation( 180-angle );
    Pin::setLength( length );
    setCursor( Qt::CrossCursor );
    setFlag( QGraphicsItem::ItemStacksBehindParent, true );
    setFlag( QGraphicsItem::ItemIsSelectable, false );
    setAcceptHoverEvents( true );

    Circuit::self()->addPin( this, id );

    m_component->addSignalPin( this );
}
Pin::~Pin()
{
    hideLabelTip();
    Circuit::self()->remPin( m_id );
}

void Pin::hoverEnterEvent( QGraphicsSceneHoverEvent* event )
{
    m_isHovered = true;
    showLabelTip();
    update();
    QGraphicsItem::hoverEnterEvent( event );
}

void Pin::hoverLeaveEvent( QGraphicsSceneHoverEvent* event )
{
    m_isHovered = false;
    hideLabelTip();
    update();
    QGraphicsItem::hoverLeaveEvent( event );
}

QFont Pin::tipFont()
{
    QFont font = m_label.font();
    font.setPixelSize( 8 );
    return font;
}

void Pin::setTipText( QString text )
{
    m_tipName = text.simplified();
    if( m_isHovered ) showLabelTip();
}

void Pin::updateLabelTip()   // Text and size of the label shown while hovering the Pin
{
    m_tipText = m_labelText.isEmpty() ? m_tipName : m_labelText;
    if( m_tipText.startsWith("!") ) m_tipText.remove( 0, 1 );
    m_tipText = m_tipText.simplified();

    if( m_tipText.isEmpty() ){ m_tipRect = QRectF(); return; }

    QFontMetrics fm( tipFont() );
    double w = fm.horizontalAdvance( m_tipText )+6;
    double h = fm.height()+2;
    m_tipRect = QRectF( -w/2, -h/2, w, h );
}

void Pin::showLabelTip()
{
    updateLabelTip();
    if( m_tipRect.isEmpty() || !isVisible() || !scene() ){ hideLabelTip(); return; }

    if( !m_tipItem )
    {
        m_tipItem = new PinTip();
        scene()->addItem( m_tipItem );
    }
    m_tipItem->setTip( m_tipRect, m_tipText, tipFont() );

    /// The tip is a top level Scene item, so it is always upright even if the
    /// Pin/Component is rotated or mirrored. Place it in Scene coordinates,
    /// just outside the free end of the Pin.
    QTransform st = sceneTransform();
    QPointF center = st.map( QPointF( 0, 0 ) );          // Pin connection point
    QPointF out = st.map( QPointF(-1, 0 ) ) - center;    // Pin body goes to +x, free end is -x
    double len = sqrt( out.x()*out.x() + out.y()*out.y() );
    if( len < 1e-6 ){ hideLabelTip(); return; }
    out /= len;                                          // Outward unit vector

    // Half size of the tip along the outward direction
    double extent = fabs( out.x() )*m_tipRect.width()/2 + fabs( out.y() )*m_tipRect.height()/2;
    m_tipItem->setPos( center + out*(m_tipSpace+extent) );
}

void Pin::hideLabelTip()
{
    if( !m_tipItem ) return;

    if( m_tipItem->scene() ) m_tipItem->scene()->removeItem( m_tipItem );
    delete m_tipItem;
    m_tipItem = nullptr;
}

void Pin::connectorRemoved()
{
    setConnector( NULL );
    if( !Circuit::self()->undoRedo() ) m_component->pinMessage( 1 ); // Used by node to remove
}

void Pin::setUnused( bool unused )
{
    m_unused = unused;
    if( unused )
    {
        setCursor( Qt::ArrowCursor );
        m_label.setBrush( QColor( 180, 184, 190 ) ); // Light gray label text for NC / non-connecting pins
    }
    else
    {
        setCursor( Qt::CrossCursor );
        m_label.setBrush( QColor( 255, 255, 255 ) );
    }
    update();
}


void Pin::registerPinsW( eNode* enode, int n )     // Called by component, calls conPin
{
    if( m_blocked ) return;
    m_blocked = true;

    if( !m_isBus ) ePin::setEnode( enode );
    if( m_conPin ) m_conPin->registerEnode( enode, n ); // Call pin at other side of Connector

    m_blocked = false;
}

void Pin::registerEnode( eNode* enode, int n )     // Called by m_conPin
{
    if( m_blocked ) return;
    m_blocked = true;

    if( !m_isBus )
    {
        ePin::setEnode( enode );
        n = m_index;
    }
    m_component->registerEnode( enode, n );
    if( m_dataCannel ) m_dataCannel->registerEnode( enode, n );

    m_blocked = false;
}

void  Pin::setConnector( Connector* connector )
{
    my_connector = connector;
    m_warning = false;

    if( my_connector )
    {
        setCursor( Qt::ArrowCursor );
        if( m_isBus ) my_connector->setIsBus( true );
    }else{
        m_conPin = NULL;
        setCursor( Qt::CrossCursor );
    }
}

void Pin::removeConnector()
{
    if( my_connector ) Circuit::self()->removeConnector( my_connector );
    setConnector( NULL );
}

Pin* Pin::connectPin( bool connect )      // Auto-Connect
{
    Pin* _pin = NULL;
    QList<QGraphicsItem*> list = this->collidingItems();
    while( !list.isEmpty() )
    {
        QGraphicsItem* it = list.takeLast();
        if( it->type() == 65536+3 )          // Pin found
        {
            Pin* pin =  qgraphicsitem_cast<Pin*>( it );

            if( pin->parentItem() == this->parentItem() ) continue;
            if( fabs(scenePos().x()-pin->scenePos().x()) > 3 ) continue;
            if( fabs(scenePos().y()-pin->scenePos().y()) > 3 ) continue;
            if( m_isBus != pin->isBus() ) continue; // Only connect Bus to Bus
            if( pin->connector() ) continue;
            if( pin->unused() ) continue;
            if( !connect && pin->pinType() < pinSocket
              && pin->isVisible() && !pin->isObscuredBy( m_component ) ) _pin = pin;
            if( connect )
            {
                Circuit::self()->newconnector( this, true );
                Circuit::self()->closeconnector( pin, true );
            }
            break;
        }
        else if( connect && (it->type() == UserType+2) ) // ConnectorLine
        {
            ConnectorLine* line =  qgraphicsitem_cast<ConnectorLine*>( it );
            if( m_isBus != line->connector()->isBus() ) continue;
            Circuit::self()->newconnector( this );
            line->connectToWire( QPoint( scenePos().x(), scenePos().y()) );
            break;
        }
    }
    return _pin;
}

void Pin::isMoved()
{
    if( my_connector ) my_connector->updateConRoute( this, scenePos() );
    else if( this->isVisible() && !my_connector )
    {                                       // Auto-Connect
        if( !Circuit::self()->isBusy()
         && (QApplication::queryKeyboardModifiers() == Qt::ShiftModifier) )
            connectPin( true );
    }
    if( m_isHovered ) showLabelTip(); // Keep the floating label next to the Pin
    setLabelPos();
}

void Pin::flip( int h, int v )
{
    m_Hflip = h;
    m_Vflip = v;
    setLabelPos();
}

void Pin::mousePressEvent( QGraphicsSceneMouseEvent* event )
{
    if( m_unused ) return;
    
    if( event->button() == Qt::LeftButton ) // Start/Close Connector
    {
        if( my_connector ) event->ignore();
        else{
            if( Circuit::self()->is_constarted() )
            {
                Connector* con = Circuit::self()->getNewConnector();
                if( con->isBus() != m_isBus ) // Avoid connect Bus with no-Bus
                { event->ignore(); return; }
            }
            event->accept();
            if( Circuit::self()->is_constarted() ) Circuit::self()->closeconnector( this, true );
            else                                   Circuit::self()->newconnector( this, true );
}   }   }

void Pin::setLabelText( QString label, bool over )
{
    label = label.simplified();
    m_labelText = label;
    m_overScore = -1;
    if( over && label.startsWith("!")) // Draw overscore
    {
        if( !m_inverted ) m_overScore = 1; // label.indexOf("!");
        label.remove( 0, 1 );// replace("!","");
    }
    /// Hack: if ItemStacksBehindParent then overscore does not paint
    setFlag( QGraphicsItem::ItemStacksBehindParent, m_overScore == -1 );
    m_label.setText( label );
    if( m_isHovered ) showLabelTip();
    setLabelPos();
}

void Pin::setSpace( double s )
{
    m_space = s;
    setLabelPos();
}

void Pin::setLabelPos()
{
    if( m_labelText.isEmpty() ) return;

    QFontMetrics fm( m_label.font() );

    double xlabelpos = pos().x();
    double ylabelpos = pos().y();
    m_labelheight = (fm.height()+1)/2;
    m_labelWidth  = fm.horizontalAdvance( m_label.text() );
    double space  = m_space ? m_space : (( m_labelheight < 4 ) ? 2 : m_labelheight/2);
    double offset = m_length + space;

    if( m_angle == 0 )         // Right side
    {
        m_label.setRotation( 0 );
        if( m_Hflip == -1 ) xlabelpos -= offset;
        else                xlabelpos -= m_labelWidth+offset;
        if( m_Vflip == -1 ) ylabelpos += m_labelheight;
        else                ylabelpos -= m_labelheight;
    }
    else if( m_angle == 90 )   // Top
    {
        m_label.setRotation(m_angle);
        if( m_Hflip == -1 ) xlabelpos -= m_labelheight;
        else                xlabelpos += m_labelheight;
        if( m_Vflip == -1 ) ylabelpos += m_labelWidth+offset;
        else                ylabelpos += offset;
    }
    else if( m_angle == 180 )  // Left
    {
        m_label.setRotation( 0 );
        if( m_Hflip == -1 ) xlabelpos += m_labelWidth+offset;
        else                xlabelpos += offset;
        if( m_Vflip == -1 ) ylabelpos += m_labelheight;
        else                ylabelpos -= m_labelheight;
    }
    else if( m_angle == 270 )  // Bottom
    {
        m_label.setRotation( m_angle );
        if( m_Hflip == -1 ) xlabelpos += m_labelheight;
        else                xlabelpos -= m_labelheight;
        if( m_Vflip == -1 ) ylabelpos -= m_labelWidth+offset;
        else                ylabelpos -= offset;
    }
    m_label.setPos( xlabelpos, ylabelpos );
    m_label.setTransform( QTransform::fromScale( m_Hflip, m_Vflip ) );
    update();
}

void Pin::setLabelColor( QColor color ) { m_label.setBrush( QBrush(color) ); }

void Pin::setFontSize( int size )
{
    QFont font = m_label.font();
    font.setPixelSize( size );
    m_label.setFont( font );
}

void Pin::setPinAngle( int angle )
{
    m_angle= angle;
    setRotation( 180-angle );
}

void Pin::setX( double x )
{
    QGraphicsItem::setX( snapToGrid4(x) );
    isMoved();
}

void Pin::setY( double y )
{
    QGraphicsItem::setY( snapToGrid4(y) );
    isMoved();
}

void Pin::moveBy( int dx, int dy )
{
    m_label.moveBy( dx, dy );
    QGraphicsItem::moveBy( dx, dy );
}

void Pin::setLength( double length )
{
    if( length < 1 ) length = 1;
    m_length = length;
    int aLength = length + 3;
    if( length == 1 ) aLength = 6;
    m_area = QRectF(-3, -3, aLength, 6);
    setLabelPos();
}

void Pin::setIsBus( bool bus )
{
    if( m_isBus == bus ) return;
    m_isBus = bus;
    
    if( my_connector ) my_connector->setIsBus( true );
    if( m_conPin ) m_conPin->setIsBus( true );
    
    m_component->pinMessage( 2 );         // Propagate Is Bus (Node)

    update();
}

void Pin::setVisible( bool visible )
{
    m_label.setVisible( visible );
    if( !visible ) hideLabelTip();
    QGraphicsItem::setVisible( visible );
}

void Pin::warning( bool w )
{
    m_warning = w;
    if     (  m_warning ) Simulator::self()->addToUpdateList( this );
    else if( !m_animate ) Simulator::self()->remFromUpdateList( this );
    update();
}

void Pin::animate( bool an )
{
    if( m_unused || m_isBus ) return;
    m_animate = an;

    if     (  m_animate ) Simulator::self()->addToUpdateList( this );
    else if( !m_warning ) Simulator::self()->remFromUpdateList( this );

    if( !Simulator::self()->isRunning() ) Pin::updateStep();
    else                                  update();
}

void Pin::updateStep()
{
    if( m_unused ) return;
    //if( my_connector ) my_connector->updateLines();

    if( m_warning ){ update(); return; } // warning pulse animates per repaint

    // Animated pins are the highest-count items in the update list and every
    // update() re-rasterizes the item's DeviceCoordinateCache. The painted
    // look is fully determined by m_pinState (color + mode arrows), so skip
    // the repaint when it hasn't changed since the last one.
    if( m_pinState == m_lastPinState ) return;
    m_lastPinState = m_pinState;
    update();
}

void Pin::paint( QPainter* p, const QStyleOptionGraphicsItem*, QWidget* )
{
    if( !isVisible() ) return;

    /*QPen pen0( m_color[0], 0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );
    painter->setPen(pen0);
    painter->setBrush( Qt::red );
    painter->drawRect( boundingRect() );*/

    if( m_warning )
    {
        static double opaci = 0.3;
        static double speed = 0.05;
        if( Simulator::self()->isRunning() ) m_opCount += speed;
        else                                 m_opCount = 0.65;

        p->setOpacity( m_opCount+opaci );
        if( m_opCount > 0.7 ) m_opCount = 0.0;

        p->fillRect( QRect(-4, -4, m_length+4, 8 ), QColor(200, 100, 0, 240) );
    }

    if( m_overScore > -1 )
    {
        qreal x = m_length+2.5;
        qreal y = -m_labelheight+1;
        qreal width = m_labelWidth-1;
        if( m_angle == 0 ) y = -y; // Right

        QPen pen( m_label.brush().color(), 0.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );
        p->setPen( pen );
        p->drawLine( QPointF( x, y ), QPointF( x+width, y ) );
    }
    QPen pen( m_color[0], 2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );

    if     ( m_unused  ) pen.setColor( QColor( 180, 184, 190 ));

    else if( m_isBus   ) pen.setColor( Qt::darkGreen );
    else if( m_animate ) pen.setColor( m_color[m_pinState] );

    p->setPen(pen);
    if( m_length > 1 ) p->drawLine( QPointF(0, 0), QPointF( m_length-0.7, 0) );
    else               p->drawLine( QPointF(-0.01, 0 ), QPointF( 0.03, 0 ) );

    if( m_inverted )
    {
        p->setBrush( Qt::white );
        QPen pen = p->pen();
        pen.setWidthF( 1.8 );
        p->setPen(pen);
        int start = (m_length > 4) ? m_length-4.5 : 3.5;
        QRectF rect( start,-2.2, 4.4, 4.4 );
        p->drawEllipse(rect);
    }
    if( !m_unused && m_animate )
    {
        pen.setWidthF( 1.5 );
        p->setPen(pen);
        if( m_pinState >= input_low ) // Draw Input arrow
        {
            p->drawLine( 2, 0, 0, 2);
            p->drawLine( 0,-2, 2, 0);
        }else{
            if( m_pinState >= out_low ) // Draw lower half Output arrow
                p->drawLine( 0, 0, 2, 2);
            if( m_pinState >= driven_low )
                p->drawLine( 2,-2, 0, 0);  // Draw upper half Output arrow
        }
    }

    // Modern Wokwi-style 3D Glassmorphic Selection Target Box (centered at (0, 0) terminal connection point)
    if( m_isHovered && !m_unused && isVisible() && !my_connector )
    {
        p->save();
        p->setRenderHint( QPainter::Antialiasing, true );

        const QColor themeColor( 16, 155, 176 ); // #109BB0 teal theme

        // 1. Soft Ambient Radial Glow (Fades to transparent)
        QRadialGradient ambientGlow( QPointF( 0, 0 ), 6.5 );
        ambientGlow.setColorAt( 0.0, QColor( 16, 155, 176, 140 ) );
        ambientGlow.setColorAt( 0.5, QColor( 16, 155, 176, 55 ) );
        ambientGlow.setColorAt( 1.0, QColor( 16, 155, 176, 0 ) );
        p->setPen( Qt::NoPen );
        p->setBrush( ambientGlow );
        p->drawEllipse( QPointF( 0, 0 ), 6.5, 6.5 );

        // 2. 3D Glassmorphic Target Square Fill with #109BB0
        QRectF outerRect( -3.6, -3.6, 7.2, 7.2 );
        QLinearGradient glassGrad( -3.6, -3.6, 3.6, 3.6 );
        glassGrad.setColorAt( 0.0, QColor( 20, 195, 220, 130 ) );            // Top sheen highlight
        glassGrad.setColorAt( 0.5, QColor( themeColor.red(), themeColor.green(), themeColor.blue(), 100 ) ); // #109BB0 glass body
        glassGrad.setColorAt( 1.0, QColor( 12, 110, 125, 115 ) );            // Depth shadow

        p->setPen( Qt::NoPen );
        p->setBrush( glassGrad );
        p->drawRoundedRect( outerRect, 1.8, 1.8 );

        // 3. #109BB0 Accent Outer Border
        QPen borderPen( QColor( 20, 195, 220, 240 ), 1.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin );
        p->setPen( borderPen );
        p->setBrush( Qt::NoBrush );
        p->drawRoundedRect( outerRect, 1.8, 1.8 );

        // 4. Crisp Inner Highlight Ring
        QRectF innerRect( -2.5, -2.5, 5.0, 5.0 );
        QPen innerPen( QColor( 255, 255, 255, 160 ), 0.6, Qt::SolidLine );
        p->setPen( innerPen );
        p->drawRoundedRect( innerRect, 1.0, 1.0 );

        // 5. Precision Micro Crosshair
        QPen hairPen( QColor( 255, 255, 255, 190 ), 0.7 );
        p->setPen( hairPen );
        p->drawLine( QPointF( -1.5, 0 ), QPointF( 1.5, 0 ) );
        p->drawLine( QPointF( 0, -1.5 ), QPointF( 0, 1.5 ) );

        // 6. Glowing White Core Center Target Dot
        p->setPen( Qt::NoPen );
        p->setBrush( QColor( 255, 255, 255, 255 ) );
        p->drawEllipse( QPointF( 0, 0 ), 1.0, 1.0 );

        p->restore();
    }
}
