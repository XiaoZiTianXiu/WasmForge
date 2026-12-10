// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "PortamentoSettings.generated.h"

UENUM()
enum class EPortamentoMode : uint8
{
	Legato			UMETA(Json="legato"),
	Persistent		UMETA(Json="persistent"),
	Num				UMETA(Hidden),
	None			UMETA(Hidden)
};

USTRUCT()
struct FPortamentoSettings
{
	GENERATED_BODY()

public:

	UPROPERTY(EditDefaultsOnly, Category = "Settings")
	bool IsEnabled = false;

	UPROPERTY(EditDefaultsOnly, Category = "Settings")
	EPortamentoMode Mode = EPortamentoMode::Legato;

	UPROPERTY(EditDefaultsOnly, Category = "Settings", Meta = (ClampMin = "0", ClampMax = "10", UIMin = "0", UIMax = "10"))
	float Seconds = 1.0f;
};