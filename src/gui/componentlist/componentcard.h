/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QToolButton>
#include <QPoint>

class QFontMetrics;

// A single entry in the component library panel.
//
// Three visual kinds share one widget so the panel can mix grid cards and
// list rows freely:
//   - CategoryCard : grid card (icon top / label below) for an expandable
//                    category. A click toggles its inline component list;
//                    a small chevron marks it as expandable.
//   - LeafCard     : grid card for a placeable component. Drag drops it on
//                    the canvas; a plain click starts click-placement (the
//                    component sticks to the cursor until the next click).
//   - ListRow      : compact row (icon beside label) used inside an expanded
//                    category list and in search results. Same drag/click
//                    placement behaviour as LeafCard.
//
// Styling is declarative via objectName ("componentCard" / "componentListRow")
// in resources/themes/{light,dark}.qss — see theme.qss.template.
class ComponentCard : public QToolButton
{
    Q_OBJECT
    public:
        enum Kind { CategoryCard, LeafCard, ListRow };

        ComponentCard( Kind kind, const QString& name, const QString& nameTr,
                       const QString& compType, const QIcon& icon, const QString& iconPath,
                       QWidget* parent = nullptr );
        ~ComponentCard(){}

        QString name() const { return m_name; }

        // Fixed grid-card width (px). Exposed so ComponentPanel can decide how
        // many columns fit the available width for responsive reflow.
        static int gridCardWidth();

        // The rest of the grid-card metrics, so another panel can build a card
        // that matches instead of re-guessing them (the label font is pinned in
        // code, NOT in the .qss, so a hand-built card renders visibly larger).
        static int gridCardHeight();
        static int gridCardIconSize();
        static int gridCardFontPx();
        static int gridCardLabelWidth();

        // Word-wrap `text` to at most two lines that fit within `maxW`, eliding
        // the overflow on the second line. Lines are joined with '\n'. Public so
        // other panels building look-alike cards wrap labels identically.
        static QString wrapTwoLines( const QString& text, const QFontMetrics& fm, int maxW );

        // Expanded state only matters for CategoryCard: drives the chevron
        // direction and the :checked QSS highlight.
        void setExpanded( bool e );
        bool isExpanded() const { return m_expanded; }

        // A ListRow must never let its label dictate how wide the panel is.
        // QToolButton's default minimum width includes the full text, and the
        // rows sit in a QScrollArea with the horizontal scrollbar off, so one
        // long component name would push the content wider than the viewport
        // and clip every row off the right edge. Report a minimum that fits the
        // icon plus a few characters and let paintEvent elide the rest.
        QSize minimumSizeHint() const override;

    signals:
        // Emitted by a CategoryCard click so the panel can expand/collapse
        // the matching inline component list.
        void categoryToggled( const QString& name );

    protected:
        void mousePressEvent( QMouseEvent* event ) override;
        void mouseMoveEvent( QMouseEvent* event ) override;
        void mouseReleaseEvent( QMouseEvent* event ) override;
        void paintEvent( QPaintEvent* event ) override;

    private:
        void startDragOrPlace();   // shared leaf/row behaviour helpers
        void place();

        Kind    m_kind;
        QString m_name;
        QString m_compType;

        QPoint m_pressPos;
        bool   m_dragStarted = false;
        bool   m_expanded    = false;
};
