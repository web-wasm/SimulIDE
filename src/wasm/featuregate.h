/***************************************************************************
 *   Copyright (C) 2026 by ElectronicWings                                 *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#pragma once

#include <QSet>
#include <QString>

// Parent-supplied gate over which library components and toolbar actions
// are visible. Loaded once at SimulIDE startup from
// sessionStorage["simulide_features"] (WASM only); on desktop builds the
// gate is inert and everything stays enabled.
//
// JSON shape the parent writes to sessionStorage:
//   {
//     "components": ["FixedVolt", "DigitalInput", ...], // ALLOWLIST: only
//                                                       // listed types
//                                                       // appear.
//     "toolbar":    ["new", "save", "powerCirc", ...]   // ALLOWLIST: only
//                                                       // listed buttons
//                                                       // appear.
//   }
//
// If no config exists in sessionStorage (standalone usage, dev builds),
// every gate query returns true and the UI is unchanged.
class FeatureGate
{
    public:
        static FeatureGate* self();

        // True if a parent-supplied config was actually loaded. When false
        // every gate query short-circuits to allowed=true (standalone /
        // fallback behaviour).
        bool isActive() const { return m_active; }

        // Library component type (matches LibraryItem::type() — i.e. the
        // 4th argument of the LibraryItem constructor, e.g. "FixedVolt",
        // "DigitalInputBus", "Fixed Voltage"). Category-header library
        // items (createItemFnPtr == nullptr) bypass the gate so the
        // sidebar still shows the section dividers.
        bool componentAllowed( const QString& type ) const;

        // Toolbar action key (stable identifier the C++ side chooses —
        // see the call sites in CircuitWidget::createToolBars).
        bool toolbarAllowed( const QString& key ) const;

    private:
        FeatureGate();
        void loadFromSessionStorage();

        bool          m_active = false;
        QSet<QString> m_components;
        QSet<QString> m_toolbar;
};
