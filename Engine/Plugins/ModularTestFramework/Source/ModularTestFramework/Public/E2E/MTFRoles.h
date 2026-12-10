// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/SubclassOf.h"
#include "UObject/Object.h"

#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFOpRegistry.h"
#include "E2E/MTFWireReply.h"
#include "MTFOpCaptureScope.h"

#include "MTFRoles.generated.h"

class FMTFInProcessBackend;
class FMTFMultiProcessBackend;
class UE2EModularTestSuite;
class UMTFEnv;

// Lifecycle-only role surface. Content ops live on handlers reached via GetOps<THandler>().
// All methods here and on op handlers are game-thread only; async work resumes on the
// game thread via UMTFEnv::TickUntil.
//
// For the picker between RunInline / Invoke / GetOps op-authoring paths, see the top-of-file walkthrough in MTFOpDispatcher.h.

namespace UE::MTF::Private
{
	enum class EWireWaitOutcome : uint8
	{
		Completed,
		WorkerSilent,
		OuterDeadlineExpired,
	};

	// A live-pinging worker gets OuterDeadline x this before OuterDeadlineExpired; project server boot phases stall the game thread for minutes while the process stays healthy.
	inline constexpr double WireOuterCapLiveMultiplier = 5.0;

	// TNumericLimits<double>::Max() disables a cap; passed-in value is interpreted strictly less-than as "active".
	MODULARTESTFRAMEWORK_API EWireWaitOutcome WaitForWireFutureWithHeartbeat(
		TFuture<FMTFOpReplyResult>& Future,
		TFunctionRef<bool(double SilentCap)> IsWorkerLiveFn,
		double SilentCapSeconds,
		double OuterDeadlineSeconds);

	// TestTotal means the enclosing test deadline was the limiter, not this op.
	FName ClassifyWireWaitExhaustion(EWireWaitOutcome Outcome, double DefaultCap, double Remaining);

