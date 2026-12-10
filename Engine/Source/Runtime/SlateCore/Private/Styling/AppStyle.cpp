// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Styling/AppStyle.h"

#include "Styling/CoreStyle.h"
#include "Styling/SlateStyleRegistry.h"

FName FAppStyle::AppStyleName = "CoreStyle";

const ISlateStyle& FAppStyle::Get()
{
	if (const ISlateStyle* AppStyle = FSlateStyleRegistry::FindSlateStyle(AppStyleName))
	{
		return *AppStyle;
	}

	return FCoreStyle::GetCoreStyle();
}

void FAppStyle::SetAppStyleSetName(const FName& InName)
{
	// warn style not found ?

	AppStyleName = InName;
}

const FName FAppStyle::GetAppStyleSetName()
{
	return AppStyleName;
}

void FAppStyle::SetAppStyleSet(const ISlateStyle& InStyle)
{
	AppStyleName = InStyle.GetStyleSetName();
}

