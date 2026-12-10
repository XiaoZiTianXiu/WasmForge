// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "UObject/Object.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "DynamicMeshElementSelectionMechanicContextObject.generated.h"

#define UE_API MODELINGCOMPONENTS_API

class UDynamicMeshElementSelectionMechanic;
class UInteractiveToolsContext;

UCLASS(MinimalAPI, Transient)
class UE_EXPERIMENTAL(5.9, "The dynamic mesh element selection mechanic is experimental while the API is under active development.") UDynamicMeshElementSelectionMechanicContextObject
	: public UObject
{
	GENERATED_BODY()

	friend class UDynamicMeshElementSelectionMechanic;

public:
	/** Add a context object to InToolsContext if none is found, so that UI can bind to mechanics set up by its tools. */
	static UE_API UDynamicMeshElementSelectionMechanicContextObject* Register(UInteractiveToolsContext* InToolsContext);
	static UE_API void Deregister(UInteractiveToolsContext* InToolsContext);

	/** @return the most recently set up mechanic that is enabled, else the most recently set up mechanic, or nullptr */
	UE_API UDynamicMeshElementSelectionMechanic* GetActiveMechanic() const;

private:
	void AddMechanic(UDynamicMeshElementSelectionMechanic* InMechanic);
	void RemoveMechanic(UDynamicMeshElementSelectionMechanic* InMechanic);

	TArray<TWeakObjectPtr<UDynamicMeshElementSelectionMechanic>> Mechanics;
};

#undef UE_API
