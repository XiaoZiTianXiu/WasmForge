// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RCSignatureAction.h"
#include "Widgets/SCompoundWidget.h"

class SLayeredImage;

class SRCSignatureActionIcon : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRCSignatureActionIcon) {}
		SLATE_ARGUMENT(FRCSignatureActionIcon, ActionIcon)
	SLATE_END_ARGS()

	static constexpr float IconSize = 16.f;

	void Construct(const FArguments& InArgs);

	void SetActionIcon(const FRCSignatureActionIcon& InActionIcon);

private:
	TSharedPtr<SLayeredImage> LayeredImage;
};
