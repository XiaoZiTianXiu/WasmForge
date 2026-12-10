// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ModelContextProtocolTasks.h"

#include "IModelContextProtocolModule.h"
#include "IModelContextProtocolTool.h"
#include "ModelContextProtocol.h"
#include "ModelContextProtocolAnalytics.h"
#include "ModelContextProtocolSession.h"
#include "ModelContextProtocolToolInvocation.h"
#include "ModelContextProtocolUtils.h"
#include "Async/Async.h"
#include "Containers/StringConv.h"
#include "HttpServerResponse.h"
#include "Misc/ScopeExit.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryArchive.h"

#if WITH_MCP_PLATFORM_CRYPTO
#include "IPlatformCrypto.h"
#include "PlatformCryptoTypes.h"
#endif

namespace UE::ModelContextProtocol::Private
{
	static bool TryGenerateTaskId(FGuid& TaskId)
	{
#if WITH_MCP_PLATFORM_CRYPTO
		return IPlatformCrypto::Get().CreateContext()->CreateRandomBytes(MakeArrayView(reinterpret_cast<uint8*>(&TaskId), sizeof(TaskId))) == EPlatformCryptoResult::Success;
#else
		return false;
#endif
	}

	static constexpr int32 MaximumUnfinishedTasks = 8;
	static constexpr int32 MaximumTaskRecords = 4096;
	static constexpr int32 MaximumTaskStatusMessageCharacters = 1024;
	static constexpr int32 MaximumTaskRequestIdCharacters = 1024;
	static constexpr int32 MaximumTaskAnalyticsToolNameCharacters = 128;
	static constexpr int32 MaximumTaskCreationRequestBytes = 64 * 1024;
	static constexpr uint64 MaximumTaskResultBytes = 16ull * 1024 * 1024;
	static constexpr uint64 MaximumTaskStringAllocationBytes = MaximumTaskResultBytes * sizeof(TCHAR) + 64 * 1024;
	static constexpr uint64 MaximumStoredTaskResultBytes = 128ull * 1024 * 1024;
	static const FTimespan TerminalTaskRetention = FTimespan::FromHours(1);

	static TSharedRef<TAtomic<uint64>> GetTaskResultBudget()
	{
		static const auto Budget = MakeShared<TAtomic<uint64>>(0);
		return Budget;
	}

	class FTaskResultReservation
	{
	public:
		explicit FTaskResultReservation(const TSharedRef<TAtomic<uint64>>& InBudget) : Budget(InBudget) { *Budget += ByteCount; }
		~FTaskResultReservation() { *Budget -= ByteCount; }

		void Shrink(uint64 RetainedBytes)
		{
			check(RetainedBytes <= ByteCount);
			*Budget -= ByteCount - RetainedBytes;
			ByteCount = RetainedBytes;
		}

	private:
		TSharedRef<TAtomic<uint64>> Budget;
		uint64 ByteCount = MaximumTaskResultBytes;
	};

	class FTaskResultMemoryWriter final : public FMemoryWriter
	{
	public:
		explicit FTaskResultMemoryWriter(TArray<uint8>& Buffer) : FMemoryWriter(Buffer) {}
		virtual void Serialize(void* Data, int64 ByteCount) override
		{
			if (IsError() || ByteCount == 0) { return; }
			check(ByteCount > 0 && ByteCount % sizeof(TCHAR) == 0 && ByteCount / sizeof(TCHAR) <= MAX_int32);
			FStringView Characters(static_cast<const TCHAR*>(Data), static_cast<int32>(ByteCount / sizeof(TCHAR)));
			if (PendingHighSurrogate)
			{
				const TCHAR Pair[] = { PendingHighSurrogate, Characters[0] };
				PendingHighSurrogate = 0;
				const bool bHasLowSurrogate = StringConv::IsLowSurrogate(Pair[1]);
				WriteUtf8(FStringView(Pair, bHasLowSurrogate ? 2 : 1));
				if (bHasLowSurrogate) { Characters.RightChopInline(1); }
			}
			// The JSON writer can split a surrogate pair across consecutive writes.
			if (!Characters.IsEmpty() && StringConv::IsHighSurrogate(Characters[Characters.Len() - 1]))
			{
				PendingHighSurrogate = Characters[Characters.Len() - 1];
				Characters.LeftChopInline(1);
			}
			if (!Characters.IsEmpty()) { WriteUtf8(Characters); }
		}

