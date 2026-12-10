// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuCO/CustomizableObjectCompilerTypes.h"

class UCustomizableObject;

#define UE_API CUSTOMIZABLEOBJECTEDITOR_API


UE_API FCompilationOptions GetCompilationOptions(const UCustomizableObject& Object);


#undef UE_API