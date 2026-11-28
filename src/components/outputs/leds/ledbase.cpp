/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QRadialGradient>

#include "ledbase.h"
#include "chip.h"
#include "circuitwidget.h"
#include "connector.h"
#include "simulator.h"
#include "e-node.h"
#include "pin.h"

#include "doubleprop.h"
#include "stringprop.h"
#include "boolprop.h"

#define tr(str) simulideTr("LedBase",str)

eNode LedBase::m_gndEnode("");
int   LedBase::m_overBright = 0;

// Extra space around m_area for the halo to fade out before being clipped
// by boundingRect. Increasing this makes the bloom extend further past
// the LED body for every LED-derived class at once.
static constexpr qreal kHaloPad = 10.0;

QRectF LedBase::boundingRect() const
{
    return QRectF( m_area.x()      - kHaloPad,
                   m_area.y()      - kHaloPad,
                   m_area.width()  + kHaloPad * 2,
                   m_area.height() + kHaloPad * 2 );
}

QPainterPath LedBase::shape() const
{
    QPainterPath path;
    path.addRect( QRectF(-7.5, -8.0, 19.5, 16.0) );
    return path;
}

QPainterPath LedBase::ledShape( const QRectF& body )
{
    // A real LED viewed from the side: rectangular cylindrical body with
    // a hemispherical lens on one end (the dome) and a flat back on the
    // other. Dome faces RIGHT in the local item frame; rotate the
    // component for vertical / other orientations.
    const qreal h = body.height();
    const qreal r = h / 2.0;                  // dome radius = half body height
    const qreal flatR = qMin( 1.5, r * 0.25 );// tiny corner round on the flat side

    QPainterPath path;
    path.moveTo( body.left() + flatR, body.top() );

    // Top edge from flat side to start of dome
    path.lineTo( body.right() - r, body.top() );

    // Dome: 180° arc swept clockwise from top to bottom
    path.arcTo( body.right() - r * 2, body.top(), r * 2, h, 90.0, -180.0 );

    // Bottom edge back to the flat side
    path.lineTo( body.left() + flatR, body.bottom() );

    // Soft corner on the bottom-left of the flat back
    path.arcTo( body.left(), body.bottom() - flatR * 2,
                flatR * 2,  flatR * 2,
                270.0, -90.0 );

    // Left edge up
    path.lineTo( body.left(), body.top() + flatR );

    // Soft corner on the top-left
    path.arcTo( body.left(), body.top(),
                flatR * 2, flatR * 2,
                180.0, -90.0 );

    path.closeSubpath();
    return path;
}

void LedBase::drawModernLeads( QPainter* p, bool isTwoPin, bool drawCathodeKink )
{
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    // Sleek borderless metallic silver-grey leads
    QLinearGradient leadGrad( -20.0, -8.0, -20.0, 8.0 );
    leadGrad.setColorAt( 0.0, QColor( 195, 200, 208 ) );
    leadGrad.setColorAt( 0.4, QColor( 155, 160, 168 ) );
    leadGrad.setColorAt( 1.0, QColor( 120, 125, 132 ) );

    p->setPen( Qt::NoPen );
    p->setBrush( leadGrad );

    const qreal w = 2.0; // Slim, realistic 2.0px lead width
    const qreal halfW = w / 2.0;

    if( !isTwoPin )
    {
        // --- Single Grounded LED: ONLY 1 Lead centered at y = 0 ---
        QPainterPath singlePath;
        singlePath.moveTo( -7.0, -halfW );
        singlePath.lineTo( -19.0, -halfW );
        singlePath.arcTo( -20.0, -halfW, w, w, 90, 180 );
        singlePath.lineTo( -7.0, halfW );
        singlePath.closeSubpath();
        p->drawPath( singlePath );
    }
    else
    {
        // --- Standard 2-Pin LED: Anode (left) and Cathode (right) ---
        QPainterPath anodePath;
        const qreal aY = -4.0;
        anodePath.moveTo( -7.0, aY - halfW );
        anodePath.lineTo( -19.0, aY - halfW );
        anodePath.arcTo( -20.0, aY - halfW, w, w, 90, 180 );
        anodePath.lineTo( -7.0, aY + halfW );
        anodePath.closeSubpath();
        p->drawPath( anodePath );

        const qreal cY1 = 4.0;
        const qreal cY2 = 7.0;
        QPainterPath cathodePath;

        if( drawCathodeKink )
        {
            cathodePath.moveTo( -7.0, cY1 - halfW );
            cathodePath.lineTo( -9.5, cY1 - halfW );
            cathodePath.lineTo( -12.5, cY2 - halfW );
            cathodePath.lineTo( -15.0, cY2 - halfW );
            cathodePath.arcTo( -16.0, cY2 - halfW, w, w, 90, 180 );
            cathodePath.lineTo( -12.5, cY2 + halfW );
            cathodePath.lineTo( -9.5, cY1 + halfW );
            cathodePath.lineTo( -7.0, cY1 + halfW );
            cathodePath.closeSubpath();
        }
        else
        {
            cathodePath.moveTo( -7.0, cY1 - halfW );
            cathodePath.lineTo( -15.0, cY1 - halfW );
            cathodePath.arcTo( -16.0, cY1 - halfW, w, w, 90, 180 );
            cathodePath.lineTo( -7.0, cY1 + halfW );
            cathodePath.closeSubpath();
        }
        p->drawPath( cathodePath );
    }

    p->restore();
}

