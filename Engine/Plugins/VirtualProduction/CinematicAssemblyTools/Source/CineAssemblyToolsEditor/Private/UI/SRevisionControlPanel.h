// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

#include "Widgets/DeclarativeSyntaxSupport.h"

/**
 * UI for the Revision Control panel in the Production Wizard
 */
class SRevisionControlPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRevisionControlPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:

	/** Returns the icon badge to indicate connection status */
	static const FSlateBrush* GetSourceControlIconBadge();
};
