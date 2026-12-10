// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/ISlateStyle.h"
#include "Styling/SlateStyle.h"

class FDMTextureSetStyle final : public FSlateStyleSet
{
public:
	static const ISlateStyle& Get();

	FDMTextureSetStyle();

	virtual ~FDMTextureSetStyle() override = default;
};
