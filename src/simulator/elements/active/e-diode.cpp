/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/
// Based on Falstad Circuit Simulator Diode model: https://falstad.com

#include <QtMath>
#include <QDir>
#include <QFile>
#include <QDomDocument>
#include <QRegularExpression>

#include "e-diode.h"
#include "e-pin.h"
#include "e-node.h"
#include "simulator.h"
#include "mainwindow.h"
#include "utils.h"

QMap<QString, diodeData_t> eDiode::m_diodes;
QMap<QString, diodeData_t> eDiode::m_zeners;
QMap<QString, diodeData_t> eDiode::m_leds;

eDiode::eDiode( QString id )
      : eResistor( id )
{
    m_vt = 0.025865;
    m_vzCoef = 1/m_vt;
    m_maxCur = 1;

    if( m_diodes.isEmpty() ) getModels();
}
eDiode::~eDiode(){}

void eDiode::stamp()
{
    m_converged = true;
    m_admit   = m_bAdmit;
    m_voltPN  = 0;
    m_current = 0;

    eResistor::stamp();

    eNode* node = m_ePin[0]->getEnode();
    if( node ) node->addToNoLinList( this );

    node = m_ePin[1]->getEnode();
    if( node ) node->addToNoLinList( this );

    m_ePin[0]->createCurrent();
    m_ePin[1]->createCurrent();
}

void eDiode::voltChanged()
{
    double voltPN = m_ePin[0]->getVoltage() - m_ePin[1]->getVoltage();

    if( m_changed ) m_changed = false;
    else if( qFabs( voltPN - m_voltPN )                          // Converged
           < rel_tol*qMax( qFabs(voltPN), qFabs(m_voltPN) ) + volt_tol )
    { m_step = 0; m_converged = true; return; }
    m_converged = false;
    Simulator::self()->notCorverged();

    m_step += .01;
    double gmin = m_bAdmit*qExp( m_step );
    if( gmin > .1 ) gmin = .1;

    if( voltPN > m_vCriti && qFabs(voltPN - m_voltPN) > m_vScale*2 ) // check new voltage; has current changed by factor of e^2?
    {
        voltPN = limitStep( voltPN, m_voltPN, m_vScale, m_vCriti );
    }
    else if( m_bkDown != 0 && voltPN < 0 )
    {
        voltPN = -voltPN - m_zOfset;
        double vold = -m_voltPN - m_zOfset;

        if( voltPN > m_vzCrit && qFabs(voltPN - vold) > m_vt*2 )
            voltPN = limitStep( voltPN, vold, m_vt, m_vzCrit );
        voltPN = -(voltPN+m_zOfset);
    }
    m_voltPN = voltPN;

    double eval = qExp( voltPN*m_vdCoef );

    if( m_bkDown == 0 || voltPN >= 0  )  // No breakdown Diode or Forward biased Zener
    {
        m_admit   = m_satCur * m_vdCoef*eval + gmin;
        m_current = m_satCur * (eval-1);
    }else{                               // Reverse biased Zener or Diode with breakdown
        double expCoef = qExp( (-voltPN-m_zOfset)*m_vzCoef );
        m_admit   = m_satCur * ( m_vdCoef*eval + m_vzCoef*expCoef ) + gmin;
        m_current = m_satCur * ( eval-1 - expCoef ) ;
    }
    eResistor::stampAdmit();

    double stCurr = m_current - m_admit*voltPN;
    m_ePin[0]->stampCurrent(-stCurr );
    m_ePin[1]->stampCurrent( stCurr );
}

inline double eDiode::limitStep( double vnew, double vold, double scale, double vc )
{
    if( vold > 0 )
    {
        double arg = 1 + (vnew-vold)/scale;
        if( arg > 0 ) vnew = vold + scale*qLn( arg );
        else          vnew = vc;
    }else             vnew = scale*qLn( vnew/scale );

    return vnew;
}

void eDiode::SetParameters( double sc, double ec, double bv, double sr )
{
    m_satCur = sc;
    m_emCoef = ec;
    m_bkDown = bv;
    setResSafe( sr );

    updateValues();
}

void eDiode::setThreshold( double vCrit )
{
    if( vCrit < 0.01 ) return;
    m_satCur = m_vScale/(qExp(vCrit/m_vScale)*qSqrt(2));
    updateValues();
}

void eDiode::setSatCur( double satCur )
{
    if( satCur <= 0 ) return;
    m_satCur = satCur;
    updateValues();
}

void eDiode::setEmCoef( double emCoef )
{
    if( emCoef < 0.01 ) return;
    m_emCoef = emCoef;
    updateValues();
}

void  eDiode::setBrkDownV( double bkDown )
{
    if( bkDown >= 0 ) m_bkDown = bkDown;
    else              m_bkDown = -bkDown;
    updateValues();
}

void eDiode::updateValues()
{
    m_vScale = m_emCoef*m_vt;
    m_vdCoef = 1/m_vScale;
    m_vCriti = m_vScale*qLn( m_vScale/(qSqrt(2)*m_satCur) );
    m_zOfset = m_bkDown - m_vt*qLn(-(1-0.005/m_satCur) );
    m_vzCrit = m_vt*qLn( m_vt/(qSqrt(2)*m_satCur) );
    m_bAdmit = m_satCur*1e-2;
    m_changed = true;
}


