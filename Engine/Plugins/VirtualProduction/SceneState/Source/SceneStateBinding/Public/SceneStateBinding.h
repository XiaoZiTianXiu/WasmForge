// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PropertyBindingBinding.h"
#include "SceneStateBindingDataHandle.h"
#include "SceneStateBinding.generated.h"

#define UE_API SCENESTATEBINDING_API

/** Represents a binding from a source property to a destination property */
USTRUCT()
struct FSceneStateBinding : public FPropertyBindingBinding
{
	GENERATED_BODY()

	using FPropertyBindingBinding::FPropertyBindingBinding;

	//~ Begin FPropertyBindingBinding
	UE_API virtual FConstStructView GetSourceDataHandleStruct() const override;
	//~ End FPropertyBindingBinding

	/** Handle to the data containing the source property */
	UPROPERTY()
	FSceneStateBindingDataHandle SourceDataHandle;

	/** Handle to the data containing the target property */
	UPROPERTY()
	FSceneStateBindingDataHandle TargetDataHandle;
};

#undef UE_API
