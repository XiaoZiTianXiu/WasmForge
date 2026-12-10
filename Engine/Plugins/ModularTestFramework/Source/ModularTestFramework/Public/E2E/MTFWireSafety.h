// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Concepts/DerivedFrom.h"
#include "CoreMinimal.h"
#include "Templates/Decay.h"
#include "Templates/SubclassOf.h"
#include "Templates/UnrealTypeTraits.h"
#include "UObject/ObjectPtr.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/WeakObjectPtr.h"

class UScriptStruct;
class UWorld;

// Compile-time check: does a type round-trip cleanly across op dispatch? Applied via
// static_assert inside the MTF_*_OP_N macros. Permissive by default - a type is safe
// unless a specialization below explicitly rejects it.
//
// Only covers the TOP-LEVEL op arg/return type. Nested fields inside a USTRUCT aren't
// reached by this trait; the worker's handshake-time recursive check catches those.

namespace UE::MTF
{
	template <typename T>
	struct TIsMTFWireSafeDecayed;

	template <typename T>
	struct TIsMTFWireSafe
	{
		static constexpr bool Value = true;
	};

	// Raw UObject-derived pointers: pointer identity doesn't cross process boundaries.
	template <UE::CDerivedFrom<UObject> T>
	struct TIsMTFWireSafe<T*>
	{
		static constexpr bool Value = false;
	};

	template <typename T>
	struct TIsMTFWireSafe<TWeakObjectPtr<T>>
	{
		static constexpr bool Value = false;
	};

	template <typename T>
	struct TIsMTFWireSafe<TObjectPtr<T>>
	{
		static constexpr bool Value = false;
	};

	// Container recursion routes through Decayed so cv-qualified inner types still hit the
	// rejection specializations (TArray<const TWeakObjectPtr<T>> stays rejected).
	template <typename T>
	struct TIsMTFWireSafe<TArray<T>>
	{
		static constexpr bool Value = TIsMTFWireSafeDecayed<T>::Value;
	};

	template <typename K, typename V>
	struct TIsMTFWireSafe<TMap<K, V>>
	{
		static constexpr bool Value = TIsMTFWireSafeDecayed<K>::Value && TIsMTFWireSafeDecayed<V>::Value;
	};

	template <typename T>
	struct TIsMTFWireSafe<TSet<T>>
	{
		static constexpr bool Value = TIsMTFWireSafeDecayed<T>::Value;
	};

	// Positive-list the types recommended by MTF_OP_ASSERT_WIRE_SAFE's error text.
	template <typename T>
	struct TIsMTFWireSafe<TSubclassOf<T>>
	{
		static constexpr bool Value = true;
	};

	template <>
	struct TIsMTFWireSafe<FSoftObjectPath>
	{
		static constexpr bool Value = true;
	};

	template <>
	struct TIsMTFWireSafe<FSoftClassPath>
	{
		static constexpr bool Value = true;
	};

	// Strip cv/ref so `const FString&` / `int32 const` hit the rejection specializations.
	template <typename T>
	struct TIsMTFWireSafeDecayed
	{
		static constexpr bool Value = TIsMTFWireSafe<typename TDecay<T>::Type>::Value;
	};

	static_assert(TIsMTFWireSafe<int32>::Value,                                     "int32 must be wire-safe");
	static_assert(TIsMTFWireSafe<FString>::Value,                                   "FString must be wire-safe");
	static_assert(TIsMTFWireSafe<FName>::Value,                                     "FName must be wire-safe");
	static_assert(TIsMTFWireSafe<TSubclassOf<UObject>>::Value,                      "TSubclassOf<UObject> must be wire-safe");
	static_assert(TIsMTFWireSafe<FSoftObjectPath>::Value,                           "FSoftObjectPath must be wire-safe");
	static_assert(!TIsMTFWireSafe<UObject*>::Value,                                 "Raw UObject* must be rejected");
	static_assert(!TIsMTFWireSafe<TWeakObjectPtr<UObject>>::Value,                  "TWeakObjectPtr<UObject> must be rejected");
	static_assert(!TIsMTFWireSafe<TObjectPtr<UObject>>::Value,                      "TObjectPtr<UObject> must be rejected");
	static_assert(!TIsMTFWireSafe<TArray<TWeakObjectPtr<UObject>>>::Value,          "TArray<TWeakObjectPtr> must be rejected");
	static_assert(!TIsMTFWireSafe<TArray<const TWeakObjectPtr<UObject>>>::Value,    "Rejection must survive cv-qualified inner types");
	static_assert(!TIsMTFWireSafe<TMap<FName, TWeakObjectPtr<UObject>>>::Value,     "TMap value-side recursion must reject wire-unsafe values");
	static_assert(!TIsMTFWireSafe<TSet<TWeakObjectPtr<UObject>>>::Value,            "TSet element recursion must reject wire-unsafe elements");

