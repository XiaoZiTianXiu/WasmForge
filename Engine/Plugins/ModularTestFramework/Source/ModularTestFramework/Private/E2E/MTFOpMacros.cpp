// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFOpMacros.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFOpRegistry.h"
#include "E2E/MTFOpTransport.h"
#include "E2E/MTFRoles.h"
#include "E2E/MTFWireMessages.h"
#include "E2E/MTFWireSession.h"
#include "ModularTestSuite.h"
#include "MTFTimeoutSettings.h"
#include "MTFTimeoutTypes.h"

#include "Async/Future.h"
#include "HAL/PlatformTime.h"
#include "HAL/UnrealMemory.h"
#include "Logging/LogMacros.h"
#include "Misc/ScopeExit.h"
#include "Misc/Timespan.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Serialization/StructuredArchiveAdapters.h"
#include "Serialization/StructuredArchiveSlots.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"

DEFINE_LOG_CATEGORY_STATIC(LogMTFOpDispatch, Log, All);

namespace UE::MTF
{
	// Defined here so the dispatch template below can pull Transport out of handlers
	// without GetTransport() appearing on the author-facing public surface.
	struct FMTFOpHandlerTransportAccess
	{
		static FMTFOpTransport* Get(const UMTFServerOpHandler* H) { return H->Transport.Get(); }
		static FMTFOpTransport* Get(const UMTFClientOpHandler* H) { return H->Transport.Get(); }
	};

	namespace
	{
		// FProperty::SerializeItem via a memory archive wrapped in FObjectAndNameAsStringProxyArchive:
		// the proxy serializes UObject refs as full path names, which is the only cross-process-safe
		// representation for FObjectProperty / FClassProperty (TSubclassOf<>) members. Plain
		// FMemoryWriter check(0)s on UObject*&, since it has no notion of object identity.
		void MarshalInputParmsToBytes(UFunction* Fn, const void* Parms, TArray<uint8>& OutBytes)
		{
			FMemoryWriter Writer(OutBytes);
			FObjectAndNameAsStringProxyArchive Proxy(Writer, /*bInLoadIfFindFails=*/false);
			FStructuredArchiveFromArchive Adapter(Proxy);
			FStructuredArchiveSlot Root = Adapter.GetSlot();
			FStructuredArchiveRecord Record = Root.EnterRecord();

			for (TFieldIterator<FProperty> It(Fn); It; ++It)
			{
				FProperty* P = *It;
				if (!P->HasAllPropertyFlags(CPF_Parm))
				{
					continue;
				}
				if (P->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					continue;
				}
				void* Data = P->ContainerPtrToValuePtr<void>(const_cast<void*>(Parms));
				P->SerializeItem(Record.EnterField(*P->GetName()), Data);
			}
		}

		bool UnmarshalInputParmsFromBytes(UFunction* Fn, const TArray<uint8>& Bytes, void* Parms)
		{
			FMemoryReader Reader(Bytes);
			FObjectAndNameAsStringProxyArchive Proxy(Reader, /*bInLoadIfFindFails=*/true);
			FStructuredArchiveFromArchive Adapter(Proxy);
			FStructuredArchiveSlot Root = Adapter.GetSlot();
			FStructuredArchiveRecord Record = Root.EnterRecord();

			for (TFieldIterator<FProperty> It(Fn); It; ++It)
			{
				FProperty* P = *It;
				if (!P->HasAllPropertyFlags(CPF_Parm))
				{
					continue;
				}
				if (P->HasAnyPropertyFlags(CPF_ReturnParm))
				{
					continue;
				}
				void* Data = P->ContainerPtrToValuePtr<void>(Parms);
				P->SerializeItem(Record.EnterField(*P->GetName()), Data);
			}
			return !Reader.IsError();
		}

		void MarshalReturnValueToBytes(UFunction* Fn, const void* Parms, TArray<uint8>& OutBytes)
		{
			FProperty* RetProp = Fn->GetReturnProperty();
			if (RetProp == nullptr)
			{
				return;
			}
			FMemoryWriter Writer(OutBytes);
			FObjectAndNameAsStringProxyArchive Proxy(Writer, /*bInLoadIfFindFails=*/false);
			FStructuredArchiveFromArchive Adapter(Proxy);
			FStructuredArchiveSlot Root = Adapter.GetSlot();
			void* Data = RetProp->ContainerPtrToValuePtr<void>(const_cast<void*>(Parms));
			RetProp->SerializeItem(Root, Data);
		}

