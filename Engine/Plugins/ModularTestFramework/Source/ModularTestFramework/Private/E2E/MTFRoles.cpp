// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFRoles.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFWaitHeartbeat.h"
#include "HAL/PlatformTime.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"
#include "ModularTestLog.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/Class.h"

namespace UE::MTF::Private
{
	EWireWaitOutcome WaitForWireFutureWithHeartbeat(
		TFuture<FMTFOpReplyResult>& Future,
		TFunctionRef<bool(double SilentCap)> IsWorkerLiveFn,
		double SilentCapSeconds,
		double OuterDeadlineSeconds)
	{
		constexpr double DefaultPollIntervalSeconds = 0.5;
		constexpr double MinPollIntervalSeconds = 0.01;

		// Clamp to the caller's deadline so a sub-0.5s OuterDeadline is not rounded up to a full poll; floored so a zero deadline cannot busy-spin WaitFor(0).
		const double PollIntervalSeconds = FMath::Clamp(OuterDeadlineSeconds, MinPollIntervalSeconds, DefaultPollIntervalSeconds);

		const double WaitStartSeconds = FPlatformTime::Seconds();

		// Report progress against the live-extended deadline this loop actually enforces, and map the unbounded sentinel onto the heartbeat's non-positive cap.
		const double HeartbeatCapSeconds = OuterDeadlineSeconds < TNumericLimits<double>::Max() ? OuterDeadlineSeconds * WireOuterCapLiveMultiplier : 0.0;
		FMTFWaitHeartbeat WaitHeartbeat(TEXT("wire op reply"), HeartbeatCapSeconds, WaitStartSeconds);

		while (!Future.WaitFor(FTimespan::FromSeconds(PollIntervalSeconds)))
		{
			if (!IsWorkerLiveFn(SilentCapSeconds))
			{
				return EWireWaitOutcome::WorkerSilent;
			}

			if (OuterDeadlineSeconds < TNumericLimits<double>::Max()
				&& FPlatformTime::Seconds() - WaitStartSeconds > OuterDeadlineSeconds * WireOuterCapLiveMultiplier)
			{
				return EWireWaitOutcome::OuterDeadlineExpired;
			}

			WaitHeartbeat.Tick(FPlatformTime::Seconds());
		}

		return EWireWaitOutcome::Completed;
	}

	FName ClassifyWireWaitExhaustion(EWireWaitOutcome Outcome, double DefaultCap, double Remaining)
	{
		if (Outcome == EWireWaitOutcome::WorkerSilent)
		{
			return FName(TEXT("WorkerSilent"));
		}

		return DefaultCap > Remaining ? FName(TEXT("TestTotal")) : FName(TEXT("OpDispatch"));
	}
}

namespace
{
	bool ValidateBridgeTypes(const UE::MTF::FOpHandler* Handler, FName OpName, const TArray<FInstancedStruct>& Args, const FInstancedStruct& OutResult, const TCHAR* LogPrefix)
	{
		if (Handler == nullptr || Handler->GetReturnStruct == nullptr)
		{
			return true;
		}

		UScriptStruct* DeclaredReturn = Handler->GetReturnStruct();
		if (DeclaredReturn == nullptr)
		{
			UE_LOGF(LogModularTest, Error, "%ls: op '%ls' has non-USTRUCT return type; bridge requires USTRUCT signatures, use the typed RunInline/Invoke path", LogPrefix, *OpName.ToString());
			return false;
		}

		if (Args.Num() != Handler->GetArgStructs.Num())
		{
			UE_LOGF(LogModularTest, Error, "%ls: op '%ls' expects %d args, caller sent %d", LogPrefix, *OpName.ToString(), Handler->GetArgStructs.Num(), Args.Num());
			return false;
		}

		for (int32 Index = 0; Index < Args.Num(); ++Index)
		{
			UE::MTF::FStructResolver Resolver = Handler->GetArgStructs[Index];
			UScriptStruct* DeclaredArg = Resolver != nullptr ? Resolver() : nullptr;
			if (DeclaredArg == nullptr)
			{
				UE_LOGF(LogModularTest, Error, "%ls: op '%ls' has non-USTRUCT arg at position %d; bridge requires USTRUCT signatures, use the typed RunInline/Invoke path", LogPrefix, *OpName.ToString(), Index);
				return false;
			}

			const UScriptStruct* SentArg = Args[Index].GetScriptStruct();
			if (SentArg != DeclaredArg)
			{
				UE_LOGF(LogModularTest, Error, "%ls: op '%ls' arg %d declared as '%ls', caller sent '%ls'", LogPrefix, *OpName.ToString(), Index, *DeclaredArg->GetName(), SentArg != nullptr ? *SentArg->GetName() : TEXT("(null)"));
				return false;
			}
		}

		const UScriptStruct* SeededReturn = OutResult.GetScriptStruct();
		if (SeededReturn != nullptr && SeededReturn != DeclaredReturn)
		{
			UE_LOGF(LogModularTest, Error, "%ls: op '%ls' returns '%ls', OutResult pre-seeded as '%ls'", LogPrefix, *OpName.ToString(), *DeclaredReturn->GetName(), *SeededReturn->GetName());
			return false;
		}

		return true;
	}
}

