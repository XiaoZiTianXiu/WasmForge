// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SceneStateBindingDataHandle.h"
#include "PropertyBindingBindableStructDescriptor.h"
#include "SceneStateBindingDesc.generated.h"

USTRUCT()
struct FSceneStateBindingDesc : public FPropertyBindingBindableStructDescriptor
{
	GENERATED_BODY()

	FSceneStateBindingDesc() = default;

#if WITH_EDITOR
	explicit FSceneStateBindingDesc(const FName InName, const UStruct* InStruct, const FGuid InGuid, const FSceneStateBindingDataHandle& InDataHandle)
		: Super(InName, InStruct, InGuid)
		, DataHandle(InDataHandle)
	{
	}
#endif

	UPROPERTY()
	FSceneStateBindingDataHandle DataHandle;

#if WITH_EDITORONLY_DATA
	/** Section of the bindable struct. Can be used to group bindable structs within the same category menu. */
	UPROPERTY()
	FText Section;
#endif
};
