// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Types/SlateEnums.h"
#include "DragBoxPosition.generated.h"

/** Used to restore position of widget in SDraggableBoxOverlay. */
USTRUCT()
struct FToolWidget_DragBoxPosition
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Layout")
	FVector2f RelativeOffset = FVector2f::ZeroVector;

	UPROPERTY(EditAnywhere, Category = "Layout")
	TEnumAsByte<EHorizontalAlignment> HAlign = HAlign_Left;

	UPROPERTY(EditAnywhere, Category = "Layout")
	TEnumAsByte<EVerticalAlignment> VAlign = VAlign_Bottom;

	FToolWidget_DragBoxPosition() = default;
	explicit FToolWidget_DragBoxPosition(
		const FVector2f& RelativeOffset, const TEnumAsByte<EHorizontalAlignment>& HAlign, const TEnumAsByte<EVerticalAlignment>& VAlign
		)
		: RelativeOffset(RelativeOffset)
		, HAlign(HAlign)
		, VAlign(VAlign)
	{}
	
	bool operator==(const FToolWidget_DragBoxPosition& Other) const
	{
		return Other.RelativeOffset == RelativeOffset && HAlign == Other.HAlign && VAlign == Other.VAlign;
	}
};
