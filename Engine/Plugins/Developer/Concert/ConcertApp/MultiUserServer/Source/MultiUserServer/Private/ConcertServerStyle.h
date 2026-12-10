// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class FSlateStyleSet;
class ISlateStyle;

/** Style data for Insights tools */
class FConcertServerStyle
{
public:
	static void Initialize();
	static void Shutdown();

	static const ISlateStyle& Get();
	static FName GetStyleSetName();

private:
	
	static TSharedPtr<FSlateStyleSet> StyleInstance;
	
	static FString InContent(const FString& RelativePath, const ANSICHAR* Extension);
	static TSharedRef<FSlateStyleSet> Create();

};
