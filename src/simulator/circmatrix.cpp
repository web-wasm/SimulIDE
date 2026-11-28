/***************************************************************************
 *   Copyright (C) 2012 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QDebug>
#include <iostream>
#include <QtMath>
//#include <iomanip> // setw()

#include "circmatrix.h"
#include "simulator.h"

CircMatrix* CircMatrix::m_pSelf = nullptr;

CircMatrix::CircMatrix()
{
    m_pSelf = this;
    m_numEnodes = 0;
}
CircMatrix::~CircMatrix(){}

void CircMatrix::createMatrix( QList<eNode*> &eNodeList )
{
    m_eNodeList = &eNodeList;
    m_numEnodes = eNodeList.size();

    m_circMatrix.clear();
    m_coefVect.clear();

    m_circMatrix.resize( m_numEnodes , d_vector_t( m_numEnodes , 0 ) );
    m_coefVect.resize( m_numEnodes , 0 );

    /// qDebug() <<"\n  Initializing Matrix: "<< m_numEnodes << " eNodes";
    analyze();
}

// The recursion guard (inGroup) is scoped to the CURRENT group only, exactly
// like the original nodeGroup->contains() check: with one-sided admittance
// stamps (addSingAdm) adjacency is not symmetric, so a node reached from an
// earlier start node must still be re-visitable — and merged — when a later
// group reaches it. A global visited bitmap here changes the node grouping
// and breaks solving (wrong voltages -> currents -> no wire animation).
void CircMatrix::addConnections( int enodNum, QList<int>* nodeGroup, std::vector<bool>& inGroup )
{
    inGroup[enodNum] = true;
    nodeGroup->append( enodNum );

    eNode* enod = m_eNodeList->at( enodNum );
    enod->setSingle( false );

    QList<int> cons = enod->getConnections();

    for( int nodeNum : cons )
    {
        if( nodeNum < 0 ) continue;
        if( !inGroup[nodeNum] ) addConnections( nodeNum, nodeGroup, inGroup );
    }
}

void CircMatrix::analyze()
{
    m_aList.clear();
    m_aFaList.clear();
    m_bList.clear();
    m_bScratch.clear();
    m_pivotList.clear();
    m_eNodeActList.clear();
    int group = 0;
    int singleNode = 0;

    // Group membership is tracked with bitmaps instead of QList::contains /
    // removeOne — those linear scans made analyze() ~O(n³) on large circuits.
    // Semantics match the original exactly:
    //  - grouped: node was reached from an earlier start node, so don't START
    //    a new group from it (the original allNodes/removeOne behavior).
    //  - inGroup: membership of the group being built — per-group recursion
    //    guard AND the copy-loop membership test; reset after every group.
    //    A grouped node CAN still be pulled into a later group (see the
    //    addConnections comment on one-sided adjacency).
    std::vector<bool> grouped( m_numEnodes, false );
    std::vector<bool> inGroup( m_numEnodes, false );

    for( int i=0; i<m_numEnodes; ++i ) // Get a list of groups of nodes interconnected
    {
        if( grouped[i] ) continue;
        QList<int> nodeGroup;
        addConnections( i, &nodeGroup, inGroup ); // Get a group of nodes interconnected
        for( int n : nodeGroup ) grouped[n] = true;

        int numEnodes = nodeGroup.size();
        if( numEnodes==1 )           // Sigle nodes do by themselves
        {
            eNode* enod = m_eNodeList->at( nodeGroup[0] );
            enod->setSingle( true );
            singleNode++;
            inGroup[nodeGroup[0]] = false; // reset for next group
        }else{
            dp_matrix_t a;
            d_matrix_t ap;
            dp_vector_t b;
            QList<eNode*> eNodeActive;

            a.resize( numEnodes, dp_vector_t( numEnodes, 0 ) );
            ap.resize( numEnodes, d_vector_t( numEnodes, 0 ) );
            b.resize( numEnodes, 0 );

            // inGroup[] was already set for all members during addConnections
            int ny=0;
            for( int y=0; y<m_numEnodes; ++y )    // Copy data to reduced Matrix
            {
                if( !inGroup[y] ) continue;
                int nx=0;
                for( int x=0; x<m_numEnodes; ++x )
                {
                    if( !inGroup[x] ) continue;
                    a[nx][ny] = &(m_circMatrix[x][y]);
                    nx++;
                }
                b[ny] = &(m_coefVect[y]);
                eNode* node = m_eNodeList->at(y);
                node->setNodeGroup( group );
                eNodeActive.append( node );
                ny++;
            }
            for( int n : nodeGroup ) inGroup[n] = false; // reset for next group

            m_aList.append( a );
            m_aFaList.append( ap );
            m_bList.append( b );
            m_bScratch.append( d_vector_t( numEnodes, 0 ) );
            m_pivotList.append( i_vector_t( numEnodes, 0 ) );
            m_eNodeActList.append( eNodeActive );
            group++;
        }
    }
    m_admitChanged.clear();
    m_currChanged.clear();
    m_groupOk.clear();
    m_admitChanged.resize( group, true );
    m_currChanged.resize(  group, true );
    m_groupOk.resize( group, true ); // first solve always factors (m_admitChanged)

    /// qDebug() <<"CircMatrix::solveMatrix"<<group<<"Circuits";
    /// qDebug() <<"CircMatrix::solveMatrix"<<singleNode<<"Single Nodes\n";
}

bool CircMatrix::solveMatrix()
{
    bool ok = true;
    for( int i=0; i<m_bList.size(); ++i )
    {
        if( !m_admitChanged[i] && !m_currChanged[i] ) continue;

        m_eNodeActive = &(m_eNodeActList[i]);
        int n = m_eNodeActive->size();

        if( m_admitChanged[i] ) m_groupOk[i] = factorMatrix( n, i );

        // A singular group keeps its previous node voltages (better than writing
        // zeros over a valid state) and is reported. Flags are cleared either
        // way, so a permanently broken circuit costs one failed factorization
        // per change, not one per NonLinear iteration.
        //
        // m_groupOk must persist across calls to guard the current-only path:
        // a later stampCoef sets m_currChanged without m_admitChanged, and
        // solving then would use the unusable L/U left by the failed
        // factorization and divide by its zero pivot.
        if( m_groupOk[i] ) luSolve( n, i );
        else{
            ok = false;
            // Named diagnostic: the status-bar warning is generic and only shows
            // for a few frames. This fires once per topology change (the flags
            // below are cleared either way), so it does not spam the console.
            QString nodes;
            for( int e=0; e<n && e<8; ++e ) nodes += " "+m_eNodeActive->at(e)->itemId();
            if( n > 8 ) nodes += " ...";
            qDebug() << "CircMatrix: SINGULAR node group" << i << "of" << n
                     << "nodes (no DC path to reference?):" << nodes;
        }

        m_currChanged[i]  = false;
        m_admitChanged[i] = false;
    }
    return ok;
}

// Crout LU with PARTIAL PIVOTING (row interchanges), producing PA = LU.
// Returns false if the matrix is singular (a column is entirely zero below the
// diagonal), in which case the factorization is NOT usable.
//
// Pivoting is not optional here even though a ground-referenced passive network
// gives a symmetric positive-definite matrix (on which unpivoted Crout is
// stable). Several stamps break both symmetry and definiteness:
//   - eCoil::addIductor() stamps NEGATIVE admittances (mutual inductance),
//   - eBJT::voltChanged() stamps four different asymmetric conductances,
//   - Csource stamps a one-sided controlled source.
// Those matrices can have an arbitrarily small pivot in the natural ordering,
// where the old code silently skipped normalization ("if( div == 0 ) continue")
// and produced a corrupt L/U that still "solved".
//
// The whole matrix is copied out of the pointer matrix BEFORE factoring. That
// is required, not an optimization: rows of `a` get swapped as we go, while
// `ap` must keep pointing at the eNode-assigned cells it is stamped through, so
// the two can no longer be read in lockstep. Cost is O(n^2) against the O(n^3)
// factorization, and it is the same number of pointer dereferences the old
// interleaved version did.
bool CircMatrix::factorMatrix( int n, int group )
{
    dp_matrix_t& ap = m_aList[group];
    d_matrix_t&   a = m_aFaList[group];
    i_vector_t& ipvt = m_pivotList[group];

    for( int row=0; row<n; ++row )
        for( int col=0; col<n; ++col ) a[row][col] = *(ap[row][col]);

    for( int col=0; col<n; ++col )          // Crout's method: loop through columns
    {
        for( int row=0; row<col; ++row )    // Upper triangular elements
        {
            double q = a[row][col];
            for( int k=0; k<row; ++k ) q -= a[row][k]*a[k][col];
            a[row][col] = q;
        }
        double largest   = 0;
        int    largestRow = col;

        for( int row=col; row<n; ++row )    // Lower triangular elements + pivot search
        {
            double q = a[row][col];
            for( int k=0; k<col; ++k ) q -= a[row][k]*a[k][col];
            a[row][col] = q;

            double mag = qFabs( q );
            if( mag > largest ){ largest = mag; largestRow = row; }
        }
        // Swap whole rows: std::vector::swap exchanges the inner buffers, so
        // this is a pointer swap, not an n-element copy.
        if( largestRow != col ) a[col].swap( a[largestRow] );
        ipvt[col] = largestRow;

        double div = a[col][col];
        if( div == 0 ) return false;        // Singular: no usable pivot in this column

        if( col != n-1 )                    // Normalize column respect to diagonal
        {
            double mult = 1/div;
            for( int row=col+1; row<n; ++row ) a[row][col] *= mult;
        }
    }
    return true;
}

// Solves the system to get voltages for each node. Only valid after a
// factorMatrix() that returned true; every a[i][i] is then nonzero, so the
// old per-row "div != 0" guard is gone.
//
// The row interchanges recorded in ipvt are replayed onto b as we sweep it
// (LINPACK dgesl style), which applies P without permuting the solution: x
// comes out in the original node order, so setVolt() indexing is unchanged.
void CircMatrix::luSolve( int n, int group )
{
    const d_matrix_t&  a  = m_aFaList[group];
    const dp_vector_t& bp = m_bList[group];
    const i_vector_t&  ipvt = m_pivotList[group];

    // Per-group scratch preallocated in analyze() — this is the hottest math
    // path (every nonlinear iteration), so no heap allocation here.
    d_vector_t& b = m_bScratch[group];

    for( int i=0; i<n; ++i ) b[i] = *(bp[i]);

    int i;
    for( i=0; i<n; ++i )                 // Skip leading zeros of the permuted b
    {
        int row = ipvt[i];
        double swap = b[row];
        b[row] = b[i];
        b[i]   = swap;
        if( swap != 0 ) break;           // First nonzero b element
    }

    int bi = i++;
    for( ; i<n; ++i )
    {
        int row = ipvt[i];
        double tot = b[row];
        b[row] = b[i];
        for( int j=bi; j<i; ++j ) tot -= a[i][j]*b[j]; // Forward substitution from lower triangular matrix
        b[i] = tot;
    }

    for( i=n-1; i>=0; --i )
    {
        double tot = b[i];
        for( int j=i+1; j<n; ++j ) tot -= a[i][j]*b[j]; // Back substitution from upper triangular matrix

        double volt = tot/a[i][i];
        b[i] = volt;
        m_eNodeActive->at(i)->setVolt( volt );         // Set Node Voltages
    }
}