	// Pattern-matches &TLambda::operator() to extract the deduced parameter pack and applies
	// TIsMTFWireSafeDecayed to each. Catches Server->RunInline(MTF_OP(TEXT("Name")), [](UWorld*, UObject* Raw){...})
	// where the lambda body holds a wire-unsafe param the call-site TCallArgs check can't see.
	namespace Private
	{
		template <typename TLambda>
		struct TLambdaParamWireSafetyCheck
		{
			template <typename TResult, typename... TArgs>
			static constexpr bool Check(TResult (TLambda::*)(UWorld*, TArgs...) const)
			{
				return (UE::MTF::TIsMTFWireSafeDecayed<TArgs>::Value && ...);
			}

			template <typename TResult, typename... TArgs>
			static constexpr bool Check(TResult (TLambda::*)(UWorld*, TArgs...))
			{
				return (UE::MTF::TIsMTFWireSafeDecayed<TArgs>::Value && ...);
			}

			// Lambdas missing UWorld* first arg fall through to the variadic and the static_assert
			// reports "lambda parameter is not wire-safe" instead of an unresolved-overload error.
			static constexpr bool Check(...) { return false; }

			static constexpr bool Value = Check(&TLambda::operator());
		};
	}

	static_assert(Private::TLambdaParamWireSafetyCheck<decltype([](UWorld*, int32) {})>::Value,
		"wire-safe lambda parameter (int32) must pass");
	static_assert(!Private::TLambdaParamWireSafetyCheck<decltype([](UWorld*, UObject*) {})>::Value,
		"wire-unsafe lambda parameter (UObject*) must be rejected");
	static_assert(!Private::TLambdaParamWireSafetyCheck<decltype([](UWorld*, TObjectPtr<UObject>) {})>::Value,
		"wire-unsafe lambda parameter (TObjectPtr<UObject>) must be rejected");
	static_assert(!Private::TLambdaParamWireSafetyCheck<decltype([](UWorld*, TWeakObjectPtr<UObject>) {})>::Value,
		"wire-unsafe lambda parameter (TWeakObjectPtr<UObject>) must be rejected");
	static_assert(!Private::TLambdaParamWireSafetyCheck<decltype([](UWorld*, TArray<TWeakObjectPtr<UObject>>) {})>::Value,
		"wire-unsafe lambda parameter (TArray<TWeakObjectPtr<UObject>>) must be rejected");
	static_assert(!Private::TLambdaParamWireSafetyCheck<decltype([](int32) {})>::Value,
		"lambda missing UWorld* first arg must be rejected via the variadic fallback");

	// Runtime field-graph walker. Closes the gap left by the compile-time top-level wire-safety
	// trait: USTRUCT fields aren't reached at compile time, so a nested raw UObject*, TObjectPtr,
	// TWeakObjectPtr, TLazyObjectPtr or TScriptInterface slips through. Returns false on the first
	// wire-unsafe field; OutFailPath names the dotted field path.
	MODULARTESTFRAMEWORK_API bool ValidateStructFieldsWireSafe(const UScriptStruct* Struct, FString& OutFailPath);

	MODULARTESTFRAMEWORK_API bool ValidateUFunctionWireSafety(UFunction* Function, FString& OutError);

	namespace Private
	{
		template <typename T, typename = void>
		struct THasStaticStruct
		{
			static constexpr bool Value = false;
		};

		template <typename T>
		struct THasStaticStruct<T, std::void_t<decltype(T::StaticStruct())>>
		{
			static constexpr bool Value = true;
		};

		// Indirected through a helper template so MSVC doesn't try to resolve
		// TStruct::StaticStruct() for primitives when the if-constexpr condition is false.
		template <typename TStruct>
		inline UScriptStruct* GetStaticStructAtRegistration()
		{
			return TStruct::StaticStruct();
		}

		// Called once per (TArg + TResult) on first wire-trampoline invocation. Skips primitives /
		// FString / FName / TSubclassOf via the SFINAE gate; walks USTRUCT fields recursively for
		// types that expose StaticStruct(). Runs at first dispatch (not static-init) because
		// StaticStruct's package isn't registered until after engine init.
		template <typename T>
		inline bool ValidateOneArgStructFields(const TCHAR* ContextName, FString& OutError)
		{
			if constexpr (THasStaticStruct<std::decay_t<T>>::Value)
			{
				FString FailPath;
				if (!UE::MTF::ValidateStructFieldsWireSafe(GetStaticStructAtRegistration<std::decay_t<T>>(), FailPath))
				{
					OutError = FString::Printf(TEXT("MTF op '%s' has wire-unsafe USTRUCT field: %s"), ContextName, *FailPath);
					return false;
				}
			}
			return true;
		}
	}
}

#define MTF_OP_ASSERT_WIRE_SAFE(T, OpName) \
	static_assert(UE::MTF::TIsMTFWireSafeDecayed<T>::Value, \
		"MTF op '" #OpName "': type '" #T "' is not wire-safe for MultiProcess. " \
		"Raw UObject*, TWeakObjectPtr<T>, and TObjectPtr<T> don't cross process " \
		"boundaries. Use FActorHandle for actor refs, FSoftObjectPath / FSoftClassPath " \
		"for asset refs, TSubclassOf<T> for class refs, or wrap in a USTRUCT with " \
		"wire-safe members.");

#if !defined(UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_6_0) || UE_ENABLE_INCLUDE_ORDER_DEPRECATED_IN_6_0 // 5.x has no 6.0 include-order switch
#include "Templates/EnableIf.h"
#endif