	// Single implementation point for the Server/Client role op-dispatch templates.
	// Each role exposes thin RunInline / RunInlineAsync / Invoke forwards specialising bIsServer.
	struct FRoleOpDispatcher
	{
		template <bool bIsServer, uint64 OpHash, auto DebugSource, typename TRole, typename TLambda, typename... TCallArgs>
		static auto RunInline(TRole* Self, TLambda&& Lambda, TCallArgs&&... Args)
			-> std::invoke_result_t<TLambda, UWorld*, TCallArgs...>
		{
			using TResult = std::invoke_result_t<TLambda, UWorld*, TCallArgs...>;

			static_assert(std::is_empty_v<std::decay_t<TLambda>>,
				"MTF op lambda must be captureless");
			static_assert((UE::MTF::TIsMTFWireSafeDecayed<TCallArgs>::Value && ...),
				"MTF op arg is not wire-safe; see MTFWireSafety.h");
			static_assert(UE::MTF::Private::TLambdaParamWireSafetyCheck<std::decay_t<TLambda>>::Value,
				"MTF op lambda parameter type is not wire-safe; see MTFWireSafety.h");
			static_assert(std::is_void_v<TResult> || UE::MTF::TIsMTFWireSafeDecayed<TResult>::Value,
				"MTF op return type is not wire-safe; see MTFWireSafety.h");
			static_assert(std::is_void_v<TResult> || std::is_default_constructible_v<TResult>,
				"MTF RunInline return type must be default-constructible (or void)");

			using TReg = std::conditional_t<bIsServer,
				TAutoRegisteredServerOp<OpHash, std::decay_t<TLambda>, DebugSource>,
				TAutoRegisteredClientOp<OpHash, std::decay_t<TLambda>, DebugSource>>;
			(void)&TReg::bRegistered;

			UMTFEnv* Env = Self->template GetTypedOuter<UMTFEnv>();
			const FString OpCallSite(ANSI_TO_TCHAR(DebugSource.Data));

			if (!Self->IsProxyMode())
			{
				UE::MTF::Private::FMTFOpCaptureScope CaptureScope;

				if constexpr (std::is_void_v<TResult>)
				{
					Lambda(Self->GetHandlerWorld(), Forward<TCallArgs>(Args)...);

					if (Env != nullptr)
					{
						TArray<FMTFRemoteFailure> ConsumedFailures = CaptureScope.ConsumeFailures();
						UE::MTF::Private::ReportFailuresThroughEnv(Env, ConsumedFailures, OpCallSite);
					}
					return;
				}
				else
				{
					TResult Result = Lambda(Self->GetHandlerWorld(), Forward<TCallArgs>(Args)...);

					if (Env != nullptr)
					{
						TArray<FMTFRemoteFailure> ConsumedFailures = CaptureScope.ConsumeFailures();
						UE::MTF::Private::ReportFailuresThroughEnv(Env, ConsumedFailures, OpCallSite);
					}
					return Result;
				}
			}

			TArray<uint8> ArgBytes;
			UE::MTF::Private::MarshalArgs(ArgBytes, Forward<TCallArgs>(Args)...);

			TArray<uint8> ReplyBytes;
			TArray<FMTFRemoteFailure> ReplyFailures;
			FString Error;
			const bool bDispatched = Self->DispatchOpHashedOverWire(OpHash, bIsServer, MoveTemp(ArgBytes), ReplyBytes, ReplyFailures, Error);

			if (Env != nullptr)
			{
				UE::MTF::Private::ReportFailuresThroughEnv(Env, ReplyFailures, OpCallSite);
			}
			else
			{
				UE::MTF::Private::FMTFOpCaptureScope::PushFailuresToActiveBuffer(MoveTemp(ReplyFailures));
			}

			if (!bDispatched)
			{
				FMTFRemoteFailure DispatchFailure;
				DispatchFailure.Severity = EMTFRemoteFailureSeverity::Require;
				DispatchFailure.File = OpCallSite;
				DispatchFailure.FormattedMessage = FString::Printf(TEXT("MTF %ls op (hash %llu) wire dispatch failed: %ls"), bIsServer ? TEXT("server") : TEXT("client"), OpHash, *Error);

				TArray<FMTFRemoteFailure> DispatchFailures;
				DispatchFailures.Add(MoveTemp(DispatchFailure));

				if (Env != nullptr)
				{
					UE::MTF::Private::ReportFailuresThroughEnv(Env, DispatchFailures, OpCallSite);
				}
				else
				{
					UE::MTF::Private::FMTFOpCaptureScope::PushFailuresToActiveBuffer(MoveTemp(DispatchFailures));
				}

				if constexpr (std::is_void_v<TResult>)
				{
					return;
				}
				else
				{
					return TResult{};
				}
			}

			if constexpr (!std::is_void_v<TResult>)
			{
				TResult Result{};
				FString UnmarshalError;
				const bool bUnmarshalled = UE::MTF::Private::UnmarshalValue(ReplyBytes, Result, UnmarshalError);
				checkf(bUnmarshalled, TEXT("MTF %ls op (hash %llu) reply unmarshal failed: %ls"),
					bIsServer ? TEXT("server") : TEXT("client"), OpHash, *UnmarshalError);

				return Result;
			}
		}

