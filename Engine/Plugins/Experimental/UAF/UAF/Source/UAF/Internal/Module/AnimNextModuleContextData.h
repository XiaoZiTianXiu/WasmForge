// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAFAssetInstance.h"
#include "Script/UAFAssetContextData.h"
#include "AnimNextModuleContextData.generated.h"

struct FAnimNextModuleInstance;
struct FInstancedPropertyBag;

// Context structure passed to script calls
USTRUCT()
struct FAnimNextModuleContextData : public FUAFAssetContextData
{
	GENERATED_BODY()

	FAnimNextModuleContextData() = default;

	UAF_API FAnimNextModuleContextData(FAnimNextModuleInstance& InInstance, FName InEventName, float InDeltaTime);

	// Get the object that the module instance is bound to, if any
	UAF_API UObject* GetObject() const;

	// Get the currently executing module.
	UAF_API FAnimNextModuleInstance& GetModuleInstance() const;

	// Get the arguments the running event was called with, if any. Only valid for the duration of the call
	const FInstancedPropertyBag* GetEventArguments() const
	{
		return EventArguments;
	}

	// Set the arguments passed to the event. The bag must outlive the call; it is not copied
	void SetEventArguments(const FInstancedPropertyBag* InEventArguments)
	{
		EventArguments = InEventArguments;
	}

private:
	const FInstancedPropertyBag* EventArguments = nullptr;
};
