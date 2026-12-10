// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#if WITH_STATETREE_TRACE_DEBUGGER
#include "IRewindDebuggerExtension.h"

class IRewindDebugger;

namespace UE::StateTreeDebugger
{

class FRewindDebuggerPlaybackExtension final : public IRewindDebuggerExtension
{
	virtual void Update(float DeltaTime, IRewindDebugger* RewindDebugger) override;
	virtual void AnalysisSessionOpened(IRewindDebugger* RewindDebugger) override;
	virtual void AnalysisSessionClosed(IRewindDebugger* RewindDebugger) override;
	virtual void Clear(IRewindDebugger* RewindDebugger) override;

	/** Last scrub time we received. Used to avoid redundant updates. */
	double LastScrubTime = 0.0;
};

} // UE::StateTreeDebugger

#endif // WITH_STATETREE_TRACE_DEBUGGER