	private:
		void WriteUtf8(FStringView Characters)
		{
			if (IsError()) { return; }
			const auto Utf8 = StringCast<UTF8CHAR>(Characters.GetData(), Characters.Len());
			if (static_cast<uint64>(Utf8.Length()) > MaximumTaskResultBytes - static_cast<uint64>(Tell()))
			{
				SetError();
				return;
			}
			FMemoryWriter::Serialize(const_cast<UTF8CHAR*>(Utf8.Get()), Utf8.Length());
		}

		TCHAR PendingHighSurrogate = 0;
	};

	class FTaskResultReader final : public FMemoryArchive
	{
	public:
		explicit FTaskResultReader(FCompositeBuffer InBuffer) : Buffer(MoveTemp(InBuffer)) { SetIsLoading(true); }
		virtual int64 TotalSize() override { return static_cast<int64>(Buffer.GetSize()); }
		virtual void Serialize(void* Data, int64 Bytes) override
		{
			if (IsError()) { return; }
			if (Bytes < 0 || Offset < 0 || Offset > TotalSize() || Bytes > TotalSize() - Offset) { SetError(); return; }
			Buffer.CopyTo(FMutableMemoryView(Data, static_cast<uint64>(Bytes)), static_cast<uint64>(Offset));
			Offset += Bytes;
		}
	private:
		FCompositeBuffer Buffer;
	};

