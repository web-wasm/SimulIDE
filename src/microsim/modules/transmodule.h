/***************************************************************************
 *   Copyright (C) 2026 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QByteArray>
#include <QString>

class SerialMonitor;

class TransModule
{
    public:
        TransModule( QString name );
        ~TransModule();

        QString moduleName() { return m_moduleName; }

        void printOut( uint8_t data );
        void printIn( uint8_t data );

        bool monitorOpen() { return m_monOpen; }

        void closeMonitor();
        void openMonitor( QString id, int num=0, bool send=false );
        void setMonitorTittle( QString t );
        virtual void monitorClosed();

        // ---- Headless capture -----------------------------------------
        //
        // When enabled, every byte crossing this endpoint is recorded here
        // whether or not a monitor window is open. A parent driving the
        // simulation through the JS bridge has no window at all, and still has
        // to be able to read what the firmware printed — see
        // SimulIDEBridge::readSerial.
        //
        // OFF by default, switched on per endpoint by enableCapture(). Every
        // TransModule subclass funnels through printIn/printOut — McuSpi,
        // McuTwi, McuUsart, SdCard, OledController, I2CRam, OneWire, Esp01 —
        // and a display driven over SPI pushes a byte per pixel through it.
        // Capturing unconditionally would put two QByteArray appends in that
        // hot path and pin 2*m_maxCapture bytes of wasm heap per peripheral,
        // for buffers nothing can read: only the endpoints the bridge exposes
        // are ever consumed. An endpoint that turns this on is also
        // responsible for calling clearBuffers() on stamp(), so a reading
        // always belongs to the current run.
        //
        // Direction follows printIn/printOut, which is the monitor's own
        // convention and is stated from the ENDPOINT's point of view:
        //   inBuffer  — bytes this endpoint RECEIVED, i.e. what the MCU sent.
        //               This is "what the sketch printed", and the one a
        //               testbench asserts on.
        //   outBuffer — bytes this endpoint SENT to the MCU.
        //
        // Capped rather than unbounded: a sketch printing in a tight loop for a
        // long run would otherwise grow these without limit inside a wasm heap.
        // Once full the OLDEST half is discarded, because the interesting part
        // of a serial log is almost always the end, and the count of discarded
        // bytes is reported so a reader is never silently shown a partial log.
        const QByteArray& inBuffer()  const { return m_inBuffer; }
        const QByteArray& outBuffer() const { return m_outBuffer; }
        uint64_t inDropped()  const { return m_inDropped; }
        uint64_t outDropped() const { return m_outDropped; }
        bool captureEnabled() const { return m_capture; }
        void enableCapture( bool en ) { m_capture = en; }
        void clearBuffers();

    protected:
        void capture( QByteArray& buf, uint64_t& dropped, uint8_t data );

        static const int m_maxCapture = 65536;

        QString m_moduleName;

        bool m_monOpen;

        SerialMonitor* m_monitor;

        bool       m_capture;
        QByteArray m_inBuffer;
        QByteArray m_outBuffer;
        uint64_t   m_inDropped;
        uint64_t   m_outDropped;
};
