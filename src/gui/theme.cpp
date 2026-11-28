/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QFile>
#include <QByteArray>
#include <QPainter>
#include <QFont>
#include <QPixmap>
#include <QPixmapCache>
#include <QIconEngine>
#include <QApplication>
#include <QSvgRenderer>

#include "theme.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

Theme::Mode Theme::s_mode = Theme::Light;
QString Theme::s_monoFamily;

// ThemedIconEngine — renders an SVG resource at paint time, recolouring its
// `currentColor` strokes to the *current* Theme::iconColor(). Because the
// colour is resolved on each paint (not baked once at construction), a live
// theme switch re-tints every icon automatically as widgets repaint — no
// registry of QActions, no manual setIcon() calls. Renders are cached in the
// global QPixmapCache keyed by path+colour+size so repeated paints are cheap.
class ThemedIconEngine : public QIconEngine
{
    public:
        ThemedIconEngine( const QString& path, Theme::IconRole role )
            : m_path( path ), m_role( role ) {}

        QIconEngine* clone() const override { return new ThemedIconEngine( m_path, m_role ); }

        void paint( QPainter* painter, const QRect& rect,
                    QIcon::Mode mode, QIcon::State state ) override
        {
            painter->drawPixmap( rect, pixmap( rect.size(), mode, state ) );
        }

        QPixmap pixmap( const QSize& size, QIcon::Mode mode, QIcon::State /*state*/ ) override
        {
            const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
            Theme::IconRole activeRole = (mode == QIcon::Disabled) ? Theme::IconDefault : m_role;
            if( mode == QIcon::Active && m_role == Theme::IconDefault )
            {
                activeRole = Theme::IconActive;
            }
            const QString colorName = Theme::iconColor( activeRole ).name();
            const QString key = m_path + "|" + colorName
                              + "|" + QString::number( size.width() )
                              + "x" + QString::number( size.height() )
                              + "@" + QString::number( dpr, 'f', 2 )
                              + "|m" + QString::number( int(mode) );

            QPixmap pm;
            if( QPixmapCache::find( key, &pm ) ) return pm;

            QFile f( m_path );
            if( !f.open( QIODevice::ReadOnly ) ) return QPixmap();
            QByteArray svg = f.readAll();
            f.close();
            // Legacy filled icons have no currentColor — render them as-is.
            if( svg.contains( "currentColor" ) )
                svg.replace( "currentColor", colorName.toUtf8() );

            QSvgRenderer renderer( svg );
            if( !renderer.isValid() ) return QPixmap();

            pm = QPixmap( size * dpr );
            pm.fill( Qt::transparent );
            QPainter p( &pm );
            p.setRenderHint( QPainter::Antialiasing, true );
            renderer.render( &p );
            p.end();
            pm.setDevicePixelRatio( dpr );

            if( mode == QIcon::Disabled ){       // engines must fade themselves
                QPixmap faded( pm.size() );
                faded.setDevicePixelRatio( dpr );
                faded.fill( Qt::transparent );
                QPainter fp( &faded );
                fp.setOpacity( 0.35 );
                fp.drawPixmap( 0, 0, pm );
                fp.end();
                pm = faded;
            }
            QPixmapCache::insert( key, pm );
            return pm;
        }

    private:
        QString         m_path;
        Theme::IconRole m_role;
};

QIcon Theme::icon( const QString& resourcePath, IconRole role )
{
    return QIcon( new ThemedIconEngine( resourcePath, role ) );
}

QPixmap Theme::coloredPixmap( const QString& resourcePath, const QColor& color, const QSize& size )
{
    QFile file( resourcePath );
    if( !file.open( QIODevice::ReadOnly ) ) return QPixmap();
    QByteArray svg = file.readAll();
    file.close();

    // Recolour both Lucide's stroke="currentColor" and the legacy #999999
    // placeholder (stroke or fill) to the requested colour.
    const QByteArray hex = color.name( QColor::HexRgb ).toUtf8();
    svg.replace( "stroke=\"currentColor\"", "stroke=\""+hex+"\"" );
    svg.replace( "stroke=\"#999999\"",      "stroke=\""+hex+"\"" );
    svg.replace( "fill=\"currentColor\"",   "fill=\""+hex+"\"" );
    svg.replace( "fill=\"#999999\"",        "fill=\""+hex+"\"" );

    QSvgRenderer renderer( svg );
    if( !renderer.isValid() ) return QPixmap();

    const qreal dpr = qApp ? qApp->devicePixelRatio() : 1.0;
    QPixmap pm( size * dpr );
    pm.setDevicePixelRatio( dpr );
    pm.fill( Qt::transparent );
    QPainter p( &pm );
    p.setRenderHint( QPainter::Antialiasing, true );
    renderer.render( &p );
    return pm;
}

