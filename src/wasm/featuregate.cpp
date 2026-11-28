/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include "featuregate.h"

FeatureGate* FeatureGate::self()
{
    static FeatureGate s;
    return &s;
}

FeatureGate::FeatureGate()
{
    loadFromSessionStorage();
}

void FeatureGate::loadFromSessionStorage()
{
#ifdef __EMSCRIPTEN__
    // emscripten_run_script_string is portable across all Emscripten
    // versions; the returned pointer stays valid long enough for
    // QString::fromUtf8 to copy.
    const char* raw = emscripten_run_script_string(
        "(function(){"
        "  try { return sessionStorage.getItem('simulide_features') || ''; }"
        "  catch(e){ return ''; }"
        "})()"
    );
    if( !raw || !*raw ) return;

    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson( QByteArray( raw ), &err );
    if( err.error != QJsonParseError::NoError || !doc.isObject() ){
        qWarning() << "FeatureGate: ignoring malformed sessionStorage[simulide_features]:"
                   << err.errorString();
        return;
    }
    QJsonObject obj = doc.object();

    if( obj.value("components").isArray() ){
        for( const QJsonValue& v : obj.value("components").toArray() )
            if( v.isString() ) m_components.insert( v.toString() );
    }
    if( obj.value("toolbar").isArray() ){
        for( const QJsonValue& v : obj.value("toolbar").toArray() )
            if( v.isString() ) m_toolbar.insert( v.toString() );
    }
    m_active = true;
    qInfo().noquote() << "FeatureGate: active —"
                      << m_components.size() << "components,"
                      << m_toolbar.size() << "toolbar actions allowed.";
#endif
}

bool FeatureGate::componentAllowed( const QString& type ) const
{
    // Empty allowlist (config absent, key missing, or `[]`) → allow all.
    // Non-empty allowlist → only listed types are visible.
    if( m_components.isEmpty() ) return true;
    return m_components.contains( type );
}

bool FeatureGate::toolbarAllowed( const QString& key ) const
{
    if( m_toolbar.isEmpty() ) return true;
    return m_toolbar.contains( key );
}
