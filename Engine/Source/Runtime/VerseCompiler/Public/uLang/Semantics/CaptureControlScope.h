// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// uLang Compiler Public API

#pragma once

#include "uLang/Semantics/CaptureScope.h"
#include "uLang/Semantics/ControlScope.h"

namespace uLang
{
class CCaptureControlScope : public CControlScope, public CCaptureScope
{
public:
    CCaptureControlScope(CScope* Parent, CSemanticProgram& Program)
        : CControlScope{Parent, Program}
    {
    }

    virtual CScope* AsScope() override { return this; }

    virtual const CCaptureScope* AsCaptureScopeNullable() const override { return this; }

    virtual CCaptureScope* GetParentCaptureScope() const override
    {
        return _Parent->GetCaptureScope();
    }
};
}
