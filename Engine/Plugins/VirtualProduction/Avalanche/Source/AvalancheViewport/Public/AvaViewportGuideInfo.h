// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/MathFwd.h"
#include "Templates/SharedPointerFwd.h"
#include "Types/SlateEnums.h"
#include "AvaViewportGuideInfo.generated.h"

class FJsonObject;

UENUM()
enum class EAvaViewportGuideState : uint8
{
	Disabled,
	Enabled,
	SnappedTo
};

USTRUCT()
struct AVALANCHEVIEWPORT_API FAvaViewportGuideInfo
{
	GENERATED_BODY()

	static bool DeserializeJson(const TSharedRef<FJsonObject>& InJsonObject, FAvaViewportGuideInfo& OutGuideInfo, const FVector2f& InViewportSize);

	bool SerializeJson(const TSharedRef<FJsonObject>& InJsonObject, const FVector2f& InViewportSize) const;

	UPROPERTY()
	TEnumAsByte<EOrientation> Orientation = EOrientation::Orient_Horizontal;

	UPROPERTY()
	float OffsetFraction = 0.0f;

	UPROPERTY()
	EAvaViewportGuideState State = EAvaViewportGuideState::Disabled;

	UPROPERTY()
	bool bLocked = false;

	bool IsEnabled() const { return State != EAvaViewportGuideState::Disabled; }
};