	static FSharedBuffer SerializeTaskError(int32 Code, const FString& Message)
	{
		FUtf8String Serialized;
		const auto Writer = TJsonWriterFactory<UTF8CHAR, TCondensedJsonPrintPolicy<UTF8CHAR>>::Create(&Serialized);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("code"), Code);
		Writer->WriteValue(TEXT("message"), Message.Left(MaximumTaskStatusMessageCharacters));
		Writer->WriteObjectEnd();
		Writer->Close();
		return FSharedBuffer::Clone(*Serialized, Serialized.Len());
	}

	const TCHAR* FModelContextProtocolTasks::LexToString(ETaskStatus Status)
	{
		switch (Status)
		{
		case ETaskStatus::Working: return TEXT("working");
		case ETaskStatus::Completed: return TEXT("completed");
		case ETaskStatus::Failed: return TEXT("failed");
		case ETaskStatus::Cancelled: return TEXT("cancelled");
		default: checkNoEntry(); return TEXT("");
		}
	}

	struct FModelContextProtocolTasks::FTask
	{
		FString TaskId;
		FGuid InvocationId;
		FModelContextProtocolToolRequestId RequestId;
		FString ToolName;
		TSharedPtr<IModelContextProtocolTool> Tool;
		TSharedPtr<FToolInvocation> Invocation;
		TSharedRef<TAtomic<bool>> CompletionReceived = MakeShared<TAtomic<bool>>(false);
		TSharedPtr<FJsonObject> Arguments;
		FDateTime CreatedAt;
		FDateTime LastUpdatedAt;
		FDateTime ExpiresAt;
		ETaskStatus Status = ETaskStatus::Working;
		FString StatusMessage;
		FSharedBuffer Payload;
		TSharedPtr<FTaskResultReservation> Reservation;
		double StartedSeconds = 0;
		bool bStarted = false;
		bool bCancelRequested = false;
		bool bCancelIssued = false;

		bool IsTerminal() const
		{
			return Status != ETaskStatus::Working;
		}

		TSharedRef<FJsonObject> MakeFields() const
		{
			auto Fields = MakeShared<FJsonObject>();
			Fields->SetStringField(TEXT("taskId"), TaskId);
			Fields->SetStringField(TEXT("status"), LexToString(Status));
			if (Status == ETaskStatus::Failed)
			{
				Fields->SetStringField(TEXT("statusMessage"), StatusMessage);
			}
			Fields->SetStringField(TEXT("createdAt"), CreatedAt.ToIso8601());
			Fields->SetStringField(TEXT("lastUpdatedAt"), LastUpdatedAt.ToIso8601());
			if (IsTerminal())
			{
				Fields->SetNumberField(TEXT("ttlMs"), (ExpiresAt - CreatedAt).GetTicks() / ETimespan::TicksPerMillisecond);
			}
			else
			{
				Fields->SetField(TEXT("ttlMs"), MakeShared<FJsonValueNull>());
			}
			Fields->SetNumberField(TEXT("pollIntervalMs"), 1000);
			return Fields;
		}
	};

	struct FModelContextProtocolTasks::FCompletion
	{
		FSharedBuffer Payload;
		FString ErrorMessage;
		bool bFailed = false;
		bool bSuccess = false;
		FString ResolvedInnerToolName;
	};

	FModelContextProtocolTasks::FModelContextProtocolTasks(TWeakPtr<bool> InServerLifetimeToken, TFunction<bool()> InCanExecute)
		: ServerLifetimeToken(MoveTemp(InServerLifetimeToken)), CanExecute(MoveTemp(InCanExecute)), ResultBudget(GetTaskResultBudget())
	{
		const FDateTime UtcAnchor(FDateTime::UtcNow().GetTicks() / ETimespan::TicksPerMillisecond * ETimespan::TicksPerMillisecond);
		const double MonotonicAnchor = FPlatformTime::Seconds();
		Clock = [UtcAnchor, MonotonicAnchor]() { return UtcAnchor + FTimespan(static_cast<int64>((FPlatformTime::Seconds() - MonotonicAnchor) * 1000) * ETimespan::TicksPerMillisecond); };
	}

	FModelContextProtocolTasks::~FModelContextProtocolTasks()
	{
		Stop();
	}

	void FModelContextProtocolTasks::RemoveExpired()
	{
		check(IsInGameThread());
		const FDateTime Now = Clock();
		if (Now < NextExpiry) { return; }
		NextExpiry = FDateTime::MaxValue();
		for (auto Iterator = Tasks.CreateIterator(); Iterator; ++Iterator)
		{
			const FTask& Task = Iterator.Value().Get();
			if (!Task.IsTerminal()) { continue; }
			if (Now < Task.ExpiresAt)
			{
				NextExpiry = FMath::Min(NextExpiry, Task.ExpiresAt);
				continue;
			}
			UE_LOGF(LogModelContextProtocol, Verbose, "Expired task record");
			ReservedResultBytes -= Task.Payload.GetSize();
			Iterator.RemoveCurrent();
		}
	}

	bool FModelContextProtocolTasks::TryCreate(const TSharedPtr<IModelContextProtocolTool>& Tool, const FString& ToolName, const TSharedPtr<FJsonObject>& Arguments, const TSharedPtr<FJsonValue>& RequestId, int32 RequestBytes, const FHttpResultCallback& OnComplete)
	{
		check(IsInGameThread());
		RemoveExpired();
		if (bStopped || !ServerLifetimeToken.IsValid())
		{
			OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InternalError), TEXT("Server is stopping"), EHttpServerResponseCodes::ServiceUnavail));
			return true;
		}
		const TCHAR* FallbackReason = nullptr;
		if (RequestBytes > MaximumTaskCreationRequestBytes || (RequestId.IsValid() && RequestId->AsString().Len() > MaximumTaskRequestIdCharacters))
		{
			++RequestFallbacks;
			FallbackReason = TEXT("request retention capacity");
		}
		else if (UnfinishedTasks >= MaximumUnfinishedTasks)
		{
			++ExecutionFallbacks;
			FallbackReason = TEXT("unfinished executions");
		}
		else if (Tasks.Num() >= MaximumTaskRecords)
		{
			++RecordFallbacks;
			FallbackReason = TEXT("retained records");
		}
		else if (ResultBudget->Load() > MaximumStoredTaskResultBytes - MaximumTaskResultBytes)
		{
			++PayloadFallbacks;
			FallbackReason = TEXT("result reservations");
		}
		if (FallbackReason)
		{
			UE_LOGF(LogModelContextProtocol, Verbose, "Using ordinary tool result because task capacity is full: %ls", FallbackReason);
			return false;
		}
		auto Task = MakeShared<FTask>();
		Task->Reservation = MakeShared<FTaskResultReservation>(ResultBudget);
		do
		{
			FGuid TaskId;
			if (!TryGenerateTaskId(TaskId))
			{
				return false;
			}
			Task->TaskId = TaskId.ToString(EGuidFormats::DigitsLower);
		} while (Tasks.Contains(Task->TaskId));
		Task->InvocationId = FGuid::NewGuid();
		Task->RequestId = FModelContextProtocolToolRequestId(RequestId, Task->InvocationId);
		Task->Tool = Tool;
		Task->ToolName = ToolName;
		Task->Arguments = Arguments;
		Task->Invocation = MakeShared<FToolInvocation>(Tool);
		Task->CreatedAt = Clock();
		Task->LastUpdatedAt = Task->CreatedAt;
		Tasks.Add(Task->TaskId, Task);
		++UnfinishedTasks;
		ReservedResultBytes += MaximumTaskResultBytes;
		UE_LOGF(LogModelContextProtocol, Verbose, "Created task: records=%d, unfinished=%d", Tasks.Num(), UnfinishedTasks);
		OnComplete(CreateJsonRpcTaskResultResponse(RequestId, Task->MakeFields()));
		if (!bStopped && ServerLifetimeToken.IsValid() && Tasks.Contains(Task->TaskId) && !Task->IsTerminal())
		{
			PendingStarts.Emplace(Task->TaskId, Task->InvocationId);
		}
		return true;
	}

	void FModelContextProtocolTasks::Finish(const TSharedRef<FTask>& Task, ETaskStatus Status, const FSharedBuffer& Result, int32 ErrorCode, const FString& ErrorMessage)
	{
		check(IsInGameThread());
		if (Task->IsTerminal())
		{
			return;
		}
		const FDateTime Now = Clock();
		Task->Status = Status;
		Task->StatusMessage = ErrorMessage.Left(MaximumTaskStatusMessageCharacters);
		UE_LOGF(LogModelContextProtocol, Verbose, "Finished task: status=%ls", LexToString(Status));
		Task->LastUpdatedAt = Now;
		Task->ExpiresAt = Now + TerminalTaskRetention;
		NextExpiry = FMath::Min(NextExpiry, Task->ExpiresAt);
		Task->Payload = ErrorCode ? SerializeTaskError(ErrorCode, ErrorMessage) : Result;
		if (Task->Payload)
		{
			const FSharedBuffer Storage = Task->Payload;
			Task->Reservation->Shrink(Storage.GetSize());
			Task->Payload = FSharedBuffer::TakeOwnership(Storage.GetData(), Storage.GetSize(), [OwnedStorage = Storage, Reservation = Task->Reservation](void*, uint64) mutable { OwnedStorage.Reset(); Reservation.Reset(); });
		}
		Task->Reservation.Reset();
		ReservedResultBytes -= MaximumTaskResultBytes;
		ReservedResultBytes += Task->Payload.GetSize();
		--UnfinishedTasks;
		PendingCancellations.RemoveSingleSwap(Task->TaskId, EAllowShrinking::No);
		Task->ToolName.Empty();
		Task->Tool.Reset();
		Task->Arguments.Reset();
		Task->Invocation.Reset();
		Task->RequestId = FModelContextProtocolToolRequestId();
		if (OnTaskChanged)
		{
			OnTaskChanged(Task->TaskId);
		}
	}

	void FModelContextProtocolTasks::Complete(const FString& TaskId, const FGuid& InvocationId, FCompletion Completion)
	{
		check(IsInGameThread());
		const TSharedRef<FTask>* Found = Tasks.Find(TaskId);
		if (bStopped || !ServerLifetimeToken.IsValid() || !Found || (*Found)->InvocationId != InvocationId || (*Found)->IsTerminal())
		{
			return;
		}
		const TSharedRef<FTask> Task = *Found;
		Finish(Task, Completion.bFailed ? ETaskStatus::Failed : ETaskStatus::Completed, Completion.Payload, 0, Completion.ErrorMessage);
	}

	void FModelContextProtocolTasks::DrainCancellations()
	{
		const TArray<FString> TaskIds = PendingCancellations;
		for (const FString& TaskId : TaskIds)
		{
			if (bStopped || !ServerLifetimeToken.IsValid() || !CanExecute())
			{
				return;
			}
			PendingCancellations.RemoveSingleSwap(TaskId, EAllowShrinking::No);
			const TSharedRef<FTask>* Found = Tasks.Find(TaskId);
			if (!Found || (*Found)->IsTerminal() || !(*Found)->bStarted || !(*Found)->bCancelRequested || (*Found)->bCancelIssued || (*Found)->CompletionReceived->Load())
			{
				continue;
			}
			const TSharedRef<FTask> Task = *Found;
			Task->bCancelIssued = true;
			const TSharedPtr<IModelContextProtocolTool> Tool = Task->Tool;
			const auto RequestId = Task->RequestId;
			Tool->CancelAsync(RequestId);
		}
	}

	void FModelContextProtocolTasks::Tick()
	{
		check(IsInGameThread());
		if (bStopped || bTicking || !ServerLifetimeToken.IsValid())
		{
			return;
		}
		TGuardValue<bool> TickGuard(bTicking, true);
		RemoveExpired();
		if (!CanExecute())
		{
			return;
		}
		TArray<TPair<FString, FGuid>> Starts = MoveTemp(PendingStarts);
		PendingStarts.Reset();
		DrainCancellations();
		for (int32 Index = 0; Index < Starts.Num(); ++Index)
		{
			if (bStopped || !ServerLifetimeToken.IsValid())
			{
				return;
			}
			if (!CanExecute())
			{
				for (; Index < Starts.Num(); ++Index)
				{
					const TSharedRef<FTask>* Pending = Tasks.Find(Starts[Index].Key);
					if (Pending && (*Pending)->InvocationId == Starts[Index].Value && !(*Pending)->IsTerminal() && !(*Pending)->bStarted)
					{
						PendingStarts.AddUnique(Starts[Index]);
					}
				}
				return;
			}
			const TSharedRef<FTask>* Found = Tasks.Find(Starts[Index].Key);
			if (!Found || (*Found)->InvocationId != Starts[Index].Value || (*Found)->IsTerminal() || (*Found)->bStarted)
			{
				continue;
			}
			const TSharedRef<FTask> Task = *Found;
			if (!IModelContextProtocolModule::GetChecked().GetTools().Contains(Task->Tool.ToSharedRef()))
			{
				Task->Invocation->Complete();
				Finish(Task, ETaskStatus::Failed, {}, static_cast<int32>(EJsonRpcErrorCode::InvalidParams), FString::Printf(TEXT("Unknown tool: %s"), *Task->ToolName));
				continue;
			}
			Task->bStarted = true;
			UE_LOGF(LogModelContextProtocol, Verbose, "Starting task execution");
			Task->StartedSeconds = FPlatformTime::Seconds();
			const auto Tool = Task->Tool;
			const auto Arguments = MoveTemp(Task->Arguments);
			const auto Invocation = Task->Invocation.ToSharedRef();
			const FGuid InvocationId = Task->InvocationId;
			const FString TaskId = Task->TaskId;
			const FString ToolName = Task->ToolName;
			const double StartedSeconds = Task->StartedSeconds;
			const TWeakPtr<FModelContextProtocolTasks> WeakTasks = AsShared();
			const auto Completed = Task->CompletionReceived;
			const TWeakPtr<FTaskResultReservation> WeakReservation = Task->Reservation;
			const auto RequestId = Task->RequestId;
			Tool->RunAsync(RequestId, Arguments, EProtocolVersion::Version2026_07_28, [WeakTasks, WeakReservation, Invocation, InvocationId, TaskId, ToolName, StartedSeconds, Completed](const FModelContextProtocolToolResult& Result)
			{
				if (Completed->Exchange(true))
				{
					return;
				}
				const auto Reservation = WeakReservation.Pin();
				if (!Reservation)
				{
					if (IsInGameThread()) { Invocation->Complete(); }
					else { AsyncTask(ENamedThreads::GameThread, [Invocation]() { Invocation->Complete(); }); }
					return;
				}
				FCompletion Completion;
				Completion.bSuccess = Analytics::IsToolResultSuccess(Result.JsonObject);
				if (Result.ResolvedInnerToolName.Len() <= MaximumTaskAnalyticsToolNameCharacters)
				{
					Completion.ResolvedInnerToolName = Result.ResolvedInnerToolName;
				}
				// Each valid TCHAR code unit uses at least one UTF-8 byte before JSON escaping.
				FJsonStringBudget StringBudget{MaximumTaskStringAllocationBytes, MaximumTaskResultBytes};
				const auto Validated = AddProtocolFieldsToResult(MakeShared<FJsonValueObject>(Result.JsonObject), EProtocolVersion::Version2026_07_28, Methods::ToolsCall, &StringBudget);
				TArray<uint8> Serialized;
				FTaskResultMemoryWriter Archive(Serialized);
				const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Archive);
				const bool bSerialized = Validated.IsValid() && FJsonSerializer::Serialize(Validated, FString(), Writer);
				if (StringBudget.bExceeded || Archive.IsError())
				{
					Completion.bFailed = true;
					Completion.ErrorMessage = TEXT("Task result exceeds the 16 MiB retention limit");
					Completion.Payload = SerializeTaskError(static_cast<int32>(EJsonRpcErrorCode::InternalError), Completion.ErrorMessage);
				}
				else if (!bSerialized)
				{
					Completion.bFailed = true;
					Completion.ErrorMessage = TEXT("Invalid MCP result object");
					Completion.Payload = SerializeTaskError(static_cast<int32>(EJsonRpcErrorCode::InternalError), Completion.ErrorMessage);
				}
				else
				{
					// Preserved number values can contain JSON whitespace that would split the SSE data line.
					Serialized.RemoveAll([](uint8 Byte) { return Byte == '\r' || Byte == '\n'; });
					Serialized.Shrink();
					Completion.Payload = Serialized.Max() == Serialized.Num() ? MakeSharedBufferFromArray(MoveTemp(Serialized)) : FSharedBuffer::Clone(Serialized.GetData(), Serialized.Num());
				}
				Completion.bSuccess &= !Completion.bFailed;
				auto Consume = [WeakTasks, Invocation, InvocationId, TaskId, ToolName, StartedSeconds, Reservation, Completion = MoveTemp(Completion)]() mutable
				{
					ON_SCOPE_EXIT { Invocation->Complete(); };
					check(Reservation.IsValid());
					const double Duration = FPlatformTime::Seconds() - StartedSeconds;
					Analytics::RecordToolCallEvent(FString(), ToolName, Duration, Completion.bSuccess);
					if (!Completion.ResolvedInnerToolName.IsEmpty())
					{
						Analytics::RecordToolCallEvent(FString(), Completion.ResolvedInnerToolName, Duration, Completion.bSuccess);
					}
					if (const auto Tasks = WeakTasks.Pin())
					{
						Tasks->Complete(TaskId, InvocationId, MoveTemp(Completion));
					}
				};
				if (IsInGameThread())
				{
					Consume();
				}
				else
				{
					AsyncTask(ENamedThreads::GameThread, MoveTemp(Consume));
				}
			});
		}
	}

	uint64 FModelContextProtocolTasks::GetStoredResultBytes() const
	{
		return ReservedResultBytes - static_cast<uint64>(UnfinishedTasks) * MaximumTaskResultBytes;
	}

