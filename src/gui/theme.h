/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#ifndef THEME_H
#define THEME_H

#include <QColor>
#include <QString>
#include <QIcon>
#include <QPixmap>

// Central runtime theme state for SimulIDE's UI.
//
// Widget chrome is themed declaratively via resources/themes/{light,dark}.qss
// (generated from tokens.json). But the circuit canvas is painted in C++
// (CircuitView / Circuit::drawBackground) where QSS can't reach — so those
// colours live here instead, keyed off the same light/dark mode.
//
// This is also the single switch point the runtime theme toggle and the
// WASM jsbridge setTheme() build on: flip the mode, restyle, repaint.
class Theme
{
    public:
        enum Mode { Light, Dark };

        static Mode mode()    { return s_mode; }
        static bool isDark()  { return s_mode == Dark; }

        static void setMode( Mode m )            { s_mode = m; }
        static void setMode( const QString& name )            // "light" | "dark"
        { s_mode = ( name.compare("dark", Qt::CaseInsensitive) == 0 ) ? Dark : Light; }

        // The bundled monospace family's REAL registered name, captured from
        // QFontDatabase::addApplicationFont at startup (mainwindow). Naming a
        // family that isn't actually loaded (e.g. "Cascadia Code") makes Qt's
        // WASM matcher fall back to the proportional app font, which drifts the
        // hex viewer's columns — so callers use this guaranteed name instead.
        static QString monoFamily()
        { return s_monoFamily.isEmpty() ? QStringLiteral("monospace") : s_monoFamily; }
        static void setMonoFamily( const QString& f ) { s_monoFamily = f; }

        // Icon colour roles. Default is a soft, subtle grey (the
        // "soft and subtle" icon language) — active state is shown by the
        // button background, not by recolouring the glyph. Start/Stop are the
        // semantic exception: the run control is green, the stop control red,
        // because colour there signals the action.
        enum IconRole { IconDefault, IconStart, IconStop, IconDebug, IconActive, IconWarn };

        static QColor iconColor( IconRole role = IconDefault )
        {
            switch( role ){
                case IconStart: return isDark() ? QColor("#4ade80") : QColor("#22c55e"); // green = run (spec #22C55E)
                case IconStop:  return isDark() ? QColor("#f87171") : QColor("#ef4444"); // red  = stop (spec #EF4444)
                case IconDebug: return QColor("#F9B508");                                // yellow/amber = debug
                case IconActive: return QColor("#0E9BB0");                               // teal = active
                case IconWarn:  return isDark() ? QColor("#fbbf24") : QColor("#f59e0b"); // orange = pause (spec #F59E0B)
                default:        return isDark() ? QColor("#cccccc") : QColor("#595959"); // soft grey
            }
        }

        // Loads an SVG resource and returns a crisp QIcon. Lucide icons are
        // stroke-based with stroke="currentColor", recoloured live to
        // iconColor(role) for the active theme (so a theme switch re-tints
        // them). SVGs without currentColor (legacy filled icons) render
        // unchanged, so call sites route through this safely either way.
        static QIcon icon( const QString& resourcePath, IconRole role = IconDefault );

        // Recolours a Lucide/stroke SVG resource to an arbitrary colour and
        // rasterises it to a crisp (device-pixel-ratio aware) pixmap. Used for
        // editor file-type tab icons that need a specific muted tone rather than
        // one of the IconRole colours.
        static QPixmap coloredPixmap( const QString& resourcePath, const QColor& color,
                                      const QSize& size = QSize( 16, 16 ) );

        // Theme requested by the embedding page (WASM only): reads
        // sessionStorage["simulide_theme"] ("light" | "dark"). Returns an
        // empty string when not set, malformed, or on desktop builds — the
        // caller then falls back to the simulide.ini "theme" setting. Same
        // mechanism FeatureGate uses for sessionStorage["simulide_features"].
        static QString sessionTheme();

        // Canvas colours (painted in CircuitView::drawBackground and
        // Circuit::drawBackground). Kept faint so the circuit stays the hero.
        static QColor canvasBg()
        { return isDark() ? QColor( 26, 26, 26 )        // #1a1a1a near-black stage
                          : QColor( 255, 255, 255 ); }  // pure white (light canvas)

        // Subtle engineering grid — neutral dots at ~8% so they never overpower
        // the circuit (spec). Border/dot colour derives from #3B3B3B.
        static QColor gridDot()
        { return isDark() ? QColor( 255, 255, 255, 26 )  // ~10% white on dark
                          : QColor( 59, 59, 59, 20 ); }  // ~8% of #3B3B3B

        // Text painted directly on the circuit canvas (component id labels):
        // pure black on the light canvas, white on the dark canvas.
        static QColor canvasText()
        { return isDark() ? QColor("#ffffff") : QColor("#000000"); }

