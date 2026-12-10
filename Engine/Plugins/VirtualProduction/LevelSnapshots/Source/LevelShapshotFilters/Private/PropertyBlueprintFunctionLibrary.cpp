// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PropertyBlueprintFunctionLibrary.h"

#include "LevelSnapshotFilterParams.h"

FString UPropertyBlueprintFunctionLibrary::GetPropertyOriginPath(const TFieldPath<FProperty>& Property)
{
	return Property.ToString();
}

FString UPropertyBlueprintFunctionLibrary::GetPropertyName(const TFieldPath<FProperty>& Property)
{
	return Property->GetName();
}

AActor* UPropertyBlueprintFunctionLibrary::LoadSnapshotActor(const FIsDeletedActorValidParams& Params)
{
	return ensure(Params.HelperForDeserialization) ? Params.HelperForDeserialization(Params.SavedActorPath) : nullptr;
}

UClass* UPropertyBlueprintFunctionLibrary::GetActorClassFromDeletedParams(const FIsDeletedActorValidParams& Params)
{
	return ensure(Params.ClassGetter) ? Params.ClassGetter(Params.SavedActorPath) : nullptr;
}
