/***************************************************************************
 *   Copyright (C) 2016 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <QPainter>

#include "connector.h"
#include "simulator.h"
#include "hd44780_base.h"
#include "utils.h"

Hd44780_Base::Hd44780_Base( QString type, QString id )
            : Component( type, id )
            , m_fontImg( ":font2.png" )
{
    m_graphical = true;
    
    m_rows = 2;
    m_cols = 16;

    setLabelPos( 70,-82, 0);
    setShowId( false );
}
Hd44780_Base::~Hd44780_Base(){}

void Hd44780_Base::init()
{
    m_lastCircTime = Simulator::self()->circTime();
    m_lastClock = false;
    m_writeDDRAM = true;
    m_blinking = false;
    m_cursPos     = 0;
    m_shiftPos    = 0;
    m_direction   = 1;
    m_shiftDisp   = 0;
    m_dispOn      = 0;
    m_cursorOn    = 0;
    m_cursorBlink = 0;
    m_dataLength  = 8;
    m_lineLength  = 80;
    m_nibble      = 0;
    m_input = 0;
    
    m_DDaddr = 0;
    m_CGaddr = 0;
    
    m_imgWidth  = (m_cols*6-1)*2;
    m_imgHeight = (m_rows*9-1)*2;
    m_area = QRectF( 0, -(m_imgHeight+33), m_imgWidth+20, m_imgHeight+33 );
    setTransformOriginPoint( toGrid( m_area.center() ));

    m_dirty = true;
    clearLcd();
}

// Called from the subclasses' updateStep(). See header comment.
bool Hd44780_Base::needsRepaint()
{
    bool running = Simulator::self()->isRunning();
    if( running != m_lastRunning ){ m_lastRunning = running; m_dirty = true; }

    if( m_dispOn && m_cursorBlink )   // Advance the cursor-blink phase (this
    {                                 // used to happen inside paint())
        uint64_t circTime = Simulator::self()->circTime();
        if( circTime-m_lastCircTime >= 409600*1e6 )  // Blink period = 409.6 ms
        {
            m_lastCircTime = circTime;
            m_blinking = !m_blinking;
            m_dirty = true;
        }
    }
    else if( m_blinking ){ m_blinking = false; m_dirty = true; }

    bool dirty = m_dirty;
    m_dirty = false;
    return dirty;
}

void Hd44780_Base::writeData( int data )
{
    m_dirty = true;
    if( m_writeDDRAM )                                 // Write to DDRAM
    {
        m_DDram[m_DDaddr] = data;
        m_DDaddr += m_direction;
        
        if( m_DDaddr > 79 ) m_DDaddr = 0;
        if( m_DDaddr < 0 )  m_DDaddr = 79;
        
        if( m_shiftDisp )
        {
            m_shiftPos += m_direction;
            int lineEnd = m_lineLength-1;

            if( m_shiftPos>lineEnd ) m_shiftPos = 0;
            if( m_shiftPos<0 )       m_shiftPos = lineEnd;
    }   }
    else{                                             // Write to CGRAM
        m_CGram[m_CGaddr] = data;
        m_CGaddr += 1;
        
        if( m_CGaddr > 63 ) m_CGaddr = 0;
}   }

void Hd44780_Base::proccessCommand( int command )
{
    //qDebug() << "Hd44780_Base::proccessCommand: " << command;
    if( command == 0 )  return;
    m_dirty = true; // every command below changes something visible (cursor,
                    // shift, on/off, blink, addressing for the next write)
    if( command & 128){ setDDaddr( command-128 );return; } //1....... Set DDRAM address    Sets the DDRAM address. DDRAM data are sent and received after this setting 37 μs
    if( command & 64) { setCGaddr( command-64 ); return; } //01...... Set CGRAM address    Sets the CGRAM address. CGRAM data are sent and received after this setting 37 μs
    if( command & 32) { functionSet( command );  return; } //001..... Function set         Sets interface data length(DL), nº of display line(N), and character font(F) 37 μs
    if( command & 16) { C_D_Shift( command );    return; } //0001.... Cursor/display shift Sets cursor-move or display-shift(S/C), shift direction(R/L). DDRAM unchanged 37 μs
    if( command & 8 ) { dispControl( command );  return; } //00001... Display on/off       Sets on/off of all display(D), cursor on/off(C), blink of cursor position character(B) 37 μs
    if( command & 4 ) { entryMode( command );    return; } //000001.. Entry mode set       Sets cursor move direction(I/D); Shift the display(S). Performed during data read/write. 37 μs
    if( command & 2 ) { cursorHome();            return; } //0000001. Cursor home          Cursor to home position. Returns display being shifted to original position. DDRAM unchanged. 1.52 ms
    if( command & 1 ) { clearLcd();              return; } //00000001 Clear display        Clears display and returns cursor to the home position (address 0). 1.52 ms
}

void Hd44780_Base::functionSet( int data )
{
    if( data & 16 ) m_dataLength = 8;    // Data Length
    else            m_dataLength = 4;
    
    if( data & 8 ) m_lineLength = 40;    // Display Lines 
    else           m_lineLength = 80;
    
    // Sets the character font.
    //if( data & 4 ) ;
    //else            ;
    //qDebug()<<m_dataLength<<m_lineLength<<(data & 16);
}
  
void Hd44780_Base::C_D_Shift( int data )
{
    int dir = 1;                    // Move Right/Left
    if( data & 4 ) dir = -1;

    if( data & 8 )                  // Shift Display
    {
        m_shiftPos += dir;
        int lineEnd = m_lineLength-1;

        if( m_shiftPos > lineEnd ) m_shiftPos = 0;
        if( m_shiftPos < 0       ) m_shiftPos = lineEnd;
    }
    else                            // Shift Cursor
    {
        m_DDaddr -= dir;

        if( m_DDaddr > 79 ) m_DDaddr = 0;
        if( m_DDaddr < 0 )  m_DDaddr = 79;
    }
}

void Hd44780_Base::dispControl( int data )
{
    if( data & 4 ) m_dispOn = 1;         // Display On/Off
    else           m_dispOn = 0;
    
    if( data & 2 ) m_cursorOn = 1;       // Cursor On/Off
    else           m_cursorOn = 0;
    
    if( data & 1 ) m_cursorBlink = 1;    // Cursor Blink
    else           m_cursorBlink = 0;
}

void Hd44780_Base::entryMode( int data )
{
    // Cursor move left/right
    if( data & 2 ) m_direction = 1;
    else           m_direction = -1;
    
    // Shift Display
    if( data & 1 ) m_shiftDisp = 1;
    else           m_shiftDisp = 0;
}

void Hd44780_Base::clearLcd()
{
    clearDDRAM();
    cursorHome();
}

void Hd44780_Base::cursorHome()
{
    setDDaddr( 0 );
    m_cursPos  = 0;
    m_shiftPos = 0;
}

void Hd44780_Base::setDDaddr( int addr )
{
    if( (m_lineLength==40) && (addr>63) ) addr -= 24;
    m_DDaddr = addr & 0b01111111;
    
    m_writeDDRAM = true;
}

void Hd44780_Base::setCGaddr( int addr )
{
    m_CGaddr = addr & 0b00111111;
    m_writeDDRAM = false;
}

void Hd44780_Base::clearDDRAM()
{
    for(int i=0; i<80; i++) m_DDram[i] = 32;
}

void Hd44780_Base::setCols( int cols )
{
    if( cols > 20 ) cols = 20;
    if( cols < 8 ) cols = 8;
    m_cols = cols;
    init();
}

void Hd44780_Base::setRows( int rows )
{
    if( rows > 4 ) rows = 4;
    if( rows < 1 ) rows = 1;
    m_rows = rows;
    init();
}

void Hd44780_Base::showPins( bool show )
{
    m_pinRS->setVisible( show );
    m_pinRW->setVisible( show );
    m_pinEn->setVisible( show );
    
    for( int i=0; i<8; i++ ) m_dataPin[i]->setVisible( show );
}

// ---------------------------------------------------------------------------
// Screen readback
// ---------------------------------------------------------------------------

// Character code -> the Unicode character that glyph actually draws.
//
// The font atlas (:font2.png, 256 glyphs of 10x16) is the stock HD44780 A00
// ROM, which is NOT Latin-1 and not quite ASCII either: 0x5C is the yen sign,
// 0x7E/0x7F are arrows, 0xA1-0xDF is half-width katakana and 0xE0-0xFF is a
// Greek/maths block. Mapping only 0x20-0x7E and calling the rest "unknown"
// turned readable katakana into a row of replacement characters, so the whole
// table is spelled out here.
//
// Codes the atlas leaves blank (0x08-0x1F, 0x80-0xA0) come back as a space:
// screenText() reports what the glass READS, and a blank cell reads as blank.
// Nothing is lost — screenCodes() still carries the exact byte.
static QChar hd44780RomChar( int code )
{
    // A00's Greek / maths / currency block. Best-effort single code points:
    // a few cells (0xE9 "⁻¹", 0xF8 "x̄") are two-glyph forms in the ROM with no
    // single Unicode equivalent, so they take the closest base character.
    static const ushort symbols[32] = {
        0x03B1, 0x00E4, 0x03B2, 0x03B5, 0x00B5, 0x03C3, 0x03C1, 0x0067, // E0-E7
        0x221A, 0x207B, 0x0237, 0x02E3, 0x00A2, 0x00A3, 0x00F1, 0x00F6, // E8-EF
        0x0070, 0x0071, 0x03B8, 0x221E, 0x03A9, 0x00FC, 0x03A3, 0x03C0, // F0-F7
        0x0078, 0x0079, 0x5343, 0x4E07, 0x5186, 0x00F7, 0x0020, 0x2588  // F8-FF
    };

    if( code == 0x5C ) return QChar( 0x00A5 );                 // ¥, not backslash
    if( code == 0x7E ) return QChar( 0x2192 );                 // →
    if( code == 0x7F ) return QChar( 0x2190 );                 // ←
    if( code >= 0x20 && code <= 0x7D ) return QChar( code );   // plain ASCII

    // Half-width katakana, contiguous with Unicode's own block.
    if( code >= 0xA1 && code <= 0xDF ) return QChar( 0xFF61 + (code - 0xA1) );

    if( code >= 0xE0 && code <= 0xFF ) return QChar( symbols[code - 0xE0] );

    return QChar( ' ' );                                       // blank in the ROM
}

//
// The DDRAM address of a visible cell is NOT row*cols+col: the controller maps
// row 2 onto the second half of each line's 40-byte block, and the display
// shift (m_shiftPos) slides the window over that block, wrapping at the line
// boundary. ddramAddr() is that mapping, lifted verbatim out of paint() so the
// two can never disagree about which byte a cell shows.
int Hd44780_Base::ddramAddr( int row, int col )
{
    int mem_pos = 0;
    if( row < 2 ) mem_pos += row*40+col;
    else          mem_pos += (row-2)*40+20+col;

    int lineEnd   = 79;
    int lineStart = 0;
    if( m_lineLength == 40 ){
        if( mem_pos < 40 ) lineEnd   = 39;
        else               lineStart = 40;
    }
    mem_pos += m_shiftPos;
    if( mem_pos > lineEnd   ) mem_pos -= m_lineLength;
    if( mem_pos < lineStart ) mem_pos += m_lineLength;

    return mem_pos;
}

QVector<int> Hd44780_Base::screenCodes()
{
    QVector<int> codes;
    codes.reserve( m_rows*m_cols );

    for( int row=0; row<m_rows; row++ )
        for( int col=0; col<m_cols; col++ )
        {
            int addr = ddramAddr( row, col );
            // Guard: a corrupt shift/length combination must not index outside
            // the 80-byte DDRAM. Report a blank rather than reading garbage.
            codes.append( (addr >= 0 && addr < 80) ? m_DDram[addr] : 0x20 );
        }
    return codes;
}

QStringList Hd44780_Base::screenText()
{
    QStringList lines;
    // An unpowered panel shows nothing, whatever DDRAM holds — same rule
    // paint() applies before it rasterises any character.
    if( !m_dispOn ){
        for( int row=0; row<m_rows; row++ ) lines.append( QString( m_cols, ' ' ) );
        return lines;
    }

    const QVector<int> codes = screenCodes();
    for( int row=0; row<m_rows; row++ )
    {
        QString line;
        line.reserve( m_cols );
        for( int col=0; col<m_cols; col++ )
        {
            int code = codes.at( row*m_cols + col );

            // Codes below 8 are CGRAM: glyphs the sketch uploaded itself, so
            // there is no character they "are" — a Devanagari or Cyrillic
            // font built out of custom glyphs is just eight 5x8 bitmaps as far
            // as the controller is concerned. Each slot gets its own Private
            // Use code point (U+E000 + slot) so the cells stay distinct and
            // stable instead of collapsing into identical replacement marks;
            // cgramGlyphs() hands back the actual bitmaps to draw or match.
            if( code < 8 ) line.append( QChar( 0xE000 + code ) );
            else           line.append( hd44780RomChar( code ) );
        }
        lines.append( line );
    }
    return lines;
}

QStringList Hd44780_Base::cgramGlyphs()
{
    // 8 slots x 8 bytes, low 5 bits per byte = one pixel row, MSB leftmost —
    // the same walk paint() does when it rasterises a CGRAM character. Each
    // glyph comes back as 8 strings of 5 chars joined by '/', e.g.
    // "01110/10001/.../00000", which is enough to render or fingerprint it.
    QStringList glyphs;
    for( int slot=0; slot<8; slot++ )
    {
        QStringList rows;
        for( int y=0; y<8; y++ )
        {
            const int addr = slot*8 + y;
            int data = (addr >= 0 && addr < 64) ? m_CGram[addr] : 0;

            QString bits;
            for( int x=4; x>=0; x-- ) bits.append( (data >> x) & 1 ? '1' : '0' );
            rows.append( bits );
        }
        glyphs.append( rows.join( '/' ) );
    }
    return glyphs;
}

QPoint Hd44780_Base::cursorPos()
{
    if( !m_dispOn ) return QPoint( -1, -1 );

    for( int row=0; row<m_rows; row++ )
        for( int col=0; col<m_cols; col++ )
            if( ddramAddr( row, col ) == m_DDaddr ) return QPoint( col, row );

    return QPoint( -1, -1 );   // address is scrolled outside the window
}

void Hd44780_Base::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    QPen pen(Qt::black, 1, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p->setPen( pen );

    // Commented out the old simple bluish-gray PCB background and light-green screen
    // to upgrade to a premium dark-green PCB mask, corner mounting holes with silver rings,
    // a black bezel, a moss-green LCD screen, and faint character cell segments for a clean,
    // professional and realistic look.
    /*
    p->setBrush( QColor(50, 70, 100) );
    p->drawRoundedRect( m_area, 2, 2 );
    p->setBrush( QColor(200, 220, 180) );
    p->drawRoundedRect( 4, -(29+m_imgHeight), m_imgWidth+12, m_imgHeight+12, 8, 8 );
    */

    // Draw upgraded deep-green PCB background
    p->setBrush( QColor( 12, 114, 67 ) ); // Green PCB mask
    p->drawRoundedRect( m_area, 2, 2 );

    // Draw metallic-ringed corner mounting holes
    QPen ringPen( QColor( 190, 190, 190 ), 1.5 );
    p->setPen( ringPen );
    p->setBrush( Qt::NoBrush );
    p->drawEllipse( QPointF( 8, -(m_imgHeight+25) ), 4.5, 4.5 );
    p->drawEllipse( QPointF( m_area.width() - 8, -(m_imgHeight+25) ), 4.5, 4.5 );
    p->drawEllipse( QPointF( 8, -9 ), 4.5, 4.5 );
    p->drawEllipse( QPointF( m_area.width() - 8, -9 ), 4.5, 4.5 );

    p->setPen( Qt::NoPen );
    p->setBrush( QColor( 25, 25, 25 ) );
    p->drawEllipse( QPointF( 8, -(m_imgHeight+25) ), 3.0, 3.0 );
    p->drawEllipse( QPointF( m_area.width() - 8, -(m_imgHeight+25) ), 3.0, 3.0 );
    p->drawEllipse( QPointF( 8, -9 ), 3.0, 3.0 );
    p->drawEllipse( QPointF( m_area.width() - 8, -9 ), 3.0, 3.0 );

    // Commented out the gold connection pads drawing block as they are not needed on the PCB.
    /*
    int numPads = (m_area.width() - 24) / 8;
    if (numPads > 16) numPads = 16;
    QPen padPen( QColor( 212, 175, 55 ), 1 );
    p->setPen( padPen );
    p->setBrush( QColor( 212, 175, 55 ) );
    for( int i = 0; i < numPads; i++ )
    {
        double px = 16 + i * 8;
        p->drawEllipse( QPointF( px, -4 ), 2.5, 2.5 );
        p->setBrush( QColor( 25, 25, 25 ) );
        p->setPen( Qt::NoPen );
        p->drawEllipse( QPointF( px, -4 ), 1.0, 1.0 );
        p->setBrush( QColor( 212, 175, 55 ) );
        p->setPen( padPen );
    }
    */

    // Draw black screen bezel
    p->setPen( QPen( QColor( 10, 10, 10 ), 1 ) );
    p->setBrush( QColor( 15, 15, 15 ) );
    p->drawRoundedRect( 4, -(29+m_imgHeight), m_imgWidth+12, m_imgHeight+12, 4, 4 );

    // Draw LCD screen inside the bezel with dynamic backlight color changing based on display power (m_dispOn)
    p->setPen( Qt::NoPen );
    QColor lcdBgColor;
    QColor inactiveSegmentColor;
    if( m_dispOn != 0 )
    {
        lcdBgColor = QColor( 156, 220, 25 );         // Bright backlit yellow-green (#9cdc19)
        inactiveSegmentColor = QColor( 140, 200, 20, 50 ); // Subtle backlit inactive cell blocks
    }
    else
    {
        if( !Simulator::self()->isRunning() )
        {
            lcdBgColor = QColor( 36, 59, 12 ).lighter( 140 );   // 40% lighter green
            inactiveSegmentColor = QColor( 28, 46, 9, 5 );       // Faint/reduced intensity by 98% (opacity ~2%)
        }
        else
        {
            lcdBgColor = QColor( 36, 59, 12 );           // Dark unlit moss green (#243b0c)
            inactiveSegmentColor = QColor( 28, 46, 9 );   // Very dark inactive cell blocks
        }
    }

    p->setBrush( lcdBgColor );
    p->drawRoundedRect( 8, -(25+m_imgHeight), m_imgWidth+4, m_imgHeight+4, 4, 4 );

    // Draw faint inactive character segments / blocks for realistic visual display
    p->setBrush( inactiveSegmentColor );
    for( int row=0; row<m_rows; row++ )
    {
        for( int col=0; col<m_cols; col++ )
        {
            p->drawRect( 10+col*12, -(m_imgHeight+22)+row*18, 10, 16 );
        }
    }

    p->setPen( pen ); // Restore original pen for further drawing

    if( m_dispOn != 0 )
    {
        // Cursor-blink phase advances in needsRepaint(), not here: paint()
        // only runs when something changed, so it can no longer drive timing.

        for( int row=0; row<m_rows; row++ )
        {
            for( int col=0; col<m_cols; col++ )
            {
                int mem_pos = ddramAddr( row, col );
                int char_num = m_DDram[mem_pos];
                QImage charact( 10, 16, QImage::Format_RGB32 );

                if( mem_pos == m_DDaddr )
                {
                    if( m_blinking )     // Draw black instead of character
                    {
                        charact.fill(qRgb(0, 0, 0));
                        p->drawImage(10+col*12,-(m_imgHeight+22)+row*18,charact );
                        continue;
                    }
                    if( m_cursorOn )     // Draw cursor if enabled
                    {
                        charact = m_fontImg.copy( 0, 0, 10, 16 );
                        int y = 14;
                        for( int x=9; x>0; x-=2 )
                        {
                            charact.setPixel(x,   y,   qRgb(0, 0, 0));
                            charact.setPixel(x-1, y,   qRgb(0, 0, 0));
                            charact.setPixel(x,   y+1, qRgb(0, 0, 0));
                            charact.setPixel(x-1, y+1, qRgb(0, 0, 0));
                        }
                        p->drawImage(10+col*12,-(m_imgHeight+22)+row*18,charact );
                }   }
                if( char_num < 8 )                        // CGRam Character
                {
                    charact = m_fontImg.copy( 0, 0, 10, 16 );
                    int addr = char_num*8;

                    for( int y=0; y<16; y+=2 )
                    {
                        int data = m_CGram[ addr ];
                        addr++;

                        for( int x=9; x>0; x-=2 )
                        {
                            if( data & 1 ) {
                                charact.setPixel(x,   y,   qRgb(0, 0, 0));
                                charact.setPixel(x-1, y,   qRgb(0, 0, 0));
                                charact.setPixel(x,   y+1, qRgb(0, 0, 0));
                                charact.setPixel(x-1, y+1, qRgb(0, 0, 0));
                            }
                            data = data>>1;
                }   }   }
                else charact = m_fontImg.copy( char_num*10, 0, 10, 16 );

                p->drawImage( 10+col*12,-(m_imgHeight+22)+row*18,charact );
        }   }
    }
    Component::paintSelected( p );
}
