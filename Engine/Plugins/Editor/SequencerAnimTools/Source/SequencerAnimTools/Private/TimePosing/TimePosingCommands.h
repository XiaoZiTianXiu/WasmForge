// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

namespace UE::AIE::TimePosing
{
	/** Commands for the Time Posing tool. Registered/unregistered by the SequencerAnimTools module. */
	class FTimePosingCommands : public TCommands<FTimePosingCommands>
	{
	public:
		FTimePosingCommands()
			: TCommands<FTimePosingCommands>(
				TEXT("TimePosing"),
				NSLOCTEXT("Contexts", "TimePosing", "Time Posing"),
				NAME_None,
				FAppStyle::GetAppStyleSetName())
		{
		}

		/**
		 * Toggle the Time Posing tool. Bound by FCurveEditorTimePosingToolExtension::BindCommands
		 * for the curve editor's tool list, and by the viewport menu's command list, which is
		 * appended to the level editor's global actions so the chord works over the viewport.
		 */
		TSharedPtr<FUICommandInfo> ActivateTimePosingTool;

		/** Set UTimePosingSettings::LinkMode. Radio group, bound alongside ActivateTimePosingTool. */
		TSharedPtr<FUICommandInfo> LinkToCurrentFrame;
		TSharedPtr<FUICommandInfo> LinkAroundRange;
		TSharedPtr<FUICommandInfo> KeepRangeFixed;

		virtual void RegisterCommands() override;
	};
}
