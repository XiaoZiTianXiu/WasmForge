// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

class FLevelSequenceEditorCommands
	: public TCommands<FLevelSequenceEditorCommands>
{
public:

	/** Default constructor. */
	FLevelSequenceEditorCommands();

	/** Initialize commands */
	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> CreateNewLevelSequenceInLevel;
	TSharedPtr<FUICommandInfo> CreateNewLevelSequenceWithShotsInLevel;
	TSharedPtr<FUICommandInfo> ToggleCinematicViewportCommand;
	
	TSharedPtr<FUICommandInfo> SnapSectionsToTimelineUsingSourceTimecode;
	TSharedPtr<FUICommandInfo> SyncSectionsUsingSourceTimecode;

	TSharedPtr<FUICommandInfo> FixActorReferences;

	TSharedPtr<FUICommandInfo> AddActorsToBinding;
	TSharedPtr<FUICommandInfo> RemoveActorsFromBinding;
	TSharedPtr<FUICommandInfo> ReplaceBindingWithActors;
	TSharedPtr<FUICommandInfo> RemoveAllBindings;
	TSharedPtr<FUICommandInfo> RemoveInvalidBindings;

	/** Imports animation from fbx. */
	TSharedPtr< FUICommandInfo > ImportFBX;

	/** Exports animation to fbx. */
	TSharedPtr< FUICommandInfo > ExportFBX;

	TSharedPtr<FUICommandInfo> BakeTransform;
};