        // Primary surface, for the few spots that must colour via QPalette
        // instead of QSS (e.g. the top toolbar row, which hits a WASM Qt
        // hit-region bug when painted with QSS + WA_StyledBackground).
        // Mirrors the @bgSurface@ token in tokens.json.
        static QColor surface()
        { return isDark() ? QColor( 38, 38, 38 )         // #262626
                          : QColor( 255, 255, 255 ); }   // #ffffff

        // ---- Code editor palette ----
        // The editor text area is painted in C++ (QPalette + custom paintEvent),
        // so QSS can't reach it. These are the EXACT VS Code "Default Dark+" /
        // "Default Light+" workbench colour values, so the editor matches VS
        // Code 1:1 (no brand substitutions inside the code area).
        // EXACT VS Code Default Dark+ / Light+ values (2026-07-10 spec). The
        // editor text surface replicates VS Code 1:1; the surrounding workbench
        // chrome stays design-system themed.
        static QColor editorBg()              // editor.background
        { return isDark() ? QColor("#1e1e1e") : QColor("#ffffff"); }
        static QColor editorText()            // editor.foreground
        { return isDark() ? QColor("#d4d4d4") : QColor("#000000"); }
        static QColor editorCurrentLine()     // editor.lineHighlightBackground (no border)
        { return isDark() ? QColor("#2a2d2e") : QColor("#f5f5f5"); }
        static QColor editorGutterBg()        // editorGutter.background = editor.bg
        { return isDark() ? QColor("#1e1e1e") : QColor("#ffffff"); }
        static QColor editorGutterText()      // editorLineNumber.foreground
        { return isDark() ? QColor("#858585") : QColor("#237893"); }
        static QColor editorGutterCurrent()   // editorLineNumber.activeForeground
        { return isDark() ? QColor("#c6c6c6") : QColor("#0b216f"); }
        static QColor editorGutterBorder()    // vertical divider between gutter and text
        { return isDark() ? QColor("#33383f") : QColor("#d7dae0"); }
        static QColor editorGutterMapped()    // full-width gutter band on debugger-mapped lines
        { return isDark() ? QColor( 255, 255, 255, 18 ) : QColor( 0, 0, 0, 16 ); }
        static QColor editorSelection()       // editor.selectionBackground
        { return isDark() ? QColor("#264f78") : QColor("#add6ff"); }
        static QColor editorCaret()           // editorCursor.foreground
        { return isDark() ? QColor("#aeafad") : QColor("#000000"); }
        static QColor editorBracketMatch()    // editorBracketMatch.border (outline)
        { return isDark() ? QColor("#515c6a") : QColor("#b9b9b9"); }
        static QColor editorIndentGuide()     // editorIndentGuide.background
        { return isDark() ? QColor("#404040") : QColor("#d3d3d3"); }
        static QColor editorWordOccurrence()  // editor.wordHighlightBackground (translucent)
        { return isDark() ? QColor( 87, 87, 87, 184 ) : QColor( 87, 87, 87, 41 ); }
        static QColor editorWhitespace()      // editorWhitespace.foreground / invisibles
        { return isDark() ? QColor("#404040") : QColor("#d4d4d4"); }

        // Foreground colour for a syntax token, keyed by the .syntax rule role
        // name (case-insensitive). Falls back to editorText() for unknown roles.
        static QColor editorToken( const QString& role );
        // Font weight for a token category (spec: keywords 600, functions/types
        // 500, everything else 400). Returned as a QTextCharFormat weight int.
        static int    editorTokenWeight( const QString& role );

        // ---- Firmware hex viewer (CodeEditor in hex mode) ----
        // Bytes use editorText(); the address column + header are muted, the
        // ASCII gutter a distinct softer tone, so the eye separates the three
        // columns without heavy borders. The active byte/row use the brand accent.
        static QColor hexAddress()            // offset column + 00..0F header
        { return editorGutterText(); }        // neutral grey (#9b9b9b / #858585)
        static QColor hexAscii()              // ASCII gutter
        { return isDark() ? QColor("#9CA3AF") : QColor("#6B7280"); }
        static QColor hexRowHighlight()       // full-width hover/active row band
        { return editorCurrentLine(); }       // subtle (#f3f3f3 / #2a2a2a)
        static QColor hexByteAccent()         // hovered/selected byte + its ASCII char
        { return isDark() ? QColor("#0E9BB0") : QColor("#0A626F"); }   // brand accent
        static QColor hexByteAccentText()     // text on the accent chip
        { return QColor("#ffffff"); }

    private:
        static Mode s_mode;
        static QString s_monoFamily;
};

#endif
