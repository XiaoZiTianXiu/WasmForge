// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SlateIM.h"

#include "Misc/SlateIMManager.h"

namespace SlateIM
{
	void Padding(const FMargin NextPadding)
	{
		FSlateIMManager::Get().NextPadding = NextPadding;
	}

	void HAlign(EHorizontalAlignment NextAlignment)
	{
		FSlateIMManager::Get().NextHAlign = NextAlignment;
	}
	
	void VAlign(EVerticalAlignment NextAlignment)
	{
		FSlateIMManager::Get().NextVAlign = NextAlignment;
	}

	void AutoSize()
	{
		FSlateIMManager::Get().NextAutoSize = true;
	}

	void Fill()
	{
		FSlateIMManager::Get().NextAutoSize = false;
	}

	void MinWidth(float InMinWidth)
	{
		FSlateIMManager::Get().NextMinWidth = InMinWidth;
	}

	void MinHeight(float InMinHeight)
	{
		FSlateIMManager::Get().NextMinHeight = InMinHeight;
	}

	void MaxWidth(float InMaxWidth)
	{
		FSlateIMManager::Get().NextMaxWidth = InMaxWidth;
	}

	void MaxHeight(float InMaxHeight)
	{
		FSlateIMManager::Get().NextMaxHeight = InMaxHeight;
	}

	void Maximize()
	{
		HAlign(HAlign_Fill);
		VAlign(VAlign_Fill);
		Fill();
	}
}
