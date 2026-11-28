/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/
 
#include "itemlibrary.h"
#include "circuit.h"

//BEGIN Item includes
#include "acsource.h"
#include "ampmeter.h"
#include "adc.h"
#include "aip31068_i2c.h"
#include "audio_out.h"
#include "battery.h"
#include "bcdto7s.h"
#include "bcdtodec.h"
#include "bincounter.h"
#include "bjt.h"
#include "buffer.h"
#include "bus.h"
#include "capacitor.h"
#include "clock.h"
#include "comparator.h"
#include "counter.h"
#include "csource.h"
#include "currsource.h"
#include "dac.h"
#include "dcmotor.h"
#include "dectobcd.h"
#include "demux.h"
#include "dht22.h"
#include "diac.h"
#include "dial.h"
#include "diode.h"
#include "ds1307.h"
#include "ds1621.h"
#include "ds18b20.h"
#include "dynamic_memory.h"
#include "elcapacitor.h"
#include "ellipse.h"
#include "esp01.h"
#include "esp32.h"
#include "digitalinput.h"
#include "digitalinputbus.h"
#include "fixedvolt.h"
#include "flipflopd.h"
#include "flipflopjk.h"
#include "flipfloprs.h"
#include "flipflopt.h"
#include "freqmeter.h"
#include "fulladder.h"
#include "halfadder.h"
#include "halfsubtractor.h"
#include "fullsubtractor.h"
#include "function.h"
#include "gate_and.h"
#include "gate_or.h"
#include "gate_xor.h"
#include "gate_not.h"
#include "gate_nand.h"
#include "gate_nor.h"
#include "gate_xnor.h"
#include "gc9a01a.h"
#include "ground.h"
#include "header.h"
#include "hd44780.h"
#include "ili9341.h"
#include "image.h"
#include "i2cram.h"
#include "i2ctoparallel.h"
#include "inductor.h"
#include "jfet.h"
#include "keypad.h"
#include "ky023.h"
#include "ky040.h"
#include "ks0108.h"
#include "lamp.h"
#include "latchd.h"
#include "latcht.h"
#include "latchsr.h"
#include "latchjk.h"
#include "ldr.h"
#include "led.h"
#include "ledbar.h"
#include "ledmatrix.h"
#include "ledrgb.h"
#include "singlegroundedled.h"
#include "l293d.h"
#include "line.h"
#include "lm555.h"
#include "logicanalizer.h"
#include "magnitudecomp.h"
#include "max72xx_matrix.h"
#include "mcu.h"
#include "memory.h"
#include "mosfet.h"
#include "mux.h"
#include "mux_analog.h"
#include "op_amp.h"
#include "oscope.h"
#include "pcd8544.h"
#include "pcf8833.h"
#include "probe.h"
#include "digitaloutput.h"
#include "digitaloutputbus.h"
#include "potentiometer.h"
#include "push.h"
#include "rail.h"
#include "rectangle.h"
#include "relay.h"
#include "resistor.h"
#include "resistordip.h"
#include "rtd.h"
#include "scr.h"
#include "sdcard.h"
#ifndef __EMSCRIPTEN__
#include "serialport.h"
#endif
#include "serialterm.h"
#include "servo.h"
#include "sevensegment.h"
#include "sevensegment_bcd.h"
#include "sh1107.h"
#include "shiftreg.h"
#include "socket.h"
#include "sr04.h"
#include "ssd1306.h"
#include "st7735.h"
#include "st7789.h"
#include "stepper.h"
#include "strain.h"
#include "subcircuit.h"
#include "subpackage.h"
#include "switch.h"
#include "switchdip.h"
#include "thermistor.h"
#include "testunit.h"
#include "textcomponent.h"
#include "touchpad.h"
#include "transformer.h"
#include "triac.h"
#include "tunnel.h"
#include "varcapacitor.h"
#include "varinductor.h"
#include "varresistor.h"
#include "voltmeter.h"
#include "volt_reg.h"
#include "voltsource.h"
#include "wavegen.h"
#include "ws2812.h"
#include "zener.h"

