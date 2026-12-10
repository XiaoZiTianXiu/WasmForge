// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IWorkspaceOutlinerItemDetails.h"

namespace UE::UAF::Editor
{

class FAnimNextCollapseNodeItemDetails : public UE::Workspace::IWorkspaceOutlinerItemDetails
{
public:
	FAnimNextCollapseNodeItemDetails() = default;
	virtual ~FAnimNextCollapseNodeItemDetails() override = default;

	virtual bool HandleDoubleClick(const FToolMenuContext& ToolMenuContext) const override;
	virtual bool CanDelete(const FWorkspaceOutlinerItemExport& Export) const override;
	virtual void Delete(TConstArrayView<FWorkspaceOutlinerItemExport> Exports) const override;
	virtual bool CanRename(const FWorkspaceOutlinerItemExport& Export) const override;
	virtual void Rename(const FWorkspaceOutlinerItemExport& Export, const FText& InName) const override;
	virtual bool ValidateName(const FWorkspaceOutlinerItemExport& Export, const FText& InName, FText& OutErrorMessage) const override;
	virtual UPackage* GetPackage(const FWorkspaceOutlinerItemExport& Export) const override;
	virtual const FSlateBrush* GetItemIcon(const FWorkspaceOutlinerItemExport& Export) const override;
	virtual FString GetDisplayString(const FWorkspaceOutlinerItemExport& Export) const override;

	static void RegisterToolMenuExtensions();
	static void UnregisterToolMenuExtensions();
};

}
