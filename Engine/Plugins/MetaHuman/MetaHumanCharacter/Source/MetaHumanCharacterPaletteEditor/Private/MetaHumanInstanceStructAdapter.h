// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "MetaHumanPaletteItemPath.h"
#include "StructUtils/InstancedStruct.h"

#include "MetaHumanInstanceStructAdapter.generated.h"

class UMetaHumanSessionHandleBase;
class UMetaHumanInstance;

/**
 * Temporary scaffolding that lets Python author Instance parameter overrides as reflected structs,
 * until FInstancedPropertyBag has Python support. Delete this class then; the permanent API is the
 * FInstancedPropertyBag functions on the editing sessions and UMetaHumanInstance.
 */
UCLASS()
class UMetaHumanInstanceStructAdapter : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Convert reflected struct fields to a property bag and set them as overrides through the session handle. */
	UFUNCTION(meta = (PythonCallable))
	static bool SetInstanceParameterOverridesFromStruct(UMetaHumanSessionHandleBase* Session, const FMetaHumanPaletteItemPath& ItemPath, const FInstancedStruct& Values);

	/** Read overrides into a copy of Shape. Every requested field must exist with the exact reflected type. */
	UFUNCTION(meta = (PythonCallable))
	static FInstancedStruct GetInstanceParameterOverridesAsStruct(UMetaHumanInstance* Instance, const FMetaHumanPaletteItemPath& ItemPath, const FInstancedStruct& Shape);

	/** Read effective parameters into a copy of Shape, without triggering a build or assembly. */
	UFUNCTION(meta = (PythonCallable))
	static FInstancedStruct GetCurrentInstanceParametersAsStruct(UMetaHumanInstance* Instance, const FMetaHumanPaletteItemPath& ItemPath, const FInstancedStruct& Shape);
};
