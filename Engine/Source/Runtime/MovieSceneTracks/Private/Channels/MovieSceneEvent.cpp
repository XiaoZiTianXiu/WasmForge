// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Channels/MovieSceneEvent.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneEvent)

UClass* FMovieSceneEvent::GetBoundObjectPropertyClass() const 
{ 
	if (FObjectProperty* ObjectProperty = CastField<FObjectProperty>(Ptrs.BoundObjectProperty.Get()))
	{
		return ObjectProperty->PropertyClass; 
	}
	else if (FInterfaceProperty* InterfaceProperty = CastField<FInterfaceProperty>(Ptrs.BoundObjectProperty.Get()))
	{
		return InterfaceProperty->InterfaceClass;
	}
	return nullptr; 
}

