/***************************************************************************
 *   Minimal ZIP writer companion to qzipreader.cpp                        *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDateTime>
#include <string.h>
#include <zlib.h>

#include "qzipwriter.h"

static inline void writeU16( QByteArray& b, quint16 v )
{
    b.append( char( v & 0xff ) );
    b.append( char( (v >> 8) & 0xff ) );
}

static inline void writeU32( QByteArray& b, quint32 v )
{
    writeU16( b, quint16( v & 0xffff ) );
    writeU16( b, quint16( (v >> 16) & 0xffff ) );
}

// Raw deflate (no zlib header), as required inside zip entries.
// Returns empty on failure or empty input; caller falls back to stored.
static QByteArray deflateRaw( const QByteArray& in )
{
    if( in.isEmpty() ) return QByteArray();

    uLong bound = compressBound( (uLong)in.size() );
    QByteArray out( (int)bound, Qt::Uninitialized );

    z_stream s;
    memset( &s, 0, sizeof(s) );
    if( deflateInit2( &s, Z_DEFAULT_COMPRESSION, Z_DEFLATED,
                      -MAX_WBITS, 8, Z_DEFAULT_STRATEGY ) != Z_OK )
        return QByteArray();

    s.next_in   = (Bytef*)in.constData();
    s.avail_in  = (uInt)in.size();
    s.next_out  = (Bytef*)out.data();
    s.avail_out = (uInt)out.size();

    int res = deflate( &s, Z_FINISH );
    deflateEnd( &s );
    if( res != Z_STREAM_END ) return QByteArray();

    out.resize( (int)s.total_out );
    return out;
}

qZipWriter::qZipWriter()
{
    // One timestamp for the whole archive (DOS format, 2s resolution)
    QDateTime now = QDateTime::currentDateTime();
    QDate d = now.date();
    QTime t = now.time();
    int year = d.year() < 1980 ? 1980 : d.year();
    m_dosDate = quint16( ((year-1980) << 9) | (d.month() << 5) | d.day() );
    m_dosTime = quint16( (t.hour() << 11) | (t.minute() << 5) | (t.second()/2) );
}

void qZipWriter::addFile( const QString& path, const QByteArray& data )
{
    Entry e;
    e.name       = path;
    e.uncompSize = quint32( data.size() );
    e.crc        = quint32( ::crc32( 0, (const Bytef*)data.constData(), (uInt)data.size() ) );

    QByteArray comp = deflateRaw( data );
    if( !comp.isEmpty() && comp.size() < data.size() ) e.method = 8; // deflate
    else{                                              e.method = 0; // stored
        comp = data;
    }
    e.compSize = quint32( comp.size() );
    e.offset   = quint32( m_data.size() );

    QByteArray name = path.toUtf8();

    writeU32( m_data, 0x04034b50 );      // local file header signature
    writeU16( m_data, 20 );              // version needed to extract
    writeU16( m_data, 0x0800 );          // flags: UTF-8 file names
    writeU16( m_data, e.method );
    writeU16( m_data, m_dosTime );
    writeU16( m_data, m_dosDate );
    writeU32( m_data, e.crc );
    writeU32( m_data, e.compSize );
    writeU32( m_data, e.uncompSize );
    writeU16( m_data, quint16( name.size() ) );
    writeU16( m_data, 0 );               // extra field length
    m_data.append( name );
    m_data.append( comp );

    m_entries.append( e );
}

QByteArray qZipWriter::zipData() const
{
    QByteArray out = m_data;
    quint32 cdOffset = quint32( out.size() );

    for( const Entry& e : m_entries )
    {
        QByteArray name = e.name.toUtf8();

        writeU32( out, 0x02014b50 );     // central directory header signature
        // "version made by" host = 3 (Unix): qZipReader takes isFile/isDir
        // from the unix mode in the external attributes high word, so a
        // non-unix host value would make every entry read as "not a file".
        writeU16( out, (3 << 8) | 20 );
        writeU16( out, 20 );             // version needed to extract
        writeU16( out, 0x0800 );         // flags: UTF-8 file names
        writeU16( out, e.method );
        writeU16( out, m_dosTime );
        writeU16( out, m_dosDate );
        writeU32( out, e.crc );
        writeU32( out, e.compSize );
        writeU32( out, e.uncompSize );
        writeU16( out, quint16( name.size() ) );
        writeU16( out, 0 );              // extra field length
        writeU16( out, 0 );              // comment length
        writeU16( out, 0 );              // disk number start
        writeU16( out, 0 );              // internal attributes
        writeU32( out, quint32(0100644) << 16 ); // external: unix regular file rw-r--r--
        writeU32( out, e.offset );
        out.append( name );
    }
    quint32 cdSize = quint32( out.size() ) - cdOffset;

    writeU32( out, 0x06054b50 );         // end of central directory
    writeU16( out, 0 );                  // disk number
    writeU16( out, 0 );                  // central directory disk
    writeU16( out, quint16( m_entries.size() ) );
    writeU16( out, quint16( m_entries.size() ) );
    writeU32( out, cdSize );
    writeU32( out, cdOffset );
    writeU16( out, 0 );                  // comment length

    return out;
}