		bool UnmarshalReturnValueFromBytes(UFunction* Fn, const TArray<uint8>& Bytes, void* Parms)
		{
			FProperty* RetProp = Fn->GetReturnProperty();
			if (RetProp == nullptr)
			{
				return true;
			}
			FMemoryReader Reader(Bytes);
			FObjectAndNameAsStringProxyArchive Proxy(Reader, /*bInLoadIfFindFails=*/true);
			FStructuredArchiveFromArchive Adapter(Proxy);
			FStructuredArchiveSlot Root = Adapter.GetSlot();
			void* Data = RetProp->ContainerPtrToValuePtr<void>(Parms);
			RetProp->SerializeItem(Root, Data);
			return !Reader.IsError();
		}

		void InitializeFrameProperties(UFunction* Fn, void* Frame)
		{
			for (TFieldIterator<FProperty> It(Fn); It; ++It)
			{
				FProperty* P = *It;
				if (!P->HasAllPropertyFlags(CPF_Parm))
				{
					continue;
				}
				if (!P->HasAllPropertyFlags(CPF_ZeroConstructor))
				{
					P->InitializeValue_InContainer(Frame);
				}
			}
		}

		void DestroyFrameProperties(UFunction* Fn, void* Frame)
		{
			for (TFieldIterator<FProperty> It(Fn); It; ++It)
			{
				FProperty* P = *It;
				if (!P->HasAllPropertyFlags(CPF_Parm))
				{
					continue;
				}
				if (!P->HasAllPropertyFlags(CPF_ZeroConstructor))
				{
					P->DestroyValue_InContainer(Frame);
				}
			}
		}