//END Item includes

ItemLibrary* ItemLibrary::m_pSelf = nullptr;

ItemLibrary::ItemLibrary()
{
    m_pSelf = this;
    loadItems();
}
ItemLibrary::~ItemLibrary()
{
    for( LibraryItem* item : m_items ) delete item;
}

void ItemLibrary::loadItems()
{
    m_items.clear();

    // Catalog layout follows Electronic_Components_Restructured.json.
    // Type ids (LibraryItem 4th arg, set inside each component's libraryItem())
    // are NEVER changed here — only the display name and tree category are
    // overridden, so saved circuits keep loading. cat() adds a category header
    // (parent=="" => top level); comp() places a component under a category.
    auto cat = [this]( QString name, QString parent, QString icon ){
        addItem( new LibraryItem( name, parent, icon, name, nullptr ) );
    };
    auto comp = [this]( LibraryItem* it, QString name, QString category ){
        if( !it ) return;
        it->setName( name );
        it->setCategory( category );
        addItem( it );
    };

    // ---- Meters ----
    cat( "Meters", "", "" );
    comp( Probe::libraryItem(),       "Probe",           "Meters" );
    comp( Voltimeter::libraryItem(),  "Voltmeter",       "Meters" );
    comp( Amperimeter::libraryItem(), "Ammeter",         "Meters" );
    comp( FreqMeter::libraryItem(),   "Frequency Meter", "Meters" );
    comp( Oscope::libraryItem(),      "Oscilloscope",    "Meters" );
    comp( LAnalizer::libraryItem(),   "Logic Analyzer",  "Meters" );
    comp( SerialTerm::libraryItem(),  "Serial Terminal", "Meters" );

    // ---- Sources ----
    cat( "Sources", "", "" );
    comp( AcSource::libraryItem(),   "AC Voltage Source", "Sources" );
    comp( WaveGen::libraryItem(),    "Wave Generator",    "Sources" );
    comp( VoltSource::libraryItem(), "DC Voltage Source", "Sources" );
    comp( CurrSource::libraryItem(), "DC Current Source", "Sources" );
    comp( Battery::libraryItem(),    "Battery",           "Sources" );
    comp( Rail::libraryItem(),       "Vcc",               "Sources" );
    comp( Ground::libraryItem(),     "Ground",            "Sources" );

    // ---- Passive Components ----
    cat( "Passive Components", "", "" );
    comp( Resistor::libraryItem(),     "Resistor",               "Passive Components" );
    comp( ResistorDip::libraryItem(),  "Resistor DIP",           "Passive Components" );
    comp( Potentiometer::libraryItem(),"Potentiometer",          "Passive Components" );
    comp( VarResistor::libraryItem(),  "Variable Resistor",      "Passive Components" );
    comp( Capacitor::libraryItem(),    "Capacitor",              "Passive Components" );
    comp( elCapacitor::libraryItem(),  "Electrolytic Capacitor", "Passive Components" );
    comp( VarCapacitor::libraryItem(), "Variable Capacitor",     "Passive Components" );
    comp( Inductor::libraryItem(),     "Inductor",               "Passive Components" );
    comp( VarInductor::libraryItem(),  "Variable Inductor",      "Passive Components" );
    comp( Transformer::libraryItem(),  "Transformer",            "Passive Components" );

    // ---- Active Components ----
    cat( "Active Components", "", "" );
    comp( Diode::libraryItem(),      "Diode",           "Active Components" );
    comp( Zener::libraryItem(),      "Zener Diode",     "Active Components" );
    comp( SCR::libraryItem(),        "SCR",             "Active Components" );
    comp( Diac::libraryItem(),       "Diac",            "Active Components" );
    comp( Triac::libraryItem(),      "Triac",           "Active Components" );
    comp( BJT::libraryItem(),        "BJT",             "Active Components" );
    comp( Mosfet::libraryItem(),     "MOSFET",          "Active Components" );
    comp( Jfet::libraryItem(),       "JFET",            "Active Components" );
    // "Optocoupler" is an XML subcircuit (analog.xml) -> Active Components
    comp( OpAmp::libraryItem(),      "OpAmp",           "Active Components" );
    comp( Comparator::libraryItem(), "Comparator",      "Active Components" );
    comp( MuxAnalog::libraryItem(),  "Analog Mux",      "Active Components" );
    comp( VoltReg::libraryItem(),    "Volt. Regulator", "Active Components" );

    // ---- Switches ----
    cat( "Switches", "", "" );
    comp( Push::libraryItem(),      "Push-Button",          "Switches" );
    comp( Switch::libraryItem(),    "Switch (all)",         "Switches" );
    comp( SwitchDip::libraryItem(), "DIP Switch",           "Switches" );
    comp( Relay::libraryItem(),     "Relay (all)",          "Switches" );
    comp( KeyPad::libraryItem(),    "KeyPad",               "Switches" );
    comp( TouchPad::libraryItem(),  "TouchPad (Resistive)", "Switches" );
    comp( KY023::libraryItem(),     "Joystick Dual Axis",   "Switches" );
    comp( KY040::libraryItem(),     "Rotary Encoder",       "Switches" );

    // ---- Digital ----
    cat( "Digital", "", "" );
    cat( "Digital I/O", "Digital", "1to1.svg" );
    comp( DigitalInput::libraryItem(),    "Digital Input",      "Digital I/O" );
    comp( DigitalInputBus::libraryItem(), "Digital Input Bus",  "Digital I/O" );
    comp( DigitalOutput::libraryItem(),   "Digital Output",     "Digital I/O" );
    comp( DigitalOutputBus::libraryItem(),"Digital Output Bus", "Digital I/O" );
    comp( Clock::libraryItem(),           "Clock Generator",    "Digital I/O" );
    comp( SingleGroundedLed::libraryItem(),"Digital LED",       "Digital I/O" );
    comp( SevenSegmentBCD::libraryItem(), "7 Seg BCD",          "Digital I/O" );

    cat( "Gates", "Digital", "gates.svg" );
    comp( AndGate::libraryItem(),  "AND",    "Gates" );
    comp( OrGate::libraryItem(),   "OR",     "Gates" );
    comp( XorGate::libraryItem(),  "XOR",    "Gates" );
    comp( NotGate::libraryItem(),  "NOT",    "Gates" );
    comp( NandGate::libraryItem(), "NAND",   "Gates" );
    comp( NorGate::libraryItem(),  "NOR",    "Gates" );
    comp( XnorGate::libraryItem(), "XNOR",   "Gates" );
    comp( Buffer::libraryItem(),   "Buffer", "Gates" );
    // "Tri-State Buffer" has no dedicated class (Buffer covers it)

    cat( "Combinational", "Digital", "2to2.svg" );
    comp( FullAdder::libraryItem(),     "Full Adder",           "Combinational" );
    comp( HalfAdder::libraryItem(),     "Half Adder",           "Combinational" );
    comp( HalfSubtractor::libraryItem(),"Half Subtractor",      "Combinational" );
    comp( FullSubtractor::libraryItem(),"Full Subtractor",      "Combinational" );
    comp( Mux::libraryItem(),           "Mux",                  "Combinational" );
    comp( Demux::libraryItem(),         "Demux",                "Combinational" );
    comp( DecToBcd::libraryItem(),      "Encoder (10/16 to 4)", "Combinational" );
    comp( BcdToDec::libraryItem(),      "Decoder (4 to 10/16)", "Combinational" );
    comp( MagnitudeComp::libraryItem(), "Magnitude Comparator", "Combinational" );
    comp( BcdTo7S::libraryItem(),       "BCD-7Seg Decoder",     "Combinational" );

    cat( "Sequential", "Digital", "subc.svg" );
    comp( Counter::libraryItem(),    "Counter",        "Sequential" );
    comp( BinCounter::libraryItem(), "Binary Counter", "Sequential" );
    comp( ShiftReg::libraryItem(),   "Shift Register", "Sequential" );
    comp( FlipFlopD::libraryItem(),  "D Flip-Flop",    "Sequential" );
    comp( FlipFlopT::libraryItem(),  "T Flip-Flop",    "Sequential" );
    comp( FlipFlopRS::libraryItem(), "RS Flip-Flop",   "Sequential" );
    comp( FlipFlopJK::libraryItem(), "JK Flip-Flop",   "Sequential" );
    comp( LatchSR::libraryItem(),    "SR Latch",       "Sequential" );
    comp( LatchJK::libraryItem(),    "JK Latch",       "Sequential" );
    comp( LatchD::libraryItem(),     "D Latch",        "Sequential" );
    comp( LatchT::libraryItem(),     "T Latch",        "Sequential" );

    cat( "Memory", "Digital", "subc.svg" );
    comp( Memory::libraryItem(),        "Ram/Rom",     "Memory" );
    comp( DynamicMemory::libraryItem(), "Dynamic Ram", "Memory" );
    comp( I2CRam::libraryItem(),        "I2C Ram",     "Memory" );

    cat( "74xx Series", "Digital", "74xx.svg" ); // populated by 74IC.xml

    // ---- Outputs ----
    cat( "Outputs", "", "" );
    cat( "LED Modules", "Outputs", "leds.svg" );
    comp( Led::libraryItem(),            "LED",            "LED Modules" );
    comp( LedRgb::libraryItem(),         "RGB LED",        "LED Modules" );
    comp( LedBar::libraryItem(),         "LED Bar",        "LED Modules" );
    comp( SevenSegment::libraryItem(),   "7 Segment",      "LED Modules" );
    comp( LedMatrix::libraryItem(),      "LED Matrix",     "LED Modules" );
    comp( Max72xx_matrix::libraryItem(), "Max72xx matrix", "LED Modules" );
    comp( WS2812::libraryItem(),         "WS2812 RGB LED", "LED Modules" );

    cat( "Displays", "Outputs", "displays.svg" );
    comp( Aip31068_i2c::libraryItem(), "I2C LCD (Aip31068)",          "Displays" );
    comp( GC9A01A::libraryItem(),      "GC9A01A",                     "Displays" );
    comp( Hd44780::libraryItem(),      "LCD (Hd44780)",               "Displays" );
    comp( Ili9341::libraryItem(),      "TFT Color Display (Ili9341)", "Displays" );
    comp( Ks0108::libraryItem(),       "GLCD 128x64 (KS0108)",        "Displays" );
    comp( Pcd8544::libraryItem(),      "GLCD 5110 (Pcd8544)",         "Displays" );
    comp( PCF8833::libraryItem(),      "Color GLCD (Pcf8833)",        "Displays" );
    comp( Sh1107::libraryItem(),       "OLED Display (Sh1107)",       "Displays" );
    comp( Ssd1306::libraryItem(),      "I2C/SPI OLED (SSD1306)",      "Displays" );
    comp( St7735::libraryItem(),       "TFT LCD (St7735)",            "Displays" );
    comp( St7789::libraryItem(),       "GLCD (St7789)",               "Displays" );

    cat( "Motors", "Outputs", "motors.svg" );
    comp( DcMotor::libraryItem(), "DC Motor",      "Motors" );
    comp( Stepper::libraryItem(), "Stepper Motor", "Motors" );
    comp( Servo::libraryItem(),   "Servo Motor",   "Motors" );
    comp( L293d::libraryItem(),   "L293D Motor Driver", "Motors" );

    cat( "Other Output", "Outputs", "1to1.svg" );
    comp( AudioOut::libraryItem(), "Audio Speaker",     "Other Output" );
    comp( Lamp::libraryItem(),     "Incandescent Lamp", "Other Output" );

    // ---- Sensors & Modules ----
    cat( "Sensors & Modules", "", "" );
    comp( SR04::libraryItem(),          "Ultrasonic Sensor (HC-SR04)", "Sensors & Modules" );
    comp( Dht22::libraryItem(),         "DHT22/11",           "Sensors & Modules" );
    comp( DS1621::libraryItem(),        "DS1621",             "Sensors & Modules" );
    comp( Ds18b20::libraryItem(),       "DS18B20",            "Sensors & Modules" );
    comp( SdCard::libraryItem(),        "SD Card Reader",     "Sensors & Modules" );
    comp( DS1307::libraryItem(),        "DS1307",             "Sensors & Modules" );
    comp( Esp01::libraryItem(),         "Esp01 (TCP)",        "Sensors & Modules" );
    // I2C/SPI/Parallel Digital Pot are XML subcircuits (digipot.xml) -> here
    comp( I2CToParallel::libraryItem(), "I2C to Parallel",    "Sensors & Modules" );
    comp( ADC::libraryItem(),           "ADC",                "Sensors & Modules" );
    comp( DAC::libraryItem(),           "DAC",                "Sensors & Modules" );
    comp( Ldr::libraryItem(),           "LDR",                "Sensors & Modules" );
    comp( Thermistor::libraryItem(),    "Thermistor",         "Sensors & Modules" );
    comp( RTD::libraryItem(),           "RTD",                "Sensors & Modules" );
    comp( Strain::libraryItem(),        "Force Strain Gauge", "Sensors & Modules" );
    comp( Lm555::libraryItem(),         "555 Timer",          "Sensors & Modules" );

    // ---- Microcontrollers ---- (chips are added by the MCU/board XML catalogs)
    cat( "Microcontrollers", "", "" );
    cat( "Arduino",     "Microcontrollers", "board.svg" );
    cat( "AVR",         "Microcontrollers", "ic2.svg" );
    cat( "PIC",         "Microcontrollers", "ic2.svg" );
    // cat( "Legacy CPUs", "Microcontrollers", "ic2.svg" );
    

    // ---- Registered but hidden ----
    // Not in the restructured catalog, but kept registered (no matching
    // category header => hidden in the picker) so they remain instantiable
    // and existing saved circuits using them still load.
    addItem( Mcu::libraryItem() );        // generic MCU, drives every AVR/PIC chip (type "MCU")
    addItem( QemuDevice::libraryItem() ); // ESP32 / Qemu emulated devices
    addItem( Function::libraryItem() );
#ifndef __EMSCRIPTEN__
    addItem( SerialPort::libraryItem() );
#endif
    // Editor infrastructure — referenced by built-in board subcircuits / tools
    addItem( SubCircuit::libraryItem() );
    addItem( Bus::libraryItem() );
    addItem( Tunnel::libraryItem() );
    addItem( Socket::libraryItem() );
    addItem( Header::libraryItem() );
    addItem( Image::libraryItem() );
    addItem( TextComponent::libraryItem() );
    addItem( Rectangle::libraryItem() );
    addItem( Ellipse::libraryItem() );
    addItem( Line::libraryItem() );
    addItem( SubPackage::libraryItem() );
    addItem( TestUnit::libraryItem() );
    addItem( Dial::libraryItem() );
}

void ItemLibrary::addItem( LibraryItem* item )
{
    if( item ) m_items.append( item );
}

Component* ItemLibrary::createItem( QString type, QString id )
{
    for( LibraryItem* item : m_items )
        if( item->isType( type ) && item->createItemFnPtr() )
            return item->createItemFnPtr()( item->type(), id );

    return nullptr;
}

// CLASS LIBRARYITEM *********************************************************

LibraryItem::LibraryItem( QString name, QString category, QString iconName,
                          QString type, createItemPtr createItem )
{
    m_name       = name;
    m_category   = category;
    m_iconfile   = iconName;
    m_createItem = createItem;

    m_typeList = type.split(",");
    m_type     = m_typeList.first();
}
LibraryItem::~LibraryItem() { }

bool LibraryItem::isType( QString type )
{
    return m_typeList.contains( type );
}
