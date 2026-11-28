/***************************************************************************
 *   Copyright (C) 2026 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QPainter>
#include <QtMath>

#include "l293d.h"
#include "itemlibrary.h"
#include "simulator.h"
#include "e-resistor.h"
#include "iopin.h"

#include "doubleprop.h"

#define tr(str) simulideTr("L293d",str)

Component* L293d::construct( QString type, QString id )
{ return new L293d( type, id ); }

LibraryItem* L293d::libraryItem()
{
    return new LibraryItem(
        tr("L293D Motor Driver"),
        "Motors",
        "ic2.svg",
        "L293d",
        L293d::construct );
}

L293d::L293d( QString type, QString id )
     : Component( type, id )
     , eElement( id )
{
    m_area = QRect(-32,-36, 64, 72 );

    m_inpHighV   = 2.3;   // Datasheet Vih / Vil
    m_inpLowV    = 1.5;
    m_dropHigh   = 1.4;   // High side saturation drop
    m_dropLow    = 1.2;   // Low side saturation drop
    m_outImp     = 1;
    m_minSupplyV = 4.5;
    m_propDelay  = 300*1000; // 300 ns

    m_pin.resize( 16 );

    // Pin i of each side is at y = m_area.y() + i*8 + 8
    // Left  side, top to bottom: 1..8
    // Right side, top to bottom: 16..9
    int xL = m_area.x()-8;
    int xR = m_area.x()+m_area.width()+8;

    auto pinPos = [this]( int i ){ return (int)m_area.y() + i*8 + 8; };

    auto addPin = [this]( int index, int angle, int x, int y, QString label )
    {
        Pin* pin = new Pin( angle, QPoint( x, y ), m_id+"-pin"+QString::number( index+1 ), index, this );
        pin->setLabelColor( QColor( 0, 0, 0 ) );
        pin->setLabelText( label );
        m_pin[index] = pin;
        return pin;
    };

    auto addIoPin = [this]( int index, int angle, int x, int y, QString label, pinMode_t mode )
    {
        IoPin* pin = new IoPin( angle, QPoint( x, y ), m_id+"-pin"+QString::number( index+1 ), index, this, mode );
        pin->setLabelColor( QColor( 0, 0, 0 ) );
        pin->setLabelText( label );
        m_pin[index] = pin;
        return pin;
    };

    m_enPin[0]  = addIoPin(  0, 180, xL, pinPos(0), "EN12", input );  // Pin 1
    m_inPin[0]  = addIoPin(  1, 180, xL, pinPos(1), "IN1" , input );  // Pin 2
    m_outPin[0] = addIoPin(  2, 180, xL, pinPos(2), "OUT1", output ); // Pin 3
    m_gndPin[0] = addPin  (  3, 180, xL, pinPos(3), "GND" );          // Pin 4
    m_gndPin[1] = addPin  (  4, 180, xL, pinPos(4), "GND" );          // Pin 5
    m_outPin[1] = addIoPin(  5, 180, xL, pinPos(5), "OUT2", output ); // Pin 6
    m_inPin[1]  = addIoPin(  6, 180, xL, pinPos(6), "IN2" , input );  // Pin 7
    m_vcc2      = addPin  (  7, 180, xL, pinPos(7), "VCC2" );         // Pin 8

    m_enPin[1]  = addIoPin(  8, 0, xR, pinPos(7), " EN34", input );   // Pin 9
    m_inPin[2]  = addIoPin(  9, 0, xR, pinPos(6), " IN3" , input );   // Pin 10
    m_outPin[2] = addIoPin( 10, 0, xR, pinPos(5), " OUT3", output );  // Pin 11
    m_gndPin[2] = addPin  ( 11, 0, xR, pinPos(4), " GND" );           // Pin 12
    m_gndPin[3] = addPin  ( 12, 0, xR, pinPos(3), " GND" );           // Pin 13
    m_outPin[3] = addIoPin( 13, 0, xR, pinPos(2), " OUT4", output );  // Pin 14
    m_inPin[3]  = addIoPin( 14, 0, xR, pinPos(1), " IN4" , input );   // Pin 15
    m_vcc1      = addPin  ( 15, 0, xR, pinPos(0), " VCC1" );          // Pin 16

    for( int i=0; i<4; ++i ) m_outPin[i]->setOutputImp( m_outImp );

    // The 4 Gnd pins are the same node inside the package: tie them together
    // so wiring only one of them powers the whole chip.
    for( int i=0; i<3; ++i )
    {
        m_gndRes[i] = new eResistor( m_id+"-gndRes"+QString::number(i) );
        m_gndRes[i]->setEpin( 0, m_gndPin[0] );
        m_gndRes[i]->setEpin( 1, m_gndPin[i+1] );
        m_gndRes[i]->setAdmit( 1e3 ); // 1 mΩ, as used for closed switches
    }
    updtThresholds();

    setLabelPos(-32,-50, 0 );

    addPropGroup( { tr("Main"), {
        new DoubProp<L293d>("Input_High_V", tr("Input High Threshold"), "V"
                           , this, &L293d::inpHighV, &L293d::setInpHighV ),

        new DoubProp<L293d>("Input_Low_V", tr("Input Low Threshold"), "V"
                           , this, &L293d::inpLowV, &L293d::setInpLowV ),

        new DoubProp<L293d>("Drop_High", tr("High Side Drop"), "V"
                           , this, &L293d::dropHigh, &L293d::setDropHigh ),

        new DoubProp<L293d>("Drop_Low", tr("Low Side Drop"), "V"
                           , this, &L293d::dropLow, &L293d::setDropLow ),

        new DoubProp<L293d>("Out_Imped", tr("Output Impedance"), "Ω"
                           , this, &L293d::outImp, &L293d::setOutImp ),

        new DoubProp<L293d>("Min_Supply_V", tr("Min Logic Supply"), "V"
                           , this, &L293d::minSupplyV, &L293d::setMinSupplyV ),

        new DoubProp<L293d>("Tpd_ps", tr("Propagation Delay"), "ns"
                           , this, &L293d::propDelay, &L293d::setPropDelay )
    },0} );
}
L293d::~L293d()
{
    for( int i=0; i<3; ++i ) delete m_gndRes[i];
}

void L293d::initialize()
{
    m_gndVolt  = 0;
    m_outHighV = 0;
    m_outLowV  = 0;

    for( int i=0; i<2; ++i ) m_enState[i] = false;
    for( int i=0; i<4; ++i ) m_inState[i] = false;
}

void L293d::stamp()
{
    for( int i=0; i<2; ++i )
        if( m_enPin[i]->isConnected() ) m_enPin[i]->changeCallBack( this );

    for( int i=0; i<4; ++i )
    {
        if( m_inPin[i]->isConnected()  ) m_inPin[i]->changeCallBack( this );
        if( m_gndPin[i]->isConnected() ) m_gndPin[i]->changeCallBack( this );

        m_outPin[i]->setStateZ( true ); // Nothing driven until VCC1 is up
    }
    if( m_vcc1->isConnected() ) m_vcc1->changeCallBack( this );
    if( m_vcc2->isConnected() ) m_vcc2->changeCallBack( this );
}

void L293d::voltChanged()
{
    double gnd = 0;
    for( int i=0; i<4; ++i )
        if( m_gndPin[i]->isConnected() ){ gnd = m_gndPin[i]->getVoltage(); break; }

    if( qFabs( gnd-m_gndVolt ) > 1e-3 )
    {
        m_gndVolt = gnd;
        updtThresholds();
    }
    double vcc1 = m_vcc1->isConnected() ? m_vcc1->getVoltage() : gnd;
    double vcc2 = m_vcc2->isConnected() ? m_vcc2->getVoltage() : gnd;

    bool powered = (vcc1-gnd) > m_minSupplyV;

    double outLow  = gnd + m_dropLow;
    double outHigh = vcc2 - m_dropHigh;
    if( outHigh < outLow ) outHigh = outLow; // No headroom left in the bridge

    bool changed = false;

    if( qFabs( outHigh-m_outHighV ) > 1e-3 ){ m_outHighV = outHigh; changed = true; }
    if( qFabs( outLow -m_outLowV  ) > 1e-3 ){ m_outLowV  = outLow;  changed = true; }

    for( int i=0; i<2; ++i )
    {
        bool en = powered && m_enPin[i]->getInpState();
        if( en != m_enState[i] ){ m_enState[i] = en; changed = true; }
    }
    for( int i=0; i<4; ++i )
    {
        bool in = powered && m_inPin[i]->getInpState();
        if( in != m_inState[i] ){ m_inState[i] = in; changed = true; }
    }
    if( changed ) Simulator::self()->addEvent( m_propDelay, this );
}

void L293d::runEvent()
{
    for( int i=0; i<4; ++i )
    {
        IoPin* pin = m_outPin[i];

        if( !m_enState[i/2] ){ pin->setStateZ( true ); continue; } // Half bridge off

        pin->setOutHighV( m_outHighV );
        pin->setOutLowV( m_outLowV );
        pin->setStateZ( false );             // Restores output mode and re-stamps
        pin->setOutState( m_inState[i] );
    }
}

void L293d::updtThresholds()
{
    for( int i=0; i<2; ++i )
    {
        m_enPin[i]->setInputHighV( m_gndVolt+m_inpHighV );
        m_enPin[i]->setInputLowV(  m_gndVolt+m_inpLowV );
    }
    for( int i=0; i<4; ++i )
    {
        m_inPin[i]->setInputHighV( m_gndVolt+m_inpHighV );
        m_inPin[i]->setInputLowV(  m_gndVolt+m_inpLowV );
    }
}

void L293d::setInpHighV( double v )
{
    if( v < m_inpLowV ) v = m_inpLowV;
    m_inpHighV = v;
    updtThresholds();
}

void L293d::setInpLowV( double v )
{
    if( v < 0 ) v = 0;
    if( v > m_inpHighV ) v = m_inpHighV;
    m_inpLowV = v;
    updtThresholds();
}

void L293d::setDropHigh( double v )
{
    if( v < 0 ) v = 0;
    m_dropHigh = v;
    if( Simulator::self()->isRunning() ) L293d::voltChanged();
}

void L293d::setDropLow( double v )
{
    if( v < 0 ) v = 0;
    m_dropLow = v;
    if( Simulator::self()->isRunning() ) L293d::voltChanged();
}

void L293d::setOutImp( double imp )
{
    if( imp < 1e-3 ) imp = 1e-3;
    if( m_outImp == imp ) return;
    m_outImp = imp;

    Simulator::self()->pauseSim();
    for( int i=0; i<4; ++i ) m_outPin[i]->setOutputImp( imp );
    L293d::runEvent();  // setOutputImp re-stamps: put the driven states back
    Simulator::self()->resumeSim();
}

void L293d::setPropDelay( double pd )
{
    if( pd < 1e-12 ) pd = 1e-12;
    if( pd > 1e-3  ) pd = 1e-3;
    m_propDelay = pd*1e12;
}

void L293d::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    p->drawRoundedRect( m_area, 1, 1 );
    p->drawArc(-4,-40, 8, 8, 0, -2880 /* -16*180 */ ); // Pin 1 notch

    QFont font;
    font.setFamily("Roboto");
    font.setPixelSize( 7 );
    font.setBold( true );
    p->setFont( font );
    p->setPen( QColor( 0, 0, 0 ) );
    p->drawText( m_area, Qt::AlignCenter, "L293D" );

    Component::paintSelected( p );
}
