/***************************************************************************
 *   Copyright (C) 2018 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <QCoreApplication>
#include <QPainter>
#include <QtMath>
//#include <QMediaDevices>
//#include <QAudioSink>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#include <emscripten/threading.h>
#include <cstdlib>
#include <cstring>

// EM_JS sidesteps EM_ASM's preprocessor-comma issue (commas in JS object
// literals would otherwise be parsed as macro argument separators).
//
// IMPORTANT: in multithread WASM the simulator runs runEvent on a Qt worker
// thread. Workers have no `window` and no Web Audio API. These EM_JS bodies
// are therefore invoked via emscripten_*_run_in_main_runtime_thread() so
// they execute on the main thread where DOM/Web Audio exist.
EM_JS(void, simulide_audio_init_js, (int sampleRate), {
    if( window.__simulide_audio ) return;
    try {
        var AC = window.AudioContext || window.webkitAudioContext;
        var ctx = new AC();
        window.__simulide_audio = { ctx: ctx, sampleRate: sampleRate, nextTime: 0 };
        console.log('[AO-WASM] AudioContext created, rate=' + ctx.sampleRate
                    + ' state=' + ctx.state);
        var resume = function(){
            if( window.__simulide_audio.ctx.state === 'suspended' )
                window.__simulide_audio.ctx.resume();
        };
        window.addEventListener('mousedown',  resume, { once: true });
        window.addEventListener('keydown',    resume, { once: true });
        window.addEventListener('touchstart', resume, { once: true });
    } catch(e) {
        console.error('[AO-WASM] AudioContext init failed:', e);
        window.__simulide_audio = null;
    }
});

EM_JS(void, simulide_audio_push_js, (const char* data, int size), {
    var A = window.__simulide_audio;
    if( !A ) return;
    var ctx = A.ctx;
    var buf = ctx.createBuffer( 1, size, A.sampleRate );
    var ch  = buf.getChannelData( 0 );
    for( var i = 0; i < size; ++i ) ch[i] = (HEAPU8[data + i] - 128) / 128.0;
    var node = ctx.createBufferSource();
    node.buffer = buf;
    node.connect( ctx.destination );
    var now = ctx.currentTime;
    if( A.nextTime < now ) A.nextTime = now;
    node.start( A.nextTime );
    A.nextTime += buf.duration;
});
#endif

#include "audio_out.h"
#include "connector.h"
#include "itemlibrary.h"
#include "propdialog.h"
#include "pin.h"
#include "label.h"
#include "simulator.h"

#include "doubleprop.h"
#include "boolprop.h"

#define tr(str) simulideTr("AudioOut",str)

Component* AudioOut::construct( QString type, QString id )
{ return new AudioOut( type, id ); }

LibraryItem* AudioOut::libraryItem()
{
    return new LibraryItem(
        tr("Audio Out"),
        "Other Outputs",
        "audio_out.svg",
        "AudioOut",
        AudioOut::construct);
}

AudioOut::AudioOut( QString type, QString id )
        : Component( type, id )
        , eResistor( id )
{
    m_area = QRect( -12, -24, 24, 40 );
    
    m_pin.resize( 2 );
    m_ePin[0] = m_pin[0] = new Pin( 180, QPoint(-16,-8), id+"-lPin", 0, this);
    m_pin[0]->setLabelColor( Qt::red );
    m_pin[0]->setFontSize( 9 );
    m_pin[0]->setLength( 6 );
    m_pin[0]->setSpace( 1.7 );
    m_pin[0]->setLabelText("+");

    m_ePin[1] = m_pin[1] = new Pin( 180, QPoint(-16,0), id+"-rPin", 1, this);
    m_pin[1]->setLabelColor( QColor( 0, 0, 0 ) );
    m_pin[1]->setFontSize( 9 );
    m_pin[1]->setLength( 6 );
    m_pin[1]->setSpace( 1.7 );
    m_pin[1]->setLabelText("–");  // U+2013

    setLabelPos(-20,-36, 0);
    
    m_admit = 1.0/8;
    m_impedance = 8;
    m_buzzer = false;
    m_audioOutput = nullptr;

#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    m_deviceinfo = QAudioDeviceInfo::defaultOutputDevice();
    if( m_deviceinfo.isNull() )
    {
        const auto deviceInfos = QAudioDeviceInfo::availableDevices( QAudio::AudioOutput );
        if( deviceInfos.isEmpty() )
        {
            qDebug() <<"   Error: No Audio Output Devices Found at all";
            qDebug() <<"Check that Qt5 multimedia & multimedia-plugins packages are installed";
        }else{
            qDebug() <<"   Error: No default Audio Output Device Found";
            qDebug() <<"Audio Output Devices available:";

            for( const QAudioDeviceInfo &deviceInfo : deviceInfos )
                qDebug() << "Device name: " << deviceInfo.deviceName();
        }
        qDebug() <<" ";
        return;
    }
    //int refreshPeriod = 10; // mS
    //int sampleRate    = 40000; // samples/S
    m_format = m_deviceinfo.preferredFormat();
    m_format.setCodec( "audio/pcm" );
    //m_format.setSampleRate( sampleRate );
    m_format.setChannelCount( 1 );
    m_format.setSampleSize( 8 );
    m_format.setSampleType( QAudioFormat::UnSignedInt );
    m_format.setByteOrder( QAudioFormat::LittleEndian );

    if( !m_deviceinfo.isFormatSupported( m_format ))
    {
        qDebug() << "Warning: Default format not supported - trying to use nearest";
        m_format = m_deviceinfo.nearestFormat( m_format );
        qDebug() << m_format.sampleRate() << m_format.channelCount()<<m_format.sampleSize();
    }
    m_audioOutput = new QAudioOutput( m_deviceinfo, m_format );
#else
    // Qt6: defer audio device probing & QAudioSink creation out of the
    // constructor — on WASM, QMediaDevices::defaultAudioOutput() blocks the
    // browser main thread on drop. initAudio() runs lazily on first stamp().
#endif

    addPropGroup( { tr("Main"), {
        new BoolProp<AudioOut>("Buzzer", tr("Buzzer"), ""
                              , this, &AudioOut::buzzer, &AudioOut::setBuzzer ),

        new DoubProp<AudioOut>("Impedance", tr("Impedance"), "Ω"
                              , this, &AudioOut::impedance, &AudioOut::setImpedance ),

        new DoubProp<AudioOut>("Frequency", tr("Frequency"), "Hz"
                              , this, &AudioOut::frequency, &AudioOut::setFrequency ),
    },0} );

    setPropStr( "Frequency", "1 kHz" );

    Simulator::self()->addToUpdateList( this );
}
AudioOut::~AudioOut()
{
    if( m_audioOutput ) delete m_audioOutput;
}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
void AudioOut::initAudio()
{
    if( m_audioInited ) return;
    m_audioInited = true; // run once even if it fails

#ifdef __EMSCRIPTEN__
    // WASM: bypass Qt multimedia entirely — both QMediaDevices and the
    // QAudioSink ctor block the browser main thread. The Web Audio API is
    // driven directly via the EM_JS bridge above. AudioContext auto-resumes
    // on the first user gesture; until then, queued buffers are silently
    // dropped by the browser, which is fine.
    m_format = QAudioFormat();
    m_format.setSampleRate( 8000 );
    m_format.setChannelCount( 1 );
    m_format.setSampleFormat( QAudioFormat::UInt8 );

    // Proxy to main thread: Web Audio API is only available there.
    emscripten_sync_run_in_main_runtime_thread( EM_FUNC_SIG_VI,
        (void*)simulide_audio_init_js, m_format.sampleRate() );
    m_wasmAudioReady = true;
#else
    m_deviceinfo = QMediaDevices::defaultAudioOutput();
    if( m_deviceinfo.isNull() )
    {
        const auto deviceInfos = QMediaDevices::audioOutputs();
        if( deviceInfos.isEmpty() )
        {
            qDebug() <<"   Error: No Audio Output Devices Found at all";
            qDebug() <<"Check that Qt6 multimedia packages are installed";
        }else{
            qDebug() <<"   Error: No default Audio Output Device Found";
            qDebug() <<"Audio Output Devices available:";
            for( const QAudioDevice &deviceInfo : deviceInfos )
                qDebug() << "Device name: " << deviceInfo.description();
        }
        return;
    }
    m_format = m_deviceinfo.preferredFormat();
    m_format.setChannelCount( 1 );
    m_format.setSampleFormat( QAudioFormat::UInt8 );

    if( !m_deviceinfo.isFormatSupported( m_format ))
    {
        qDebug() << "Warning: Default format not supported - using preferred format";
        m_format = m_deviceinfo.preferredFormat();
    }
    m_audioOutput = new QAudioSink( m_deviceinfo, m_format );
#endif
}
#endif

void AudioOut::initialize()
{
    m_dataBuffer.clear();
    Simulator::self()->cancelEvents( this );

#ifdef __EMSCRIPTEN__
    // WASM: no QAudioSink to stop/reset; AudioContext persists across
    // sim restarts and that's fine.
    return;
#else
    if( !m_audioOutput ) return;
    m_audioOutput->stop();
    m_audioOutput->reset();
#endif
}

void AudioOut::stamp()
{
    m_admit = m_buzzer ? 1e-4 : 1/m_impedance;
    eResistor::stamp();

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    initAudio(); // lazy first-time audio init (deferred from ctor for WASM)
#endif

#ifdef __EMSCRIPTEN__
    // WASM uses Web Audio JS bridge — no QAudioSink, fixed chunk size.
    if( !m_wasmAudioReady ) return;
    m_dataSize = 512; // ~64 ms at 8 kHz
    m_dataBuffer.clear();
    m_dataBuffer.reserve( m_dataSize );
    if( m_ePin[0]->isConnected() && m_ePin[1]->isConnected() )
        Simulator::self()->addEvent( 1, this );
    return;
#else
    if( !m_audioOutput ) return;

    m_audioBuffer = m_audioOutput->start();
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    m_dataSize    = m_audioOutput->periodSize();
#else
    m_dataSize    = m_audioOutput->bufferSize();
#endif
    m_dataBuffer.reserve( m_dataSize );

    if( m_ePin[0]->isConnected() && m_ePin[1]->isConnected() )
        Simulator::self()->addEvent( 1, this );
#endif
}

#ifdef __EMSCRIPTEN__
void AudioOut::wasmPushAudio( const char* data, int size )
{
    // Sync proxy: blocks this worker until main thread enqueues the buffer.
    // The data pointer stays valid for the duration because we're sync.
    // Audio chunks are ~64 ms apart at 8 kHz / 512 samples, so the cost of
    // a sync hop is negligible relative to the sample period.
    emscripten_sync_run_in_main_runtime_thread( EM_FUNC_SIG_VII,
        (void*)simulide_audio_push_js, (int)(intptr_t)data, size );
}
#endif

void AudioOut::updateStep()
{
    if( !m_changed ) return;
    m_changed = false;

    double admit = m_buzzer ? 1e-4 : 1/m_impedance;
    setAdmit( admit );
}

void AudioOut::runEvent()
{
    double voltPN = m_ePin[0]->getVoltage()-m_ePin[1]->getVoltage();
    int outVal = 128;

    if( m_buzzer){
        if( voltPN > 2.5 )
        {
            double stepsPC = 1e12/m_frequency;
            double time = Simulator::self()->circTime();
            time = remainder( time, stepsPC );
            time = qDegreesToRadians( time*360/stepsPC );

            outVal += sin( time )*128;
    }   }
    else outVal += voltPN*51;

    if     ( outVal > 255 ) outVal = 255;
    else if( outVal < 0 )   outVal = 0;

    m_dataBuffer.append( (char)outVal );

    if( m_dataBuffer.size() == m_dataSize )
    {
#ifdef __EMSCRIPTEN__
        wasmPushAudio( m_dataBuffer.data(), m_dataSize );
#else
        m_audioBuffer->write( m_dataBuffer.data(), m_dataSize );
#endif
        m_dataBuffer.clear();
    }
    double realSpeed = Simulator::self()->realSpeed();
    if( realSpeed < 1e-6 )
    {
        realSpeed = Simulator::self()->psPerSec();
        realSpeed /= 1e8;
    }
    realSpeed *= (1e12/10000);

    int sr = m_format.sampleRate();
    if( sr <= 0 ) sr = 8000; // safety: avoid divide-by-zero tight loop
    uint64_t nextEvent = realSpeed/sr;
    if( nextEvent == 0 ) nextEvent = 1; // never schedule with 0 delay
    Simulator::self()->addEvent( nextEvent, this ); // 25 us
}

void AudioOut::setImpedance( double i )
{
    m_impedance = i;
    m_changed = true;
    if( !Simulator::self()->isRunning() ) updateStep();
}

void AudioOut::setBuzzer( bool b )
{
    m_buzzer = b;
    m_changed = true;
    if( !Simulator::self()->isRunning() ) updateStep();
    updtProperties();
    update();
}

void AudioOut::slotProperties()
{
    Component::slotProperties();
    updtProperties();
}

void AudioOut::updtProperties()
{
    if( !m_propDialog ) return;
    m_propDialog->showProp("Frequency", m_buzzer );
    m_propDialog->showProp("Impedance", !m_buzzer );
    m_propDialog->adjustWidgets();
}

QPainterPath AudioOut::shape() const
{
    QPainterPath path;
    
    QVector<QPointF> points;
    points << QPointF(-10,-12 )
           << QPointF(-10, 4 )
           << QPointF( 0, 4 )
           << QPointF( 10, 16 )
           << QPointF( 10, -24 )
           << QPointF( 0, -12 )
           << QPointF(-10, -12 );
        
    path.addPolygon( QPolygonF(points) );
    path.closeSubpath();
    return path;
}

void AudioOut::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    if( m_buzzer)
    {
        p->drawChord( QRectF(-10,-24, 40, 40 ),-90*16,-180*16 );
    }
    else{
        static const QPointF points[7] = {
           QPointF(-10,-12 ),
           QPointF(-10,  4 ),
           QPointF(  0,  4 ),
           QPointF( 10, 16 ),
           QPointF( 10,-24 ),
           QPointF(  0,-12 ),
           QPointF(-10,-12 )
       };
       p->drawPolygon(points, 7);
    }

    // "X" overlay when audio is unavailable. On WASM the device handle is
    // intentionally null even when audio works, so use the readiness flag.
    bool audioUnavailable =
#ifdef __EMSCRIPTEN__
        ( m_audioInited && !m_wasmAudioReady );
#else
        m_deviceinfo.isNull();
#endif
    if( audioUnavailable ){
        p->drawLine(0,-8, 7, 0 );
        p->drawLine( 7,-8,0, 0 );
    }
    Component::paintSelected( p );
}