void LedBase::drawModernBaseFlange( QPainter* p, const QColor& baseColor )
{
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    // Borderless 3D Glass Base Flange Rim at x = -7.5 to -4.8, y = -8.2 to 8.2
    QRectF flangeRect( -7.5, -8.2, 2.7, 16.4 );
    qreal  flangeR = 1.4;

    QLinearGradient flangeGrad( -7.5, -8.2, -7.5, 8.2 );
    flangeGrad.setColorAt( 0.00, baseColor.lighter( 150 ) );
    flangeGrad.setColorAt( 0.25, baseColor );
    flangeGrad.setColorAt( 0.75, baseColor.darker( 125 ) );
    flangeGrad.setColorAt( 1.00, baseColor.darker( 170 ) );

    p->setPen( Qt::NoPen );
    p->setBrush( flangeGrad );
    p->drawRoundedRect( flangeRect, flangeR, flangeR );

    // Glass Rim Specular Highlight (No border stroke)
    QPainterPath highlight;
    highlight.moveTo( -7.0, -7.8 );
    highlight.lineTo( -5.0, -7.8 );
    p->setPen( QPen( QColor( 255, 255, 255, 180 ), 0.9, Qt::SolidLine, Qt::RoundCap ) );
    p->drawPath( highlight );

    p->restore();
}

