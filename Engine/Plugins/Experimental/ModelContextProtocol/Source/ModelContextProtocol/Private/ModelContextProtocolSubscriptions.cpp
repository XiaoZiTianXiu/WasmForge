// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolSubscriptions.h"
#include "ModelContextProtocolTasks.h"

#include "ModelContextProtocol.h"
#include "ModelContextProtocolResources.h"
#include "ModelContextProtocolUtils.h"
#include "IModelContextProtocolModule.h"
#include "IModelContextProtocolResourceProvider.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonSerializer.h"

namespace UE::ModelContextProtocol::Private
{
	static constexpr const TCHAR* SubscriptionIdMetadata = TEXT("io.modelcontextprotocol/subscriptionId");
	static constexpr int32 MaximumSubscriptions = 32;
	static constexpr int32 MaximumSubscriptionRequestIdCharacters = 1024;
	static constexpr int32 MaximumSubscriptionResourceCharacters = 64 * 1024;
	static constexpr int32 MaximumTaskChunkBytes = 64 * 1024;
	static constexpr double SubscriptionHeartbeatSeconds = 15.0;

	static TArray<uint8> SerializeSubscriptionMessage(const TSharedRef<FJsonObject>& Message)
	{
		FUtf8String Serialized;
		const auto Writer = TJsonWriterFactory<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>::Create(&Serialized);
		FJsonSerializer::Serialize(Message, Writer);
		const FUtf8String Frame = FormatSSEMessage(Serialized);
		return TArray<uint8>(reinterpret_cast<const uint8*>(*Frame), Frame.Len());
	}

	struct FModelContextProtocolSubscriptions::FSubscription
	{
		TSharedPtr<FJsonValue> RequestId;
		TOptional<TWeakPtr<const FHttpConnectionLiveness>> ConnectionLiveness;
		TSharedRef<TQueue<TArray<uint8>, EQueueMode::Spsc>> Queue = MakeShared<TQueue<TArray<uint8>, EQueueMode::Spsc>>();
		TSharedRef<TAtomic<bool>> Complete = MakeShared<TAtomic<bool>>(false);
		bool bToolsListChanged = false;
		bool bAdmitting = true;
		bool bToolsListChangedPending = false;
		TMap<FString, TWeakPtr<IModelContextProtocolResourceProvider>, FDefaultSetAllocator, TResourceUriKeyFuncs<TWeakPtr<IModelContextProtocolResourceProvider>>> Resources;
		TArray<FString> PendingResources;
		TSet<FString> TaskIds;
		TSet<FString> PendingTaskIds;
		FCompositeBuffer TaskNotification;
		uint64 TaskNotificationOffset = 0;
		int32 NextNotificationKind = 0;
		double LastWriteSeconds = FPlatformTime::Seconds();

		~FSubscription()
		{
			Complete->Store(true, EMemoryOrder::Relaxed);
		}

		TSharedRef<FJsonObject> MakeMetadata() const
		{
			auto Metadata = MakeShared<FJsonObject>();
			Metadata->SetField(SubscriptionIdMetadata, RequestId);
			return Metadata;
		}

		void EnqueueNotification(const TCHAR* Method, const TSharedRef<FJsonObject>& Params)
		{
			// A resource provider can leave one heartbeat queued if its callback reenters Tick.
			check(TaskNotification.IsNull());
			Params->SetObjectField(TEXT("_meta"), MakeMetadata());
			auto Notification = MakeShared<FJsonObject>();
			Notification->SetStringField(TEXT("jsonrpc"), JsonRpcVersion);
			Notification->SetStringField(TEXT("method"), Method);
			Notification->SetObjectField(TEXT("params"), Params);
			Queue->Enqueue(SerializeSubscriptionMessage(Notification));
			LastWriteSeconds = FPlatformTime::Seconds();
		}