QColor Theme::editorToken( const QString& role )
{
    const QString r = role.toLower();
    const bool dark = isDark();

    // Map the finite set of .syntax rule roles to VS Code Light+ / Dark+ token
    // colours. Grouped so every language's rule names land on a sensible colour.
    auto C = [&]( const char* d, const char* l ){ return QColor( dark ? d : l ); };

    // Control keywords / preprocessor / decorators (purple).
    if( r == "keyword2" || r == "control" || r.startsWith("preproc")
     || r.startsWith("preprocessor") || r.startsWith("directive")
     || r == "decorator" )
        return C("#c586c0", "#af00db");

    // Keywords / storage / modifiers / asm instructions / booleans (blue).
    if( r.startsWith("keyword") || r.startsWith("storage") || r.startsWith("modifier")
     || r.startsWith("instruction") || r == "boolean" )
        return C("#569cd6", "#0000ff");

    // Types / classes / interfaces / enums / namespaces / script objects (teal).
    if( r == "type" || r.startsWith("data") || r == "class" || r == "interface"
     || r == "enum" || r == "namespace" || r == "object" || r == "extratype" )
        return C("#4ec9b0", "#267f99");

    // Functions / methods.
    if( r.startsWith("function") || r == "method" )
        return C("#dcdcaa", "#795e26");

    // Constants / enum members / addresses (bright blue).
    if( r == "constant" || r == "enummember" || r == "address"
     || r.startsWith("label") || r == "target" )
        return C("#4fc1ff", "#0070c1");

    // Strings / attribute + css + json values.
    if( r.startsWith("quotation") || r.startsWith("string") || r == "value"
     || r == "attributevalue" || r == "cssvalue" || r == "jsonvalue" )
        return C("#ce9178", "#a31515");

    // Numbers (+ Intel-HEX byte-count/checksum).
    if( r.startsWith("number") || r == "bytecount" || r == "checksum" )
        return C("#b5cea8", "#098658");

    // Variables / parameters / properties / members.
    if( r == "variable" || r == "parameter" || r == "property" || r == "member" )
        return C("#9cdcfe", "#001080");

    // Comments.
    if( r.contains("comment") )               return C("#6a9955", "#008000");

    // HTML / XML tags & elements.
    if( r.contains("tag") || r.startsWith("element") || r.startsWith("elname")
     || r.startsWith("elend") )
        return C("#569cd6", "#800000");

    // Regular expressions.
    if( r.startsWith("regex") )               return C("#d16969", "#811f3f");
    // Escape characters.
    if( r == "escape" )                       return C("#d7ba7d", "#ee0000");

    // Invalid / deprecated.
    if( r == "invalid" )                      return C("#f44747", "#cd3131");
    if( r == "deprecated" )                   return C("#808080", "#808080");

    // Operators / delimiters / punctuation / brackets / symbols.
    if( r == "symbol" || r == "operator" || r == "delimiter"
     || r == "punctuation" || r == "bracket" )
        return C("#d4d4d4", "#000000");

    return editorText();
}

int Theme::editorTokenWeight( const QString& /*role*/ )
{
    // VS Code Default Dark+/Light+ uses a single weight (400) for all tokens —
    // no bold keywords. Kept as a function so the highlighter wiring is stable.
    return QFont::Normal;
}

QString Theme::sessionTheme()
{
#ifdef __EMSCRIPTEN__
    // emscripten_run_script_string is portable across all Emscripten
    // versions; the returned pointer stays valid long enough for
    // QString::fromUtf8 to copy. Mirrors FeatureGate::loadFromSessionStorage.
    const char* raw = emscripten_run_script_string(
        "(function(){"
        "  try { return sessionStorage.getItem('simulide_theme') || ''; }"
        "  catch(e){ return ''; }"
        "})()"
    );
    if( raw && *raw ){
        const QString s = QString::fromUtf8( raw ).trimmed().toLower();
        if( s == "dark" || s == "light" ) return s;
    }
#endif
    return QString();
}
