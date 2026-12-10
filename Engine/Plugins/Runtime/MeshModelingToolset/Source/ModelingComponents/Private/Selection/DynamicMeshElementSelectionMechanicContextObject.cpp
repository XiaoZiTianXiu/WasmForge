// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Selection/DynamicMeshElementSelectionMechanicContextObject.h"

#include "ContextObjectStore.h"
#include "InteractiveToolsContext.h"
#include "Selection/DynamicMeshElementSelectionMechanic.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DynamicMeshElementSelectionMechanicContextObject)

UDynamicMeshElementSelectionMechanicContextObject* UDynamicMeshElementSelectionMechanicContextObject::Register(UInteractiveToolsContext* InToolsContext)
{
	if (ensure(InToolsContext != nullptr && InToolsContext->ContextObjectStore != nullptr) == false)
	{
		return nullptr;
	}

	if (UDynamicMeshElementSelectionMechanicContextObject* Found = InToolsContext->ContextObjectStore->FindContext<UDynamicMeshElementSelectionMechanicContextObject>())
	{
		return Found;
	}

	UDynamicMeshElementSelectionMechanicContextObject* ContextObject = NewObject<UDynamicMeshElementSelectionMechanicContextObject>(InToolsContext->ToolManager);
	const bool bAdded = InToolsContext->ContextObjectStore->AddContextObject(ContextObject);
	ensure(bAdded);
	return ContextObject;
}

void UDynamicMeshElementSelectionMechanicContextObject::Deregister(UInteractiveToolsContext* InToolsContext)
{
	if (ensure(InToolsContext != nullptr && InToolsContext->ContextObjectStore != nullptr))
	{
		InToolsContext->ContextObjectStore->RemoveContextObjectsOfType<UDynamicMeshElementSelectionMechanicContextObject>();
	}
}

void UDynamicMeshElementSelectionMechanicContextObject::AddMechanic(UDynamicMeshElementSelectionMechanic* InMechanic)
{
	if (InMechanic != nullptr)
	{
		Mechanics.AddUnique(InMechanic);
	}
}

void UDynamicMeshElementSelectionMechanicContextObject::RemoveMechanic(UDynamicMeshElementSelectionMechanic* InMechanic)
{
	Mechanics.Remove(InMechanic);
}

UDynamicMeshElementSelectionMechanic* UDynamicMeshElementSelectionMechanicContextObject::GetActiveMechanic() const
{
	UDynamicMeshElementSelectionMechanic* MostRecentMechanic = nullptr;
	for (int32 Index = Mechanics.Num() - 1; Index >= 0; --Index)
	{
		UDynamicMeshElementSelectionMechanic* Mechanic = Mechanics[Index].Get();
		if (Mechanic == nullptr)
		{
			continue;
		}
		if (Mechanic->IsEnabled())
		{
			return Mechanic;
		}
		if (MostRecentMechanic == nullptr)
		{
			MostRecentMechanic = Mechanic;
		}
	}
	return MostRecentMechanic;
}
