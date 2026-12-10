// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"


namespace UE::PoseSearch
{
	class FDatabaseEditorCommands : public TCommands<FDatabaseEditorCommands>
	{
	public:
		FDatabaseEditorCommands()
			: TCommands<FDatabaseEditorCommands>(
				TEXT("PoseSearchDatabaseEditor"),
				NSLOCTEXT("Contexts", "PoseSearchDatabase", "Pose Search Database"),
				NAME_None,
				FAppStyle::GetAppStyleSetName())
		{
		}

		virtual void RegisterCommands() override;

	public:
		TSharedPtr<FUICommandInfo> ShowDisplayRootMotionSpeed;
		TSharedPtr<FUICommandInfo> ShowQuantizeAnimationToPoseData;
		TSharedPtr<FUICommandInfo> ShowBones;
		TSharedPtr<FUICommandInfo> ShowDisplayBlockTransition;
		// Experimental, this feature might be removed without warning, not for production use
		TSharedPtr<FUICommandInfo> ShowDisplayEventData;
	};
}

