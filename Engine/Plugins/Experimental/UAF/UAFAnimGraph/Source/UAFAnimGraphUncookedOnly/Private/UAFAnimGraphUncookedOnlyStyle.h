// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

class FUAFAnimGraphUncookedOnlyStyle final : public FSlateStyleSet
{
public:
	static FUAFAnimGraphUncookedOnlyStyle& Get();

private:
	FUAFAnimGraphUncookedOnlyStyle();
	~FUAFAnimGraphUncookedOnlyStyle();

	// Resolve path relative to plugin's resources directory
	static FString InResources(const FString& RelativePath);
};

