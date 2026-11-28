/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QMap>

#include "e-resistor.h"

struct diodeData_t
{
    double satCur;   // nA (SetParameters multiplies by 1e-9)
    double emCoef;
    double brkDow;
    double resist;
    // SPICE .model body for this part, e.g. "D(IS=2.52n RS=0.568 N=1.752 ...)".
    // When present it is the SINGLE SOURCE OF TRUTH: the four values above are
    // derived from it at load time, so Engine A and ngspice cannot disagree
    // about which physical part is on the board.
    QString spice;
};

class eNode;

class eDiode : public eResistor
{
    public:
        eDiode( QString id );
        ~eDiode();

        virtual void stamp() override;
        virtual void voltChanged() override;

        double threshold() { return m_vCriti; }
        void   setThreshold( double vCrit );

        double brkDownV(){ return m_bkDown; }
        void   setBrkDownV( double bkDown );

        double satCur() { return m_satCur; }
        void   setSatCur( double satCur );

        double emCoef() { return m_emCoef; }
        void   setEmCoef( double emCoef );

        double maxCurrent() { return m_maxCur; }
        void   setMaxCurrent( double cur ) { m_maxCur = cur; }

        QString model() { return m_model; }
        void setModel( QString model );
        void setModelData( diodeData_t data );

 static void getModels();

        // SPICE .model body for a part name, "" if that part has none.
        // Static + name-keyed so the netlister can ask without a per-component
        // virtual (see the design note at the top of spicenetlister.cpp).
 static QString spiceCard( const QString& model );

    protected:
        double limitStep( double vnew, double vold, double scale, double vc );
        void SetParameters( double sc, double ec, double bv, double sr );
        void updateValues();

        bool m_converged;

        double m_vt;
        double m_satCur;
        double m_emCoef;
        double m_vScale;
        double m_vdCoef;
        double m_vzCoef;
        double m_zOfset;
        double m_vCriti;
        double m_vzCrit;

        double m_bkDown;
        double m_maxCur;

        double m_voltPN;
        double m_bAdmit;

        QString m_diodeType;
        QString m_model;

 static QMap<QString, diodeData_t> m_diodes;
 static QMap<QString, diodeData_t> m_zeners;
 static QMap<QString, diodeData_t> m_leds;
};
