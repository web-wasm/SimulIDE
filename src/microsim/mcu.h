/***************************************************************************
 *   Copyright (C) 2020 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include "e_mcu.h"
#include "chip.h"
#include "linker.h"

/*enum deviceType_t{
    typeNONE=0,
    typeIOU,
    typeMPU,
    typeMCU
};*/

class LibraryItem;
class MCUMonitor;
class ScriptCpu;

class Mcu : public Chip, public Linker
{
        friend class McuCreator;
        friend class SubCircuit;

    public:
        Mcu( QString type, QString id, QString device );
        ~Mcu();

 static Mcu* self() { return m_pSelf; }
 static Component* construct( QString type, QString id );
 static LibraryItem* libraryItem();

        void setupMcu();

        virtual bool propNotFound( QString prop, QString val ) override;

        bool mainMcu() { return m_pSelf == this; }
        void setMainMcu( bool m ) { if( m ) slotmain(); }

        QString program() { return m_eMcu.getFileName(); }
        void setProgram( QString pro );

        // Forget the loaded firmware path. Used when the editor discards a
        // user-uploaded .hex on switching this MCU back to CODE mode, so a save
        // won't reference a deleted file and Start compiles the sketch instead
        // of reloading the old hex. Current flash contents are left untouched;
        // the next compile+upload overwrites them. Does not change hexMode.
        void clearFirmware() { m_eMcu.m_firmware.clear(); }

        bool autoLoad() { return m_autoLoad; }
        void setAutoLoad( bool al ) { m_autoLoad = al; }

        // Firmware source for this MCU: false = CODE (compile the editor sketch
        // at Start), true = HEX (user-loaded .hex, no compile). Persisted in
        // the .sim file; the editor's HEX/Code toggle reflects/sets it.
        bool hexMode() { return m_hexMode; }
        void setHexMode( bool h ) { m_hexMode = h; }
        void setHexModeFromUser();   // user loaded a .hex → HEX mode + refresh UI

        // Reload the last-loaded firmware into flash (no-op if none). Used by
        // the Start workflow for HEX MCUs so the user's hex is always present.
        bool reloadFirmware();

        bool savePGM() { return m_savePGM; }
        void setSavePGM( bool s ) { m_savePGM = s; }

        double uiFreq() { return m_uiFreq; }
        void setUiFreq( double freq );

        bool forceFreq() { return m_forceFreq; }
        void setForceFreq( bool f );

        bool rstPinEnabled();
        void enableRstPin( bool en );

        bool extOscEnabled();
        void enableExtOsc( bool en );

        bool wdtEnabled();
        void enableWdt( bool en );

        bool clockOut();
        void setClockOut( bool clkOut );

        QString varList();
        void setVarList( QString vl );

        QString cpuRegs();
        void setCpuRegs( QString vl );

        void setEeprom( QString eep );
        QString getEeprom();

        bool saveEepr() { return m_eMcu.m_saveEepr; }
        void setSaveEepr( bool s ) { m_eMcu.m_saveEepr = s; }

        int serialMon();
        void setSerialMon( int s );

        void setIdLabel( QString id ) override;

        void initialize() override;
        void stamp() override;
        void updateStep() override;
        void voltChanged() override;

        QString device() { return m_device; }
        bool isScripted() { return m_scripted; }

        // Hooks consumed by CircuitView when this MCU is dropped on the
        // schematic. Subclasses (Arduino-style boards, PIC families, etc.)
        // override these to seed the right file extension, board label and
        // skeleton template. Defaults assume a raw MCU with no board.
        virtual QString defaultExtension() const;
        virtual QString boardName()        const { return QString(); }
        virtual QString templateContent()  const;
        Cpu8bits* cpu() { return m_eMcu.cpu(); }

        void reset() { m_eMcu.hardReset( true ); }
        void crash( bool c) { m_crashed = c; update(); }

        bool load( QString fileName );

        Pin* addPin( QString id, QString type, QString label,
                             int pos, int xpos, int ypos, int angle , int length=8, int space=0 ) override;

        void setScriptLinker( ScriptCpu* l) { m_scriptLink = l; } // Called from script

        void setLinkedValue( double v, int i=0  ) override;
        void setLinkedString( QString str, int i=0 ) override;

        void paint( QPainter* p, const QStyleOptionGraphicsItem* o, QWidget* w ) override;

        void slotmain();
        void slotLoad();
        void slotReload();
        void slotOpenTerm( int num );
        void slotOpenMcuMonitor();
        // Open the MCU monitor; when atBottomRight is true, dock it to the
        // bottom-right of the main window (used when debugging starts).
        void openMcuMonitor( bool atBottomRight = false );
        void slotLinkComp();

        void loadEEPROM();
        void saveEEPROM();

    protected:
 static Mcu* m_pSelf;

        QString getPGM();
        void setPGM( QString pgm );

        void contextMenu( QGraphicsSceneContextMenuEvent* e, QMenu* m ) override;

        //deviceType_t m_deviceType;
        //bool m_isTQFP;

        bool m_autoLoad;
        bool m_hexMode;     // firmware source: false=CODE, true=user HEX
        bool m_savePGM;
        bool m_scripted;
        bool m_resetPol;
        bool m_forceFreq;

        double m_uiFreq;

        int m_serialMon;

        QString m_lastFirmDir;  // Last firmware folder used
        QString m_device;       // Name of device
        QString m_subcFolder;   // Subcircuit path

        eMcu m_eMcu;

        IoPin*  m_resetPin;
        McuPin* m_portRstPin;

        QList<Pin*> m_pinList;

        MCUMonitor* m_mcuMonitor;

        ScriptCpu* m_scriptLink;
};
