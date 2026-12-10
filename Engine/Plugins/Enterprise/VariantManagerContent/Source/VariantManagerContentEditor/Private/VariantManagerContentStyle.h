// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"

struct FVariantManagerContentStyle : public FSlateStyleSet
{
public:
	FVariantManagerContentStyle();

	static void Initialize();

	static void Shutdown();

	static const FName GetAppStyleSetName();

	static FVariantManagerContentStyle& Get()
	{
		static FVariantManagerContentStyle Inst;
		return Inst;
	}
};