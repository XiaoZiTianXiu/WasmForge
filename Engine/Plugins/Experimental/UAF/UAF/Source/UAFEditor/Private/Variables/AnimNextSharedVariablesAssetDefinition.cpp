// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextSharedVariablesAssetDefinition.h"

#include "AnimNextRigVMAssetEditorData.h"
#include "ContentBrowserMenuContexts.h"
#include "Editor.h"
#include "IWorkspaceEditorModule.h"
#include "ToolMenus.h"
#include "UAFAssetDefinitionUtils.h"
#include "UncookedOnlyUtils.h"
#include "UObject/SavePackage.h"
#include "Workspace/AnimNextWorkspaceFactory.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextSharedVariablesAssetDefinition)

#define LOCTEXT_NAMESPACE "AnimNextAssetDefinitions"

EAssetCommandResult UAssetDefinition_AnimNextSharedVariables::OpenAssets(const FAssetOpenArgs& OpenArgs) const
{
	using namespace UE::Workspace;

	for (UUAFSharedVariables* Asset : OpenArgs.LoadObjects<UUAFSharedVariables>())
	{
		IWorkspaceEditorModule& WorkspaceEditorModule = FModuleManager::Get().LoadModuleChecked<IWorkspaceEditorModule>("WorkspaceEditor");
		WorkspaceEditorModule.OpenWorkspaceForObject(Asset, EOpenWorkspaceMethod::Default, UAnimNextWorkspaceFactory::StaticClass());
	}

	return EAssetCommandResult::Handled;
}

EAssetCommandResult UAssetDefinition_AnimNextSharedVariables::PerformAssetDiff(const FAssetDiffArgs& DiffArgs) const
{
	return UE::UAF::Editor::PerformUAFAssetDiff(DiffArgs, GetAssetDisplayName());
}

#undef LOCTEXT_NAMESPACE
