// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SceneStateEditorUtils.h"
#include "UObject/Class.h"

namespace UE::SceneState::Editor
{

FText GetStructTooltip(const UStruct& InStruct)
{
	return InStruct.GetMetaDataText(TEXT("Tooltip"), TEXT("UObjectToolTips"), InStruct.GetFullGroupName(/*bStartWithOuter*/false));
}

} // UE::SceneState::Editor
