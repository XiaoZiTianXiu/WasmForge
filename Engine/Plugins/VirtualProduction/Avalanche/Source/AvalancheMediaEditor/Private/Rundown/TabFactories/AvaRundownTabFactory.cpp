// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AvaRundownTabFactory.h"

#include "Rundown/AvaRundownEditor.h"

FAvaRundownTabFactory::FAvaRundownTabFactory(const FName& InTabID, const TSharedPtr<FAvaRundownEditor>& InRundownEditor)
	: FWorkflowTabFactory(InTabID, InRundownEditor)
	, RundownEditorWeak(InRundownEditor)
{
}
