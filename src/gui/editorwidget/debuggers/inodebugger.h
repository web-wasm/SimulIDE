/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QMap>

#include "avrgccdebugger.h"

class InoDebugger : public AvrGccDebugger
{
    public:
        InoDebugger( CodeEditor* parent, OutPanelText* outPane );
        ~InoDebugger();
        
        QString getBoard() { return m_board; }
        void setBoard( QString board );

        QString customBoard() { return m_customBoard; }
        void setCustomBoard( QString b ){ m_customBoard = b; }

        virtual QString toolPath() override { return m_arduinoPath; }
        virtual void setToolPath( QString path ) override;

        virtual bool upload() override;
        virtual int  compile( bool debug ) override;

        virtual void compilerProps() override;

#ifdef __EMSCRIPTEN__
        // Async Arduino library-name search for #include autocompletion.
        // Hits GET /esm-api/arduino/libraries/search?q=<query> and feeds the
        // result back to the editor. WASM only (uses emscripten_fetch).
        void fetchIncludeLibraries( const QString& query ) override;

        // Invoked (queued, on the Qt main thread) by the static fetch
        // callbacks once the search reply lands. Public so a free C
        // function can re-enter the instance via QPointer<InoDebugger>.
        void handleLibrarySearchResponse( const QByteArray& body,
                                          const QString&    error,
                                          const QString&    query );

        // Async resolve of a library's real header(s) by name, for libraries
        // whose index entry had no provides_includes. Hits
        // GET /esm-api/arduino/libraries/headers?name=<libName> (which installs
        // the library if needed) and feeds the headers back to the editor via
        // CodeEditor::setResolvedHeaders(). WASM only.
        void fetchLibraryHeaders( const QString& libName ) override;

        // Invoked (queued, on the Qt main thread) by the static fetch callback
        // once the headers reply lands. Public for the same re-entry reason as
        // handleLibrarySearchResponse().
        void handleLibraryHeadersResponse( const QByteArray& body,
                                           const QString&    error,
                                           const QString&    libName );
#endif

    protected:
        virtual bool postProcess() override;
        
    private:
        int m_version;
        int m_lastInoLine;
        int m_loopInoLine;
        
        QString m_arduinoPath;
        QString m_builder;
        QString m_sketchBook;
        QString m_customBoard;
        QString m_board;
        QString m_defaultBoards;
        QStringList m_userBoards;

        QMap<QString, QString> m_boardMap;
};
