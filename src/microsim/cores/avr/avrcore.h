/***************************************************************************
 *   Copyright (C) 2020 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/
/*
 *   Based on simavr decoder
 *
 *   Copyright 2008, 2010 Michel Pollet <buserror@gmail.com>
 *
 */

#pragma once

#include "mcu8bits.h"
#include "mcutypes.h"

class AvrCore : public Mcu8bits
{
    public:
        AvrCore( eMcu* mcu );
        ~AvrCore();

        virtual void reset() override;
        virtual void runStep() override;

        // Return address as seen by the debugger's Step-Over. Read it straight
        // off the top of the stack (what RET would pop) instead of the cached
        // m_RET_ADDR. The cache is only written by CALL/RCALL/ICALL, so it goes
        // stale when a function is entered any other way — a tail-call (GCC
        // emits `jmp Ctor` for the last global constructor) or an interrupt.
        // Step-Over then latched m_exitPC onto a stale address and ran off into
        // unrelated code (e.g. stuck in LiquidCrystal::pulseEnable).
        virtual uint RET_ADDR() override;

    private:
        void writeFlash();

        uint16_t m_bootStart;

        int m_pageSize;
        std::vector<uint8_t>  m_tmpUsed;
        std::vector<uint16_t> m_tmpPage;

        regBits_t m_SELFPRGEN;
        regBits_t m_PGERS;
        regBits_t m_PGWRT;


        uint16_t m_rampzAddr;
        uint8_t* RAMPZ;   // optional, only for ELPM/SPM on >64Kb cores
        uint8_t* EIND;    // optional, only for EIJMP/EICALL on >64Kb cores

        void flags_ns( uint8_t res );
        void flags_zns( uint8_t res );
        void flags_Rzns( uint8_t res );
        void flags_sub( uint8_t res, uint8_t rd, uint8_t rr );
        void flags_sub_Rzns( uint8_t res, uint8_t rd, uint8_t rr );
        void flags_add_zns( uint8_t res, uint8_t rd, uint8_t rr );
        void flags_sub_zns( uint8_t res, uint8_t rd, uint8_t rr );
        void flags_znv0s( uint8_t res );
        void flags_zcnvs( uint8_t res, uint8_t vr );
        void flags_zcvs( uint8_t res, uint8_t vr );
        void flags_zns16( uint16_t res );
        int  is_instr_32b( uint32_t pc );
};