void LedBase::drawInternalLeadframe( QPainter* p, const QColor& baseColor, bool isOn )
{
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    // 1. Realistic 3D metallic silver-grey leadframe gradient with glass translucency
    QLinearGradient leadframeGrad( -6.0, -5.0, -6.0, 5.0 );
    leadframeGrad.setColorAt( 0.00, QColor( 215, 220, 228, 225 ) ); // Top metallic silver highlight
    leadframeGrad.setColorAt( 0.35, QColor( 170, 177, 187, 215 ) ); // Mid metallic sheen
    leadframeGrad.setColorAt( 0.75, QColor( 130, 137, 147, 215 ) ); // Body metallic shading
    leadframeGrad.setColorAt( 1.00, QColor( 100, 107, 117, 225 ) ); // Bottom shadow

    p->setPen( Qt::NoPen );
    p->setBrush( leadframeGrad );

    // 2. --- Anode Post (Left/Upper Lead, post finger with middle notch) ---
    QPainterPath anodePost;
    anodePost.moveTo( -6.0, -4.8 );
    anodePost.lineTo(  0.2, -4.8 );
    anodePost.lineTo(  1.5, -4.4 );
    anodePost.lineTo(  1.5, -3.4 ); // Terminal post tip for bond wire
    anodePost.lineTo(  0.2, -3.2 );
    anodePost.lineTo( -1.2, -2.4 ); // Middle trapezoidal notch step
    anodePost.lineTo( -2.6, -3.2 );
    anodePost.lineTo( -6.0, -3.2 );
    anodePost.closeSubpath();
    p->drawPath( anodePost );

    // 3. --- Cathode Anvil (Right/Lower Lead matching Anode height and reduced width) ---
    QPainterPath cathodeAnvil;
    cathodeAnvil.moveTo( -6.0,  3.2 );
    cathodeAnvil.lineTo( -3.5,  3.2 ); // Top edge of stem
    cathodeAnvil.lineTo( -2.2,  1.5 ); // Undercut chin curve of anvil body
    cathodeAnvil.lineTo( -0.4, -2.2 ); // Slanted front edge up to left horn of cup (matches anode height)
    cathodeAnvil.lineTo(  0.3, -1.0 ); // Steep left inner wall of reflector cup
    cathodeAnvil.lineTo(  0.7, -0.6 ); // Left edge of dish floor
    cathodeAnvil.lineTo(  1.3, -0.6 ); // Right edge of dish floor (holding LED die)
    cathodeAnvil.lineTo(  1.7, -1.8 ); // Sloped right wall of cup to top shoulder
    cathodeAnvil.lineTo(  1.8, -1.8 ); // Top-right corner
    cathodeAnvil.lineTo(  1.8,  4.8 ); // Outer right vertical edge (reduced width matching anode scale)
    cathodeAnvil.lineTo( -6.0,  4.8 ); // Bottom edge of stem
    cathodeAnvil.closeSubpath();
    p->drawPath( cathodeAnvil );

    // 4. --- 3D Reflector Cup Bowl & Metallic Rim ---
    QLinearGradient cupGrad( -0.4, -2.2, 1.8, -0.6 );
    cupGrad.setColorAt( 0.00, QColor( 235, 240, 248, 240 ) ); // Top silver rim highlight
    cupGrad.setColorAt( 0.45, QColor( 130, 136, 146, 210 ) ); // Shaded dish bowl interior
    cupGrad.setColorAt( 1.00, QColor( 70,  75,  85,  220 ) ); // Deep dish shadow

    QPainterPath cupBowl;
    cupBowl.moveTo( -0.4, -2.2 );
    cupBowl.cubicTo( 0.2, -1.0, 0.6, -0.6, 1.0, -0.6 );
    cupBowl.cubicTo( 1.4, -0.6, 1.6, -1.2, 1.8, -1.8 );
    cupBowl.lineTo(  1.7, -1.8 );
    cupBowl.cubicTo( 1.4, -0.4, 0.8, -0.4, -0.4, -2.2 );
    cupBowl.closeSubpath();

    p->setBrush( cupGrad );
    p->drawPath( cupBowl );

    // 5. --- Semiconductor Die Chip (Mounted in Reflector Cup floor) ---
    QRectF dieRect( 0.7, -0.9, 0.7, 0.7 );
    if( isOn )
    {
        p->setPen( QPen( QColor( 255, 255, 220 ), 0.3 ) );
        p->setBrush( QColor( 255, 255, 255 ) );
        p->drawRect( dieRect );

        // Hot die core glow emitting light out of the reflector cup
        QRadialGradient dieGlow( QPointF( 1.05, -0.55 ), 5.0 );
        dieGlow.setColorAt( 0.0, QColor( 255, 255, 255, 255 ) );
        dieGlow.setColorAt( 0.25, baseColor.lighter( 210 ) );
        dieGlow.setColorAt( 0.70, baseColor );
        dieGlow.setColorAt( 1.0, QColor( 255, 255, 255, 0 ) );
        p->setPen( Qt::NoPen );
        p->setBrush( dieGlow );
        p->drawEllipse( QPointF( 1.05, -0.55 ), 5.0, 5.0 );
    }
    else
    {
        p->setPen( Qt::NoPen );
        p->setBrush( QColor( 40, 44, 50 ) );
        p->drawRect( dieRect );
    }

    // 6. --- Fine Arching Bond Wire ---
    QPainterPath bondWire;
    bondWire.moveTo( 1.5, -3.9 );
    bondWire.cubicTo( 0.6, -2.8, 0.8, -1.4, 1.05, -0.8 );
    p->setPen( QPen( QColor( 240, 245, 250, 240 ), 0.65, Qt::SolidLine, Qt::RoundCap ) );
    p->setBrush( Qt::NoBrush );
    p->drawPath( bondWire );

    p->restore();
}

void LedBase::drawGlassDepthEffect( QPainter* p, const QColor& baseColor )
{
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    // 3D Glass Refraction Inner Depth Layer
    // Fits inside the dome shape to simulate optical glass thickness and depth (n ~ 1.5)
    QPainterPath innerGlass = LedBase::ledShape( QRectF( -5.5, -6.0, 16.5, 12.0 ) );

    QRadialGradient depthGrad( QPointF( 2.5, -1.0 ), 11.0 );
    QColor shadowColor = baseColor.darker( 200 );
    shadowColor.setAlpha( 120 );

    QColor clearColor = baseColor.lighter( 130 );
    clearColor.setAlpha( 20 );

    depthGrad.setColorAt( 0.00, clearColor );
    depthGrad.setColorAt( 0.50, QColor( 0, 0, 0, 15 ) );
    depthGrad.setColorAt( 0.85, shadowColor );
    depthGrad.setColorAt( 1.00, QColor( 10, 10, 15, 140 ) );

    p->setPen( Qt::NoPen );
    p->setBrush( depthGrad );
    p->drawPath( innerGlass );

    p->restore();
}

