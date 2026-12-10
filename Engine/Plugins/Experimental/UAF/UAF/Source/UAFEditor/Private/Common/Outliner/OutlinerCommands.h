// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "OutlinerCommands"

namespace UE::UAF::Editor
{
class FOutlinerCommands : public TCommands<FOutlinerCommands>
{
public:

	FOutlinerCommands() : TCommands<FOutlinerCommands>( TEXT("Outliner"), LOCTEXT("OutlinerCommandsLabel", "Outliner Commands"), NAME_None, FAppStyle::GetAppStyleSetName() )
	{
	}

	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> SaveAsset;
	TSharedPtr<FUICommandInfo> FindReferences;
	TSharedPtr<FUICommandInfo> ReplaceReferencesInProject;
	TSharedPtr<FUICommandInfo> ReplaceReferencesInWorkspace;
	TSharedPtr<FUICommandInfo> ReplaceReferencesInAsset;
	TSharedPtr<FUICommandInfo> MakeEntryPublic;
	TSharedPtr<FUICommandInfo> MakeEntryPrivate;
	TSharedPtr<FUICommandInfo> OpenInNewTab;
	TSharedPtr<FUICommandInfo> ExpandEntries;
	TSharedPtr<FUICommandInfo> CollapseEntries;
	TSharedPtr<FUICommandInfo> ExpandAllEntries;
	TSharedPtr<FUICommandInfo> CollapseAllEntries;
	TSharedPtr<FUICommandInfo> CollapseEntriesExceptSelected;
};
}

#undef LOCTEXT_NAMESPACE