		void EnqueueHeartbeatIfDue(double Now)
		{
			if (bAdmitting || TaskNotification || !Queue->IsEmpty() || Now - LastWriteSeconds < SubscriptionHeartbeatSeconds) { return; }
			static constexpr ANSICHAR Heartbeat[] = ": keepalive\r\n\r\n";
			Queue->Enqueue(TArray<uint8>(reinterpret_cast<const uint8*>(Heartbeat), sizeof(Heartbeat) - 1));
			LastWriteSeconds = Now;
		}

		void Close()
		{
			if (Complete->Load(EMemoryOrder::Relaxed))
			{
				return;
			}
			// Completing a partial task event here would copy its remaining payload into each reader's queue.
			if (TaskNotification.IsNull())
			{
				auto Result = MakeShared<FJsonObject>();
				Result->SetObjectField(TEXT("_meta"), MakeMetadata());
				auto Message = MakeShared<FJsonObject>();
				Message->SetStringField(TEXT("jsonrpc"), JsonRpcVersion);
				Message->SetField(TEXT("id"), RequestId);
				Message->SetField(TEXT("result"), AddProtocolFieldsToResult(MakeShared<FJsonValueObject>(Result), EProtocolVersion::Version2026_07_28, Methods::SubscriptionsListen));
				Queue->Enqueue(SerializeSubscriptionMessage(Message));
			}
			TaskNotification.Reset();
			Complete->Store(true);
		}

		void EnqueueTaskNotificationChunk()
		{
			check(Queue->IsEmpty() && TaskNotification);
			const int32 ChunkBytes = static_cast<int32>(FMath::Min<uint64>(MaximumTaskChunkBytes, TaskNotification.GetSize() - TaskNotificationOffset));
			TArray<uint8> Chunk;
			Chunk.SetNumUninitialized(ChunkBytes);
			TaskNotification.CopyTo(MakeMemoryView(Chunk), TaskNotificationOffset);
			TaskNotificationOffset += ChunkBytes;
			if (TaskNotificationOffset == TaskNotification.GetSize())
			{
				TaskNotification.Reset();
				TaskNotificationOffset = 0;
			}
			Queue->Enqueue(MoveTemp(Chunk));
			LastWriteSeconds = FPlatformTime::Seconds();
		}
	};

	FModelContextProtocolSubscriptions::~FModelContextProtocolSubscriptions()
	{
		Stop();
	}

	void FModelContextProtocolSubscriptions::SetTasks(const TSharedRef<FModelContextProtocolTasks>& InTasks)
	{
		Tasks = InTasks;
	}

	void FModelContextProtocolSubscriptions::ScheduleTaskChanged(const FString& TaskId)
	{
		check(IsInGameThread());
		for (const auto& Entry : Subscriptions)
		{
			if (Entry.Value->TaskIds.Contains(TaskId))
			{
				Entry.Value->PendingTaskIds.Add(TaskId);
			}
		}
	}

