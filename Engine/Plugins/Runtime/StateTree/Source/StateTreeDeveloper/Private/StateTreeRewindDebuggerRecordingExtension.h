// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_STATETREE_TRACE
#include "RewindDebuggerRuntimeInterface/IRewindDebuggerRuntimeExtension.h"

namespace UE::StateTreeDebugger
{

class FRewindDebuggerRecordingExtension final : public IRewindDebuggerRuntimeExtension
{
	virtual void RecordingStarted() override;
	virtual void RecordingStopped() override;
	virtual void Clear() override;
};

} // UE::StateTreeDebugger

#endif // WITH_STATETREE_TRACE