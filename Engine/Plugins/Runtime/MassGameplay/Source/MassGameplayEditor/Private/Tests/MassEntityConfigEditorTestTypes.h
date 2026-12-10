// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Mass/EntityElementTypes.h"
#include "UObject/ObjectPtr.h"

#include "MassEntityConfigEditorTestTypes.generated.h"

/** Fragment used only by the Mass entity config editor subsystem tests. */
USTRUCT()
struct FMassEntityConfigEditorTestFragment : public FMassFragment
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Test")
	int32 Value = 1;

	UPROPERTY(EditAnywhere, Category = "Test")
	float Scale = 1.f;

	UPROPERTY(EditAnywhere, Category = "Test")
	TArray<int32> Values;

	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UObject> Object;
};

/** Tag used only by the Mass entity config editor subsystem tests. */
USTRUCT()
struct FMassEntityConfigEditorTestTag : public FMassTag
{
	GENERATED_BODY()
};
