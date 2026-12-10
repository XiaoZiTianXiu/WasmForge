// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintModes/RenderGridApplicationModes.h"


// Mode constants
const FName UE::RenderGrid::Private::FRenderGridApplicationModes::ListingMode("ListingName");
const FName UE::RenderGrid::Private::FRenderGridApplicationModes::LogicMode("LogicName");


FText UE::RenderGrid::Private::FRenderGridApplicationModes::GetLocalizedMode(const FName InMode)
{
	static TMap<FName, FText> LocModes;
	if (LocModes.Num() == 0)
	{
		LocModes.Add(ListingMode, NSLOCTEXT("RenderGridBlueprintModes", "ListingMode", "Listing"));
		LocModes.Add(LogicMode, NSLOCTEXT("RenderGridBlueprintModes", "LogicMode", "Logic"));
	}

	check(InMode != NAME_None);
	const FText* OutDesc = LocModes.Find(InMode);
	check(OutDesc);

	return *OutDesc;
}