		// MarshalledReturn unmarshal must run on the game thread; the bus thread that fulfills the wire promise can't do UObject lookups via FObjectAndNameAsStringProxyArchive.
		template <bool bIsServer, uint64 OpHash, auto DebugSource, typename TRole, typename TLambda, typename... TCallArgs>
		static auto RunInlineAsync(TRole* Self, TLambda&& Lambda, TCallArgs&&... Args)
			-> TFuture<FMTFOpReplyResult>
		{
			using TResult = std::invoke_result_t<TLambda, UWorld*, TCallArgs...>;

			static_assert(!std::is_void_v<TResult>,
				"MTF RunInlineAsync requires a non-void return; use RunInline for fire-and-forget");
			static_assert(std::is_empty_v<std::decay_t<TLambda>>,
				"MTF op lambda must be captureless");
			static_assert((UE::MTF::TIsMTFWireSafeDecayed<TCallArgs>::Value && ...),
				"MTF op arg is not wire-safe; see MTFWireSafety.h");
			static_assert(UE::MTF::Private::TLambdaParamWireSafetyCheck<std::decay_t<TLambda>>::Value,
				"MTF op lambda parameter type is not wire-safe; see MTFWireSafety.h");
			static_assert(UE::MTF::TIsMTFWireSafeDecayed<TResult>::Value,
				"MTF op return type is not wire-safe; see MTFWireSafety.h");
			static_assert(std::is_default_constructible_v<TResult>,
				"MTF RunInlineAsync return type must be default-constructible");

			using TReg = std::conditional_t<bIsServer,
				TAutoRegisteredServerOp<OpHash, std::decay_t<TLambda>, DebugSource>,
				TAutoRegisteredClientOp<OpHash, std::decay_t<TLambda>, DebugSource>>;
			(void)&TReg::bRegistered;

			if (!Self->IsProxyMode())
			{
				UE::MTF::Private::FMTFOpCaptureScope CaptureScope;

				TResult Value = Lambda(Self->GetHandlerWorld(), Forward<TCallArgs>(Args)...);

				FMTFOpReplyResult Reply;
				Reply.bSucceeded = true;
				UE::MTF::Private::MarshalValue(Reply.MarshalledReturn, Value);
				Reply.Failures = CaptureScope.ConsumeFailures();
				return MakeFulfilledPromise<FMTFOpReplyResult>(MoveTemp(Reply)).GetFuture();
			}

			TArray<uint8> ArgBytes;
			UE::MTF::Private::MarshalArgs(ArgBytes, Forward<TCallArgs>(Args)...);

			return Self->DispatchOpHashedOverWireAsync(OpHash, bIsServer, MoveTemp(ArgBytes));
		}

		template <bool bIsServer, typename TRole>
		static bool InvokeOpByName(TRole* Self, FName Name, const TArray<FInstancedStruct>& Args, FInstancedStruct& OutResult);

