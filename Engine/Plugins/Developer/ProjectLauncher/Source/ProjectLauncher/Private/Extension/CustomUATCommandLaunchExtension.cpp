// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Extension/CustomUATCommandLaunchExtension.h"
#include "Model/ProjectLauncherModel.h"

#define LOCTEXT_NAMESPACE "FCustomUATCommandLaunchExtensionInstance"


namespace ProjectLauncher
{
	FCustomUATCommandLaunchExtensionInstance::FCustomUATCommandLaunchExtensionInstance( FArgs& InArgs )
		: FUATCommandLaunchExtensionInstanceBase(InArgs)
	{
	}

	void FCustomUATCommandLaunchExtensionInstance::OnAdded()
	{
		// set the defaults, placing uat commands at the start by default
		FModel::FUATCommandsDetail UATCommandsDetail; 
		GetModel()->GetUATCommandsDetail(GetProfile(), UATCommandsDetail);
		UATCommand->SetOrder( UATCommandsDetail.MinOrder - 1 ); 
		UATCommand->SetDescription( GetExtension()->GetDisplayName().ToString() );

		OnUATCommandAdded(UATCommand);

		BroadcastPropertyChanged();
	}
	
	void FCustomUATCommandLaunchExtensionInstance::OnRemoved()
	{
		OnUATCommandRemoved(UATCommand);
		GetProfile()->RemoveUATCommand(UATCommand->GetInternalName());

		BroadcastPropertyChanged();
	}




	void FCustomUATCommandLaunchExtension::GetExtensionsMenuEntry( FExtensionsMenuEntry& MenuEntry ) const
	{
		MenuEntry = FExtensionsMenuEntry::UATCommands;
	}
	
	ILauncherProfileUATCommandRef FCustomUATCommandLaunchExtension::CreateUATCommand(ILauncherProfileRef InProfile, TSharedRef<FModel> InModel) const
	{
		return InProfile->FindOrAddUATCommand( nullptr, GetInternalName() );
	}
}

#undef LOCTEXT_NAMESPACE
