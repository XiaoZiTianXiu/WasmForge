// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "CoreTypes.h"

class FString;

namespace UE4PathViews_Private
{

void CollapseRelativeDirectoriesImpl(FString& InPath, bool bCollapseAllPossible, bool& bOutAllCollapsed);
void CollapseRelativeDirectoriesImpl(FStringBuilderBase& InPath, bool bCollapseAllPossible, bool& bOutAllCollapsed);

}