// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "RewindDebuggerTrack.h"
#include "IRewindDebuggerTrackCreator.h"

namespace RewindDebugger
{
	class FRewindDebuggerTrackCreators
	{
	public:
		static void EnumerateCreators(TFunctionRef<void(const IRewindDebuggerTrackCreator*)> Callback);
		static const IRewindDebuggerTrackCreator* GetCreator(FName CreatorName);
	};
}