	void FModelContextProtocolSubscriptions::Listen(const FHttpServerRequest& Request, const TSharedPtr<FJsonValue>& RequestId, const TSharedPtr<FJsonObject>& Params, const FHttpResultCallback& OnComplete)
	{
		check(IsInGameThread());
		if (bStopped)
		{
			UE_LOGF(LogModelContextProtocol, Verbose, "Refused subscription: server is stopping");
			OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InternalError), TEXT("Server is stopping"), EHttpServerResponseCodes::ServiceUnavail));
			return;
		}
		const TSharedPtr<FJsonObject>* Notifications = nullptr;
		FString Error;
		if (!Params.IsValid() || !Params->TryGetObjectField(TEXT("notifications"), Notifications))
		{
			Error = TEXT("Expected a notifications filter object");
		}
		else
		{
			for (const TCHAR* Field : { TEXT("toolsListChanged"), TEXT("promptsListChanged"), TEXT("resourcesListChanged") })
			{
				if ((*Notifications)->HasField(Field) && !(*Notifications)->HasTypedField<EJson::Boolean>(Field))
				{
					Error = FString::Printf(TEXT("Expected boolean notifications.%s"), Field);
				}
			}
			for (const TCHAR* Field : { TEXT("resourceSubscriptions"), TEXT("taskIds") })
			{
				if (!(*Notifications)->HasField(Field))
				{
					continue;
				}
				const TArray<TSharedPtr<FJsonValue>>* Values = nullptr;
				const int32 Limit = FCString::Strcmp(Field, TEXT("taskIds")) == 0 ? 64 : 128;
				if (!(*Notifications)->TryGetArrayField(Field, Values) || Values->Num() > Limit || Values->ContainsByPredicate([](const TSharedPtr<FJsonValue>& Value) { return !Value.IsValid() || Value->Type != EJson::String; }))
				{
					Error = FString::Printf(TEXT("Expected at most %d strings in notifications.%s"), Limit, Field);
				}
			}
		}
		if (!Error.IsEmpty())
		{
			UE_LOGF(LogModelContextProtocol, Verbose, "Refused subscription: %ls", *Error);
			OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InvalidParams), Error));
			return;
		}
		if (RequestId.IsValid() && RequestId->AsString().Len() > MaximumSubscriptionRequestIdCharacters)
		{
			OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InternalError), TEXT("Subscription request ID exceeds the retention capacity"), EHttpServerResponseCodes::ServiceUnavail));
			return;
		}
		const TArray<TSharedPtr<FJsonValue>>* ResourceUris = nullptr;
		if ((*Notifications)->TryGetArrayField(TEXT("resourceSubscriptions"), ResourceUris))
		{
			int32 RemainingCharacters = MaximumSubscriptionResourceCharacters;
			for (const auto& Uri : *ResourceUris)
			{
				const FString ResourceUri = Uri->AsString();
				const int32 Characters = ResourceUri.Len();
				if (Characters > RemainingCharacters)
				{
					OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InternalError), TEXT("Subscription resource URIs exceed the retention capacity"), EHttpServerResponseCodes::ServiceUnavail));
					return;
				}
				RemainingCharacters -= Characters;
				if (!IsUriValid(ResourceUri))
				{
					OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InvalidParams), TEXT("Expected valid resource subscription URIs")));
					return;
				}
			}
		}
		Tick(false);
		if (Subscriptions.Num() >= MaximumSubscriptions)
		{
			UE_LOGF(LogModelContextProtocol, Verbose, "Refused subscription: active stream limit is 32");
			OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InternalError), TEXT("The server already has 32 active subscription streams"), EHttpServerResponseCodes::ServiceUnavail));
			return;
		}
		auto Subscription = MakeShared<FSubscription>();
		Subscription->RequestId = RequestId;
		Subscription->ConnectionLiveness = Request.ConnectionLiveness;
		(*Notifications)->TryGetBoolField(TEXT("toolsListChanged"), Subscription->bToolsListChanged);
		const FGuid InternalSubscriptionId = FGuid::NewGuid();
		Subscriptions.Add(InternalSubscriptionId, Subscription);
		ON_SCOPE_EXIT { if (Subscription->bAdmitting) { Subscriptions.Remove(InternalSubscriptionId); } };
		auto Accepted = MakeShared<FJsonObject>();
		if (Subscription->bToolsListChanged)
		{
			Accepted->SetBoolField(TEXT("toolsListChanged"), true);
		}
		if (ResourceUris)
		{
			const auto& Module = IModelContextProtocolModule::GetChecked();
			const auto Providers = Module.GetResourceProviders();
			TArray<TSharedPtr<FJsonValue>> AcceptedUris;
			const auto RemoveUri = [&Subscription](const FString& Uri)
			{
				Subscription->Resources.Remove(Uri);
				Subscription->PendingResources.RemoveAll([&Uri](const FString& PendingUri) { return PendingUri.Equals(Uri, ESearchCase::CaseSensitive); });
			};
			for (const auto& UriValue : *ResourceUris) { Subscription->Resources.FindOrAdd(UriValue->AsString()); }
			for (const TSharedPtr<FJsonValue>& UriValue : *ResourceUris)
			{
				const FString Uri = UriValue->AsString();
				if (Subscription->Resources.FindRef(Uri).IsValid()) { continue; }
				Subscription->Resources.FindOrAdd(Uri);
				bool bAccepted = false;
				for (const auto& Provider : Providers)
				{
					if (!Module.GetResourceProviders().Contains(Provider)) { continue; }
					const bool bCanRead = Provider->CanReadResource(Uri);
					if (bStopped)
					{
						UE_LOGF(LogModelContextProtocol, Verbose, "Refused subscription: server stopped during admission");
						OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InternalError), TEXT("Server stopped during subscription admission"), EHttpServerResponseCodes::ServiceUnavail));
						return;
					}
					if (bCanRead && Module.GetResourceProviders().Contains(Provider))
					{
						Subscription->Resources.FindChecked(Uri) = Provider;
						AcceptedUris.Add(MakeShared<FJsonValueString>(Uri));
						bAccepted = true;
						break;
					}
				}
				if (!bAccepted)
				{
					RemoveUri(Uri);
				}
			}
			AcceptedUris.RemoveAll([&Subscription, &Module, &RemoveUri](const TSharedPtr<FJsonValue>& UriValue)
			{
				const FString Uri = UriValue->AsString();
				const auto Provider = Subscription->Resources.FindRef(Uri).Pin();
				if (Provider && Module.GetResourceProviders().Contains(Provider.ToSharedRef())) { return false; }
				RemoveUri(Uri);
				return true;
			});
			UE_LOGF(LogModelContextProtocol, Verbose, "Resource subscription filter: requested=%d, accepted=%d, dropped=%d", ResourceUris->Num(), AcceptedUris.Num(), ResourceUris->Num() - AcceptedUris.Num());
			Accepted->SetArrayField(TEXT("resourceSubscriptions"), MoveTemp(AcceptedUris));
		}
		const TArray<TSharedPtr<FJsonValue>>* RequestedTaskIds = nullptr;
		if ((*Notifications)->TryGetArrayField(TEXT("taskIds"), RequestedTaskIds))
		{
			TArray<TSharedPtr<FJsonValue>> AcceptedTaskIds;
			const auto ActiveTasks = Tasks.Pin();
			for (const auto& TaskIdValue : *RequestedTaskIds)
			{
				const FString TaskId = TaskIdValue->AsString();
				if (ActiveTasks.IsValid() && !Subscription->TaskIds.Contains(TaskId) && ActiveTasks->Contains(TaskId))
				{
					Subscription->TaskIds.Add(TaskId);
					AcceptedTaskIds.Add(MakeShared<FJsonValueString>(TaskId));
					if (ActiveTasks->IsTerminal(TaskId)) { Subscription->PendingTaskIds.Add(TaskId); }
				}
			}
			Accepted->SetArrayField(TEXT("taskIds"), MoveTemp(AcceptedTaskIds));
		}
		auto Acknowledgment = MakeShared<FJsonObject>();
		Acknowledgment->SetObjectField(TEXT("notifications"), Accepted);
		Subscription->EnqueueNotification(TEXT("notifications/subscriptions/acknowledged"), Acknowledgment);
		Subscription->bAdmitting = false;
		UE_LOGF(LogModelContextProtocol, Verbose, "Opened subscription: internalSubscriptionId=%ls, toolsListChanged=%d, resourceUris=%d, taskIds=%d", *InternalSubscriptionId.ToString(), Subscription->bToolsListChanged, Subscription->Resources.Num(), Subscription->TaskIds.Num());
		auto Response = MakeUnique<FHttpServerResponse>();
		Response->Code = EHttpServerResponseCodes::Ok;
		Response->Headers.Add(TEXT("Content-Type"), { ContentTypeEventStream });
		Response->Headers.Add(TEXT("Cache-Control"), { TEXT("no-cache") });
		Response->Headers.Add(TEXT("X-Accel-Buffering"), { TEXT("no") });
		Response->StreamingBodyQueue = Subscription->Queue;
		Response->StreamingBodyComplete = Subscription->Complete;
		OnComplete(MoveTemp(Response));
	}

	void FModelContextProtocolSubscriptions::ScheduleToolsListChanged()
	{
		check(IsInGameThread());
		for (const auto& Entry : Subscriptions)
		{
			if (Entry.Value->bToolsListChanged)
			{
				Entry.Value->bToolsListChangedPending = true;
			}
		}
	}

	void FModelContextProtocolSubscriptions::ScheduleResourceChanged(const FString& Uri)
	{
		check(IsInGameThread());
		for (const auto& Entry : Subscriptions)
		{
			if (Entry.Value->Resources.Contains(Uri))
			{
				if (!Entry.Value->PendingResources.ContainsByPredicate([&Uri](const FString& PendingUri) { return PendingUri.Equals(Uri, ESearchCase::CaseSensitive); })) { Entry.Value->PendingResources.Add(Uri); }
			}
		}
	}

	void FModelContextProtocolSubscriptions::Tick(bool bCanPublish)
	{
		check(IsInGameThread());
		if (bStopped) { return; }
		const double Now = FPlatformTime::Seconds();
		if (bTicking)
		{
			for (const auto& Entry : Subscriptions)
			{
				FSubscription& Subscription = Entry.Value.Get();
				if (Subscription.TaskNotification && Subscription.Queue->IsEmpty())
				{
					Subscription.EnqueueTaskNotificationChunk();
				}
				else
				{
					Subscription.EnqueueHeartbeatIfDue(Now);
				}
			}
			return;
		}
		TGuardValue<bool> TickGuard(bTicking, true);
		const IModelContextProtocolModule* Module = IModelContextProtocolModule::Get();
		const auto ActiveTasks = Tasks.Pin();
		const auto ActiveSubscriptions = Subscriptions;
		for (const auto& Entry : ActiveSubscriptions)
		{
			if (bStopped) { return; }
			if (!Subscriptions.Contains(Entry.Key)) { continue; }
			FSubscription& Subscription = Entry.Value.Get();
			if (Subscription.bAdmitting) { continue; }
			if (Subscription.ConnectionLiveness.IsSet() && !Subscription.ConnectionLiveness.GetValue().IsValid())
			{
				UE_LOGF(LogModelContextProtocol, Verbose, "Closed subscription: internalSubscriptionId=%ls, reason=client disconnected", *Entry.Key.ToString());
				Subscriptions.Remove(Entry.Key);
				continue;
			}
			for (auto TaskIterator = Subscription.TaskIds.CreateIterator(); TaskIterator; ++TaskIterator)
			{
				if (!ActiveTasks.IsValid() || !ActiveTasks->Contains(*TaskIterator))
				{
					Subscription.PendingTaskIds.Remove(*TaskIterator);
					TaskIterator.RemoveCurrent();
				}
			}
			if (!Subscription.Queue->IsEmpty())
			{
				continue;
			}
			if (Subscription.TaskNotification)
			{
				Subscription.EnqueueTaskNotificationChunk();
				continue;
			}
			for (int32 Attempt = 0; bCanPublish && Attempt < 3 && Subscription.Queue->IsEmpty(); ++Attempt)
			{
				const int32 Kind = (Subscription.NextNotificationKind + Attempt) % 3;
				if (Kind == 0 && Subscription.bToolsListChangedPending)
				{
					Subscription.bToolsListChangedPending = false;
					Subscription.EnqueueNotification(TEXT("notifications/tools/list_changed"), MakeShared<FJsonObject>());
				}
				else if (Kind == 1 && !Subscription.PendingResources.IsEmpty())
				{
					const FString Uri = MoveTemp(Subscription.PendingResources[0]);
					Subscription.PendingResources.RemoveAt(0, EAllowShrinking::No);
					const auto Provider = Subscription.Resources.FindChecked(Uri).Pin();
					const auto CanPublishFrom = [this, Module, &Uri](const TSharedRef<IModelContextProtocolResourceProvider>& Candidate)
					{
						return Module->GetResourceProviders().Contains(Candidate) && Candidate->CanReadResource(Uri) && !bStopped && Module->GetResourceProviders().Contains(Candidate);
					};
					bool bAvailable = Module && Provider && CanPublishFrom(Provider.ToSharedRef());
					if (bStopped) { return; }
					if (Module && !bAvailable)
					{
						const auto Providers = Module->GetResourceProviders();
						for (const auto& Candidate : Providers)
						{
							if (Provider == Candidate) { continue; }
							bAvailable = CanPublishFrom(Candidate);
							if (bStopped) { return; }
							if (bAvailable)
							{
								Subscription.Resources.FindChecked(Uri) = Candidate;
								break;
							}
						}
					}
					if (bAvailable)
					{
						auto Params = MakeShared<FJsonObject>();
						Params->SetStringField(TEXT("uri"), Uri);
						Subscription.EnqueueNotification(TEXT("notifications/resources/updated"), Params);
					}
				}
				else if (Kind == 2 && !Subscription.PendingTaskIds.IsEmpty())
				{
					auto Pending = Subscription.PendingTaskIds.CreateIterator();
					const FString TaskId = *Pending;
					Pending.RemoveCurrent();
					if (ActiveTasks.IsValid())
					{
						auto Frame = ActiveTasks->CreateNotification(TaskId, Subscription.RequestId);
						if (Frame.IsSet())
						{
							Subscription.TaskNotification = MoveTemp(Frame.GetValue());
							Subscription.EnqueueTaskNotificationChunk();
						}
					}
				}
				if (!Subscription.Queue->IsEmpty())
				{
					Subscription.NextNotificationKind = (Kind + 1) % 3;
				}
			}
			Subscription.EnqueueHeartbeatIfDue(Now);
		}
	}

	void FModelContextProtocolSubscriptions::GetCounts(int32& ActiveStreams, int32& PendingIdentifiers, int32& QueuedChunks) const
	{
		check(IsInGameThread());
		ActiveStreams = Subscriptions.Num();
		PendingIdentifiers = 0;
		QueuedChunks = 0;
		for (const auto& Entry : Subscriptions)
		{
			const FSubscription& Subscription = Entry.Value.Get();
			PendingIdentifiers += static_cast<int32>(Subscription.bToolsListChangedPending) + Subscription.PendingResources.Num() + Subscription.PendingTaskIds.Num();
			QueuedChunks += !Subscription.Queue->IsEmpty();
		}
	}

