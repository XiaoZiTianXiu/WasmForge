// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::Subsonic::Editor
{
	class FEventCollectionEditorCommands : public TCommands<FEventCollectionEditorCommands>
	{
	public:
		FEventCollectionEditorCommands()
			: TCommands<FEventCollectionEditorCommands>("SubsonicEditor", NSLOCTEXT("SubsonicEditor", "SubsonicEditorCommands_EditorName", "Subsonic Event Collection Editor"), NAME_None, "SubsonicStyle")
		{
		}

		/** Creates and initializes Subsonic audition executor */
		TSharedPtr<FUICommandInfo> StartAudition;

		/** Destroys the auditioning executor, clearing associate subscriber state. */
		TSharedPtr<FUICommandInfo> StopAudition;

		/** Starts or stops the currently auditioning executor */
		TSharedPtr<FUICommandInfo> ToggleAudition;

		/** Initialize commands */
		virtual void RegisterCommands() override;
	};
} // namespace UE::Subsonic::Editor