		template <bool bIsServer, typename TToken, typename TRole, typename... TCallArgs>
		static auto Invoke(TRole* Self, const TToken& Token, TCallArgs&&... CallArgs)
			-> typename TToken::FResult
		{
			using TResult = typename TToken::FResult;

			static_assert((UE::MTF::TIsMTFWireSafeDecayed<TCallArgs>::Value && ...),
				"MTF op arg is not wire-safe; see MTFWireSafety.h");

			UMTFEnv* Env = Self->template GetTypedOuter<UMTFEnv>();
			const FString OpCallSite = FString::Printf(TEXT("hash:%llu"), Token.Hash);

			if (!Self->IsProxyMode())
			{
				UE::MTF::FOpHandler* Handler = nullptr;
				if constexpr (bIsServer)
				{
					Handler = UE::MTF::GetServerOpRegistry().Find(Token.Hash);
				}
				else
				{
					Handler = UE::MTF::GetClientOpRegistry().Find(Token.Hash);
				}
				checkf(Handler != nullptr,
					TEXT("MTF %ls op (hash %llu) not registered. Token's defining TU may have been linker-culled, or the name was misspelled at the call site."),
					bIsServer ? TEXT("server") : TEXT("client"), Token.Hash);

				using FFnPtr = typename TToken::FFnPtr;
				FFnPtr Fn = reinterpret_cast<FFnPtr>(Handler->DispatchFn);

				UE::MTF::Private::FMTFOpCaptureScope CaptureScope;

				if constexpr (std::is_void_v<TResult>)
				{
					Fn(Self->GetHandlerWorld(), Forward<TCallArgs>(CallArgs)...);

					if (Env != nullptr)
					{
						TArray<FMTFRemoteFailure> ConsumedFailures = CaptureScope.ConsumeFailures();
						UE::MTF::Private::ReportFailuresThroughEnv(Env, ConsumedFailures, OpCallSite);
					}
					return;
				}
				else
				{
					TResult Result = Fn(Self->GetHandlerWorld(), Forward<TCallArgs>(CallArgs)...);

					if (Env != nullptr)
					{
						TArray<FMTFRemoteFailure> ConsumedFailures = CaptureScope.ConsumeFailures();
						UE::MTF::Private::ReportFailuresThroughEnv(Env, ConsumedFailures, OpCallSite);
					}
					return Result;
				}
			}

			TArray<uint8> ArgBytes;
			UE::MTF::Private::TTokenMarshaler<typename TToken::FFnPtr>::Marshal(ArgBytes, Forward<TCallArgs>(CallArgs)...);

			TArray<uint8> ReplyBytes;
			TArray<FMTFRemoteFailure> ReplyFailures;
			FString Error;
			const bool bDispatched = Self->DispatchOpHashedOverWire(Token.Hash, bIsServer, MoveTemp(ArgBytes), ReplyBytes, ReplyFailures, Error);

			if (Env != nullptr)
			{
				UE::MTF::Private::ReportFailuresThroughEnv(Env, ReplyFailures, OpCallSite);
			}
			else
			{
				UE::MTF::Private::FMTFOpCaptureScope::PushFailuresToActiveBuffer(MoveTemp(ReplyFailures));
			}

			if (!bDispatched)
			{
				FMTFRemoteFailure DispatchFailure;
				DispatchFailure.Severity = EMTFRemoteFailureSeverity::Require;
				DispatchFailure.File = OpCallSite;
				DispatchFailure.FormattedMessage = FString::Printf(TEXT("MTF %ls op (hash %llu) wire dispatch failed: %ls"), bIsServer ? TEXT("server") : TEXT("client"), Token.Hash, *Error);

				TArray<FMTFRemoteFailure> DispatchFailures;
				DispatchFailures.Add(MoveTemp(DispatchFailure));

				if (Env != nullptr)
				{
					UE::MTF::Private::ReportFailuresThroughEnv(Env, DispatchFailures, OpCallSite);
				}
				else
				{
					UE::MTF::Private::FMTFOpCaptureScope::PushFailuresToActiveBuffer(MoveTemp(DispatchFailures));
				}

				if constexpr (std::is_void_v<TResult>)
				{
					return;
				}
				else
				{
					return TResult{};
				}
			}

			if constexpr (!std::is_void_v<TResult>)
			{
				TResult Result{};
				FString UnmarshalError;
				const bool bUnmarshalled = UE::MTF::Private::UnmarshalValue(ReplyBytes, Result, UnmarshalError);
				checkf(bUnmarshalled, TEXT("MTF %ls op (hash %llu) reply unmarshal failed: %ls"),
					bIsServer ? TEXT("server") : TEXT("client"), Token.Hash, *UnmarshalError);

				return Result;
			}
		}
	};
}

UCLASS(Abstract, MinimalAPI)
class UMTFServerRole : public UObject
{
	GENERATED_BODY()

	friend class UE2EModularTestSuite;
	friend class UMTFEnv;
	friend struct UE::MTF::Private::FRoleOpDispatcher;

public:
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API virtual bool IsReady() const;

	MODULARTESTFRAMEWORK_API virtual bool IsWorkerLive(double SilentCap) const;

	template <typename THandler>
	THandler* GetOps()
	{
		return Cast<THandler>(GetOpsByClass(THandler::StaticClass()));
	}

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E", meta = (DeterminesOutputType = "HandlerClass"))
	MODULARTESTFRAMEWORK_API UMTFServerOpHandler* GetOpsByClass(TSubclassOf<UMTFServerOpHandler> HandlerClass);

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API void ClearHandlers();

