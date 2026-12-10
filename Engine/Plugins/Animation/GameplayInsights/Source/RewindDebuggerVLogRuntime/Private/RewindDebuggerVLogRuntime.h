// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VisualLogger/VisualLoggerDefines.h"

#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
#include "RewindDebuggerRuntimeInterface/IRewindDebuggerRuntimeExtension.h"

struct FMessageEndpointBuilder;
class FMessageEndpoint;

namespace UE::RewindDebugger
{
class FRewindDebuggerVLogRuntime : public IRewindDebuggerRuntimeExtension
{
public:
	virtual void RecordingStarted() override;
	virtual void RecordingStopped() override;

	/**
	 * Both registrations live outside the inner UE_DEBUG_RECORDING_ENABLED guard so render-only remotes
	 * (UE_DEBUG_RECORDING_ENABLED=0, UE_DEBUG_RENDERING_ENABLED=1) still publish the wire types and answer the controller's snapshot request.
	 */
	virtual void RegisterMessageHandlers(const TSharedPtr<TraceBasedDebuggers::FRemoteSessionsManager>&, FMessageEndpointBuilder&) override;
	virtual void RegisterMessageTypes(const TSharedPtr<TraceBasedDebuggers::FRemoteSessionsManager>&, FMessageEndpoint&) override;

private:
#if UE_DEBUG_RECORDING_ENABLED
	bool bWasRecording = false;
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	bool bWasImmediateRenderEnabled = false;
#endif // UE_DEBUG_RENDERING_ENABLED
};

}
#endif // UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
