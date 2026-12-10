// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Styling/SegmentedControlStyle.h"
#include "Brushes/SlateNoResource.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SegmentedControlStyle)

const FName FSegmentedControlStyle::TypeName( TEXT("FSegmentedControlStyle") );

FSegmentedControlStyle::FSegmentedControlStyle()
	: BackgroundBrush(FSlateNoResource())
	, UniformPadding(0)
{
}

void FSegmentedControlStyle::GetResources( TArray< const FSlateBrush* >& OutBrushes ) const
{
	OutBrushes.Add(&BackgroundBrush);
	ControlStyle.GetResources(OutBrushes);
	FirstControlStyle.GetResources(OutBrushes);
	LastControlStyle.GetResources(OutBrushes);
}

const FSegmentedControlStyle& FSegmentedControlStyle::GetDefault()
{
	static FSegmentedControlStyle Default;
	return Default;
}
