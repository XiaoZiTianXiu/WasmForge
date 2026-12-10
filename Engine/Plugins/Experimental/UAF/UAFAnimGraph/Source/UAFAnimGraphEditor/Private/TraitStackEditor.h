// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ITraitStackEditor.h"

class IDetailPropertyRow;
class IDetailCategoryBuilder;
class SWidget;
class URigVMController;

namespace UE::UAF::Editor
{

// Interface used to talk to the trait stack editor embedded in a workspace
class FTraitStackEditor : public ITraitStackEditor
{
	// ITraitStackEditor interface
	virtual void SetTraitData(const TSharedRef<UE::Workspace::IWorkspaceEditor>& InWorkspaceEditor, const FTraitStackData& InTraitStackData) override;
	virtual TSharedRef<SWidget> CreateTraitHeaderWidget(IDetailCategoryBuilder& InCategory, IDetailPropertyRow& InPropertyRow, URigVMController* InController) override;
	virtual TSharedRef<SWidget> CreateTraitStackHeaderWidget(IDetailCategoryBuilder& InCategory, URigVMController* InController) override;
};

}