#if WITH_TESTS
	void FModelContextProtocolSubscriptions::MakeHeartbeatsDue()
	{
		check(IsInGameThread());
		for (auto& Entry : Subscriptions) { Entry.Value->LastWriteSeconds -= SubscriptionHeartbeatSeconds; }
	}

	int32 FModelContextProtocolSubscriptions::CountPayloadReferences(const FSharedBuffer& Payload) const
	{
		if (!Payload) { return 0; }
		int32 Count = 0;
		for (const auto& Entry : Subscriptions)
		{
			for (const FSharedBuffer& Segment : Entry.Value->TaskNotification.GetSegments())
			{
				if (Segment.GetData() == Payload.GetData() && Segment.GetSize() == Payload.GetSize()) { ++Count; break; }
			}
		}
		return Count;
	}
#endif

	void FModelContextProtocolSubscriptions::DumpState() const
	{
		int32 ActiveStreams = 0;
		int32 PendingIdentifiers = 0;
		int32 QueuedChunks = 0;
		GetCounts(ActiveStreams, PendingIdentifiers, QueuedChunks);
		UE_LOGF(LogModelContextProtocol, Log, "Subscriptions: activeStreams=%d, pendingIdentifiers=%d, streamsWithQueuedData=%d", ActiveStreams, PendingIdentifiers, QueuedChunks);
	}

	void FModelContextProtocolSubscriptions::Stop()
	{
		check(IsInGameThread());
		bStopped = true;
		for (const auto& Entry : Subscriptions)
		{
			UE_LOGF(LogModelContextProtocol, Verbose, "Closed subscription: internalSubscriptionId=%ls, reason=server stopped, finalResponseQueued=%d", *Entry.Key.ToString(), Entry.Value->TaskNotification.IsNull());
			Entry.Value->Close();
		}
		Subscriptions.Empty();
	}
}
