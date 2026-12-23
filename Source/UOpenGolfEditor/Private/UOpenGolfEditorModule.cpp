// SPDX-License-Identifier: MIT
#include "Modules/ModuleManager.h"

namespace CourseDesigner { void Register(); }

/** The game's editor tools. The game module (UOpenGolf) ships in the game, so it holds none. */
class FUOpenGolfEditorModule : public IModuleInterface
{
    virtual void StartupModule() override
    {
        if (!IsRunningCommandlet() && GIsEditor) CourseDesigner::Register();
    }
};
IMPLEMENT_MODULE(FUOpenGolfEditorModule, UOpenGolfEditor);
