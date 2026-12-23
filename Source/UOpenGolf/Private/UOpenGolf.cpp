// SPDX-License-Identifier: MIT
#include "Modules/ModuleManager.h"

#include "OpenGolfSettings.h"
// The game's editor tools (the Course Designer) are in the UOpenGolfEditor module.
class FOpenGolfModule : public FDefaultGameModuleImpl
{
    virtual void ShutdownModule() override { GolfSettings::ShutdownDiagnostics(); }
};
IMPLEMENT_PRIMARY_GAME_MODULE(FOpenGolfModule, UOpenGolf, "UOpenGolf");
