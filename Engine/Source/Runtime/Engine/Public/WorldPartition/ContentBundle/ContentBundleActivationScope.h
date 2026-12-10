// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "WorldPartition/ContentBundle/ContentBundleEditorSubsystemInterface.h"

class FContentBundleEditor;

#if WITH_EDITOR
class FContentBundleActivationScope
{
public:
	FContentBundleActivationScope(FGuid InContentBundleGuid)
	{
		ContentBundleGuid = InContentBundleGuid;

		IContentBundleEditorSubsystemInterface* ContentBundleEditorSubsystem = IContentBundleEditorSubsystemInterface::Get();
		ContentBundleEditorSubsystem->PushContentBundleEditing();

		if (TSharedPtr<FContentBundleEditor> ContentBundleEditor = ContentBundleEditorSubsystem->GetEditorContentBundle(ContentBundleGuid))
		{
			ContentBundleEditorSubsystem->ActivateContentBundleEditing(ContentBundleEditor);
		}
	}
	~FContentBundleActivationScope()
	{
		IContentBundleEditorSubsystemInterface* ContentBundleEditorSubsystem = IContentBundleEditorSubsystemInterface::Get();
		if (TSharedPtr<FContentBundleEditor> ContentBundleEditor = ContentBundleEditorSubsystem->GetEditorContentBundle(ContentBundleGuid))
		{
			ContentBundleEditorSubsystem->DeactivateContentBundleEditing(ContentBundleEditor);
		}

		ContentBundleEditorSubsystem->PopContentBundleEditing();
	}

private:
	FGuid ContentBundleGuid;
};
#endif
