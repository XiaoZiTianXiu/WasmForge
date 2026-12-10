// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/EngineTypes.h"

#if WITH_EDITOR

class UDataLayerInstance;
class UWorld;

/**
 * FDataLayerEditorContext
 */

struct FDataLayerEditorContext
{
public:
	static const uint32 EmptyHash = 0;
	FDataLayerEditorContext() : Hash(FDataLayerEditorContext::EmptyHash) {}
	ENGINE_API FDataLayerEditorContext(UWorld* InWorld, const TArray<FName>& InDataLayerInstances);
	inline bool IsEmpty() const { return (Hash == FDataLayerEditorContext::EmptyHash) && DataLayerInstances.IsEmpty(); }
	inline uint32 GetHash() const { return Hash; }
	inline const TArray<FName>& GetDataLayerInstanceNames() const { return DataLayerInstances; }
private:
	uint32 Hash;
	TArray<FName> DataLayerInstances;
};
#endif
