// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Workspace/RewindDebuggerExtension.h"

#include "IRewindDebugger.h"

namespace UE::UAF::Editor
{
	FString FRewindDebuggerWorkspaceExtension::GetName()
	{
		return TEXT("UAF Workspace Extension");
	}
	
	void FRewindDebuggerWorkspaceExtension::Update(float DeltaTime, IRewindDebugger* RewindDebugger)
	{
		if (RewindDebugger->GetScrubTime() != LastScrubTime)
		{
			LastScrubTime = RewindDebugger->GetScrubTime();

			// Forward this update to workspace components
			OnRewindDebuggerUpdate.Broadcast(DeltaTime, RewindDebugger);
		}
	}

	FDelegateHandle FRewindDebuggerWorkspaceExtension::RegisterOnRewindDebuggerUpdate(FOnRewindDebuggerUpdate::FDelegate InDelegate)
	{
		return OnRewindDebuggerUpdate.Add(InDelegate);
	}
	
	bool FRewindDebuggerWorkspaceExtension::UnregisterOnRewindDebuggerUpdate(const FDelegateHandle InHandle)
	{
		return OnRewindDebuggerUpdate.Remove(InHandle);
	}
}