		template <typename THandler>
		bool DispatchOpRemoteT(THandler* Handler, FName FunctionName,
			const FMTFOpArg* Args, int32 ArgCount, void* ReturnValueOut, const TCHAR* WhichLabel)
		{
			if (Handler == nullptr)
			{
				return false;
			}
			UClass* Cls = Handler->GetClass();
			UFunction* Fn = Cls->FindFunctionByName(FunctionName);
			if (Fn == nullptr)
			{
				UE_LOGF(LogMTFOpDispatch, Error, "%ls: function '%ls' not found on '%ls'",
					WhichLabel, *FunctionName.ToString(), *Cls->GetPathName());
				return false;
			}

			FMTFOpTransport* Transport = FMTFOpHandlerTransportAccess::Get(Handler);
			if (Transport == nullptr || Transport->WireSession == nullptr)
			{
				UE_LOGF(LogMTFOpDispatch, Error, "%ls: proxy transport missing on '%ls::%ls'",
					WhichLabel, *Cls->GetPathName(), *FunctionName.ToString());
				return false;
			}

			// Alloca a parm frame at Fn->ParmsSize + Fn->MinAlignment - matches every other
			// dynamic UFunction dispatch site in UE (ScriptCore, PropertyValueFactory, Sequencer,
			// NetDriver RPC, Iris NetRPC). No reliance on caller-struct layout matching UHT's.
			const int32 AllocSize = FMath::Max<int32>(Fn->ParmsSize, 1);
			uint8* Frame = static_cast<uint8*>(FMemory_Alloca_Aligned(AllocSize, Fn->GetMinAlignment()));
			FMemory::Memzero(Frame, Fn->ParmsSize);
			InitializeFrameProperties(Fn, Frame);

			ON_SCOPE_EXIT
			{
				DestroyFrameProperties(Fn, Frame);
			};

			for (int32 Index = 0; Index < ArgCount; ++Index)
			{
				const FMTFOpArg& Arg = Args[Index];
				FProperty* P = Fn->FindPropertyByName(Arg.Name);
				if (P == nullptr)
				{
					UE_LOGF(LogMTFOpDispatch, Error, "%ls: no parm '%ls' on '%ls::%ls'",
						WhichLabel, *Arg.Name.ToString(), *Cls->GetPathName(), *FunctionName.ToString());
					return false;
				}
				P->CopyCompleteValue(P->ContainerPtrToValuePtr<void>(Frame), Arg.Value);
			}

			TArray<uint8> ArgBytes;
			MarshalInputParmsToBytes(Fn, Frame, ArgBytes);

			const FName RuntimeClassPath(*Cls->GetPathName());
			TFuture<FMTFOpReplyResult> Future = Transport->WireSession->DispatchOp(
				Transport->WorkerAddress, RuntimeClassPath, FunctionName, MoveTemp(ArgBytes));

			// Sequential test-body semantics - blocking wait is acceptable. The handshake at init
			// time uses the same pattern. If a future test needs overlapping ops, expose an async
			// variant alongside this one.
			UMTFEnv* Env = Handler->template GetTypedOuter<UMTFEnv>();

			FTimespan EffectiveDuration;
			double DefaultCap = 0.0;
			double Remaining = 0.0;
			const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
			const double Scale = UE::MTF::GetEffectiveTimeoutScale();
			const double BackendCost = Env != nullptr ? Env->GetBackendCostMultiplier() : 1.0;

			if (UE::MTF::AreTimeoutsSuppressed())
			{
				// FTimespan::MaxValue is UE's "wait forever" idiom; matches TFuture::Get and TaskGraph defaults.
				EffectiveDuration = FTimespan::MaxValue();
			}
			else
			{
				DefaultCap = Settings->OpDispatchSeconds * BackendCost * Scale;
				Remaining = Env != nullptr ? Env->Deadline().Remaining() : FTimespan::MaxValue().GetTotalSeconds();
				const double EffectiveCap = FMath::Min(DefaultCap, Remaining);
				EffectiveDuration = FTimespan::FromSeconds(EffectiveCap);
			}

			const double DispatchStart = FPlatformTime::Seconds();
			// Defensive: future op handlers that loop back through the controller's TickUntil will see the clamped deadline.
			FMTFDeadlineScope DeadlineGuard(Env, EffectiveDuration.GetTotalSeconds());

			const bool bSuppressed = UE::MTF::AreTimeoutsSuppressed();
			const double SilentCap = bSuppressed ? TNumericLimits<double>::Max() : Settings->OpDispatchSeconds * BackendCost * Scale;
			const double OuterCap = bSuppressed ? TNumericLimits<double>::Max() : EffectiveDuration.GetTotalSeconds();
			const UE::MTF::Private::EWireWaitOutcome WaitOutcome = UE::MTF::Private::WaitForWireFutureWithHeartbeat(
				Future,
				[Handler](double SilentCapInner) -> bool
				{
					if (UMTFServerRole* OuterServerRole = Handler->template GetTypedOuter<UMTFServerRole>())
					{
						return OuterServerRole->IsWorkerLive(SilentCapInner);
					}
					if (UMTFClientRole* OuterClientRole = Handler->template GetTypedOuter<UMTFClientRole>())
					{
						return OuterClientRole->IsWorkerLive(SilentCapInner);
					}
					return true;
				},
				SilentCap,
				OuterCap);

			if (WaitOutcome != UE::MTF::Private::EWireWaitOutcome::Completed)
			{
				if (UE::MTF::AreTimeoutsSuppressed() && WaitOutcome != UE::MTF::Private::EWireWaitOutcome::WorkerSilent)
				{
					return false;
				}

				const double Elapsed = FPlatformTime::Seconds() - DispatchStart;
				const FString InFlight = FString::Printf(TEXT("%ls::%ls"), *Cls->GetPathName(), *FunctionName.ToString());
				if (Env != nullptr)
				{
					const FName StageThatExhausted = UE::MTF::Private::ClassifyWireWaitExhaustion(WaitOutcome, DefaultCap, Remaining);
					Env->PopulateAndLogTimeout(FName(TEXT("OpDispatch")), InFlight, Elapsed, EffectiveDuration.GetTotalSeconds(), InFlight, StageThatExhausted);
				}
				else
				{
					UE_LOGF(LogMTFOpDispatch, Error, "%ls: '%ls' timed out after %.1fs (no Env)", WhichLabel, *InFlight, Elapsed);
				}
				return false;
			}

			FMTFOpReplyResult Result = Future.Get();

			{
				const FString InFlight = FString::Printf(TEXT("%ls::%ls"), *Cls->GetPathName(), *FunctionName.ToString());
				if (Env != nullptr)
				{
					Env->ReportRemoteFailures(Result.Failures, InFlight);
				}
				else
				{
					UE::MTF::Private::FMTFOpCaptureScope::PushFailuresToActiveBuffer(MoveTemp(Result.Failures));
				}
			}

			if (!Result.bSucceeded)
			{
				UE_LOGF(LogMTFOpDispatch, Error, "%ls: worker reported failure on '%ls::%ls': %ls",
					WhichLabel, *Cls->GetPathName(), *FunctionName.ToString(), *Result.ErrorText);
				return false;
			}

			FProperty* RetProp = Fn->GetReturnProperty();
			if (ReturnValueOut != nullptr && RetProp != nullptr)
			{
				if (!UnmarshalReturnValueFromBytes(Fn, Result.MarshalledReturn, Frame))
				{
					UE_LOGF(LogMTFOpDispatch, Error, "%ls: return-value unmarshal failed on '%ls::%ls'",
						WhichLabel, *Cls->GetPathName(), *FunctionName.ToString());
					return false;
				}
				RetProp->CopyCompleteValue(ReturnValueOut, RetProp->ContainerPtrToValuePtr<void>(Frame));
			}
			return true;
		}
	}