namespace UE::MTF::Private
{
	template <bool bIsServer, typename TRole>
	bool FRoleOpDispatcher::InvokeOpByName(TRole* Self, FName Name, const TArray<FInstancedStruct>& Args, FInstancedStruct& OutResult)
	{
		constexpr UE::MTF::EOpSide RoleSide = bIsServer ? UE::MTF::EOpSide::Server : UE::MTF::EOpSide::Client;
		const TCHAR* MethodLabel = bIsServer ? TEXT("InvokeServerOpByName") : TEXT("InvokeClientOpByName");
		const TCHAR* SideLabel = bIsServer ? TEXT("server") : TEXT("client");

		const uint64 Hash = UE::MTF::HashOpName(Name);
		UE::MTF::FOpHandler* Handler = UE::MTF::GetOpRegistry(RoleSide).Find(Hash);
		if (Handler == nullptr || Handler->TrampolineFn == nullptr)
		{
			UE_LOGF(LogModularTest, Error, "%ls: %ls op '%ls' (hash %llu) not registered or missing trampoline", MethodLabel, SideLabel, *Name.ToString(), Hash);
			return false;
		}

		if (!ValidateBridgeTypes(Handler, Name, Args, OutResult, MethodLabel))
		{
			return false;
		}

		// Snapshot the trampoline before dispatch; the lambda body could touch another module's
		// op-registration static-init, which would rehash the TMap and invalidate Handler.
		UE::MTF::FOpTrampolineFn TrampolineFn = Handler->TrampolineFn;

		TArray<uint8> ArgBytes;
		{
			FMemoryWriter Writer(ArgBytes, /*bIsPersistent*/ false);
			FObjectAndNameAsStringProxyArchive Proxy(Writer, /*bInLoadIfFindFails*/ false);

			for (const FInstancedStruct& Arg : Args)
			{
				const UScriptStruct* ArgStruct = Arg.GetScriptStruct();
				if (ArgStruct == nullptr)
				{
					UE_LOGF(LogModularTest, Error, "%ls: %ls op '%ls' arg has null UScriptStruct", MethodLabel, SideLabel, *Name.ToString());
					return false;
				}

				const_cast<UScriptStruct*>(ArgStruct)->SerializeItem(Proxy, const_cast<uint8*>(Arg.GetMemory()), nullptr);
			}

			if (Writer.IsError())
			{
				UE_LOGF(LogModularTest, Error, "%ls: %ls op '%ls' arg marshal stream error", MethodLabel, SideLabel, *Name.ToString());
				return false;
			}
		}

		TArray<uint8> ReplyBytes;
		TArray<FMTFRemoteFailure> Failures;
		FString Error;
		if (Self->IsProxyMode())
		{
			bool bParentDeadlineExhausted = false;
			if (!Self->DispatchOpHashedOverWire(Hash, bIsServer, MoveTemp(ArgBytes), ReplyBytes, Failures, Error, &bParentDeadlineExhausted))
			{
				if (bParentDeadlineExhausted)
				{
					// The enclosing test deadline, not this op, ran out; the wait owns that outcome, so don't fail the test on a per-op Error.
					UE_LOGF(LogModularTest, Verbose, "%ls: %ls op '%ls' wire dispatch hit the test deadline: %ls", MethodLabel, SideLabel, *Name.ToString(), *Error);
					return false;
				}

				UE_LOGF(LogModularTest, Error, "%ls: %ls op '%ls' wire dispatch failed: %ls", MethodLabel, SideLabel, *Name.ToString(), *Error);
				return false;
			}
		}
		else
		{
			UE::MTF::Private::FMTFOpCaptureScope CaptureScope;

			TrampolineFn(Self->GetHandlerWorld(), ArgBytes, ReplyBytes, Error);

			Failures = CaptureScope.ConsumeFailures();

			if (!Error.IsEmpty())
			{
				UE_LOGF(LogModularTest, Error, "%ls: %ls op '%ls' trampoline error: %ls", MethodLabel, SideLabel, *Name.ToString(), *Error);
				return false;
			}
		}

		if (UMTFEnv* Env = Self->template GetTypedOuter<UMTFEnv>())
		{
			Env->ReportRemoteFailures(Failures, Name.ToString());
		}
		else
		{
			UE::MTF::Private::FMTFOpCaptureScope::PushFailuresToActiveBuffer(MoveTemp(Failures));
		}

		const UScriptStruct* ResultStruct = OutResult.GetScriptStruct();
		if (ResultStruct == nullptr && !ReplyBytes.IsEmpty())
		{
			UE_LOGF(LogModularTest, Error, "%ls: %ls op '%ls' produced a reply but OutResult was not pre-seeded with a UScriptStruct", MethodLabel, SideLabel, *Name.ToString());
			return false;
		}

		if (ResultStruct != nullptr && ReplyBytes.IsEmpty())
		{
			UE_LOGF(LogModularTest, Verbose, "%ls: %ls op '%ls' produced no reply (void return); OutResult left unchanged", MethodLabel, SideLabel, *Name.ToString());
		}

		if (ResultStruct != nullptr && !ReplyBytes.IsEmpty())
		{
			FMemoryReader Reader(ReplyBytes, /*bIsPersistent*/ false);
			FObjectAndNameAsStringProxyArchive Proxy(Reader, /*bInLoadIfFindFails*/ true);
			const_cast<UScriptStruct*>(ResultStruct)->SerializeItem(Proxy, OutResult.GetMutableMemory(), nullptr);
			if (Reader.IsError())
			{
				UE_LOGF(LogModularTest, Error, "%ls: %ls op '%ls' reply unmarshal stream error", MethodLabel, SideLabel, *Name.ToString());
				return false;
			}
		}

		return true;
	}
}

