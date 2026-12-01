// SPDX-License-Identifier: MIT
#pragma once

#include "Modules/ModuleInterface.h"

class IOpenGolfLinuxDLSS : public IModuleInterface
{
public:
    enum class EMode { Off, Quality, DLAA };
    virtual bool SupportsDLSS() = 0;
    virtual bool SetMode(EMode Mode) = 0;
    virtual EMode GetMode() const = 0;
};
