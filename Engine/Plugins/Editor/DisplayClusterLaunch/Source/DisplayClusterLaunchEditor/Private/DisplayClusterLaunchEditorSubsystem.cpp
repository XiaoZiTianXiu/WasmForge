// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterLaunchEditorSubsystem.h"

#include "AsyncFunctionResult/AsyncFunctionResultStringArray.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "DisplayClusterLaunchEditorModule.h"
#include "Modules/ModuleManager.h"
#include "UObject/StrongObjectPtr.h"

namespace UE::DisplayClusterLaunch::Private
{
	FDisplayClusterLaunchEditorModule* GetLaunchModule()
	{
		return FModuleManager::GetModulePtr<FDisplayClusterLaunchEditorModule>(TEXT("DisplayClusterLaunchEditor"));
	}
}

UAsyncFunctionResultStringArray* UDisplayClusterLaunchEditorSubsystem::LaunchNodes(ADisplayClusterRootActor* RootActor, const TArray<FString>& NodeIds, const FString& PrimaryNodeId)
{
	using namespace UE::DisplayClusterLaunch::Private;

	FDisplayClusterLaunchEditorModule* LaunchModule = GetLaunchModule();
	if (LaunchModule == nullptr)
	{
		return UE::AsyncFunctionResult::MakeErrorResult<UAsyncFunctionResultStringArray>(TEXT("The DisplayClusterLaunchEditor module isn't loaded."));
	}

	UAsyncFunctionResultStringArray* Result = NewObject<UAsyncFunctionResultStringArray>();
	LaunchModule->LaunchNodes(RootActor, NodeIds, PrimaryNodeId, /*bAllowDialogs*/ false,
		[StrongResult = TStrongObjectPtr<UAsyncFunctionResultStringArray>(Result)](TArray<FString> LaunchedNodeIds, FString Error)
		{
			if (Error.IsEmpty())
			{
				StrongResult->SetValue(LaunchedNodeIds);
			}
			else
			{
				StrongResult->SetError(Error);
			}
		});

	return Result;
}

void UDisplayClusterLaunchEditorSubsystem::TerminateLaunchedNodes()
{
	if (FDisplayClusterLaunchEditorModule* LaunchModule = UE::DisplayClusterLaunch::Private::GetLaunchModule())
	{
		LaunchModule->TerminateActiveDisplayClusterProcesses();
	}
}

TArray<FString> UDisplayClusterLaunchEditorSubsystem::GetLaunchedNodeIds()
{
	FDisplayClusterLaunchEditorModule* LaunchModule = UE::DisplayClusterLaunch::Private::GetLaunchModule();
	return LaunchModule ? LaunchModule->GetActiveProcessNodeIds() : TArray<FString>();
}
