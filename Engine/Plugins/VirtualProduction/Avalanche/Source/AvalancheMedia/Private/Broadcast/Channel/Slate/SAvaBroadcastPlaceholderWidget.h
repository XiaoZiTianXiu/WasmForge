// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"
#include "Widgets/SCompoundWidget.h"

class FText;
class STextBlock;

class SAvaBroadcastPlaceholderWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SAvaBroadcastPlaceholderWidget) {}
	SLATE_END_ARGS()

	/** Constructs this widget with InArgs */
	void Construct(const FArguments& InArgs);

	void SetChannelName(const FText& InChannelName);
	
protected:
	TSharedPtr<STextBlock> ChannelText;
};
