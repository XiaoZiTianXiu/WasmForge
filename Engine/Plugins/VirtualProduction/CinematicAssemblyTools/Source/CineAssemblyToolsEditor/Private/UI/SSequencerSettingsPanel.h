// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Widgets/SCompoundWidget.h"

#include "Widgets/DeclarativeSyntaxSupport.h"

/**
 * UI for the Sequencer Settings panel in the Production Wizard
 */
class SSequencerSettingsPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SSequencerSettingsPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
};
