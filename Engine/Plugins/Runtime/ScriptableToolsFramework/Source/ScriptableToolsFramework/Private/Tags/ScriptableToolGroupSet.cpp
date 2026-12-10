// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tags/ScriptableToolGroupSet.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ScriptableToolGroupSet)

void FScriptableToolGroupSet::SanitizeGroups()
{
	FGroupSet GroupSetCopy = Groups;
	GroupSetCopy.Remove(nullptr);
	Groups = GroupSetCopy;
}

