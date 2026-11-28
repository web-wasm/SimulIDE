/***************************************************************************
 *   Minimal ZIP writer companion to qzipreader.h                          *
 *                                                                         *
 *   Produces standard .zip archives (deflate or stored entries) that are  *
 *   readable by qZipReader and by external tools. Used by the Save        *
 *   Project feature to bundle the circuit + MCU folders for download.     *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef QZIPWRITER_H
#define QZIPWRITER_H

#include <QByteArray>
#include <QString>
#include <QList>

class qZipWriter
{
    public:
        qZipWriter();

        // Add one file entry. path uses '/' separators and must be relative
        // (e.g. "circuit.sim2" or "Uno-2/Uno-2.ino").
        void addFile( const QString& path, const QByteArray& data );

        // Finalize: returns the complete archive bytes
        // (local entries + central directory + end record).
        QByteArray zipData() const;

        int count() const { return m_entries.size(); }

    private:
        struct Entry {
            QString name;
            quint32 crc;
            quint32 compSize;
            quint32 uncompSize;
            quint32 offset;
            quint16 method; // 0 = stored, 8 = deflate
        };

        quint16 m_dosTime;
        quint16 m_dosDate;
        QByteArray m_data;      // concatenated local headers + file data
        QList<Entry> m_entries;
};

#endif // QZIPWRITER_H
