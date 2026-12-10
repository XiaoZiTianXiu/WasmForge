// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Framework/Commands/Commands.h"

namespace UE::UAF
{

// Shared commands valid for any UAF RigVM Asset.
class FAnimNextRigVMAssetCommands : public TCommands<FAnimNextRigVMAssetCommands>
{
public:
	FAnimNextRigVMAssetCommands();

	virtual void RegisterCommands() override;

	TSharedPtr<FUICommandInfo> FindInAnimNextRigVMAsset;

	TSharedPtr<FUICommandInfo> FindAndReplaceInAnimNextRigVMAsset;

	TSharedPtr<FUICommandInfo> OpenUAFBrowser;
};

}