void LedBase::drawEpoxyDome( QPainter* p, const QColor& baseColor, bool isOn, int intensity )
{
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );

    // Bullet dome shape (No border stroke)
    QPainterPath dome = LedBase::ledShape( QRectF( -6.0, -6.5, 17.5, 13.0 ) );

    QRadialGradient domeGrad( QPointF( 3.0, -0.5 ), 11.5 );
    if( m_crashed )
    {
        domeGrad.setColorAt( 0.0, QColor( 75, 58, 48, 230 ) );
        domeGrad.setColorAt( 0.6, QColor( 42, 32, 26, 240 ) );
        domeGrad.setColorAt( 1.0, QColor( 22, 16, 12, 245 ) );
    }
    else if( isOn )
    {
        int hotBoost = qBound( 80, 100 + intensity / 3, 140 );
        QColor hotColor(
            qMin( 255, baseColor.red()   + hotBoost ),
            qMin( 255, baseColor.green() + hotBoost ),
            qMin( 255, baseColor.blue()  + hotBoost ) );

        int alphaCore = qBound( 200, 220 + intensity / 8, 250 );
        domeGrad.setColorAt( 0.00, QColor( 255, 255, 255, alphaCore ) );
        domeGrad.setColorAt( 0.18, hotColor );
        domeGrad.setColorAt( 0.55, QColor( baseColor.red(), baseColor.green(), baseColor.blue(), 210 ) );
        domeGrad.setColorAt( 1.00, QColor( baseColor.darker(145).red(), baseColor.darker(145).green(), baseColor.darker(145).blue(), 235 ) );
    }
    else // OFF state: Translucent modern glass epoxy bulb
    {
        Q_UNUSED( intensity );
        QColor coreColor = baseColor.lighter( 140 );
        coreColor.setAlpha( 170 );

        QColor midColor = baseColor;
        midColor.setAlpha( 190 );

        QColor edgeColor = baseColor.darker( 150 );
        edgeColor.setAlpha( 225 );

        domeGrad.setColorAt( 0.00, coreColor );
        domeGrad.setColorAt( 0.45, midColor );
        domeGrad.setColorAt( 1.00, edgeColor );
    }

    p->setPen( Qt::NoPen );
    p->setBrush( domeGrad );
    p->drawPath( dome );

    p->restore();
}

void LedBase::drawSpecularHighlights( QPainter* p )
{
    p->save();
    p->setRenderHint( QPainter::Antialiasing, true );
    p->setPen( Qt::NoPen );

    // 1. Sleek Vertical Lens Glare Strip (Left side)
    QPainterPath leftPanel;
    leftPanel.moveTo( -5.5, -6.0 );
    leftPanel.lineTo(  3.5, -6.0 );
    leftPanel.arcTo( -0.5, -6.2, 11.5, 12.4, 90, -45 );
    leftPanel.lineTo(  1.5,  0.5 );
    leftPanel.lineTo( -5.5,  0.5 );
    leftPanel.closeSubpath();

    p->setBrush( QColor( 255, 255, 255, 90 ) );
    p->drawPath( leftPanel );

    // 2. Top-Right Curved Glass Glare Crescent (matching reference image)
    QPainterPath domeGlare;
    domeGlare.moveTo( 4.5, -5.5 );
    domeGlare.arcTo( 0.0, -6.2, 11.0, 12.4, 45, 65 );
    domeGlare.arcTo( 1.5, -5.0, 8.5, 9.6, 110, -65 );
    domeGlare.closeSubpath();

    p->setBrush( QColor( 255, 255, 255, 140 ) );
    p->drawPath( domeGlare );

    p->restore();
}

QString LedBase::getColorList() {
    return "Yellow,Red,Green,Blue,Orange,Purple,White;"
           +tr("Yellow")+","+tr("Red")+","+tr("Green")+","+tr("Blue")
          +","+tr("Orange")+","+tr("Purple")+","+tr("White");}

