/***************************************************************************
 *   Copyright (C) 2025 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include "theme.h"
#include <QGraphicsProxyWidget>
#include <QPainter>
#include <QFileInfo>
#include <QFileDialog>
#include <QDir>
#include <QAction>
#include <QMenu>
#include <QSet>

#include "sdcard.h"
#include "sdfat.h"
#include "sdexplorer.h"
#include "simulator.h"
#include "itemlibrary.h"
#include "circuit.h"
#include "pin.h"
#include "mainwindow.h"
#include "circuitwidget.h"
#include "dialogchrome.h"
#include "qzipwriter.h"
#include "propdialog.h"
#include "utils.h"

#include "stringprop.h"
#include "intprop.h"
#include "actionprop.h"
#include "widgetprop.h"

#define tr(str) simulideTr("SdCard",str)

Component* SdCard::construct( QString type, QString id )
{
    return new SdCard( type, id );
}

LibraryItem* SdCard::libraryItem()
{
    return new LibraryItem(
        tr("SD Card Reader"),
        "Peripherals",
        "sdcard.svg",
        "SdCard",
        SdCard::construct );
}

SdCard::SdCard( QString type, QString id )
      : Component( type, id )
      , SpiModule( id )
      , m_pinCS( 180, QPoint(-32, -8 ), id+"-PinCS", 0, this, input  )
      , m_pinDI( 180, QPoint(-32,  0 ), id+"-PinDI", 0, this, input  )
      , m_pinCK( 180, QPoint(-32,  8 ), id+"-PinCK", 0, this, input  )
      , m_pinDO( 180, QPoint(-32, 16 ), id+"-PinDO", 0, this, output )
{
    m_pinCS.setLabelText("CS");
    m_pinDI.setLabelText("DI");
    m_pinCK.setLabelText("CK");
    m_pinDO.setLabelText("DO");

    m_pinDO.setOutHighV( 3.3 );

    m_pin.resize( 4 );
    m_pin= { &m_pinCS, &m_pinDI, &m_pinCK, &m_pinDO };
    for( int i=0; i < 4; i++) m_pin[i]->setLabelColor(Qt::black);

    // TwiModule:
    m_MOSI   = &m_pinDI;
    m_MISO   = &m_pinDO;
    m_SS     = &m_pinCS;
    m_clkPin = &m_pinCK;

    m_area = QRectF(-8*3, -8*2, 8*8, 8*5 );
    setLabelPos(-10,-30, 0 );

    m_diskImage = nullptr;
    m_sizeMB    = 32;
    m_ejected   = false;

    Simulator::self()->addToUpdateList( this );

    m_path = QPainterPath();
    m_path.moveTo(-8*3,-8*2 );
    m_path.lineTo( 8*4,-8*2 );
    m_path.lineTo( 8*4,-12 );
    m_path.arcTo( 22,-12, 32, 32, 112, 136 );
    m_path.lineTo( 8*4, 20 );
    m_path.lineTo( 8*4, 8*3 );
    m_path.lineTo(-8*3, 8*3 );
    m_path.lineTo(-8*3,-8*2 );

    // Values, then the card's contents, then the whole-card operations. All one
    // group on purpose: double-clicking the component opens this window, which
    // used to hold nothing actionable, and tabs would hide things again.
    QList<ComProperty*> mainProps = {
        new StrProp <SdCard>("File", tr("Image File"), ""
                           , this, &SdCard::getFile, &SdCard::setFile, 0, "file" ),
        // Unit stays empty on purpose: NumProp feeds it to getMultiplier(),
        // which reads the "M" of "MB" as mega and would store 32 as 3.2e-05.
        new IntProp <SdCard>("Size", tr("New Card Size (MB)"), ""
                           , this, &SdCard::sizeMB, &SdCard::setSizeMB ),
        new ComProperty( "", "separator", "", "", 0 ),

        // Browse the card: add, rename and download individual files.
        new WidgetProp("Files", tr("Card Contents"),
                       [this]( QWidget* parent )->QWidget*{ return new SdExplorer( this, parent ); } ),

        new ComProperty( "", "separator", "", "", 0 ),
    };
    mainProps.append( cardActionProps() );

    addPropGroup( { tr("Main"), mainProps, 0 } );

    addPropGroup( { "Hidden", {
        new StrProp <SdCard>("CardDir", "", ""
                           , this, &SdCard::cardDir, &SdCard::setCardDir ),
    }, groupHidden} );
}

SdCard::~SdCard()
{
    // The properties dialog outlives us — ~CompBase() closes it with
    // deleteLater() — so cut the explorer's link before this object is gone.
    if( m_explorer ) m_explorer->cardGone();

    removeCard();
}

void SdCard::stamp()
{
    m_boot = 10;

    // A real card is either in the slot or it isn't; in the browser the user
    // has no way to make a formatted image, so an unconfigured card gets one
    // here instead of failing every SD.begin(). Ejecting is respected: that is
    // the user saying "no card", and stays that way until they insert one.
    if( !m_diskImage && !m_ejected ) createCard();

    resetCard();

    if( m_diskImage ) SpiModule::setMode( SPI_SLAVE );
    else              SpiModule::setMode( SPI_OFF );

}

void SdCard::setup()   // Called after all properties are loaded
{
    // Copy/paste duplicates every property, hidden ones included, so a pasted
    // card arrives claiming the original's folder. Give it its own folder with
    // a copy of the contents: pasting a card clones it, like a real one.
    if( !m_cardDir.isEmpty() && dirClaimedByOther() )
    {
        const QString oldImg = cardDirPath()+"/card.img";
        removeCard();

        m_cardDir = allocCardDir();
        const QString newDir = cardDirPath();
        QDir().mkpath( newDir );

        if( QFileInfo::exists( oldImg ) ) QFile::copy( oldImg, newDir+"/card.img" );
        if( !m_fileName.isEmpty() ) m_fileName = m_cardDir+"/card.img";
    }

    // The image is normally attached by setFile() while properties load, but a
    // project's card folder can land after that: retry here.
    if( !m_diskImage && !m_fileName.isEmpty() ) attachImage( resolvePath( m_fileName ) );
}

void SdCard::voltChanged()
{
    SpiModule::voltChanged();
    //if( !m_enabled ) resetCard();
}

void SdCard::endTransaction()
{
    SpiModule::endTransaction();

    if( m_boot ){   // Booting
        m_boot--;
        if( m_boot == 0 ) m_useSS = true;
        else              return;
    }

    m_rxReg = m_srReg;
    m_srReg = 0xFF;
    m_rxBytes++;

    switch( m_rxBytes ) {
        case 1:{                               // command
            if( m_replyBytes )
            {
                int index = m_repply[0] - m_replyBytes;
                m_srReg = m_repply[index];
                m_replyBytes--;
                m_rxBytes = 0;
            }
            else if( m_bytesToRead )
            {
                readData();
                m_rxBytes = 0;
            }
            else if( m_bytesToWrite )
            {
                writeData();
                m_rxBytes = 0;
            }
            else if( (m_rxReg & 0b11000000) == 0b01000000 ) // Check for Host start bits 01
            {
                m_command = m_rxReg & 0b00111111;
                m_arg = 0;
                m_cmdBuff[0] = m_rxReg;
            }
            else m_rxBytes = 0;                /// TODO: Report Error?
        }break;
        case 2: m_arg |= m_rxReg << 8*3; m_cmdBuff[1] = m_rxReg; break; // 1/4 parameter
        case 3: m_arg |= m_rxReg << 8*2; m_cmdBuff[2] = m_rxReg; break; // 2/4 parameter
        case 4: m_arg |= m_rxReg << 8*1; m_cmdBuff[3] = m_rxReg; break; // 3/4 parameter
        case 5: m_arg |= m_rxReg << 8*0; m_cmdBuff[4] = m_rxReg; break; // 4/4 parameter
        case 6:  // crc
        {
            if( m_doCRC && m_rxReg != (( CRC7(m_cmdBuff, 5) << 1) | 1) )
                m_R1 |= 1<<3;  /// FIXME???     // R1 |0|ParameterE|AddressE|EraseE|CRCE|IllegalC|EraseR|idle|

            //qDebug() << "SdCard::endTransaction Command" << m_command;

            m_repply = nullptr;
            m_bytesToWrite = 0;
            m_bytesToRead  = 0;
            m_replyBytes = 0;
            m_rxBytes = 0;

            // In idle state, the card accepts only CMD0, CMD1, ACMD41 and CMD8 /// CMD58 is error?.
            if( (m_R1 & 1) && m_command != 0 && m_command != 8
             && m_command != 41 && m_command != 55 && m_command != 58 && m_command != 59 )
            {
                m_R1 |= 1<<2;   // Illegal Command
                //qDebug() << "Warning: SdCard::endTransaction Illegal Command in Idle State";
            }
            else if( m_appCom ) appCommand();
            else                command();

            m_srReg = m_R1;    // Response
            m_replyIndex = 0;
            if( m_repply ) m_replyBytes = m_repply[0]-1;

            //qDebug() << "SdCard::endTransaction Reply:" << m_srReg << "reply data:"<<m_replyBytes;
        }break;
        default: readData();
    }
}

void SdCard::command()
{
    switch( m_command ) {
    case  0: resetCard();         break; // GO_IDLE_STATE - init card in spi mode if CS low
    case  1:                      break; // SEND_OP_COND
          /// TODO: Initialization should take hundreds of ms
    case  8: m_repply = d_COND;          // SEND_IF_COND - verify SD Memory Card interface operating condition.
        m_repply[4] = m_arg & 0xFF; // check patern
        break;
    case  9: m_repply = d_CSD;    break; // SEND_CSD - Read CSD register
    case 10: m_repply = d_CID;    break; // SEND_CID - Read CID register
    case 12: m_multi = 0;         break; // STOP_TRANSMISSION - end multiple block sequence
    case 13:                             // SEND_STATUS - read the card status register
        m_repply = d_Packet;
        m_repply[1] = 0x00;  // R2
        break;
    case 16:                      break; // SET_BLOCKLEN - Set block length (in bytes) for all following block commands
        /// TODO: set block size
    case 17: // Fallthrough                 READ_SINGLE_BLOCK
    case 18:                             // READ_MULTIPLE_BLOCK until a STOP_TRANSMISSION
        m_repply = d_Packet;
        m_repply[1] = 0xFE;  // start block
        m_multi = (m_command == 18);
        //qDebug() << "SdCard::command: read at" << m_arg << m_multi;
        if( !m_diskImage->seek( m_arg ) ){ qDebug() << "SdCard::command: File seek failed!"; return; }
        readDataBlock();
        break;
    case 24: // Fallthrough                 WRITE_BLOCK
    case 25:                             // WRITE_MULTIPLE_BLOCK until a STOP_TRANSMISSION
        if( !m_diskImage->seek( m_arg ) ){ qDebug() << "SdCard::command: File seek failed!"; return; }
        m_bytesToWrite = 516; // 1 byte + token + 512 bytes + crc16
        m_multi = (m_command == 25);
        //qDebug() << "SdCard::command: write at" << m_arg << m_multi;
        break;
    case 32: m_start = m_arg/512; break; // ERASE_WR_BLK_START - sets the address of the first block to be erased
    case 33: m_end   = m_arg/512; break; // ERASE_WR_BLK_END - sets the address of the last block of the continuous range to be erased
    case 38: eraseBlocks();       break; // ERASE    - previously selected blocks
    case 55: m_appCom = 1;        break; // APP_CMD  - Set app command
    case 58: m_repply = d_OCR;    break; // READ_OCR - Read OCR register
    case 59: m_doCRC = m_arg;     break; // CRC_OFF  - Set CRC checking
    default:
        //m_reply[0] |= 0x04;  // R1 |0|ParameterE|AddressE|EraseE|CRCE|IllegalC|EraseR|idle|
        qDebug() << "sdcard command CMD%1 not implemented" << m_command;
        break;
    }
}

void SdCard::appCommand()
{
    switch( m_command ) {
    case 13: m_repply = d_STATUS; break; // SD_STATUS - Send the SD Status.
    case 23:                      break; // SET_WR_BLK_ERASE_COUNT - Set the number of write blocks to be pre-erased before writing
    case 41: m_R1 = 0;            break; // SD_SEND_OP_COMD - Sends host capacity support information and activates the card's initialization process
         // Initialized, exit idle
        /// TODO: Initialization should take hundreds of ms
    case 42:                             // SET_CLR_CARD_DETECT - Connect[1]/Disconnect[0] the 50KOhm pull-up resistor on CS (pin 1) of the card. The pull-up may be used for card detection.
        /// TODO: m_pinCS.setPullup( 50*1000 ); // qDebug() << "sdcard set_clr_card_detect\n";
        break;
    case 51: m_repply = d_SCR;    break; // SEND_SCR - Reads the SD Configuration Register (SCR).
    default:
    //    m_reply[0] |= 0x04;  // R1 |0|ParameterE|AddressE|EraseE|CRCE|IllegalC|EraseR|idle|
    //    qDebug() << "Warning SdCard::appCommand"<< m_command<<"not implemented" ;
        break;
    }
    m_appCom = 0;
}

void SdCard::readData()
{
    m_srReg = m_buffer[512-m_bytesToRead];
    m_bytesToRead--;

    if( m_bytesToRead == 0 )
    {
        uint16_t crc16 = m_doCRC ? CRC16( m_buffer, 512 ) : 0xFFFFFFFF;

        m_repply = d_CRC;
        m_repply[1] = crc16 >> 8;
        m_repply[2] = crc16 & 0xFF;
        m_replyBytes = 2;

        if( !m_multi ) return;
        m_reply[2] = 0xFF;
        m_reply[3] = 0xFE;  // start block
        m_replyBytes = 5;

        m_arg += 512;
        readDataBlock();
    }
}

void SdCard::writeData()
{
    if( m_bytesToWrite == 515 )  // token
    {
        if( m_rxReg != 0xFE && m_rxReg != 0xFC )
            m_bytesToWrite = 515; // must be 0xFE
    }
    else if( m_bytesToWrite == 1 )          // CRC Low byte
    {
        m_crc16 |= m_rxReg;
        uint8_t resp = 0x05;
        if( m_doCRC && m_crc16 != CRC16( m_buffer, 512 ) )
            resp = 0x0B; // Data rejected due to a CRC error

        m_srReg = resp; // write response
    }
    else if( m_bytesToWrite == 2 )          // CRC High byte
        m_crc16 = (uint16_t)m_rxReg << 8;
    else if( m_bytesToWrite == 3 ){          // Write data to Disk
        int64_t writen = m_diskImage->write( reinterpret_cast<const char*>(m_buffer), 512 );
        if( writen < 0 ) {;} /// TODO: write error
        //qDebug() << "Writen" << writen ;
        //qDebug() << reinterpret_cast<const char*>(m_buffer);
        //qDebug() << m_buffer;
    }
    else {
        m_buffer[514-m_bytesToWrite] = m_rxReg; // Data
    }
    m_bytesToWrite--;
    if( m_bytesToWrite == 0 && m_multi ) m_bytesToWrite = 515;
}

void SdCard::readDataBlock()
{
    m_bytesToRead = 512;
    QByteArray data = m_diskImage->read(512);
    const int read = qMin( data.size(), 512 );
    std::copy( data.constData(), data.constData() + read, m_buffer );
    // A read past the end of the image returns short: a real card answers with
    // zeros, and leaving the previous block in the buffer would feed the host
    // stale sectors.
    if( read < 512 ) memset( m_buffer+read, 0, 512-read );
    //qDebug() << reinterpret_cast<const char*>(m_buffer);
    //qDebug() << m_buffer;
}

void SdCard::eraseBlocks()
{
    memset( m_buffer, 0, 512 );
    if( !m_diskImage->seek( m_arg ) ){ qDebug() << "SdCard::eraseBlocks: File seek failed"; return; }
    for( uint32_t i = m_start; i<m_end; i++ ) m_diskImage->write( reinterpret_cast<const char*>(m_buffer), 512 );
}

// ------------------------------- card storage -------------------------------
// Cards live in the project root next to the MCU source folders, one folder per
// card ("sdcard0/card.img"). That is what makes their contents part of the
// project: buildProjectZip() bundles those folders and loadProject() restores
// them, so what a sketch wrote survives Save/Open Project.

QString SdCard::projectRoot()
{
    return MainWindow::self()->getConfigPath("");
}

QString SdCard::allocCardDir()
{
    QSet<QString> used;
    if( Circuit::self() )
    {
        for( Component* comp : *Circuit::self()->compList() )
        {
            if( comp == this || comp->itemType() != "SdCard" ) continue;
            const QString dir = static_cast<SdCard*>( comp )->m_cardDir;
            if( !dir.isEmpty() ) used.insert( dir );
        }
    }
    QDir root( projectRoot() );
    for( int i=0; i<100; ++i )
    {
        const QString name = "sdcard"+QString::number( i );
        if( used.contains( name ) ) continue;
        if( root.exists( name ) ) continue;   // leftovers: never adopt someone else's card
        return name;
    }
    return "sdcard0";
}

bool SdCard::dirClaimedByOther()
{
    if( !Circuit::self() ) return false;
    for( Component* comp : *Circuit::self()->compList() )
    {
        if( comp == this || comp->itemType() != "SdCard" ) continue;
        if( static_cast<SdCard*>( comp )->m_cardDir == m_cardDir ) return true;
    }
    return false;
}

QString SdCard::cardDirPath()
{
    if( m_cardDir.isEmpty() ) m_cardDir = allocCardDir();
    return projectRoot()+"/"+m_cardDir;
}

QString SdCard::resolvePath( QString file )
{
    if( file.isEmpty() ) return file;
    if( QDir::isAbsolutePath( file ) ) return file;

    const QString inProject = projectRoot()+"/"+file;      // ours: "sdcard0/card.img"
    if( QFileInfo::exists( inProject ) ) return inProject;

    QDir circuitDir = QFileInfo( Circuit::self()->getFilePath() ).absoluteDir();
    return circuitDir.absoluteFilePath( file );            // desktop: next to the .sim2
}

QString SdCard::imageRelPath()
{
    if( m_fileName.isEmpty() || QDir::isAbsolutePath( m_fileName ) ) return QString();
    if( !QFileInfo::exists( projectRoot()+"/"+m_fileName ) ) return QString();
    return m_fileName;
}

void SdCard::flushImage()
{
    if( m_diskImage && m_diskImage->isOpen() ) m_diskImage->flush();
}

void SdCard::clearProjectCards()
{
    QDir root( projectRoot() );
    const QStringList dirs = root.entryList( {"sdcard*"}, QDir::Dirs | QDir::NoDotAndDotDot );
    for( const QString& name : dirs )
    {
        if( !name.startsWith("sdcard") ) continue;   // never widen past our own folders
        QDir( root.absoluteFilePath( name ) ).removeRecursively();
    }
}

void SdCard::setSizeMB( int mb )
{
    if( mb < 4 )    mb = 4;      // below this there is no valid FAT16 geometry
    if( mb > 1024 ) mb = 1024;   // byte-addressed (SDSC) protocol: keep well under 2 GB
    m_sizeMB = mb;
}

bool SdCard::createCard()
{
    const QString dir = cardDirPath();
    QDir().mkpath( dir );

    const QString img = dir+"/card.img";
    removeCard();

    QString error;
    if( !SdFat::createImage( img, (qint64)m_sizeMB*1024*1024, &error ) ){
        qDebug() << "SdCard::createCard: could not format card:" << error;
        return false;
    }
    m_ejected = false;

    return attachImage( img );
}

void SdCard::formatCard( int sizeMB )
{
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();

    if( m_diskImage )
    {
        const QMessageBox::StandardButton ret
        = DialogChrome::messageBox( MainWindow::self(), tr("Format SD Card"),
              tr("This erases everything on the card.\n\nDownload the card files first if you need them.\n\nFormat a new %1 MB card?").arg( sizeMB ),
              QMessageBox::Yes | QMessageBox::No, QMessageBox::No );
        if( ret != QMessageBox::Yes ) return;
    }
    setSizeMB( sizeMB );
    createCard();
}

void SdCard::LoadFile()
{
#ifdef __EMSCRIPTEN__
    // WASM: QFileDialog::getOpenFileName() is broken here: the browser gives no
    // "cancel" signal for <input type=file>, so cancelling leaves the nested
    // QEventLoop suspended and trips ASYNCIFY. Use the async content API, and
    // copy the image into the card folder so it becomes part of the project.
    QString id = m_id;
    QFileDialog::getOpenFileContent( tr("img files (*.img);;All files (*.*)"),
        [this, id]( const QString& fileName, const QByteArray& fileContent )
        {
            if( fileName.isEmpty() ) return;                      // user cancelled
            if( Circuit::self()->getCompById( id ) != this ) return; // component gone

            if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();

            const QString dir = cardDirPath();
            QDir().mkpath( dir );
            const QString img = dir+"/card.img";

            removeCard();
            QFile f( img );
            if( !f.open( QIODevice::WriteOnly | QIODevice::Truncate ) ){
                qDebug() << "SdCard::LoadFile: cannot store disk image at" << img;
                return;
            }
            f.write( fileContent );
            f.close();

            m_ejected = false;
            attachImage( img );
        });
#else
    QDir circuitDir = QFileInfo( Circuit::self()->getFilePath() ).absoluteDir();
    QString fil = circuitDir.absolutePath();
    const QString dir = fil;

    QString fileName = QFileDialog::getOpenFileName( 0l, tr("Load Disk Image"), dir,
                       tr("img files (*.img);;All files (*.*)"));

    if( fileName.isEmpty() ) return;

    m_ejected = false;
    setFile( fileName );
#endif
}

void SdCard::setFile( QString fileName )
{
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();

    // Remember the path even when it can't be opened: a circuit saved in the
    // browser keeps pointing at its card folder, and loadProject() puts the
    // image back before the circuit is loaded.
    m_fileName = fileName;
    removeCard();
    if( fileName.isEmpty() ) return;

    QString abs = resolvePath( fileName );

#ifdef __EMSCRIPTEN__
    // Adopt images from anywhere else (the properties panel stages picked files
    // in the temp dir) into the card folder: a card outside the project root is
    // not bundled in the project zip and is gone on the next page load. Every
    // route to a card image converges here, so this is the one place the policy
    // has to hold. Desktop keeps referencing the user's own file in place.
    const QString root = projectRoot()+"/";
    if( !abs.startsWith( root ) && QFileInfo::exists( abs ) )
    {
        const QString dir = cardDirPath();
        QDir().mkpath( dir );
        const QString img = dir+"/card.img";

        QFile::remove( img );
        if( QFile::copy( abs, img ) ) abs = img;
        else qDebug() << "SdCard::setFile: could not copy image into the project:" << abs;
    }
#endif

    attachImage( abs );
}

bool SdCard::attachImage( QString fileNameAbs )
{
    if( !QFileInfo::exists( fileNameAbs ) ) {
        qDebug() << "SdCard::attachImage Error: file doesn't exist:\n"+fileNameAbs;
        return false;
    }
    removeCard();
    m_diskImage = new QFile( fileNameAbs );

    if( !m_diskImage->open( QIODevice::ReadWrite ) ){
        qDebug() << "SdCard::attachImage Error: Could not open file:\n"+fileNameAbs;
        removeCard();
        return false;
    }
    // Store our own cards project-relative so the circuit survives a reload:
    // absolute paths point into a temp/config layout that changes per session.
    const QString root = projectRoot()+"/";
    m_fileName = fileNameAbs.startsWith( root ) ? fileNameAbs.mid( root.size() )
                                                : fileNameAbs;

    m_diskKb = m_diskImage->size() >> 10;  // Size in KB

    int size = m_diskKb/512 - 1;
    d_CSD[9]  = size >> 16;                      // reserved3:2 c_size_high:6
    d_CSD[10] = size >>  8;                      // c_size_mid:8
    d_CSD[11] = size >>  0;                      // c_size_low:8
    d_CSD[17] = (CRC7(&d_CSD[2], 15) << 1) | 1;  // crc:7 always1:1

    uint16_t crc16 = (CRC16(&d_CSD[2], 16));
    d_CSD[18] = crc16 >> 8;                      // CRC16 High
    d_CSD[19] = crc16;                           // CRC16 Low

    if( m_diskKb >= 4194304L) d_SCR[1] = 0xC1;  // Busy:1 CCS:1 resrved:5  S18A:1
    else                      d_SCR[1] = 0x81;  // Busy:1 CCS:1 resrved:5  S18A:1

    qDebug() << "sdcard size =" << m_diskKb << "KB  ->  " << (m_diskImage->size() / 512) << "blocks";
    update();
    if( m_propDialog ) m_propDialog->updtValues();   // keep the open panel in sync

    return true;
}

void SdCard::resetCard()
{
    m_repply = nullptr;
    m_appCom = 0;
    m_replyBytes = 0;
    m_replyBytes = 0;
    m_bytesToRead = 0;
    m_bytesToWrite = 0;
    m_rxBytes = 0;
    m_multi = 0;
    m_doCRC = 0;
    m_R1 = 1;           // Idle
}

void SdCard::removeCard()
{
    if( !m_diskImage ) return;
    if( m_diskImage->isOpen() ) m_diskImage->close();
    delete m_diskImage;
    m_diskImage = nullptr;
    update();
}

void SdCard::ejectCard()
{
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();

    removeCard();
    m_fileName.clear();
    m_ejected = true;   // "no card in the slot": don't auto-insert one on power-up
    if( m_propDialog ) m_propDialog->updtValues();
}

// ------------------------------- downloads ----------------------------------
// The card image is a block device: on its own it is useless to the user. What
// they want back are the files their sketch wrote, so the default action walks
// the filesystem and hands over a zip; the raw image stays available for
// anything the walker can't read.

void SdCard::saveData( const QByteArray& data, QString fileName )
{
#ifdef __EMSCRIPTEN__
    QFileDialog::saveFileContent( data, fileName );   // browser download
#else
    QDir circuitDir = QFileInfo( Circuit::self()->getFilePath() ).absoluteDir();
    QString path = QFileDialog::getSaveFileName( MainWindow::self(), tr("Save SD Card Data"),
                                                 circuitDir.absoluteFilePath( fileName ) );
    if( path.isEmpty() ) return;

    QFile f( path );
    if( !f.open( QIODevice::WriteOnly | QIODevice::Truncate ) ){
        qDebug() << "SdCard::saveData: cannot write" << path;
        return;
    }
    f.write( data );
    f.close();
#endif
}

void SdCard::downloadFiles()
{
    if( !m_diskImage ) return;
    m_diskImage->flush();   // the sketch's writes are only in the image once flushed

    // Read through a second handle: the simulation relies on the file position
    // of m_diskImage between blocks of a multi-block transfer.
    QFile img( m_diskImage->fileName() );
    if( !img.open( QIODevice::ReadOnly ) ){
        qDebug() << "SdCard::downloadFiles: cannot read" << m_diskImage->fileName();
        return;
    }
    QVector<SdFat::Entry> files = SdFat::extractFiles( &img );
    img.close();

    if( files.isEmpty() ){
        DialogChrome::messageBox( MainWindow::self(), tr("Download SD Card Files"),
              tr("No files found on the card.\n\nA sketch must close() the files it writes for the data to reach the card.\n\nUse \"Download Card Image\" to get the raw .img instead."),
              QMessageBox::Ok, QMessageBox::Ok );
        return;
    }

    qZipWriter zip;
    for( const SdFat::Entry& entry : files ) zip.addFile( entry.path, entry.data );

    saveData( zip.zipData(), (m_cardDir.isEmpty() ? QString("sdcard") : m_cardDir)+"-files.zip" );
}

// ---------------------- what the card explorer drives ------------------------
// Everything here goes through the open image handle. Card writes are only safe
// with the simulation stopped: a running sketch has its own idea of the FAT,
// so each mutating action powers the circuit down first.

QVector<SdFat::DirEntry> SdCard::listCardDir( QString dirPath, bool* ok )
{
    if( ok ) *ok = false;
    if( !m_diskImage ) return QVector<SdFat::DirEntry>();

    m_diskImage->flush();   // include whatever the sketch just wrote

    // Read through a SECOND handle. This runs while the simulation does — the
    // explorer polls — and readDataBlock() reads sequentially from
    // m_diskImage's file position across a multi-block transfer: seeking it
    // here would hand the sketch the wrong sector.
    QFile img( m_diskImage->fileName() );
    if( !img.open( QIODevice::ReadOnly ) ) return QVector<SdFat::DirEntry>();

    QVector<SdFat::DirEntry> list = SdFat::listDir( &img, dirPath, ok );
    img.close();

    return list;
}

void SdCard::setExplorer( SdExplorer* explorer )
{
    m_explorer = explorer;
}

void SdCard::unsetExplorer( SdExplorer* explorer )
{
    if( m_explorer == explorer ) m_explorer = nullptr;
}

void SdCard::refreshExplorer()
{
    if( m_explorer ) m_explorer->refresh();
}

bool SdCard::makeFolder( QString dirPath, QString name )
{
    if( !m_diskImage ) return false;
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();

    m_diskImage->flush();

    QString error;
    if( !SdFat::makeDir( m_diskImage, dirPath, name, &error ) ){
        DialogChrome::messageBox( MainWindow::self(), tr("New Folder"),
              tr("Could not create \"%1\":\n\n%2").arg( name, error ),
              QMessageBox::Ok, QMessageBox::Ok );
        return false;
    }
    m_diskImage->flush();
    return true;
}

bool SdCard::renameCardEntry( QString dirPath, QString oldName, QString newName )
{
    if( !m_diskImage ) return false;
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();

    m_diskImage->flush();

    QString error;
    if( !SdFat::renameEntry( m_diskImage, dirPath, oldName, newName, &error ) ){
        DialogChrome::messageBox( MainWindow::self(), tr("Rename"),
              tr("Could not rename \"%1\":\n\n%2").arg( oldName, error ),
              QMessageBox::Ok, QMessageBox::Ok );
        return false;
    }
    m_diskImage->flush();
    return true;
}

void SdCard::downloadCardFile( QString filePath )
{
    if( !m_diskImage ) return;
    m_diskImage->flush();

    QFile img( m_diskImage->fileName() );   // second handle: see listCardDir()
    if( !img.open( QIODevice::ReadOnly ) ) return;

    bool ok = false;
    const QByteArray data = SdFat::readFile( &img, filePath, &ok );
    img.close();

    if( !ok ){
        DialogChrome::messageBox( MainWindow::self(), tr("Save File"),
              tr("Could not read \"%1\" from the card.").arg( filePath ),
              QMessageBox::Ok, QMessageBox::Ok );
        return;
    }
    saveData( data, QFileInfo( filePath ).fileName() );
}

// Put files from the host onto the card, so a sketch can read data that was
// already there (configs, CSVs, web assets) instead of only what it writes.
void SdCard::uploadFilesTo( QString dirPath )
{
    if( !m_diskImage ){
        DialogChrome::messageBox( MainWindow::self(), tr("Add Files to SD Card"),
              tr("There is no card to write to.\n\nFormat a new card or insert an .img file first."),
              QMessageBox::Ok, QMessageBox::Ok );
        return;
    }
    // Writing the FAT under a running sketch would fight whatever it has
    // cached about the volume: power down first, like inserting a card does.
    if( Simulator::self()->isRunning() ) CircuitWidget::self()->powerCircOff();

#ifdef __EMSCRIPTEN__
    // The browser picker hands over one file at a time; repeat for more. It
    // arrives asynchronously, so the explorer is refreshed from the callback.
    QString id = m_id;
    QFileDialog::getOpenFileContent( tr("All files (*.*)"),
        [this, id, dirPath]( const QString& fileName, const QByteArray& content )
        {
            if( fileName.isEmpty() ) return;                      // user cancelled
            if( Circuit::self()->getCompById( id ) != this ) return; // component gone

            addFileToCard( dirPath, QFileInfo( fileName ).fileName(), content );
            refreshExplorer();
        });
#else
    const QStringList files = QFileDialog::getOpenFileNames( MainWindow::self(),
                                    tr("Add Files to SD Card"),
                                    QFileInfo( Circuit::self()->getFilePath() ).absolutePath() );
    for( const QString& path : files )
    {
        QFile f( path );
        if( !f.open( QIODevice::ReadOnly ) ){
            qDebug() << "SdCard::uploadFilesTo: cannot read" << path;
            continue;
        }
        addFileToCard( dirPath, QFileInfo( path ).fileName(), f.readAll() );
        f.close();
    }
    refreshExplorer();
#endif
}

void SdCard::addFileToCard( QString dirPath, QString name, const QByteArray& data )
{
    if( !m_diskImage ) return;

    m_diskImage->flush();

    QString error;
    if( !SdFat::addFile( m_diskImage, dirPath, name, data, &error ) )
    {
        DialogChrome::messageBox( MainWindow::self(), tr("Add Files to SD Card"),
              tr("Could not add \"%1\" to the card:\n\n%2").arg( name, error ),
              QMessageBox::Ok, QMessageBox::Ok );
        return;
    }
    m_diskImage->flush();

    qDebug() << "sdcard: added" << name << data.size() << "bytes";
}

void SdCard::downloadImage()
{
    if( !m_diskImage ) return;
    m_diskImage->flush();

    QFile img( m_diskImage->fileName() );
    if( !img.open( QIODevice::ReadOnly ) ){
        qDebug() << "SdCard::downloadImage: cannot read" << m_diskImage->fileName();
        return;
    }
    const QByteArray data = img.readAll();
    img.close();

    saveData( data, (m_cardDir.isEmpty() ? QString("sdcard") : m_cardDir)+".img" );
}

// The card operations, offered in two places: the context menu and — because
// double-clicking a component opens the properties window and users never find
// the right-click menu — as buttons in that window. Both call the same code.

// Labels differ per platform: in the browser these really are downloads.
#ifdef __EMSCRIPTEN__
 #define SD_SAVE_FILES tr("Download Card Files (.zip)")
 #define SD_SAVE_IMAGE tr("Download Card Image (.img)")
#else
 #define SD_SAVE_FILES tr("Save Card Files (.zip)")
 #define SD_SAVE_IMAGE tr("Save Card Image (.img)")
#endif

void SdCard::addCardActions( QMenu* menu )
{
    QAction* addAction = menu->addAction( Theme::icon(":/upload.svg"),tr("Add Files to Card") );
    QObject::connect( addAction, &QAction::triggered, [=](){ uploadFiles(); } );
    addAction->setEnabled( m_diskImage );

    QMenu* formatMenu = menu->addMenu( Theme::icon(":/new.svg"), tr("Format New Card") );
    for( int mb : { 8, 32, 128 } ){
        QAction* sizeAction = formatMenu->addAction( QString::number( mb )+" MB" );
        QObject::connect( sizeAction, &QAction::triggered, [=](){ formatCard( mb ); } );
    }

    QAction* loadAction = menu->addAction( Theme::icon(":/load.svg"),tr("Insert Card from .img File") );
    QObject::connect( loadAction, &QAction::triggered, [=](){ LoadFile(); } );

    if( m_diskImage ){
        menu->addSeparator();
        QAction* zipAction = menu->addAction( Theme::icon(":/save.svg"), SD_SAVE_FILES );
        QAction* imgAction = menu->addAction( Theme::icon(":/saveas.svg"), SD_SAVE_IMAGE );
        QObject::connect( zipAction, &QAction::triggered, [=](){ downloadFiles(); } );
        QObject::connect( imgAction, &QAction::triggered, [=](){ downloadImage(); } );

        QAction* ejectAction = menu->addAction( QIcon(":/detach.svg"),tr("Eject SD card") );
        QObject::connect( ejectAction, &QAction::triggered, [=](){ ejectCard(); } );
    }
}

// Whole-card operations only: adding, renaming and downloading individual
// files belong to the explorer above, which knows which folder is open.
QList<ComProperty*> SdCard::cardActionProps()
{
    auto hasCard = [this](){ return m_diskImage != nullptr; };

    return {
        // Formats at the size set above, so the panel needs no size submenu.
        new ActionProp("Format_Card", tr("Format New Card")
                      , [this](){ formatCard( m_sizeMB ); } ),

        new ActionProp("Insert_Image", tr("Insert Card from .img File")
                      , [this](){ LoadFile(); } ),

        new ActionProp("Save_Files", SD_SAVE_FILES
                      , [this](){ downloadFiles(); }, hasCard ),

        new ActionProp("Save_Image", SD_SAVE_IMAGE
                      , [this](){ downloadImage(); }, hasCard ),

        new ActionProp("Eject_Card", tr("Eject SD card")
                      , [this](){ ejectCard(); }, hasCard ),
    };
}

void SdCard::contextMenu( QGraphicsSceneContextMenuEvent* event, QMenu* menu )
{
    addCardActions( menu );

    menu->addSeparator();
    Component::contextMenu( event, menu );
}

void SdCard::paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w )
{
    Component::paint( p, o, w );

    if( m_diskImage ){
        p->setBrush( QColor( 50,50,50 ) );
        p->drawRoundedRect( 8,-12, 32, 32, 2, 2 );
        p->setBrush( QColor( 200,255,200 ) );
    }
    else p->setBrush( QColor( Qt::white ) );

    p->drawPath( m_path );
    p->drawText( QRectF(-8*3, -8*2, 54, 8*5 ), Qt::AlignCenter, "SD");

    Component::paintSelected( p );
}
