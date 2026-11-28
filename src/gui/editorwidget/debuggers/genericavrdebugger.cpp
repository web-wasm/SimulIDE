/***************************************************************************
 *   Copyright (C) 2026 by Santiago González                               *
 *                                                                         *
 ***( see copyright.txt file at root folder )*******************************/

#include <QFileInfo>

#include "genericavrdebugger.h"
#include "mainwindow.h"

GenericAvrDebugger::GenericAvrDebugger( CodeEditor* parent, OutPanelText* outPane )
                  : AvrGccDebugger( parent, outPane )
{
#ifdef __EMSCRIPTEN__
    // WASM: build artifacts live in the source file's (MCU-specific) folder so
    // each MCU stays separated. The zip is extracted here, so the .elf lands at
    // <mcuDir>/build/<name>.elf (postProcess appends "/build/"). No trailing
    // slash — append logic adds the separator.
    m_buildPath = QFileInfo( m_file ).absolutePath();
#else
    m_buildPath = MainWindow::self()->getConfigPath("codeeditor/buildAvr");
#endif
}

GenericAvrDebugger::~GenericAvrDebugger(){}

bool GenericAvrDebugger::postProcess()
{
    QString oldBuildPath = m_buildPath;

    m_buildPath = m_buildPath+"/build/";

    bool ok = AvrGccDebugger::postProcess();

    m_buildPath = oldBuildPath;
    return ok;
}