bool UMTFServerRole::IsReady() const
{
	return false;
}

UWorld* UMTFServerRole::GetHandlerWorld() const
{
	return nullptr;
}

UMTFServerOpHandler* UMTFServerRole::GetOpsByClass(TSubclassOf<UMTFServerOpHandler> HandlerClass)
{
	if (HandlerClass == nullptr)
	{
		return nullptr;
	}

	UClass* Key = HandlerClass.Get();
	if (TObjectPtr<UMTFServerOpHandler>* Existing = HandlerInstances.Find(Key))
	{
		return *Existing;
	}

	UMTFServerOpHandler* NewHandler = NewObject<UMTFServerOpHandler>(this, HandlerClass);
	NewHandler->SetHandlerWorld(GetHandlerWorld());
	ConfigureHandlerInstance(NewHandler);

	HandlerInstances.Add(Key, NewHandler);
	return NewHandler;
}

void UMTFServerRole::ClearHandlers()
{
	for (TMap<TObjectPtr<UClass>, TObjectPtr<UMTFServerOpHandler>>::TIterator It = HandlerInstances.CreateIterator(); It; ++It)
	{
		if (It.Value() != nullptr && It.Value()->ShouldPersistPerSuite())
		{
			continue;
		}
		It.RemoveCurrent();
	}
}

bool UMTFServerRole::InvokeServerOpByName(FName Name, const TArray<FInstancedStruct>& Args, FInstancedStruct& OutResult)
{
	return UE::MTF::Private::FRoleOpDispatcher::InvokeOpByName<true>(this, Name, Args, OutResult);
}

void UMTFServerRole::DropAllHandlers()
{
	// Clear transports before drop so stale handler refs see IsProxyMode()==false.
	for (TPair<TObjectPtr<UClass>, TObjectPtr<UMTFServerOpHandler>>& Pair : HandlerInstances)
	{
		if (Pair.Value != nullptr)
		{
			Pair.Value->ClearTransport();
		}
	}
	HandlerInstances.Reset();
}

bool UMTFServerRole::IsProxyMode() const
{
	return false;
}

bool UMTFServerRole::IsWorkerLive(double /*SilentCap*/) const
{
	// In-process never reaches the wire dispatch path (IsProxyMode() is false); _Remote variants override this with the actual heartbeat query.
	return true;
}

