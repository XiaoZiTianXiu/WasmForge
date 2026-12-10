// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "RewindDebuggerVLogRuntime.h"

#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED

// These includes used to be gated on UE_DEBUG_RECORDING_ENABLED, alongside the message handler registration below.
// They are pulled into the outer guard so render-only remotes (rec=0 ren=1) still answer the controller's
// snapshot request - see the comment above FRewindDebuggerVLogRuntime::RegisterMessageHandlers for the rationale.
#include "Engine/Engine.h"
#include "MessageEndpoint.h"
#include "MessageEndpointBuilder.h"
#include "Misc/App.h"
#include "Misc/StringOutputDevice.h"
#include "RewindDebuggerVLogRuntimeTypes.h"
#include "SessionInfo.h"
#if UE_DEBUG_RECORDING_ENABLED
#include "VisualLogger/VisualLoggerSettings.h"
#endif // UE_DEBUG_RECORDING_ENABLED

#include "VisualLogger/VisualLogger.h"

namespace UE::RewindDebugger
{

void FRewindDebuggerVLogRuntime::RecordingStarted()
{
#if UE_DEBUG_RECORDING_ENABLED
	FVisualLogger& Logger = FVisualLogger::Get();
	bWasRecording = Logger.IsRecording();
	Logger.SetIsRecordingToTrace(true);
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	bWasImmediateRenderEnabled = FVisualLogger::IsImmediateRenderEnabled();
	FVisualLogger::SetImmediateRenderEnabled(true);
#endif // UE_DEBUG_RENDERING_ENABLED
}

void FRewindDebuggerVLogRuntime::RecordingStopped()
{
#if UE_DEBUG_RECORDING_ENABLED
	FVisualLogger& Logger = FVisualLogger::Get();
	Logger.SetIsRecordingToTrace(false);
	if (!bWasRecording)
	{
		Logger.SetIsRecording(false);
	}
#endif // UE_DEBUG_RECORDING_ENABLED

#if UE_DEBUG_RENDERING_ENABLED
	if (!bWasImmediateRenderEnabled)
	{
		FVisualLogger::SetImmediateRenderEnabled(false);
	}
#endif // UE_DEBUG_RENDERING_ENABLED
}

using namespace TraceBasedDebuggers;

FVLogExtensionSessionData* GetSessionData(const TSharedPtr<FRemoteSessionsManager>& InSessionManager, const FGuid InSessionId)
{
	if (InSessionManager)
	{
		if (const TSharedPtr<FSessionInfo> SessionInfoPtr = InSessionManager->GetSessionInfo(InSessionId).Pin())
		{
			return SessionInfoPtr->GetDebuggerData<FVLogExtensionSessionData>();
		}
	}
	return nullptr;
}

void FRewindDebuggerVLogRuntime::RegisterMessageHandlers(
	const TSharedPtr<FRemoteSessionsManager>& InSessionsManager, FMessageEndpointBuilder& InEndPointBuilder)
{
	using namespace UE::TraceBasedDebuggers;

	InEndPointBuilder
		.Handling<FVerbosityFilteringStateChangeCommandMessage>(
			[WeakSessionsManager = InSessionsManager.ToWeakPtr()](const FVerbosityFilteringStateChangeCommandMessage& InMessage, const TSharedRef<IMessageContext>&)
			{
				UE_AUTORTFM_ONCOMMIT(InMessage, WeakSessionsManager)
				{
					const TSharedPtr<FRemoteSessionsManager> SessionsManager = WeakSessionsManager.Pin();
					if (!SessionsManager.IsValid())
					{
						return;
					}

					FVerbosityFilteringStateChangeResponseMessage ResponseMessage;
					ResponseMessage.InstanceID = FApp::GetInstanceId();

#if UE_DEBUG_RECORDING_ENABLED
					// Recording-side-only mutation: the UVisualLoggerSettings setter and the FVisualLogger atomic both live behind UE_DEBUG_RECORDING_ENABLED.
					UVisualLoggerSettings* Settings = GetMutableDefault<UVisualLoggerSettings>();
					Settings->SetUseVerbosityFilterWhenRecording(InMessage.bEnableFiltering);
					ResponseMessage.bFilteringEnabled = Settings->bUseVerbosityFilterWhenRecording;
#else
					// Render-only remote: the toggle has no effect here. Echo back false so the controller-side UI does not display a misleading "enabled" state,
					// but still send the response so the widget exits Waiting.
					ResponseMessage.bFilteringEnabled = false;
#endif // UE_DEBUG_RECORDING_ENABLED

					SessionsManager->PublishMessage(ResponseMessage);
				};
			})
		.Handling<FVisualLoggerPerCategoryFilterCommandMessage>(
			[WeakSessionsManager = InSessionsManager.ToWeakPtr()](const FVisualLoggerPerCategoryFilterCommandMessage& InMessage, const TSharedRef<IMessageContext>&)
			{
				UE_AUTORTFM_ONCOMMIT(InMessage, WeakSessionsManager)
				{
					const TSharedPtr<FRemoteSessionsManager> SessionsManager = WeakSessionsManager.Pin();
					if (!SessionsManager.IsValid())
					{
						return;
					}

					FVisualLogger::ApplyFilterToCategory(InMessage.Payload.CategoryName, InMessage.Payload.PackedState, InMessage.FieldMask);

					// Echo the post-apply state back so the controller-side UI can confirm the change took.
					// Targeted single-category read (registry-internal map lookup + atomic load under read lock)
					FVisualLoggerPerCategoryFilterResponseMessage ResponseMessage;
					ResponseMessage.InstanceID = FApp::GetInstanceId();
					ResponseMessage.Payload.CategoryName = InMessage.Payload.CategoryName;
					uint32 PostApplyPackedState = 0;
					if (FVisualLogger::ReadCategoryFilterPackedState(InMessage.Payload.CategoryName, PostApplyPackedState))
					{
						ResponseMessage.Payload.PackedState = PostApplyPackedState;
					}
					SessionsManager->PublishMessage(ResponseMessage);
				};
			})
		.Handling<FVisualLoggerBulkFilterCommandMessage>(
			[WeakSessionsManager = InSessionsManager.ToWeakPtr()](const FVisualLoggerBulkFilterCommandMessage& InMessage, const TSharedRef<IMessageContext>&)
			{
				UE_AUTORTFM_ONCOMMIT(InMessage, WeakSessionsManager)
				{
					const TSharedPtr<FRemoteSessionsManager> SessionsManager = WeakSessionsManager.Pin();
					if (!SessionsManager.IsValid())
					{
						return;
					}

					if (InMessage.Operation == static_cast<uint8>(EVisualLoggerBulkFilterOperation::ResetAll))
					{
						FVisualLogger::ResetAllCategoryFiltersToDefault();
					}
					else
					{
						// Unknown operation values decay to ApplyToAll for forward compat.
						FVisualLogger::ApplyFilterToAllCategories(InMessage.PackedState, InMessage.FieldMask);
					}

					// The controller-side handler re-issues a snapshot request to rehydrate its mirror from the post-apply state,
					// so the response payload only needs to carry the InstanceID (acks the round-trip and routes the response).
					FVisualLoggerBulkFilterResponseMessage ResponseMessage;
					ResponseMessage.InstanceID = FApp::GetInstanceId();
					SessionsManager->PublishMessage(ResponseMessage);
				};
			})
		.Handling<FVisualLoggerFilterSnapshotMessage>(
			[WeakSessionsManager = InSessionsManager.ToWeakPtr()](const FVisualLoggerFilterSnapshotMessage&, const TSharedRef<IMessageContext>&)
			{
				UE_AUTORTFM_ONCOMMIT(WeakSessionsManager)
				{
					const TSharedPtr<FRemoteSessionsManager> SessionsManager = WeakSessionsManager.Pin();
					if (!SessionsManager.IsValid())
					{
						return;
					}

					TArray<TPair<FName, uint32>> Snapshot;
					FVisualLogger::SnapshotCategoryFilters(Snapshot);

					FVisualLoggerFilterSnapshotResponseMessage ResponseMessage;
					ResponseMessage.InstanceID = FApp::GetInstanceId();
#if UE_DEBUG_RECORDING_ENABLED
					ResponseMessage.bUseVerbosityFilterWhenRecording = FVisualLogger::IsUsingVerbosityFilterWhenRecording();
					ResponseMessage.bRecordingSupported = true;
#endif // UE_DEBUG_RECORDING_ENABLED
#if UE_DEBUG_RENDERING_ENABLED
					ResponseMessage.bUseVerbosityFilterWhenRendering = FVisualLogger::IsUsingVerbosityFilterWhenRendering();
					ResponseMessage.bRenderingSupported = true;
#endif // UE_DEBUG_RENDERING_ENABLED
					ResponseMessage.Categories.Reserve(Snapshot.Num());
					for (const TPair<FName, uint32>& Row : Snapshot)
					{
						FVisualLoggerCategoryFilterPayload& Payload = ResponseMessage.Categories.Emplace_GetRef();
						Payload.CategoryName = Row.Key;
						Payload.PackedState = Row.Value;
					}
					SessionsManager->PublishMessage(ResponseMessage);
				};
			});

	if (InSessionsManager && InSessionsManager->IsController())
	{
		InEndPointBuilder
			.Handling<FVerbosityFilteringStateChangeResponseMessage>(
				[WeakSessionsManager = InSessionsManager.ToWeakPtr()](const FVerbosityFilteringStateChangeResponseMessage& InMessage, const TSharedRef<IMessageContext>&)
				{
					if (FVLogExtensionSessionData* DebuggerData = GetSessionData(WeakSessionsManager.Pin(), InMessage.InstanceID))
					{
						DebuggerData->bUsingVerbosityFilterWhenRecording = InMessage.bFilteringEnabled;
						DebuggerData->NotifyDataUpdated();
					}
				})
			.Handling<FVisualLoggerPerCategoryFilterResponseMessage>(
				[WeakSessionsManager = InSessionsManager.ToWeakPtr()](const FVisualLoggerPerCategoryFilterResponseMessage& InMessage, const TSharedRef<IMessageContext>&)
				{
					if (FVLogExtensionSessionData* DebuggerData = GetSessionData(WeakSessionsManager.Pin(), InMessage.InstanceID))
					{
						DebuggerData->VisualLoggerCategoryFiltersByName.Add(InMessage.Payload.CategoryName, InMessage.Payload.PackedState);
						DebuggerData->NotifyDataUpdated();
					}
				})
			.Handling<FVisualLoggerBulkFilterResponseMessage>(
				[WeakSessionsManager = InSessionsManager.ToWeakPtr()](const FVisualLoggerBulkFilterResponseMessage& InMessage, const TSharedRef<IMessageContext>&)
				{
					// A bulk apply may have touched fields the controller does not have a per-category mirror for (ResetAll wipes every category; ApplyToAll may flip bits the controller never sent).
					// Re-issue a snapshot request to the remote so the controller's VisualLoggerCategoryFiltersByName mirror rehydrates from the authoritative post-apply state.
					// The repaint is driven by the snapshot-response handler when the post-bulk snapshot lands - calling NotifyDataUpdated here would repaint with the pre-bulk mirror values for the duration of the round-trip.
					const TSharedPtr<FRemoteSessionsManager> SessionsManager = WeakSessionsManager.Pin();
					if (!SessionsManager.IsValid())
					{
						return;
					}
					const TSharedPtr<FSessionInfo> SessionInfo = SessionsManager->GetSessionInfo(InMessage.InstanceID).Pin();
					if (!SessionInfo.IsValid())
					{
						return;
					}
					SessionsManager->SendCommand(SessionInfo->Address, FVisualLoggerFilterSnapshotMessage{});

					// Re-arm the snapshot watchdog so a dropped post-bulk snapshot lands on the timed-out switcher slot rather than leaving the widget mirroring stale state forever.
					// Mirrors the timestamp-stamp SLogCategoryFilter performs when it sends its own snapshot request from the widget side.
					if (FVLogExtensionSessionData* DebuggerData = SessionInfo->GetDebuggerData<FVLogExtensionSessionData>())
					{
						DebuggerData->SnapshotRequestTimeSeconds = FPlatformTime::Seconds();
						DebuggerData->bSnapshotReceived = false;
						DebuggerData->bSnapshotTimedOut = false;
					}
				})
			.Handling<FVisualLoggerFilterSnapshotResponseMessage>(
				[WeakSessionsManager = InSessionsManager.ToWeakPtr()](const FVisualLoggerFilterSnapshotResponseMessage& InMessage, const TSharedRef<IMessageContext>&)
				{
					if (FVLogExtensionSessionData* DebuggerData = GetSessionData(WeakSessionsManager.Pin(), InMessage.InstanceID))
					{
						DebuggerData->VisualLoggerCategoryFiltersByName.Reset();
						DebuggerData->VisualLoggerCategoryFiltersByName.Reserve(InMessage.Categories.Num());
						for (const FVisualLoggerCategoryFilterPayload& Payload : InMessage.Categories)
						{
							DebuggerData->VisualLoggerCategoryFiltersByName.Add(Payload.CategoryName, Payload.PackedState);
						}
						DebuggerData->bUsingVerbosityFilterWhenRecording = InMessage.bUseVerbosityFilterWhenRecording;
						DebuggerData->bUsingVerbosityFilterWhenRendering = InMessage.bUseVerbosityFilterWhenRendering;
						DebuggerData->bRemoteRecordingSupported = InMessage.bRecordingSupported;
						DebuggerData->bRemoteRenderingSupported = InMessage.bRenderingSupported;

						// Mark the session as having received at least one full snapshot.
						// SLogCategoryFilter keeps the switcher in Waiting until this flag flips, so a state-change response
						// arriving before the snapshot cannot flash a half-populated list to the user.
						DebuggerData->bSnapshotReceived = true;

						// A delayed-but-not-lost response: clear the timeout flag so the widget rehydrates
						// rather than keeping the timed-out banner up. SnapshotRequestTimeSeconds stays as-is;
						// the widget treats it as "request fulfilled" once bSnapshotReceived flips.
						DebuggerData->bSnapshotTimedOut = false;

						DebuggerData->NotifyDataUpdated();
					}
				});
	}
}

void FRewindDebuggerVLogRuntime::RegisterMessageTypes(
	const TSharedPtr<FRemoteSessionsManager>& InSessionsManager, FMessageEndpoint& InMessageEndpoint)
{
	if (InSessionsManager)
	{
		// Dedicated VLog category filter messages (per-category, bulk, snapshot). See RewindDebuggerVLogRuntimeTypes.h.
		InSessionsManager->RegisterExternalSupportedMessageType<FVerbosityFilteringStateChangeCommandMessage>();
		InSessionsManager->RegisterExternalSupportedMessageType<FVerbosityFilteringStateChangeResponseMessage>();
		InSessionsManager->RegisterExternalSupportedMessageType<FVisualLoggerPerCategoryFilterCommandMessage>();
		InSessionsManager->RegisterExternalSupportedMessageType<FVisualLoggerPerCategoryFilterResponseMessage>();
		InSessionsManager->RegisterExternalSupportedMessageType<FVisualLoggerBulkFilterCommandMessage>();
		InSessionsManager->RegisterExternalSupportedMessageType<FVisualLoggerBulkFilterResponseMessage>();
		InSessionsManager->RegisterExternalSupportedMessageType<FVisualLoggerFilterSnapshotMessage>();
		InSessionsManager->RegisterExternalSupportedMessageType<FVisualLoggerFilterSnapshotResponseMessage>();

		if (InSessionsManager->IsController())
		{
			InMessageEndpoint.Subscribe<FVerbosityFilteringStateChangeResponseMessage>();
			InMessageEndpoint.Subscribe<FVisualLoggerPerCategoryFilterResponseMessage>();
			InMessageEndpoint.Subscribe<FVisualLoggerBulkFilterResponseMessage>();
			InMessageEndpoint.Subscribe<FVisualLoggerFilterSnapshotResponseMessage>();
		}
	}

	InMessageEndpoint.Subscribe<FVerbosityFilteringStateChangeCommandMessage>();
	InMessageEndpoint.Subscribe<FVisualLoggerPerCategoryFilterCommandMessage>();
	InMessageEndpoint.Subscribe<FVisualLoggerBulkFilterCommandMessage>();
	InMessageEndpoint.Subscribe<FVisualLoggerFilterSnapshotMessage>();
}

} // UE::RewindDebugger

#endif // UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED