// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintModes/RenderGridApplicationModeBase.h"
#include "BlueprintModes/RenderGridApplicationModes.h"
#include "IRenderGridEditor.h"


UE::RenderGrid::Private::FRenderGridApplicationModeBase::FRenderGridApplicationModeBase(TSharedPtr<IRenderGridEditor> InRenderGridEditor, FName InModeName)
	: FBlueprintEditorApplicationMode(InRenderGridEditor, InModeName, FRenderGridApplicationModes::GetLocalizedMode, false, false)
	, BlueprintEditorWeakPtr(InRenderGridEditor)
{}

URenderGridBlueprint* UE::RenderGrid::Private::FRenderGridApplicationModeBase::GetBlueprint() const
{
	if (const TSharedPtr<IRenderGridEditor> BlueprintEditor = BlueprintEditorWeakPtr.Pin())
	{
		return BlueprintEditor->GetRenderGridBlueprint();
	}
	return nullptr;
}

TSharedPtr<UE::RenderGrid::IRenderGridEditor> UE::RenderGrid::Private::FRenderGridApplicationModeBase::GetBlueprintEditor() const
{
	return BlueprintEditorWeakPtr.Pin();
}
