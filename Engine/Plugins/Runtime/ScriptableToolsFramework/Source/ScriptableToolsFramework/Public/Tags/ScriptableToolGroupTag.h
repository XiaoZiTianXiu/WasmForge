// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Misc/Optional.h"

#include "ScriptableToolGroupTag.generated.h"

UCLASS(MinimalAPI, Abstract, Blueprintable, Const)
class UScriptableToolGroupTag
	: public UObject
{
public:
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "General")
	FString Name;
};
