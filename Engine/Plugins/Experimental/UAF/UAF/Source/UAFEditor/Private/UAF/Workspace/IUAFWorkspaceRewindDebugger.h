// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

namespace UE::UAF::Editor
{
	class IUAFWorkspaceRewindDebugger
	{
	public:
		virtual ~IUAFWorkspaceRewindDebugger() = default;
		
		using FOnRewindDebuggerUpdate = TMulticastDelegate<void(float, class IRewindDebugger*)>;

		virtual FDelegateHandle RegisterOnRewindDebuggerUpdate(FOnRewindDebuggerUpdate::FDelegate InDelegate) = 0;
		virtual bool UnregisterOnRewindDebuggerUpdate(const FDelegateHandle InHandle) = 0;
	};
}