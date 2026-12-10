// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

namespace uLang
{
enum class ESemanticPass
{
    SemanticPass_Invalid = 0,

    SemanticPass_Types,
    SemanticPass_Attributes,
    SemanticPass_Code,

    SemanticPass__MinValid = SemanticPass_Types,
    SemanticPass__MaxValid = SemanticPass_Code
};
}