	bool DispatchServerOpRemote(UMTFServerOpHandler* Handler, FName FunctionName,
		const FMTFOpArg* Args, int32 ArgCount, void* ReturnValueOut)
	{
		return DispatchOpRemoteT(Handler, FunctionName, Args, ArgCount, ReturnValueOut, TEXT("DispatchServerOpRemote"));
	}

	bool DispatchClientOpRemote(UMTFClientOpHandler* Handler, FName FunctionName,
		const FMTFOpArg* Args, int32 ArgCount, void* ReturnValueOut)
	{
		return DispatchOpRemoteT(Handler, FunctionName, Args, ArgCount, ReturnValueOut, TEXT("DispatchClientOpRemote"));
	}

	bool ExecuteOpOnWorker(UObject* Handler, FName FunctionName, const TArray<uint8>& ArgBytes,
		TArray<uint8>& OutReplyBytes, FString& OutError)
	{
		if (Handler == nullptr)
		{
			OutError = TEXT("Handler is null");
			return false;
		}
		UFunction* Fn = Handler->GetClass()->FindFunctionByName(FunctionName);
		if (Fn == nullptr)
		{
			OutError = FString::Printf(TEXT("Function '%ls' not found on '%ls'"),
				*FunctionName.ToString(), *Handler->GetClass()->GetPathName());
			return false;
		}

		const int32 AllocSize = FMath::Max<int32>(Fn->ParmsSize, 1);
		uint8* Frame = static_cast<uint8*>(FMemory_Alloca_Aligned(AllocSize, Fn->GetMinAlignment()));
		FMemory::Memzero(Frame, Fn->ParmsSize);
		InitializeFrameProperties(Fn, Frame);

		// ON_SCOPE_EXIT guarantees parm destruction even if ProcessEvent check()s or throws.
		// Without it, FString/TArray payloads orphan their heap storage when the stack unwinds.
		ON_SCOPE_EXIT
		{
			DestroyFrameProperties(Fn, Frame);
		};

		if (!ArgBytes.IsEmpty() && !UnmarshalInputParmsFromBytes(Fn, ArgBytes, Frame))
		{
			OutError = TEXT("Failed to unmarshal input parameters");
			return false;
		}

		// ProcessEvent invokes UHT's exec thunk for Fn, which calls the stub (the non-_Impl
		// method). On the worker the stub has IsProxyMode()==false, so it forwards to _Impl.
		Handler->ProcessEvent(Fn, Frame);

		MarshalReturnValueToBytes(Fn, Frame, OutReplyBytes);
		return true;
	}

