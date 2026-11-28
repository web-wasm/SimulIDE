/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QWidget>
#include <QSet>
#include <QString>

class QLineEdit;
class QScrollArea;
class QVBoxLayout;
class QToolButton;
class QPropertyAnimation;
class QTreeWidgetItem;

// Component library panel.
//
// A self-contained floating overlay anchored to the left edge of the canvas.
// It renders the component catalogue (read live from the hidden ComponentList
// tree, which stays the data/model backer) as a search box + a scrollable
// grid of cards grouped by section, with expandable category cards that reveal
// an inline list of their components — the grid + list hybrid from the design.
//
// A notch on the right edge slides the panel off-screen (leaving just the
// notch) and back, animated. Chrome is themed via objectName in
// resources/themes/{light,dark}.qss.
class ComponentPanel : public QWidget
{
    Q_OBJECT
    public:
        ComponentPanel( QWidget* parent );
        ~ComponentPanel(){}

 static ComponentPanel* self() { return m_pSelf; }

        // Rebuild the card/list content from the current ComponentList tree,
        // search filter and expanded-category set. Cheap enough to call on
        // every interaction (the catalogue is small).
        void rebuild();

        // Called by MainWindow to anchor the panel into the area between the
        // top toolbar and the footer. The panel positions itself, honouring
        // its collapsed state.
        void setAvailableGeometry( int top, int height );

        bool isCollapsed() const { return m_collapsed; }

        // Animated full show/hide (slides in from / out to the left). Preferred
        // over show()/hide() so opening/closing the panel smoothly pushes the
        // canvas; slid() fires each frame so the host can track the inset.
        void setPanelShown( bool shown );

    signals:
        // Emitted on every frame of the slide/collapse animation so MainWindow
        // can re-run its canvas-inset update and the circuit shifts in step.
        void slid();

    public slots:
        void toggleCollapse();

    private slots:
        void onSearch( const QString& text );
        void onCategoryToggled( const QString& name );

    protected:
        // Recompute the responsive column count when the panel is resized
        // (e.g. on small screens where the panel is width-capped) and rebuild
        // only if the number of columns actually changed.
        void resizeEvent( QResizeEvent* event ) override;

    private:
        void buildSection( QTreeWidgetItem* mainCat );
        // Build one independent grid of cards (rows above / below an open card)
        // and append it to the content layout — keeps the parent cards from
        // being resized by the expander's width.
        void buildCardGrid( const QList<QTreeWidgetItem*>& cards );
        // Add a collapsible (default-expanded) sub-category group: a header
        // (label + chevron) over its components. Used inside an expanded
        // category to group e.g. 7400 Series into 00-99 / 100-199 / ….
        void addSubGroup( QVBoxLayout* lay, const QString& title,
                          const QList<QTreeWidgetItem*>& comps );
        // OLD: appended the expanded list to the panel content layout (below the
        // whole section). Superseded by makeExpandedWidget(), which returns a
        // widget the section grid drops in right under the clicked card.
        // void buildExpandedList( QTreeWidgetItem* category );
        // Build the inline component list for an expanded category as a
        // self-contained, highlighted widget (object "componentExpandedBox")
        // so the section grid can place it directly beneath the clicked card.
        QWidget* makeExpandedWidget( QTreeWidgetItem* category );
        void buildSearchResults();
        // Render `comps` as a grid of icon cards (with a list-row fallback for
        // icon-less components), into `targetLay`. Shared by expanded
        // categories and search.
        // OLD (always built into the panel content layout):
        // void buildCompCards( const QList<QTreeWidgetItem*>& comps );
        void buildCompCards( const QList<QTreeWidgetItem*>& comps, QVBoxLayout* targetLay );
        void clearContent();
        void collectComponents( QTreeWidgetItem* node, QList<QTreeWidgetItem*>& out ) const;
        void applyGeometry();

        // Effective panel width: normally m_panelWidth, but clamped to the
        // parent width on small screens so the panel never overflows the canvas
        // area (responsive). Identical to m_panelWidth on normal desktops.
        int  effectivePanelWidth() const;
        // How many grid columns fit the current effective width (2..kGridCols).
        int  columnsForWidth() const;

        QLineEdit*   m_search;
        QScrollArea* m_scroll;
        QWidget*     m_content;
        QVBoxLayout* m_contentLay;
        QToolButton* m_notch;

        QPropertyAnimation* m_anim;
        bool m_hideOnAnimEnd = false;   // set when sliding out to a full hide

        // OLD (multi-expand): a set of every open category — several could be
        // expanded at once, which scattered the panel and confused which list
        // belonged to which card.
        // QSet<QString> m_expanded;   // expanded category names
        // NEW (accordion): the single currently-open category (empty = none).
        // Opening one closes any other, so at most one list shows at a time.
        QString       m_expandedCat;
        QString       m_filter;

        bool m_collapsed = false;
        int  m_top    = 0;
        int  m_availH = 0;

        int m_notchWidth  = 0;      // notch removed; rail Components button toggles
        // The notch tab, when present, sits just outside the body on the right
        // edge, so total = body + notch.
        //
        // 254 is sized around the card grid, not picked for its own sake: three
        // 70px cards + two 6px gaps = 222. That grid must fit in its NARROWEST
        // home — nested inside an expanded category box — so the width has to
        // cover kBodyPad (10) *and* kExpanderPad (6) on each side:
        //   222 + 2*6 (expander) + 2*10 (body) = 254.
        // 247 (which counted only kBodyPad) is what made an expanded category
        // 7px too wide to fit, clipping it off the panel's right edge.
        // Narrowing the panel or widening the card without rechecking this sum
        // drops the grid to 2 columns.
        int m_panelWidth  = 254;    // expanded total width
        int m_notchHeight = 80;     // compact tab height (not full-height)

        // Responsive sizing: on a screen too narrow for the full panel, the
        // panel width is clamped to the parent (leaving m_edgeGap of canvas
        // visible) but never below m_minPanelWidth. That floor MUST genuinely
        // fit 2 cards at the deepest nesting, because columnsForWidth() clamps
        // to a 2-column minimum and will hand back 2 whether or not they fit:
        //   2*70 + 6 = 146, + 2*6 (expander) + 2*10 (body) = 178.
        int m_minPanelWidth = 178;  // floor: still fits 2 cards, even nested
        int m_edgeGap       = 24;   // sliver of canvas kept when width-capped
        int m_cols          = 3;    // current responsive column count

 static ComponentPanel* m_pSelf;
};
