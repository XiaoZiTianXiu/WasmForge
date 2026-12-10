// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FilterBlueprintFunctionLibrary.h"

#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

ULevelSnapshotFilter* UFilterBlueprintFunctionLibrary::CreateFilterByClass(const TSubclassOf<ULevelSnapshotFilter>& Class, FName Name, UObject* Outer)
{
	if (!IsValid(Outer))
	{
		Outer = GetTransientPackage();
	}
	
	return NewObject<ULevelSnapshotFilter>(Outer, Class, Name);
}
