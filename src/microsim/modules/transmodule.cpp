/***************************************************************************
 *   Copyright (C) 2026 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include "transmodule.h"
#include "circuitwidget.h"
#include "serialmon.h"

TransModule::TransModule( QString name )
{
    m_moduleName = name.split("-").last();
    m_monitor = nullptr;
    m_monOpen = false;
    m_capture    = false;
    m_inDropped  = 0;
    m_outDropped = 0;
}
TransModule::~TransModule(){}

void TransModule::clearBuffers()
{
    m_inBuffer.clear();
    m_outBuffer.clear();
    m_inDropped  = 0;
    m_outDropped = 0;
}

// Append one byte, discarding the oldest half if the cap is reached.
//
// Halving rather than dropping a byte at a time keeps this amortised O(1): a
// per-byte remove-from-front would memmove the whole buffer for every byte
// once full, which is exactly the situation this cap exists to survive.
//
// remove(), not right(): QByteArray::right() is sliced(), which returns a view
// sharing the SAME allocation behind an offset — the block this cap exists to
// reclaim would stay alive and the steady-state footprint would be the full
// cap rather than half of it. remove() memmoves in place.
void TransModule::capture( QByteArray& buf, uint64_t& dropped, uint8_t data )
{
    if( buf.size() >= m_maxCapture ){
        const int drop = m_maxCapture/2;
        buf.remove( 0, drop );
        dropped += drop;
    }
    buf.append( (char)data );
}

void TransModule::openMonitor( QString id, int num, bool send )
{
    if( !m_monitor )
        m_monitor = new SerialMonitor( CircuitWidget::self(), this, send );

    //if( num > 0 ) id.append( QString::number(num) );
    setMonitorTittle( id );
    m_monitor->show();
    m_monOpen = true;
}

void TransModule::closeMonitor()
{
    if( m_monitor ) m_monitor->close();
}

void TransModule::printOut( uint8_t data )
{
    if( m_capture ) capture( m_outBuffer, m_outDropped, data );
    if( m_monitor ) m_monitor->printOut( data );
}

void TransModule::printIn( uint8_t data )
{
    if( m_capture ) capture( m_inBuffer, m_inDropped, data );
    if( m_monitor ) m_monitor->printIn( data );
}

void TransModule::setMonitorTittle( QString t )
{
    if( m_monitor ) m_monitor->setWindowTitle( t+"-"+m_moduleName );
}

void TransModule::monitorClosed()
{
    m_monOpen = false;
}