bool UMTFServerRole::DispatchOpHashedOverWire(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes, TArray<uint8>& OutReplyBytes, TArray<FMTFRemoteFailure>& OutFailures, FString& OutError, bool* OutParentDeadlineExhausted)
{
	TFuture<FMTFOpReplyResult> Future = DispatchOpHashedOverWireAsync(OpHash, bServerSide, MoveTemp(ArgBytes));

	UMTFEnv* Env = GetTypedOuter<UMTFEnv>();
	const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
	const bool bSuppressed = UE::MTF::AreTimeoutsSuppressed();
	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double BackendCost = Env != nullptr ? Env->GetBackendCostMultiplier() : 1.0;
	const double DefaultCap = Settings->OpDispatchSeconds * BackendCost * Scale;
	const double Remaining = Env != nullptr ? Env->Deadline().Remaining() : FTimespan::MaxValue().GetTotalSeconds();
	const double SilentCap = bSuppressed ? TNumericLimits<double>::Max() : DefaultCap;
	const double OuterCap = bSuppressed ? TNumericLimits<double>::Max() : FMath::Min(DefaultCap, Remaining);

	const UE::MTF::Private::EWireWaitOutcome WaitOutcome = UE::MTF::Private::WaitForWireFutureWithHeartbeat(
		Future,
		[this](double SilentCapInner) { return IsWorkerLive(SilentCapInner); },
		SilentCap,
		OuterCap);

	if (WaitOutcome == UE::MTF::Private::EWireWaitOutcome::WorkerSilent)
	{
		OutError = FString::Printf(TEXT("Op (hash %llu) wire dispatch failed: worker stopped advertising > %.1fs"), OpHash, SilentCap);
		return false;
	}
	if (WaitOutcome == UE::MTF::Private::EWireWaitOutcome::OuterDeadlineExpired)
	{
		if (OutParentDeadlineExhausted != nullptr)
		{
			*OutParentDeadlineExhausted = (UE::MTF::Private::ClassifyWireWaitExhaustion(WaitOutcome, DefaultCap, Remaining) == FName(TEXT("TestTotal")));
		}

		OutError = FString::Printf(TEXT("Op (hash %llu) timed out after %.1fs (budget %.1fs, live-extended x%.0f)"), OpHash, OuterCap * UE::MTF::Private::WireOuterCapLiveMultiplier, OuterCap, UE::MTF::Private::WireOuterCapLiveMultiplier);
		return false;
	}

	FMTFOpReplyResult Result = Future.Get();

	OutFailures = MoveTemp(Result.Failures);

	if (!Result.bSucceeded)
	{
		OutError = MoveTemp(Result.ErrorText);
		return false;
	}

	OutReplyBytes = MoveTemp(Result.MarshalledReturn);
	return true;
}

TFuture<FMTFOpReplyResult> UMTFServerRole::DispatchOpHashedOverWireAsync(uint64 /*OpHash*/, bool /*bServerSide*/, TArray<uint8> /*ArgBytes*/)
{
	FMTFOpReplyResult Result;
	Result.bSucceeded = false;
	Result.ErrorText = TEXT("UMTFServerRole base impl: not in proxy mode");
	return MakeFulfilledPromise<FMTFOpReplyResult>(MoveTemp(Result)).GetFuture();
}

int32 UMTFClientRole::GetIndex() const
{
	return Index;
}

void UMTFClientRole::SetIndex(int32 InIndex)
{
	Index = InIndex;
}

bool UMTFClientRole::Connect(UMTFServerRole* /*Server*/)
{
	return false;
}

bool UMTFClientRole::Disconnect()
{
	return false;
}

bool UMTFClientRole::IsConnected() const
{
	return false;
}

UWorld* UMTFClientRole::GetHandlerWorld() const
{
	return nullptr;
}

UMTFClientOpHandler* UMTFClientRole::GetOpsByClass(TSubclassOf<UMTFClientOpHandler> HandlerClass)
{
	if (HandlerClass == nullptr)
	{
		return nullptr;
	}

	UClass* Key = HandlerClass.Get();
	if (TObjectPtr<UMTFClientOpHandler>* Existing = HandlerInstances.Find(Key))
	{
		return *Existing;
	}

	UMTFClientOpHandler* NewHandler = NewObject<UMTFClientOpHandler>(this, HandlerClass);
	NewHandler->SetHandlerWorld(GetHandlerWorld());
	ConfigureHandlerInstance(NewHandler);

	HandlerInstances.Add(Key, NewHandler);
	return NewHandler;
}

