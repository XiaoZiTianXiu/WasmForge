// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/UAFInputVariableReference.h"

#include "UObject/PropertyTag.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFInputVariableReference)

bool FUAFInputVariableReference::SerializeFromMismatchedTag(const FPropertyTag& Tag, FStructuredArchive::FSlot Slot)
{
	UScriptStruct* BaseStruct = FAnimNextVariableReference::StaticStruct();
	if (!Tag.GetType().IsStruct(BaseStruct->GetFName()))
	{
		return false;
	}

	// Load the legacy payload as the base type, which in editor also runs the base's PostSerialize and its name/guid validation.
	// Then hand it to the converting constructor so if any conversion specific logic has to happen in the future it can be done in one place.
	FAnimNextVariableReference OldReference;
	BaseStruct->SerializeItem(Slot, &OldReference, nullptr);

	*this = FUAFInputVariableReference(OldReference);

	return true;
}
