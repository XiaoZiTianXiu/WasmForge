// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StatusBarFeature.h"

#include "ToolMenus.h"
#include "Features/StatusBar/Widgets/SSandboxStatusBarWidget.h"

namespace UE::SandboxedEditing
{
namespace StatusBarDetail
{
static void RegisterStatusBar(const TSharedRef<FSandboxSystemModel>& InViewModel, const FStatusBarCommandMappings& InCommandMappings)
{
	UToolMenu* Menu = UToolMenus::Get()->ExtendMenu(TEXT("LevelEditor.StatusBar.ToolBar"));
	FToolMenuSection& AssetManagementSection = Menu->AddSection(
		TEXT("Asset Management"), FText::GetEmpty(), FToolMenuInsert(NAME_None, EToolMenuInsertType::First)
		);

	// Capture the shared model and command list by value so they outlive the registration scope.
	TSharedRef<FSandboxSystemModel> ViewModel = InViewModel;
	TSharedRef<FUICommandList> CommandList = InCommandMappings.GetCommandList();
	AssetManagementSection.AddDynamicEntry(TEXT("SandboxStatusBar"), FNewToolMenuSectionDelegate::CreateLambda(
		[ViewModel, CommandList](FToolMenuSection& InSection)
		{
			InSection.AddEntry(
				FToolMenuEntry::InitWidget(TEXT("SandboxStatusBar"), SNew(SSandboxStatusBarWidget, ViewModel, CommandList), FText::GetEmpty(), true, false)
			);
		}));
}
}
	
FStatusBarFeature::FStatusBarFeature(const TSharedRef<FSandboxSystemModel>& InSandboxModel)
	: SandboxModel(InSandboxModel)
	, CommandMappings(SandboxModel)
{
	StatusBarDetail::RegisterStatusBar(SandboxModel, CommandMappings);
}
}