void UMTFClientRole::ClearHandlers()
{
	for (TMap<TObjectPtr<UClass>, TObjectPtr<UMTFClientOpHandler>>::TIterator It = HandlerInstances.CreateIterator(); It; ++It)
	{
		if (It.Value() != nullptr && It.Value()->ShouldPersistPerSuite())
		{
			continue;
		}
		It.RemoveCurrent();
	}
}

bool UMTFClientRole::InvokeClientOpByName(FName Name, const TArray<FInstancedStruct>& Args, FInstancedStruct& OutResult)
{
	return UE::MTF::Private::FRoleOpDispatcher::InvokeOpByName<false>(this, Name, Args, OutResult);
}

void UMTFClientRole::DropAllHandlers()
{
	for (TPair<TObjectPtr<UClass>, TObjectPtr<UMTFClientOpHandler>>& Pair : HandlerInstances)
	{
		if (Pair.Value != nullptr)
		{
			Pair.Value->ClearTransport();
		}
	}
	HandlerInstances.Reset();
}

bool UMTFClientRole::IsProxyMode() const
{
	return false;
}

bool UMTFClientRole::IsWorkerLive(double /*SilentCap*/) const
{
	return true;
}

bool UMTFClientRole::DispatchOpHashedOverWire(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes, TArray<uint8>& OutReplyBytes, TArray<FMTFRemoteFailure>& OutFailures, FString& OutError, bool* OutParentDeadlineExhausted)
{
	TFuture<FMTFOpReplyResult> Future = DispatchOpHashedOverWireAsync(OpHash, bServerSide, MoveTemp(ArgBytes));

	UMTFEnv* Env = GetTypedOuter<UMTFEnv>();
	const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
	const bool bSuppressed = UE::MTF::AreTimeoutsSuppressed();
	const double Scale = UE::MTF::GetEffectiveTimeoutScale();
	const double BackendCost = Env != nullptr ? Env->GetBackendCostMultiplier() : 1.0;
	const double DefaultCap = Settings->OpDispatchSeconds * BackendCost * Scale;
	const double Remaining = Env != nullptr ? Env->Deadline().Remaining() : FTimespan::MaxValue().GetTotalSeconds();
	const double SilentCap = bSuppressed ? TNumericLimits<double>::Max() : DefaultCap;
	const double OuterCap = bSuppressed ? TNumericLimits<double>::Max() : FMath::Min(DefaultCap, Remaining);

	const UE::MTF::Private::EWireWaitOutcome WaitOutcome = UE::MTF::Private::WaitForWireFutureWithHeartbeat(
		Future,
		[this](double SilentCapInner) { return IsWorkerLive(SilentCapInner); },
		SilentCap,
		OuterCap);

	if (WaitOutcome == UE::MTF::Private::EWireWaitOutcome::WorkerSilent)
	{
		OutError = FString::Printf(TEXT("Op (hash %llu) wire dispatch failed: worker stopped advertising > %.1fs"), OpHash, SilentCap);
		return false;
	}
	if (WaitOutcome == UE::MTF::Private::EWireWaitOutcome::OuterDeadlineExpired)
	{
		if (OutParentDeadlineExhausted != nullptr)
		{
			*OutParentDeadlineExhausted = (UE::MTF::Private::ClassifyWireWaitExhaustion(WaitOutcome, DefaultCap, Remaining) == FName(TEXT("TestTotal")));
		}

		OutError = FString::Printf(TEXT("Op (hash %llu) timed out after %.1fs (budget %.1fs, live-extended x%.0f)"), OpHash, OuterCap * UE::MTF::Private::WireOuterCapLiveMultiplier, OuterCap, UE::MTF::Private::WireOuterCapLiveMultiplier);
		return false;
	}

	FMTFOpReplyResult Result = Future.Get();

	OutFailures = MoveTemp(Result.Failures);

	if (!Result.bSucceeded)
	{
		OutError = MoveTemp(Result.ErrorText);
		return false;
	}

	OutReplyBytes = MoveTemp(Result.MarshalledReturn);
	return true;
}

TFuture<FMTFOpReplyResult> UMTFClientRole::DispatchOpHashedOverWireAsync(uint64 /*OpHash*/, bool /*bServerSide*/, TArray<uint8> /*ArgBytes*/)
{
	FMTFOpReplyResult Result;
	Result.bSucceeded = false;
	Result.ErrorText = TEXT("UMTFClientRole base impl: not in proxy mode");
	return MakeFulfilledPromise<FMTFOpReplyResult>(MoveTemp(Result)).GetFuture();
}
