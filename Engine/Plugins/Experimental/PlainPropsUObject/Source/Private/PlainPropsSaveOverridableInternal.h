// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PlainPropsTypes.h"
#include "PlainPropsSave.h"

struct FOverriddenPropertySet;
struct FOverriddenPropertyNode;

namespace PlainProps
{

namespace UE
{

FName GetOverridePropertyName(const FOverriddenPropertyNode& Override);

FBuiltStruct* SaveStructOverrides(const FOverriddenPropertySet& Overrides, FBaseline Base, FBindId BindId, const FSaveContext& Context);

const FOverriddenPropertySet* GetSaveOverrides();

bool IsExternalizedArray(const FOverriddenPropertyNode* Node);

} // namespace UE
} // namespace PlainProps