	// BP/Verse/Python entry to the op registry. Resolves DefineServerOp tokens only, not handler-bound MTF_DEFINE_SERVER_OPERATION methods. OutResult must be pre-seeded with the expected result UScriptStruct.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API bool InvokeServerOpByName(FName Name, const TArray<FInstancedStruct>& Args, UPARAM(ref) FInstancedStruct& OutResult);

	// Synchronous; do not call inside a TickUntil predicate (blocks the game thread up to OpDispatchSeconds in MultiProcess).
	template <typename TToken, typename... TCallArgs>
	auto Invoke(const TToken& Token, TCallArgs&&... CallArgs) -> typename TToken::FResult
	{
		return UE::MTF::Private::FRoleOpDispatcher::Invoke<true>(this, Token, Forward<TCallArgs>(CallArgs)...);
	}

	// Synchronous; do not call inside a TickUntil predicate (blocks the game thread up to OpDispatchSeconds in MultiProcess).
	template <uint64 OpHash, auto DebugSource, typename TLambda, typename... TCallArgs>
	auto RunInline(TMTFOpSite<OpHash, DebugSource>, TLambda&& Lambda, TCallArgs&&... Args)
		-> std::invoke_result_t<TLambda, UWorld*, TCallArgs...>
	{
		return UE::MTF::Private::FRoleOpDispatcher::RunInline<true, OpHash, DebugSource>(this, Forward<TLambda>(Lambda), Forward<TCallArgs>(Args)...);
	}

	template <uint64 OpHash, auto DebugSource, typename TLambda, typename... TCallArgs>
	auto RunInlineAsync(TMTFOpSite<OpHash, DebugSource>, TLambda&& Lambda, TCallArgs&&... Args)
		-> TFuture<FMTFOpReplyResult>
	{
		return UE::MTF::Private::FRoleOpDispatcher::RunInlineAsync<true, OpHash, DebugSource>(this, Forward<TLambda>(Lambda), Forward<TCallArgs>(Args)...);
	}

protected:
	// Remote roles override to drop raw wire pointers before the backend tears down.
	virtual void OnBackendShutdown() {}

	virtual void ConfigureHandlerInstance(UMTFServerOpHandler* Handler) {}

	// Null on Remote (the server world lives in a subprocess).
	MODULARTESTFRAMEWORK_API virtual UWorld* GetHandlerWorld() const;

	// Unconditional drop; ClearHandlers is the per-suite reset.
	MODULARTESTFRAMEWORK_API void DropAllHandlers();

	MODULARTESTFRAMEWORK_API virtual bool IsProxyMode() const;

	// Sync wrapper composes async + WaitFor + unpack; subclasses override DispatchOpHashedOverWireAsync.
	MODULARTESTFRAMEWORK_API bool DispatchOpHashedOverWire(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes, TArray<uint8>& OutReplyBytes, TArray<FMTFRemoteFailure>& OutFailures, FString& OutError, bool* OutParentDeadlineExhausted = nullptr);

	MODULARTESTFRAMEWORK_API virtual TFuture<FMTFOpReplyResult> DispatchOpHashedOverWireAsync(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes);

private:
	UPROPERTY(Transient)
	TMap<TObjectPtr<UClass>, TObjectPtr<UMTFServerOpHandler>> HandlerInstances;
};

UCLASS(Abstract, MinimalAPI)
class UMTFClientRole : public UObject
{
	GENERATED_BODY()

	friend class UE2EModularTestSuite;
	friend class FMTFInProcessBackend;
	friend class FMTFMultiProcessBackend;
	friend class UMTFEnv;
	friend struct UE::MTF::Private::FRoleOpDispatcher;

public:
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API int32 GetIndex() const;

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API virtual bool Connect(UMTFServerRole* Server);

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API virtual bool Disconnect();

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API virtual bool IsConnected() const;

