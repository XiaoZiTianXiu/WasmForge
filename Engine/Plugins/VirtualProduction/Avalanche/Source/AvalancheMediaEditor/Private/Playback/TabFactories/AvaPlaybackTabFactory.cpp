// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaPlaybackTabFactory.h"

#include "Playback/AvaPlaybackGraphEditor.h"

FAvaPlaybackTabFactory::FAvaPlaybackTabFactory(const FName& InTabID, const TSharedPtr<FAvaPlaybackGraphEditor>& InPlaybackEditor)
	: FWorkflowTabFactory(InTabID, InPlaybackEditor)
	, PlaybackEditorWeak(InPlaybackEditor)
{
}
