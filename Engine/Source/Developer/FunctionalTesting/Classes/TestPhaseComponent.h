// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/UObjectGlobals.h"
#include "Components/SceneComponent.h"
#include "TestPhaseComponent.generated.h"

UCLASS(hidecategories=Object, editinlinenew)
class UTestPhaseComponent : public USceneComponent
{
	GENERATED_BODY()

public:
	UTestPhaseComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//virtual void Start();
};
