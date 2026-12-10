// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "E2E/MTFOpMarshal.h"
#include "E2E/MTFWireSafety.h"

#include <type_traits>

class UWorld;

// Type-erased dispatcher: hash-keyed worker invokes any captureless lambda after marshal/unmarshal.

namespace UE::MTF
{
	using FOpTrampolineFn = void(*)(UWorld* World, const TArray<uint8>& ArgBytes, TArray<uint8>& OutReplyBytes, FString& OutError);

	// Captureless thunk returning UScriptStruct* for a template-deduced type, nullptr for primitives. Lazy resolve sidesteps StaticStruct's static-init ordering.
	using FStructResolver = UScriptStruct*(*)();
}

namespace UE::MTF::Private
{
	template <typename TLambda, typename TResult, typename... TArgs>
	void TrampolineImpl(UWorld* World, const TArray<uint8>& ArgBytes, TArray<uint8>& OutReplyBytes, FString& OutError)
	{
		// First-dispatch USTRUCT walk; cached so the worker doesn't re-pay per call.
		static const FString CachedValidationError = []() -> FString
		{
			FString Error;
			const bool bArgsSafe = (UE::MTF::Private::ValidateOneArgStructFields<TArgs>(TEXT("RunInline"), Error) && ...);

			if constexpr (!std::is_void_v<TResult>)
			{
				if (bArgsSafe)
				{
					UE::MTF::Private::ValidateOneArgStructFields<TResult>(TEXT("RunInline"), Error);
				}
			}

			return Error;
		}();

		if (!CachedValidationError.IsEmpty())
		{
			OutError = CachedValidationError;
			return;
		}

		TTuple<std::decay_t<TArgs>...> Args;
		if (!UnmarshalArgsTuple(ArgBytes, Args, OutError))
		{
			return;
		}

		TLambda Lambda{};

		// Compile-time branch on return type: C++ has no void variable, so void and non-void paths split here.
		if constexpr (std::is_void_v<TResult>)
		{
			Args.ApplyAfter([World, &Lambda](auto&... Unpacked) { Lambda(World, Unpacked...); });
		}
		else
		{
			TResult Result = Args.ApplyAfter([World, &Lambda](auto&... Unpacked) { return Lambda(World, Unpacked...); });

			if (!MarshalValue(OutReplyBytes, Result, OutError))
			{
				return;
			}
		}
	}

	template <typename TLambda, typename TResult, typename... TArgs>
	constexpr UE::MTF::FOpTrampolineFn DeduceTrampoline(TResult (*)(UWorld*, TArgs...))
	{
		return &TrampolineImpl<TLambda, TResult, TArgs...>;
	}

	template <typename TLambda>
	constexpr UE::MTF::FOpTrampolineFn MakeTrampolineFor()
	{
		static_assert(std::is_empty_v<TLambda>,
			"MakeTrampolineFor requires a captureless (empty) lambda type");
		static_assert(std::is_default_constructible_v<TLambda>,
			"MakeTrampolineFor requires a default-constructible captureless lambda (C++20 P0624)");

		return DeduceTrampoline<TLambda>(+TLambda{});
	}

	// Captureless lambda decays to a static-storage fn-ptr; safe to outlive any caller.
	template <typename T>
	constexpr UE::MTF::FStructResolver MakeStructResolver()
	{
		return +[]() -> UScriptStruct*
		{
			if constexpr (THasStaticStruct<std::decay_t<T>>::Value)
			{
				return GetStaticStructAtRegistration<std::decay_t<T>>();
			}
			else
			{
				return nullptr;
			}
		};
	}

	template <typename TResult, typename... TArgs>
	constexpr UE::MTF::FStructResolver DeduceReturnStructResolver(TResult (*)(UWorld*, TArgs...))
	{
		return MakeStructResolver<TResult>();
	}

	template <typename TResult, typename... TArgs>
	inline TArray<UE::MTF::FStructResolver> DeduceArgStructResolvers(TResult (*)(UWorld*, TArgs...))
	{
		return { MakeStructResolver<TArgs>()... };
	}

	template <typename TLambda>
	constexpr UE::MTF::FStructResolver MakeReturnResolverFor()
	{
		return DeduceReturnStructResolver(+TLambda{});
	}

	template <typename TLambda>
	inline TArray<UE::MTF::FStructResolver> MakeArgResolversFor()
	{
		return DeduceArgStructResolvers(+TLambda{});
	}

	template <auto FnPtr, typename TResult, typename... TArgs>
	void TrampolineFnPtrImpl(UWorld* World, const TArray<uint8>& ArgBytes, TArray<uint8>& OutReplyBytes, FString& OutError)
	{
		// First-dispatch USTRUCT walk; cached so the worker doesn't re-pay per call.
		static const FString CachedValidationError = []() -> FString
		{
			FString Error;
			const bool bArgsSafe = (UE::MTF::Private::ValidateOneArgStructFields<TArgs>(TEXT("Token"), Error) && ...);

			if constexpr (!std::is_void_v<TResult>)
			{
				if (bArgsSafe)
				{
					UE::MTF::Private::ValidateOneArgStructFields<TResult>(TEXT("Token"), Error);
				}
			}

			return Error;
		}();

		if (!CachedValidationError.IsEmpty())
		{
			OutError = CachedValidationError;
			return;
		}

		TTuple<std::decay_t<TArgs>...> Args;
		if (!UnmarshalArgsTuple(ArgBytes, Args, OutError))
		{
			return;
		}

		// Compile-time branch on return type: C++ has no void variable, so void and non-void paths split here.
		if constexpr (std::is_void_v<TResult>)
		{
			Args.ApplyAfter([World](auto&... Unpacked) { FnPtr(World, Unpacked...); });
		}
		else
		{
			TResult Result = Args.ApplyAfter([World](auto&... Unpacked) { return FnPtr(World, Unpacked...); });

			if (!MarshalValue(OutReplyBytes, Result, OutError))
			{
				return;
			}
		}
	}

	template <auto FnPtr, typename TResult, typename... TArgs>
	constexpr UE::MTF::FOpTrampolineFn DeduceTrampolineFnPtr(TResult (*)(UWorld*, TArgs...))
	{
		return &TrampolineFnPtrImpl<FnPtr, TResult, TArgs...>;
	}

	template <auto FnPtr>
	constexpr UE::MTF::FOpTrampolineFn MakeTrampolineForFnPtr()
	{
		return DeduceTrampolineFnPtr<FnPtr>(FnPtr);
	}

	template <auto FnPtr>
	constexpr UE::MTF::FStructResolver MakeReturnResolverForFnPtr()
	{
		return DeduceReturnStructResolver(FnPtr);
	}

	template <auto FnPtr>
	inline TArray<UE::MTF::FStructResolver> MakeArgResolversForFnPtr()
	{
		return DeduceArgStructResolvers(FnPtr);
	}
}