// SPICE numeric literal: "2.52n", "4p", "1e-9", "75", "1MEG", "10m".
// MEG must be tested BEFORE M — in SPICE "M" is milli and "MEG" is mega, so
// reading "1MEG" as "1M" is a silent factor-of-a-million error. Trailing letters
// after the suffix are ignored, which is standard ("1nF", "10kOhm").
static double spiceNum( QString t )
{
    t = t.trimmed();
    if( t.isEmpty() ) return 0;

    int i = 0;                                   // end of the numeric part
    while( i < t.size() && (t[i].isDigit() || t[i]=='.' || t[i]=='+' || t[i]=='-'
                            || ((t[i]=='e'||t[i]=='E') && i>0
                                && i+1 < t.size()
                                && (t[i+1].isDigit()||t[i+1]=='+'||t[i+1]=='-'))) ) ++i;

    const double v = t.left( i ).toDouble();
    const QString suf = t.mid( i ).toUpper();

    if( suf.startsWith("MEG") ) return v*1e6;
    if( suf.startsWith("T") )   return v*1e12;
    if( suf.startsWith("G") )   return v*1e9;
    if( suf.startsWith("K") )   return v*1e3;
    if( suf.startsWith("M") )   return v*1e-3;   // milli — AFTER MEG
    if( suf.startsWith("U") )   return v*1e-6;
    if( suf.startsWith("N") )   return v*1e-9;
    if( suf.startsWith("P") )   return v*1e-12;
    if( suf.startsWith("F") )   return v*1e-15;
    return v;
}

// Pulls "KEY=value" out of a .model body. Returns `def` when absent, so a card
// that omits a parameter keeps SPICE's own default rather than silently zeroing it.
static double spiceParam( const QString& body, const QString& key, double def )
{
    QRegularExpression re( "\\b"+key+"\\s*=\\s*([^\\s,()]+)",
                           QRegularExpression::CaseInsensitiveOption );
    QRegularExpressionMatch m = re.match( body );
    return m.hasMatch() ? spiceNum( m.captured(1) ) : def;
}

void eDiode::getModels() // Static
{
    m_diodes.insert( "Custom", {0, 0, 0, 0, ""} );
    m_diodes.insert( "Diode Default", {171.4352819281, 2, 0, 0.05, ""} );
    m_zeners.insert( "Custom", {0, 0, 0, 0, ""} );
    m_zeners.insert( "Zener Default", {171.4352819281, 2, 5.6, 0.05, ""} );
    m_leds.insert( "Custom", {0, 0, 0, 0, ""} );
    m_leds.insert( "RGY Default", {0.0932, 3.73, 0, 0.042, ""} );

    QString modelsFile = MainWindow::self()->getDataFilePath( "diodes.model" );
    if( !QFile::exists( modelsFile ) ) return;

    QDomDocument domDoc = fileToDomDoc( modelsFile, "Diode::getModels");
    QDomNode node = domDoc.documentElement().firstChild();
    while( !node.isNull() )
    {
        QDomElement itemset = node.toElement();
        const QString type = itemset.attribute("type").toLower();

        if( itemset.tagName() == "itemset" )
        {
            QDomNode nodei = itemset.firstChild();
            while( !nodei.isNull() )
            {
                QDomElement item = nodei.toElement();
                if( item.tagName() == "item" )
                {
                    QString name = item.attribute("name");
                    diodeData_t data;
                    data.satCur = item.attribute("satCurr_nA").toDouble();
                    data.emCoef = item.attribute("emCoef").toDouble();
                    data.brkDow = item.attribute("brkDown").toDouble();
                    data.resist = item.attribute("resist").toDouble();
                    data.spice  = item.attribute("spice").trimmed();

                    // ONE SOURCE OF TRUTH. A diode's SimulIDE parameters and a
                    // SPICE .model card are the same four numbers, so when the
                    // part ships a card, Engine A's values are DERIVED from it
                    // instead of being maintained separately — the two engines
                    // then cannot describe different parts. (This exactness is a
                    // diode-only luxury; a BJT/MOSFET card does not map 1:1.)
                    if( !data.spice.isEmpty() )
                    {
                        data.satCur = spiceParam( data.spice, "IS", data.satCur*1e-9 )*1e9;
                        data.emCoef = spiceParam( data.spice, "N",  data.emCoef );
                        data.resist = spiceParam( data.spice, "RS", data.resist );
                        data.brkDow = spiceParam( data.spice, "BV", data.brkDow );
                    }

                    if     ( type == "diode") m_diodes.insert( name, data );
                    else if( type == "zener") m_zeners.insert( name, data );
                    else if( type == "led")   m_leds.insert( name, data );
                }
                nodei = nodei.nextSibling();
        }   }
        node = node.nextSibling();
}   }

QString eDiode::spiceCard( const QString& model ) // Static
{
    if( m_diodes.isEmpty() ) getModels();
    if( m_diodes.contains( model ) ) return m_diodes.value( model ).spice;
    if( m_zeners.contains( model ) ) return m_zeners.value( model ).spice;
    if( m_leds.contains( model ) )   return m_leds.value( model ).spice;
    return QString();
}

void eDiode::setModel( QString model )
{
    m_model = model;
    if( model == "Custom" ) return;
    if     ( m_diodes.contains( model ) ) setModelData( m_diodes.value( model ) );
    else if( m_zeners.contains( model ) ) setModelData( m_zeners.value( model ) );
    else if( m_leds.contains( model ) )   setModelData( m_leds.value( model ) );
}

void eDiode::setModelData( diodeData_t data )
{
    SetParameters( data.satCur*1e-9, data.emCoef, data.brkDow, data.resist );
}

