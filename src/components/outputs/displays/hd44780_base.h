/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "component.h"
#include "e-element.h"
#include "pin.h"

class Hd44780_Base : public Component
{
    public:
        Hd44780_Base( QString type, QString id );
        ~Hd44780_Base();

        int cols() { return m_cols; }
        void setCols( int cols );
        
        int rows() { return m_rows; }
        void setRows( int rows );

        void init();

        void showPins( bool show );
        
        virtual void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w );

        // The backlit glass drawn in paint() — the rounded rect inside the
        // black bezel, one character-cell margin around the text grid.
        QRectF screenRect() override
        { return QRectF( 8, -(25+m_imgHeight), m_imgWidth+4, m_imgHeight+4 ); }

        // What the glass currently reads: one string per row, m_cols wide.
        // Blank while the display is off, exactly as paint() renders it.
        //
        // The font is the stock HD44780 A00 ROM, so this is NOT plain ASCII:
        // 0x5C is the yen sign, 0x7E/0x7F are arrows, 0xA1-0xDF is half-width
        // katakana and 0xE0-0xFF a Greek/maths block — all mapped to their
        // real Unicode characters. Cells showing a CGRAM glyph (code < 8) come
        // back as U+E000 + slot, one Private Use code point per custom glyph,
        // because a sketch-defined bitmap has no character it corresponds to.
        QStringList screenText() override;

        // The eight CGRAM glyphs as bitmaps: 8 rows of 5 '0'/'1' chars joined
        // by '/', MSB leftmost. This is the only way to recover what a display
        // driven by a custom font (Devanagari, Cyrillic, bar-graph segments)
        // is actually showing — screenText() can only say WHICH slot each cell
        // uses, not what its glyph looks like.
        QStringList cgramGlyphs();

        // The same grid as raw HD44780 character codes, row-major
        // (rows*cols entries) — CGRAM glyphs (< 8) and the extended ROM
        // survive here even though screenText() cannot represent them.
        QVector<int> screenCodes();

        bool displayOn() override { return m_dispOn != 0; }

        // Where the cursor sits in the visible grid, or (-1,-1) when the
        // DDRAM address is scrolled off screen. x() is the column.
        QPoint cursorPos();
        bool   cursorVisible() { return m_cursorOn != 0; }
        bool   cursorBlinking(){ return m_blinking; }
        
    protected:
        // DDRAM address of the visible cell at (row, col), accounting for the
        // controller's two-block line layout and the current display shift.
        // Used by both paint() and screenText() so they cannot disagree.
        int ddramAddr( int row, int col );

        // Repaint gate, called from the subclasses' updateStep() each GUI
        // tick: true only when the visible state changed. Also advances the
        // cursor-blink phase and detects run-state changes (paint colors
        // differ idle vs running) — both used to rely on being repainted
        // every tick.
        bool needsRepaint();

        void clearDDRAM();
        void clearLcd();
        void writeData( int data );
        void proccessCommand( int command );
        void functionSet( int data );
        void C_D_Shift( int data );
        void dispControl( int data );
        void entryMode( int data );
        void cursorHome();
        void setDDaddr( int addr );
        void setCGaddr( int addr );
        
        QImage m_fontImg;          //Characters image

        int m_DDram[80];           //80 DDRAM
        int m_CGram[64];           //64 CGRAM
        
        int m_rows;
        int m_cols;
        int m_imgWidth;
        int m_imgHeight;
        
        int m_cursPos;
        int m_shiftPos;
        int m_direction;
        int m_shiftDisp;
        int m_dispOn;
        int m_cursorOn;
        int m_cursorBlink;
        int m_dataLength;
        //int m_dispLines;
        int m_lineLength;
        int m_DDaddr;
        int m_CGaddr;
        int m_nibble;
        int m_input;
        
        bool m_lastClock;
        bool m_writeDDRAM;
        bool m_blinking;

        bool m_dirty = true;        // visible state changed since last repaint
        bool m_lastRunning = false; // sim run-state at last repaint check

        uint64_t m_lastCircTime;

        //Inputs
        Pin* m_pinRS;
        Pin* m_pinRW;
        Pin* m_pinEn;
        std::vector<Pin*> m_dataPin;
};
