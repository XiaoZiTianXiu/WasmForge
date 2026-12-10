// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UObject/Object.h"
#include "Math/MathFwd.h"

#include "SinglePropertyTests.generated.h"

#if WITH_EDITORONLY_DATA

UCLASS()
class UPropertyEditorSinglePropertyTestClass : public UObject
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere, Category = "Properties")
	FVector Vector;
};

#endif // WITH_EDITORONLY_DATA