	void ProcessEventViaWire(UObject* Handler, FMTFOpTransport* Transport, UFunction* Function, void* Parms)
	{
		if (Transport == nullptr || Transport->WireSession == nullptr)
		{
			UE_LOGF(LogMTFOpDispatch, Error, "ProcessEvent intercept: proxy transport missing on '%ls::%ls'", *Handler->GetClass()->GetPathName(), *Function->GetName());
			return;
		}

		TArray<uint8> ArgBytes;
		MarshalInputParmsToBytes(Function, Parms, ArgBytes);

		const FName ClassPathName(*Handler->GetClass()->GetPathName());
		TFuture<FMTFOpReplyResult> Future = Transport->WireSession->DispatchOp(Transport->WorkerAddress, ClassPathName, Function->GetFName(), MoveTemp(ArgBytes));

		UMTFEnv* Env = Handler->GetTypedOuter<UMTFEnv>();

		FTimespan EffectiveDuration;
		double DefaultCap = 0.0;
		double Remaining = 0.0;
		const UMTFTimeoutSettings* Settings = UMTFTimeoutSettings::Get();
		const double Scale = GetEffectiveTimeoutScale();
		const double BackendCost = Env != nullptr ? Env->GetBackendCostMultiplier() : 1.0;

		if (AreTimeoutsSuppressed())
		{
			EffectiveDuration = FTimespan::MaxValue();
		}
		else
		{
			DefaultCap = Settings->OpDispatchSeconds * BackendCost * Scale;
			Remaining = Env != nullptr ? Env->Deadline().Remaining() : FTimespan::MaxValue().GetTotalSeconds();
			EffectiveDuration = FTimespan::FromSeconds(FMath::Min(DefaultCap, Remaining));
		}

		const FString FunctionPath = FString::Printf(TEXT("%ls::%ls"), *Handler->GetClass()->GetPathName(), *Function->GetName());
		const double DispatchStart = FPlatformTime::Seconds();

		FMTFDeadlineScope DeadlineGuard(Env, EffectiveDuration.GetTotalSeconds());

		const bool bSuppressed = AreTimeoutsSuppressed();
		const double SilentCap = bSuppressed ? TNumericLimits<double>::Max() : Settings->OpDispatchSeconds * BackendCost * Scale;
		const double OuterCap = bSuppressed ? TNumericLimits<double>::Max() : EffectiveDuration.GetTotalSeconds();
		const UE::MTF::Private::EWireWaitOutcome WaitOutcome = UE::MTF::Private::WaitForWireFutureWithHeartbeat(
			Future,
			[Handler](double SilentCapInner) -> bool
			{
				if (UMTFServerRole* OuterServerRole = Handler->GetTypedOuter<UMTFServerRole>())
				{
					return OuterServerRole->IsWorkerLive(SilentCapInner);
				}
				if (UMTFClientRole* OuterClientRole = Handler->GetTypedOuter<UMTFClientRole>())
				{
					return OuterClientRole->IsWorkerLive(SilentCapInner);
				}
				return true;
			},
			SilentCap,
			OuterCap);

		if (WaitOutcome != UE::MTF::Private::EWireWaitOutcome::Completed)
		{
			if (AreTimeoutsSuppressed() && WaitOutcome != UE::MTF::Private::EWireWaitOutcome::WorkerSilent)
			{
				UE_LOGF(LogMTFOpDispatch, Error, "ProcessEvent intercept: '%ls' future broken under suppressed timeouts (worker died or transport error); caller will see default-constructed return", *FunctionPath);
				return;
			}

			const double Elapsed = FPlatformTime::Seconds() - DispatchStart;
			if (Env != nullptr)
			{
				const FName StageThatExhausted = UE::MTF::Private::ClassifyWireWaitExhaustion(WaitOutcome, DefaultCap, Remaining);
				Env->PopulateAndLogTimeout(FName(TEXT("OpDispatch")), FunctionPath, Elapsed, EffectiveDuration.GetTotalSeconds(), FunctionPath, StageThatExhausted);
			}
			else
			{
				UE_LOGF(LogMTFOpDispatch, Error, "ProcessEvent intercept: '%ls' timed out after %.1fs (no Env)", *FunctionPath, Elapsed);
			}
			return;
		}

		FMTFOpReplyResult Result = Future.Get();

		if (Env != nullptr)
		{
			Env->ReportRemoteFailures(Result.Failures, FunctionPath);
		}
		else
		{
			UE::MTF::Private::FMTFOpCaptureScope::PushFailuresToActiveBuffer(MoveTemp(Result.Failures));
		}

		if (!Result.bSucceeded)
		{
			UE_LOGF(LogMTFOpDispatch, Error, "ProcessEvent intercept: worker reported failure on '%ls': %ls", *FunctionPath, *Result.ErrorText);
			return;
		}

		if (Function->GetReturnProperty() != nullptr)
		{
			if (!UnmarshalReturnValueFromBytes(Function, Result.MarshalledReturn, Parms))
			{
				UE_LOGF(LogMTFOpDispatch, Error, "ProcessEvent intercept: return-value unmarshal failed on '%ls'", *FunctionPath);
			}
		}
	}
}

void UMTFServerOpHandler::ProcessEvent(UFunction* Function, void* Parms)
{
	if (!IsProxyMode())
	{
		Super::ProcessEvent(Function, Parms);
		return;
	}

	UE::MTF::ProcessEventViaWire(this, UE::MTF::FMTFOpHandlerTransportAccess::Get(this), Function, Parms);
}

void UMTFClientOpHandler::ProcessEvent(UFunction* Function, void* Parms)
{
	if (!IsProxyMode())
	{
		Super::ProcessEvent(Function, Parms);
		return;
	}

	UE::MTF::ProcessEventViaWire(this, UE::MTF::FMTFOpHandlerTransportAccess::Get(this), Function, Parms);
}
