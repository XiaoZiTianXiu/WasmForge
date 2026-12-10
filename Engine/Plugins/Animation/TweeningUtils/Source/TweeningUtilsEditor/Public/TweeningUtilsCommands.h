// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::TweeningUtilsEditor { class FTweeningUtilsCommands; }

UE_DECLARE_TCOMMANDS(UE::TweeningUtilsEditor::FTweeningUtilsCommands, TWEENINGUTILSEDITOR_API)

namespace UE::TweeningUtilsEditor
{
class TWEENINGUTILSEDITOR_API FTweeningUtilsCommands : public TCommands<FTweeningUtilsCommands>
{
public:
	
	TSharedPtr<FUICommandInfo> SetControlsToTween;
	TSharedPtr<FUICommandInfo> SetTweenPushPull;
	TSharedPtr<FUICommandInfo> SetTweenBlendNeighbor;
	TSharedPtr<FUICommandInfo> SetTweenBlendRelative;
	TSharedPtr<FUICommandInfo> SetTweenBlendEase;
	TSharedPtr<FUICommandInfo> SetTweenEasyEase;
	TSharedPtr<FUICommandInfo> SetTweenBlendToTrajectory;
	TSharedPtr<FUICommandInfo> SetTweenSmoothRough;
	TSharedPtr<FUICommandInfo> SetTweenTimeOffset;
	TSharedPtr<FUICommandInfo> SetTweenBlendToNoise;
	TSharedPtr<FUICommandInfo> SetTweenBlendToWave;
	TSharedPtr<FUICommandInfo> SetTweenBlendToBuffer;
	TSharedPtr<FUICommandInfo> SetTweenScaleFromNeighborLeft;
	TSharedPtr<FUICommandInfo> SetTweenScaleFromNeighborRight;
	TSharedPtr<FUICommandInfo> SetTweenBlendToMirror;
	TSharedPtr<FUICommandInfo> ToggleOvershootMode;

	/** Triggers detection of mouse movement to drive the slider indirectly. */
	TSharedPtr<FUICommandInfo> DragAnimSliderTool;
	/** Cycles to the next tween functions */
	TSharedPtr<FUICommandInfo> ChangeAnimSliderTool;
	
	/** Positions the slider 100% to the left as if you had dragged it there. */
	TSharedPtr<FUICommandInfo> SetSliderLeft;
	/** Positions the slider 100% to the right as if you had dragged it there. */
	TSharedPtr<FUICommandInfo> SetSliderRight;
	/** Positions the slider 50% to the left as if you had dragged it there. */
	TSharedPtr<FUICommandInfo> SetSliderHalfLeft;
	/** Positions the slider 50% to the right as if you had dragged it there. */
	TSharedPtr<FUICommandInfo> SetSliderHalfRight;
	/** Positions the slider 25% to the left as if you had dragged it there. */
	TSharedPtr<FUICommandInfo> SetSliderQuarterLeft;
	/** Positions the slider 25% to the right as if you had dragged it there. */
	TSharedPtr<FUICommandInfo> SetSliderQuarterRight;

	FTweeningUtilsCommands();

	//~ Begin TCommands Interface
	virtual void RegisterCommands() override;
	//~ End TCommands Interface
};
}