#if WITH_TESTS
	FSharedBuffer FModelContextProtocolTasks::GetPayload(const FString& TaskId) const
	{
		const auto* Task = Tasks.Find(TaskId);
		return Task ? (*Task)->Payload : FSharedBuffer();
	}
#endif

	void FModelContextProtocolTasks::DumpState() const
	{
		check(IsInGameThread());
		const uint64 StoredResultBytes = GetStoredResultBytes();
		UE_LOGF(LogModelContextProtocol, Log, "Tasks: records=%d, unfinished=%d, storedResultBytes=%llu, processReservedResultBytes=%llu, fallbacks=%llu, executionFallbacks=%llu, recordFallbacks=%llu, payloadFallbacks=%llu, requestFallbacks=%llu", Tasks.Num(), UnfinishedTasks, StoredResultBytes, ResultBudget->Load(), ExecutionFallbacks + RecordFallbacks + PayloadFallbacks + RequestFallbacks, ExecutionFallbacks, RecordFallbacks, PayloadFallbacks, RequestFallbacks);
	}

	void FModelContextProtocolTasks::Stop()
	{
		check(IsInGameThread());
		if (bStopped)
		{
			return;
		}
		bStopped = true;
		if (ExecutionFallbacks || RecordFallbacks || PayloadFallbacks || RequestFallbacks)
		{
			UE_LOGF(LogModelContextProtocol, Log, "Task admission fallbacks: executions=%llu, records=%llu, payload=%llu, requests=%llu", ExecutionFallbacks, RecordFallbacks, PayloadFallbacks, RequestFallbacks);
		}
		auto DetachedTasks = MoveTemp(Tasks);
		Tasks.Reset();
		PendingStarts.Reset();
		PendingCancellations.Reset();
		NextExpiry = FDateTime::MaxValue();
		ReservedResultBytes = 0;
		UnfinishedTasks = 0;
		OnTaskChanged = nullptr;
		for (const auto& Entry : DetachedTasks) { Entry.Value->Reservation.Reset(); }
		for (const auto& Entry : DetachedTasks)
		{
			const TSharedRef<FTask> Task = Entry.Value;
			if (Task->IsTerminal())
			{
				continue;
			}
			if (!Task->bStarted)
			{
				Task->Invocation->Complete();
			}
			else if (!Task->bCancelIssued && !Task->CompletionReceived->Load())
			{
				Task->bCancelIssued = true;
				const auto Tool = Task->Tool;
				Tool->CancelAsync(Task->RequestId);
			}
		}
	}

	const TSharedRef<FModelContextProtocolTasks::FTask>* FModelContextProtocolTasks::FindExactTask(const FString& TaskId) const
	{
		check(IsInGameThread());
		const TSharedRef<FTask>* Found = Tasks.Find(TaskId);
		return !bStopped && Found && (*Found)->TaskId.Equals(TaskId, ESearchCase::CaseSensitive) ? Found : nullptr;
	}

	bool FModelContextProtocolTasks::Contains(const FString& TaskId) const
	{
		const TSharedRef<FTask>* Task = FindExactTask(TaskId);
		return Task && (!(*Task)->IsTerminal() || Clock() < (*Task)->ExpiresAt);
	}

	bool FModelContextProtocolTasks::IsTerminal(const FString& TaskId) const
	{
		const TSharedRef<FTask>* Task = FindExactTask(TaskId);
		return Task && (*Task)->IsTerminal();
	}

	FCompositeBuffer FModelContextProtocolTasks::SerializeTask(const FTask& Task, const TSharedPtr<FJsonValue>& RequestId, const TSharedPtr<FJsonValue>& SubscriptionId) const
	{
		const bool bNotification = SubscriptionId.IsValid();
		const auto Fields = Task.MakeFields();
		if (bNotification)
		{
			auto Metadata = MakeShared<FJsonObject>();
			Metadata->SetField(TEXT("io.modelcontextprotocol/subscriptionId"), SubscriptionId);
			Fields->SetObjectField(TEXT("_meta"), Metadata);
		}
		else
		{
			const auto Metadata = AddProtocolFieldsToResult(MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()), EProtocolVersion::Version2026_07_28, Methods::TasksGet);
			Fields->SetObjectField(TEXT("_meta"), Metadata->AsObject()->GetObjectField(TEXT("_meta")));
			Fields->SetStringField(TEXT("resultType"), TEXT("complete"));
		}
		TArray<uint8> Serialized;
		FTaskResultMemoryWriter Archive(Serialized);
		const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Archive);
		Writer->WriteObjectStart();
		Writer->WriteValue(TEXT("jsonrpc"), JsonRpcVersion);
		if (bNotification)
		{
			Writer->WriteValue(TEXT("method"), TEXT("notifications/tasks"));
			Writer->WriteObjectStart(TEXT("params"));
		}
		else
		{
			FJsonSerializer::Serialize(RequestId, TEXT("id"), Writer, false);
			Writer->WriteObjectStart(TEXT("result"));
		}
		for (const auto& Field : Fields->Values)
		{
			FJsonSerializer::Serialize(Field.Value, FString(Field.Key), Writer, false);
		}
		int32 PayloadOffset = 0;
		if (Task.Payload.GetSize())
		{
			Writer->WriteIdentifierPrefix(Task.Status == ETaskStatus::Completed ? TEXTVIEW("result") : TEXTVIEW("error"));
			PayloadOffset = Serialized.Num();
			Writer->WriteRawJSONValue(FUtf8StringView(UTF8TEXT("null")));
		}
		Writer->WriteObjectEnd();
		Writer->WriteObjectEnd();
		Writer->Close();
		if (Task.Payload.GetSize())
		{
			return FCompositeBuffer(FSharedBuffer::Clone(Serialized.GetData(), PayloadOffset), Task.Payload, FSharedBuffer::Clone(Serialized.GetData() + PayloadOffset + 4, Serialized.Num() - PayloadOffset - 4));
		}
		return FCompositeBuffer(FSharedBuffer::Clone(Serialized.GetData(), Serialized.Num()));
	}

	TOptional<FCompositeBuffer> FModelContextProtocolTasks::CreateNotification(const FString& TaskId, const TSharedPtr<FJsonValue>& SubscriptionId) const
	{
		const TSharedRef<FTask>* Found = FindExactTask(TaskId);
		if (!Found || ((*Found)->IsTerminal() && Clock() >= (*Found)->ExpiresAt))
		{
			return {};
		}
		static constexpr ANSICHAR Prefix[] = "event: message\r\ndata: ";
		static constexpr ANSICHAR Suffix[] = "\r\n\r\n";
		return FCompositeBuffer(FSharedBuffer::MakeView(Prefix, sizeof(Prefix) - 1), SerializeTask(Found->Get(), nullptr, SubscriptionId), FSharedBuffer::MakeView(Suffix, sizeof(Suffix) - 1));
	}

	void FModelContextProtocolTasks::ProcessRequest(const FString& Method, const TSharedPtr<FJsonObject>& Params, const TSharedPtr<FJsonValue>& RequestId, const FHttpResultCallback& OnComplete)
	{
		check(IsInGameThread());
		FString TaskId;
		if (!Params.IsValid() || !Params->TryGetStringField(TEXT("taskId"), TaskId) || TaskId.IsEmpty())
		{
			UE_LOGF(LogModelContextProtocol, Verbose, "Refused task request: expected non-empty taskId");
			OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InvalidParams), TEXT("Expected non-empty taskId")));
			return;
		}
		RemoveExpired();
		const TSharedRef<FTask>* Found = FindExactTask(TaskId);
		if (!Found)
		{
			UE_LOGF(LogModelContextProtocol, Verbose, "Task lookup failed");
			OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InvalidParams), TEXT("Task not found")));
			return;
		}
		const TSharedRef<FTask> Task = *Found;
		if (Method == Methods::TasksGet)
		{
			auto Response = MakeUnique<FHttpServerResponse>();
			Response->Code = EHttpServerResponseCodes::Ok;
			Response->Headers.Add(TEXT("Content-Type"), { TEXT("application/json;charset=utf-8") });
			Response->BodyStream = MakeShared<FTaskResultReader, ESPMode::ThreadSafe>(SerializeTask(Task.Get(), RequestId, nullptr));
			OnComplete(MoveTemp(Response));
			return;
		}
		if (Method == Methods::TasksUpdate)
		{
			if (!Params->HasTypedField<EJson::Object>(TEXT("inputResponses")))
			{
				UE_LOGF(LogModelContextProtocol, Verbose, "Refused task update: expected inputResponses object");
				OnComplete(CreateJsonRpcErrorResponse(RequestId, static_cast<int32>(EJsonRpcErrorCode::InvalidParams), TEXT("Expected inputResponses object")));
				return;
			}
			// Finite tasks never issue input requests, so all response keys are unknown.
		}
		else
		{
			check(Method == Methods::TasksCancel);
			if (!Task->IsTerminal() && !Task->bCancelRequested)
			{
				Task->bCancelRequested = true;
				UE_LOGF(LogModelContextProtocol, Verbose, "Cancellation requested: started=%d", Task->bStarted);
				if (Task->bStarted)
				{
					PendingCancellations.Add(TaskId);
				}
				else
				{
					PendingStarts.RemoveAll([&TaskId](const auto& Pending) { return Pending.Key == TaskId; });
					Task->Invocation->Complete();
					Finish(Task, ETaskStatus::Cancelled);
				}
			}
		}
		OnComplete(CreateJsonRpcResultResponse(RequestId, MakeShared<FJsonValueObject>(MakeShared<FJsonObject>()), EProtocolVersion::Version2026_07_28, Method, nullptr));
	}
}
