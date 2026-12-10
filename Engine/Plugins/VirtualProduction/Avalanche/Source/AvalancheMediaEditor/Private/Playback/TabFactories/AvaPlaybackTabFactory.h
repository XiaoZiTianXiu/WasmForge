// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "WorkflowOrientedApp/WorkflowTabFactory.h"

class FAvaPlaybackGraphEditor;

//Base class for all Tab Factories in Ava Playback Editor
class FAvaPlaybackTabFactory : public FWorkflowTabFactory
{
public:
	
	FAvaPlaybackTabFactory(const FName& InTabID, const TSharedPtr<FAvaPlaybackGraphEditor>& InPlaybackEditor);

protected:

	TWeakPtr<FAvaPlaybackGraphEditor> PlaybackEditorWeak;
};
