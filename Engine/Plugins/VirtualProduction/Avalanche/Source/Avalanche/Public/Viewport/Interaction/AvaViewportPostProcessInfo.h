// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UObject/SoftObjectPtr.h"
#include "AvaViewportPostProcessInfo.generated.h"

class UTexture;

UENUM()
enum class EAvaViewportPostProcessType_Deprecated : uint8
{
	None,
	Background,
	RedChannel,
	GreenChannel,
	BlueChannel,
	AlphaChannel
};

USTRUCT()
struct FAvaViewportPostProcessInfo_Deprecated
{
	GENERATED_BODY()

	UPROPERTY()
	EAvaViewportPostProcessType_Deprecated Type = EAvaViewportPostProcessType_Deprecated::None;

	UPROPERTY()
	TSoftObjectPtr<UTexture> Texture = nullptr;

	UPROPERTY()
	float Opacity = 1.0f;
};
