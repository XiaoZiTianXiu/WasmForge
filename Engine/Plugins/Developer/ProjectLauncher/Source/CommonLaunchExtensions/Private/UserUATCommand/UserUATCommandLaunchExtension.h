// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Extension/CustomUATCommandLaunchExtension.h"

class FUserUATCommandLaunchExtensionInstance : public ProjectLauncher::FCustomUATCommandLaunchExtensionInstance
{
public:
	FUserUATCommandLaunchExtensionInstance(FArgs& InArgs);

	virtual void CustomizeTree(ProjectLauncher::FLaunchProfileTreeData& ProfileTreeData) override;
	virtual void CustomizeUATCommandLine(FString& InOutCommandLine) override;
	
protected:
	virtual void OnUATCommandAdded(ILauncherProfileUATCommandRef InUATCommand) override;
	virtual void OnValidateProfile() override;
};

class FUserUATCommandLaunchExtension: public ProjectLauncher::FCustomUATCommandLaunchExtension
{
public:
	virtual TSharedPtr<ProjectLauncher::FLaunchExtensionInstance> CreateInstanceForProfile(ProjectLauncher::FLaunchExtensionInstance::FArgs& InArgs) override;
	virtual const TCHAR* GetInternalName() const override;
	virtual FText GetDisplayName() const override;
};