LedBase::LedBase( QString type, QString id )
       : Component( type, id )
       , eLed( id )
{
    m_graphical = true;
    m_grounded  = false;
    m_drawHalo  = true;
    m_offStateGray = false;
    m_cornerRadius = 0.0;
    m_intensity = 0;

    m_color = QColor( Qt::black );
    setColorStr("Yellow");

    Simulator::self()->addToUpdateList( this );

    addPropGroup( { tr("Main"), {
        new StrProp <LedBase>("Color", tr("Color"), getColorList()
                             , this, &LedBase::colorStr, &LedBase::setColorStr,0,"enum" ),

        new BoolProp<LedBase>("Grounded", tr("Grounded"), ""
                             , this, &LedBase::grounded, &LedBase::setGrounded, propNoCopy ),
    }, 0} );

    addPropGroup( { tr("Electric"), {
        new DoubProp<LedBase>("Threshold", tr("Forward Voltage"), "V"
                             , this, &LedBase::threshold, &LedBase::setThreshold ),

        new DoubProp<LedBase>("MaxCurrent", tr("Max Current"), "mA"
                             , this, &LedBase::maxCurrent, &LedBase::setMaxCurrent ),

        new DoubProp<LedBase>("Resistance", tr("Resistance"), "Ω"
                             , this, &LedBase::resistance, &LedBase::setResistance ),
    }, 0} );
}
LedBase::~LedBase(){}

void LedBase::initialize()
{
    m_crashed = false;
    m_warning = false;

    if( m_grounded ) m_ePin[1]->setEnode( &m_gndEnode );

    eLed::initialize();
    update();
}

void LedBase::updateStep()
{
    uint32_t intensity = m_intensity;
    eLed::updateBright();

    if( overCurrent() > 1.5 )
    {
        m_warning = true;
        m_crashed = overCurrent() > 2;
        update();
    }else{
        if( m_warning ) update();
        m_warning = false;
        m_crashed = false;
    }
    // Repaint on 16-level brightness buckets, not raw 0-255 intensity: PWM
    // dimming nudges m_intensity nearly every tick, and each update()
    // re-rasterizes the LED's cached pixmap with 3 radial gradients (an 8x8
    // matrix while dimming = >1k gradient constructions/sec). 16 levels at
    // 20 FPS is visually indistinguishable; full on/off blinking still
    // repaints on every transition.
    if( (intensity >> 4) != (m_intensity >> 4) ) update();
    if( m_changed )
    {
        m_changed = false;
        voltChanged();
    }
}

void LedBase::setGrounded( bool grounded )
{
    if( grounded == m_grounded ) return;
    m_grounded = grounded;

    if( Simulator::self()->isRunning() )  CircuitWidget::self()->powerCircOff();

    Pin* pin1 = static_cast<Pin*>(m_ePin[1]);
    pin1->setEnabled( !grounded );
    pin1->setVisible( !grounded );
    if( grounded ) pin1->removeConnector();
    else           pin1->setEnode( nullptr );
}

void LedBase::setColorStr( QString color )
{
    m_ledColorStr = color;
    double thr = 2.4;

    if     ( color == "Red"   ) { thr = 1.8; m_ledColor = red; }
    else if( color == "Green" ) { thr = 3.5; m_ledColor = green; }
    else if( color == "Blue"  ) { thr = 3.6; m_ledColor = blue;}
    else if( color == "Orange") { thr = 2.0; m_ledColor = orange; }
    else if( color == "Purple") { thr = 3.5; m_ledColor = purple; }
    else if( color == "White" ) { thr = 4.0; m_ledColor = white; }
    else                        { thr = 2.4; m_ledColor = yellow; }  // Yellow and undefined

    eLed::setThreshold( thr );

    if( m_showVal && (m_showProperty == "Color") )
        setValLabelText( color );

    update(); // paint() reads m_ledColor — force repaint so the swatch
              // changes immediately when the property is edited (sim
              // running or not).
}

