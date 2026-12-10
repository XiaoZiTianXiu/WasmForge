// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"

class FVariantManagerStyle final : public FSlateStyleSet
{
public:
	FVariantManagerStyle();

	~FVariantManagerStyle()
	{
		FSlateStyleRegistry::UnRegisterSlateStyle(*this);
	}

	static const FName GetAppStyleSetName();

	static FVariantManagerStyle& Get()
	{
		static FVariantManagerStyle Inst;
		return Inst;
	}
};
