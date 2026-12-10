// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFAssetInstance.h"
#include "Script/UAFScriptContextData.h"
#include "UAFAssetContextData.generated.h"

struct FAnimNextModuleInstance;

// Context structure passed to script calls
USTRUCT()
struct FUAFAssetContextData : public FUAFScriptContextData
{
	GENERATED_BODY()

	FUAFAssetContextData() = default;

	FUAFAssetContextData(FUAFAssetInstance& InInstance, FName InEventName, float InDeltaTime)
		: FUAFScriptContextData(InEventName)
		, Instance(&InInstance)
		, DeltaTime(InDeltaTime)
	{
	}

	// Get the current delta time for this execution
	float GetDeltaTime() const
	{
		return DeltaTime;
	}

	// Get the instance that is currently executing.
	FUAFAssetInstance& GetInstance() const
	{
		check(Instance != nullptr);
		return *Instance;
	}

	// Asset to dispatch into for a cross-VM call, or null for a local call on the executing instance's own VM.
	const UObject* GetOwnerAsset() const
	{
		return OwnerAsset;
	}

	// Set the cross-VM target asset
	void SetOwnerAsset(const UObject* InOwnerAsset)
	{
		OwnerAsset = InOwnerAsset;
	}

private:
	// Instance that is currently executing.
	FUAFAssetInstance* Instance = nullptr;

	// The current delta time for this execution
	float DeltaTime = 0.0f;

	// Optional cross-VM target (see GetOwnerAsset). Not a UPROPERTY, the caller keeps the asset alive for the synchronous call.
	const UObject* OwnerAsset = nullptr;

	friend struct FAnimNextExecuteContext;
};