	MODULARTESTFRAMEWORK_API virtual bool IsWorkerLive(double SilentCap) const;

	template <typename THandler>
	THandler* GetOps()
	{
		return Cast<THandler>(GetOpsByClass(THandler::StaticClass()));
	}

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E", meta = (DeterminesOutputType = "HandlerClass"))
	MODULARTESTFRAMEWORK_API UMTFClientOpHandler* GetOpsByClass(TSubclassOf<UMTFClientOpHandler> HandlerClass);

	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API void ClearHandlers();

	// BP/Verse/Python entry to the client op registry. Resolves DefineClientOp tokens only, not handler-bound UFUNCTION methods. OutResult must be pre-seeded with the expected result UScriptStruct.
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API bool InvokeClientOpByName(FName Name, const TArray<FInstancedStruct>& Args, UPARAM(ref) FInstancedStruct& OutResult);

	// Synchronous; do not call inside a TickUntil predicate (blocks the game thread up to OpDispatchSeconds in MultiProcess).
	template <typename TToken, typename... TCallArgs>
	auto Invoke(const TToken& Token, TCallArgs&&... CallArgs) -> typename TToken::FResult
	{
		return UE::MTF::Private::FRoleOpDispatcher::Invoke<false>(this, Token, Forward<TCallArgs>(CallArgs)...);
	}

	// Synchronous; do not call inside a TickUntil predicate (blocks the game thread up to OpDispatchSeconds in MultiProcess).
	template <uint64 OpHash, auto DebugSource, typename TLambda, typename... TCallArgs>
	auto RunInline(TMTFOpSite<OpHash, DebugSource>, TLambda&& Lambda, TCallArgs&&... Args)
		-> std::invoke_result_t<TLambda, UWorld*, TCallArgs...>
	{
		return UE::MTF::Private::FRoleOpDispatcher::RunInline<false, OpHash, DebugSource>(this, Forward<TLambda>(Lambda), Forward<TCallArgs>(Args)...);
	}

	template <uint64 OpHash, auto DebugSource, typename TLambda, typename... TCallArgs>
	auto RunInlineAsync(TMTFOpSite<OpHash, DebugSource>, TLambda&& Lambda, TCallArgs&&... Args)
		-> TFuture<FMTFOpReplyResult>
	{
		return UE::MTF::Private::FRoleOpDispatcher::RunInlineAsync<false, OpHash, DebugSource>(this, Forward<TLambda>(Lambda), Forward<TCallArgs>(Args)...);
	}

protected:
	// Remote roles override to drop raw wire pointers before the backend tears down.
	virtual void OnBackendShutdown() {}

	MODULARTESTFRAMEWORK_API void SetIndex(int32 InIndex);

	virtual void ConfigureHandlerInstance(UMTFClientOpHandler* Handler) {}

	MODULARTESTFRAMEWORK_API virtual UWorld* GetHandlerWorld() const;

	MODULARTESTFRAMEWORK_API void DropAllHandlers();

	MODULARTESTFRAMEWORK_API virtual bool IsProxyMode() const;

	// Sync wrapper composes async + WaitFor + unpack; subclasses override DispatchOpHashedOverWireAsync.
	MODULARTESTFRAMEWORK_API bool DispatchOpHashedOverWire(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes, TArray<uint8>& OutReplyBytes, TArray<FMTFRemoteFailure>& OutFailures, FString& OutError, bool* OutParentDeadlineExhausted = nullptr);

	MODULARTESTFRAMEWORK_API virtual TFuture<FMTFOpReplyResult> DispatchOpHashedOverWireAsync(uint64 OpHash, bool bServerSide, TArray<uint8> ArgBytes);

private:
	UPROPERTY(Transient)
	int32 Index = 0;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UClass>, TObjectPtr<UMTFClientOpHandler>> HandlerInstances;
};
