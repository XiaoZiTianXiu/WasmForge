// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Internationalization/Text.h"
#include "Textures/SlateIcon.h"

namespace UE::DisplayBuilders
{
	/**
	 * A class which provides a parameter object for builders consisting of an FText Label and a FSlateIcon icon
	 */
	class FLabelAndIconArgs
	{
	public:
		WIDGETREGISTRATION_API  explicit FLabelAndIconArgs( FText InLabel = FText::GetEmpty(), FSlateIcon InIcon = FSlateIcon() );
		
		FText Label;
		FSlateIcon Icon;
	};
}