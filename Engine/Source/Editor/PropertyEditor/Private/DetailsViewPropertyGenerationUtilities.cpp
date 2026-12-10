// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DetailsViewPropertyGenerationUtilities.h"

FDetailsViewPropertyGenerationUtilities::FDetailsViewPropertyGenerationUtilities(SDetailsViewBase& InDetailsView)
	: DetailsViewPtr(StaticCastWeakPtr<SDetailsViewBase>(InDetailsView.AsWeak()))
{
}

const FCustomPropertyTypeLayoutMap& FDetailsViewPropertyGenerationUtilities::GetInstancedPropertyTypeLayoutMap() const
{
	if (TSharedPtr<SDetailsViewBase> DetailsView = DetailsViewPtr.Pin())
	{
		return DetailsView->GetCustomPropertyTypeLayoutMap();
	}

	static FCustomPropertyTypeLayoutMap Empty;
	return Empty;
}

void FDetailsViewPropertyGenerationUtilities::RebuildTreeNodes()
{
	if (TSharedPtr<SDetailsViewBase> DetailsView = DetailsViewPtr.Pin())
	{
		DetailsView->RerunCurrentFilter();
	}
}