QColor LedBase::getColor( ledColor_t c, int bright )
{
    m_overBright = 0;
    int secL = bright/3;
    int secH = bright/2;
    int secX = bright*2/3;
    QColor foreColor;

    if( bright > 255 )
    {
        m_overBright = (bright-255);
        secL += m_overBright;
        bright = 255;
    }
    switch( c ) {
        case yellow: foreColor = QColor( bright, bright, secL ); break;
        case red:    foreColor = QColor( bright, secH  , secH ); break;
        case green:  foreColor = QColor( secL  , bright, secL ); break;
        case blue:   foreColor = QColor( secH  , secH  , bright ); break;
        case orange: foreColor = QColor( bright, secX  , secL ); break;
        case purple: foreColor = QColor( bright, secL  , bright ); break;
        case white:  foreColor = QColor( bright, bright, bright ); break;
    }
    return foreColor;
}
void LedBase::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );
    p->setRenderHint( QPainter::Antialiasing, true );

    const int  rawI = static_cast<int>( m_intensity );
    const bool isOn = rawI > 0;

    int viz;
    QColor base;

    if( m_offStateGray ) // 7-Segment display LED (off state is grey, on state has white core)
    {
        if( m_crashed )
        {
            viz = 0;
            base = QColor(60, 50, 40);
        }
        else if( isOn )
        {
            viz = 255; // Always full brightness when ON for 7-Segment segments
            base = getColor( m_ledColor, viz );
        }
        else
        {
            viz = 0;
            base = QColor(190, 192, 196); // Real-world unlit segment color (light grey)
        }
    }
    else // Standalone/Discrete LED, LED Bar, LED Matrix
    {
        if( m_crashed )      viz = 0;
        else if( isOn )      viz = qMin( 255, 140 + rawI * 2 / 3 );
        else                 viz = 150;  // off-state: clearly identifiable colour
        base = m_crashed ? QColor(60, 50, 40)
                         : getColor( m_ledColor, viz );
    }

    m_color = base; // Assign active state color for drawBackground consumption

    const QRectF br     = boundingRect();
    const QPointF cBR   = br.center();
    const QPointF cBody = m_area.center();
    const qreal bodyR   = qMin( m_area.width(), m_area.height() ) * 0.55;

    // ---- Halo: soft radial gradient around the LED -----------------------
    bool drawHalo = m_drawHalo;
    if( !drawHalo )
    {
        QGraphicsItem* curr = parentItem();
        while( curr ) {
            Chip* chip = dynamic_cast<Chip*>( curr );
            if( chip && chip->isBoard() ) {
                drawHalo = true;
                break;
            }
            curr = curr->parentItem();
        }
    }

    if( drawHalo && isOn && !m_crashed )
    {
        const qreal haloR = qMin( br.width(), br.height() ) / 2.0 - 1;
        const qreal coreFrac = qBound( 0.18, bodyR / haloR, 0.40 );

        QColor core  = base; core .setAlpha( qMin( 235, 110 + rawI ) );
        QColor inner = base; inner.setAlpha( qMin( 170, 70  + rawI * 2 / 3 ) );
        QColor mid   = base; mid  .setAlpha( qMin( 90,  25  + rawI / 3 ) );
        QColor edge  = base; edge .setAlpha( 0 );

        QRadialGradient halo( cBR, haloR );
        halo.setColorAt( 0.0,            core );
        halo.setColorAt( coreFrac,       inner );
        halo.setColorAt( coreFrac + 0.28, mid );
        halo.setColorAt( 1.0,            edge );

        p->setPen( Qt::NoPen );
        p->setBrush( halo );
        p->drawEllipse( cBR, haloR, haloR );
    }

    // Body brush + background
    QRadialGradient body( cBody + QPointF(-1, -1), bodyR );
    if( m_crashed ){
        body.setColorAt( 0.0, QColor(60, 50, 40) );
        body.setColorAt( 1.0, QColor(20, 18, 15) );
    }
    else if( isOn ){
        if( m_offStateGray )
        {
            body.setColorAt( 0.0, QColor(255, 255, 255) );
            body.setColorAt( 0.25, base.lighter( 145 ) );
            body.setColorAt( 0.75, base.lighter( 115 ) );
            body.setColorAt( 1.0, base );
        }
        else
        {
            QColor hot(
                qMin( 255, base.red()   + 110 ),
                qMin( 255, base.green() + 110 ),
                qMin( 255, base.blue()  + 110 ) );
            body.setColorAt( 0.0, hot );
            body.setColorAt( 0.5, base );
            body.setColorAt( 1.0, base.darker( 145 ) );
        }
    }
    else {
        if( m_offStateGray )
        {
            body.setColorAt( 0.0, base.lighter( 115 ) );
            body.setColorAt( 0.6, base );
            body.setColorAt( 1.0, base.darker( 120 ) );
        }
        else
        {
            body.setColorAt( 0.0, base.lighter( 125 ) );
            body.setColorAt( 0.6, base );
            body.setColorAt( 1.0, base.darker( 130 ) );
        }
    }
    p->setBrush( body );
    p->setPen( Qt::NoPen );
    drawBackground( p );

    if( !m_crashed )
    {
        p->setPen( Qt::NoPen );
        p->setBrush( base );
        drawForeground( p );
    }

    Component::paintSelected( p );
}

