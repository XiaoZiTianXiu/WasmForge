// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Setters/SceneStateSetterUtils.h"

namespace UE::SceneState
{

bool CallValueSetter(uint8* InDestValuePtr, const FSceneStateBindingResolvedReference& InPropertyReference, const uint8* InSourceValuePtr, int32 InArrayIndex)
{
	const FProperty* const DestProperty = InPropertyReference.SourceLeafProperty;
	if (!ensureMsgf(InArrayIndex >= 0 && InArrayIndex < DestProperty->ArrayDim, TEXT("Index %d outside property array dim bounds %d!"), InArrayIndex, DestProperty->ArrayDim))
	{
		return false;
	}

	// No setter, can't call via this method
	if (!DestProperty->HasSetter())
	{
		return false;
	}

	// Reverse logic of ContainerPtrToValuePtr (i.e. ValuePtrToContainerPtr)
	uint8* const DestContainerPtr = InDestValuePtr - (DestProperty->GetOffset_ForInternal() + DestProperty->GetElementSize() * InArrayIndex);

	// check that this reverse logic remains 'up-to-date' with the latest ContainerPtrToValuePtr logic
	checkf(DestProperty->ContainerPtrToValuePtr<uint8>(DestContainerPtr) == InDestValuePtr, TEXT("ValuePtrToContainerPtr logic outdated. Verify against ContainerPtrToValuePtr."));

	DestProperty->CallSetter(DestContainerPtr, InSourceValuePtr);
	return true;
}

} // UE::SceneState
