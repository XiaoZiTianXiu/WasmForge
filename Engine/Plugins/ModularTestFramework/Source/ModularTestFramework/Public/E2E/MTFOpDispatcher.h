// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Map.h"
#include "Hash/Fnv.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/NameTypes.h"

#include <type_traits>

#include "E2E/MTFOpTrampoline.h"
#include "E2E/MTFWireSafety.h"

class UWorld;

// =============================================================================
// MTF op authoring paths - pick one
//
// Three paths coexist. All land in the same op registry (UE::MTF::GetOpRegistry) and dispatch through the same wire layer in MultiProcess.
// The choice is about call-site shape and which languages can invoke the op.
//
// 1. Inline closure (MTF_OP(TEXT("Name")) + RunInline / RunInlineAsync).
//    Captureless lambda, name-hashed (module + file + name); anonymous to BP / Verse / Python.
//    Use when the call site is the only invocation point. The name need only be unique within its .cpp.
//
//        Server->RunInline(MTF_OP(TEXT("CountActors")), [](UWorld* World) { return ...; });
//
// 2. Named free-function (DefineServerOp / DefineClientOp + Token + Invoke).
//    Explicit global name. Invokable from BP / Verse / Python via InvokeServerOpByName; typed at C++ call sites via the token.
//    Use when invoked from multiple places, or when cross-language entry is required without a UCLASS-shaped API.
//
//        static const auto kSpawn = MTF::DefineServerOp<&Fn>(TEXT("My.Spawn"));
//        Server->Invoke(kSpawn, Class, Xf);
//
// 3. UCLASS handler method (MTF_DEFINE_SERVER_OPERATION / _CLIENT_OPERATION).
//    UFUNCTION-shaped methods on a UMTFServerOpHandler / UMTFClientOpHandler subclass; full BP / Verse / Python first-class.
//    Use when grouping related ops on a domain handler, or subclassing a base handler to override behavior.
//    See MTFOpMacros.h for the detailed walkthrough.
//
//        Server->GetOps<UMyOps>()->Spawn(Class, Xf);
//
// Coverage matrix:
//
//   Path        C++ call-site         BP / Verse / Python entry      Notes
//   ----        -------------         -------------------------      -----
//   1 (MTF_OP)  RunInline lambda      No (anonymous)                 Closure-style
//   2 (Token)   Invoke(Token)         InvokeServerOpByName(Name)     Cross-language
//   3 (macro)   GetOps<T>()->M(...)   Ordinary UFUNCTION call        UCLASS-shaped
//
// Wire-safety is enforced at compile time on all three via TIsMTFWireSafeDecayed (see MTFWireSafety.h).
// Nested USTRUCT fields are not recursively checked and fail at the worker handshake.
// All three are game-thread on both controller and worker.
// Reply unmarshal runs on the game thread because UObject lookups via FObjectAndNameAsStringProxyArchive aren't bus-thread safe.
// =============================================================================

// "Op" / "Operation" - a cross-process function call with argument marshaling.
// Not named "RPC" because UE already uses that for UFUNCTION replication and MessagingRpc.
namespace UE::MTF
{
	enum class EOpSide : uint8 { Server, Client };

	struct FOpHandler
	{
		void* DispatchFn = nullptr;
		FOpTrampolineFn TrampolineFn = nullptr;
		FName DebugName;

		// Lazy resolvers; nullptr means non-USTRUCT slot or legacy-registered op (skipped).
		FStructResolver GetReturnStruct = nullptr;
		TArray<FStructResolver> GetArgStructs;
	};

	MODULARTESTFRAMEWORK_API TMap<uint64, FOpHandler>& GetOpRegistry(EOpSide Side);

	inline TMap<uint64, FOpHandler>& GetServerOpRegistry()
	{
		return GetOpRegistry(EOpSide::Server);
	}

	inline TMap<uint64, FOpHandler>& GetClientOpRegistry()
	{
		return GetOpRegistry(EOpSide::Client);
	}

	// Hash the FName's string form so the value is stable across processes (FName indices are not).
	MODULARTESTFRAMEWORK_API uint64 HashOpName(FName Name);

	namespace Private
	{
		constexpr const char* StripPathToBasename(const char* Path)
		{
			const char* Last = Path;
			for (const char* Ch = Path; *Ch; ++Ch)
			{
				if (*Ch == '/' || *Ch == '\\')
				{
					Last = Ch + 1;
				}
			}
			return Last;
		}

		constexpr char ToLowerAscii(char Char)
		{
			return (Char >= 'A' && Char <= 'Z') ? static_cast<char>(Char + ('a' - 'A')) : Char;
		}
	}

	// Auto-scoped op identity = lowercase(module | basename(file) | name), mixed by the engine
	// UE::HashStringFNV1a64 (single source of truth). The name arrives as TEXT and is narrowed to ASCII
	// bytes here, so the value is identical across compilers, platforms, and TCHAR width.
	template <int32 NMod, int32 NFile, int32 NName>
	consteval uint64 HashName(const char (&Module)[NMod], const char (&File)[NFile], const TCHAR (&Name)[NName])
	{
		static_assert(NName > 1, "MTF op name must be non-empty");

		const char* const Basename = Private::StripPathToBasename(File);

		char Buf[NMod + NFile + NName] = {};
		int32 Len = 0;

		for (int32 Index = 0; Index < NMod - 1; ++Index)
		{
			Buf[Len++] = Private::ToLowerAscii(Module[Index]);
		}

		Buf[Len++] = '|';

		for (const char* Ch = Basename; *Ch != '\0'; ++Ch)
		{
			Buf[Len++] = Private::ToLowerAscii(*Ch);
		}

		Buf[Len++] = '|';

		for (int32 Index = 0; Index < NName - 1; ++Index)
		{
			Buf[Len++] = Private::ToLowerAscii(static_cast<char>(Name[Index]));
		}

		return UE::HashStringFNV1a64(FAnsiStringView(Buf, Len));
	}

	// Loud guard: the op name must be a string literal wrapped in TEXT() - not a variable or a bare narrow literal.
	template <int32 NMod, int32 NFile, typename TName>
	consteval uint64 HashName(const char (&)[NMod], const char (&)[NFile], const TName&)
	{
		static_assert(sizeof(TName) == 0, "MTF op name must be a string literal wrapped in TEXT(), e.g. MTF_OP(TEXT(\"Name\")).");
		return 0;
	}

	MODULARTESTFRAMEWORK_API void RegisterOp(EOpSide Side, uint64 Hash, FOpHandler Handler);

	inline void RegisterServerOp(uint64 Hash, FOpHandler Handler)
	{
		RegisterOp(EOpSide::Server, Hash, MoveTemp(Handler));
	}

	inline void RegisterClientOp(uint64 Hash, FOpHandler Handler)
	{
		RegisterOp(EOpSide::Client, Hash, MoveTemp(Handler));
	}
}

namespace UE::MTF
{
	// Structural class-type NTTP per C++20 [temp.param]/7. Lets MTF_OP push the op name
	// through TMTFOpSite into TAutoRegisteredServerOp, where it becomes Handler.DebugName so
	// duplicate-registration diagnostics name the colliding ops.
	template <std::size_t N>
	struct TFixedString
	{
		char Data[N];

		template <typename TChar>
		constexpr TFixedString(const TChar (&InStr)[N])
		{
			for (std::size_t Index = 0; Index < N; ++Index)
			{
				Data[Index] = static_cast<char>(InStr[Index]);
			}
		}
	};
}

// NTTP carrier so the call-site hash + op name survive as a constant expression through RunInline.
template <uint64 InHash, auto InDebugSource = UE::MTF::TFixedString("")>
struct TMTFOpSite
{
	static constexpr uint64 Hash = InHash;
	static constexpr auto DebugSource = InDebugSource;
};

// Function-like: the author supplies a file-local TEXT name. UE_MODULE_NAME + basename(__FILE__) are folded
// into the hash so the name need only be unique within its .cpp; the name is also the DebugName and label.
#define MTF_OP(Name) TMTFOpSite< UE::MTF::HashName(UE_MODULE_NAME, __FILE__, Name), UE::MTF::TFixedString(Name) >{}

template <UE::MTF::EOpSide Side, typename TResult, typename... TArgs>
struct TMTFOpToken
{
	using FResult = TResult;
	using FFnPtr = TResult(*)(UWorld*, TArgs...);

	uint64 Hash;
};

template <typename TResult, typename... TArgs>
using TServerOpToken = TMTFOpToken<UE::MTF::EOpSide::Server, TResult, TArgs...>;

template <typename TResult, typename... TArgs>
using TClientOpToken = TMTFOpToken<UE::MTF::EOpSide::Client, TResult, TArgs...>;

namespace UE::MTF::Private
{
	template <EOpSide Side, typename TFn>
	struct TMTFTokenFor;

	template <EOpSide Side, typename TResult, typename... TArgs>
	struct TMTFTokenFor<Side, TResult(*)(UWorld*, TArgs...)>
	{
		using Type = TMTFOpToken<Side, TResult, TArgs...>;
	};

	template <typename TFn>
	using TServerTokenFor = TMTFTokenFor<EOpSide::Server, TFn>;

	template <typename TFn>
	using TClientTokenFor = TMTFTokenFor<EOpSide::Client, TFn>;

	// Pattern-matches a token's fn-ptr signature to apply the same arg conversion the InProcess direct-call path does implicitly, so wire-side marshal writes the bytes matching the token's declared TArgs.
	template <typename TFn>
	struct TTokenMarshaler;

	template <typename TResult, typename... TArgs>
	struct TTokenMarshaler<TResult(*)(UWorld*, TArgs...)>
	{
		template <typename... TCallArgs>
		static void Marshal(TArray<uint8>& OutBytes, TCallArgs&&... CallArgs)
		{
			static_assert(sizeof...(TCallArgs) == sizeof...(TArgs),
				"MTF Invoke arg count must match token signature");

			MarshalArgs(OutBytes, static_cast<TArgs>(Forward<TCallArgs>(CallArgs))...);
		}
	};

	// Token-form analog of TLambdaParamWireSafetyCheck: pattern-matches a fn-ptr type to enforce wire-safety + default-constructible return at DefineServerOp / DefineClientOp registration time.
	template <typename TFn>
	struct TFnPtrSignatureCheck;

	template <typename TResult, typename... TArgs>
	struct TFnPtrSignatureCheck<TResult(*)(UWorld*, TArgs...)>
	{
		static_assert((UE::MTF::TIsMTFWireSafeDecayed<TArgs>::Value && ...),
			"MTF token op parameter type is not wire-safe; see MTFWireSafety.h");
		static_assert(std::is_void_v<TResult> || UE::MTF::TIsMTFWireSafeDecayed<TResult>::Value,
			"MTF token op return type is not wire-safe; see MTFWireSafety.h");
		static_assert(std::is_void_v<TResult> || std::is_default_constructible_v<TResult>,
			"MTF token op return type must be default-constructible (or void)");

		static constexpr bool Value = true;
	};
}

namespace MTF
{
	// Token names share a global hash registry (FName-hash, no module prefix); duplicate names across modules collide at static-init checkf. Prefix with a module/feature scope (e.g., "MyPlugin.MyOp").
	template <UE::MTF::EOpSide Side, auto LambdaPtr>
	auto DefineOp(const TCHAR* Name)
	{
		static_assert(sizeof(decltype(LambdaPtr)) == sizeof(void*),
			"Function pointer doesn't fit in void*; reinterpret_cast round-trip unsafe on this platform");
		static_assert(UE::MTF::Private::TFnPtrSignatureCheck<decltype(LambdaPtr)>::Value);

		using TToken = typename UE::MTF::Private::TMTFTokenFor<Side, decltype(LambdaPtr)>::Type;
		const uint64 Hash = UE::MTF::HashOpName(FName(Name));

		UE::MTF::FOpHandler Handler;
		Handler.DispatchFn = reinterpret_cast<void*>(LambdaPtr);
		Handler.TrampolineFn = UE::MTF::Private::MakeTrampolineForFnPtr<LambdaPtr>();
		Handler.DebugName = FName(Name);
		Handler.GetReturnStruct = UE::MTF::Private::MakeReturnResolverForFnPtr<LambdaPtr>();
		Handler.GetArgStructs = UE::MTF::Private::MakeArgResolversForFnPtr<LambdaPtr>();
		UE::MTF::RegisterOp(Side, Hash, MoveTemp(Handler));

		return TToken{ Hash };
	}

	template <auto LambdaPtr>
	auto DefineServerOp(const TCHAR* Name)
	{
		return DefineOp<UE::MTF::EOpSide::Server, LambdaPtr>(Name);
	}

	template <auto LambdaPtr>
	auto DefineClientOp(const TCHAR* Name)
	{
		return DefineOp<UE::MTF::EOpSide::Client, LambdaPtr>(Name);
	}
}

// TLambda is a type, not a value, so we don't violate Clang's "function parameter is not a constant
// expression" rule when call sites instantiate via `<OpHash, std::decay_t<TLambda>>`. The fn-ptr is
// computed at runtime inside the static-init body via default-constructed Lambda + unary plus,
// which is well-formed for captureless lambdas in C++20 (P0624).
template <UE::MTF::EOpSide Side, uint64 OpHash, typename TLambda, auto DebugSource = UE::MTF::TFixedString("")>
struct TAutoRegisteredOp
{
	static_assert(std::is_empty_v<TLambda>,
		"MTF auto-registered op requires a captureless (empty) lambda type");
	static_assert(std::is_default_constructible_v<TLambda>,
		"MTF auto-registered op requires a default-constructible captureless lambda (C++20 P0624)");
	static_assert(sizeof(decltype(+TLambda{})) == sizeof(void*),
		"Function pointer doesn't fit in void*; reinterpret_cast round-trip unsafe on this platform");

	inline static const bool bRegistered = []()
	{
		TLambda Lambda{};

		UE::MTF::FOpHandler Handler;
		Handler.DispatchFn = reinterpret_cast<void*>(+Lambda);
		Handler.TrampolineFn = UE::MTF::Private::MakeTrampolineFor<TLambda>();
		Handler.GetReturnStruct = UE::MTF::Private::MakeReturnResolverFor<TLambda>();
		Handler.GetArgStructs = UE::MTF::Private::MakeArgResolversFor<TLambda>();

		if constexpr (sizeof(DebugSource.Data) > 1)
		{
			Handler.DebugName = FName(ANSI_TO_TCHAR(DebugSource.Data));
		}
		else
		{
			Handler.DebugName = FName(*FString::Printf(TEXT("AutoOp_%llu"), OpHash));
		}

		UE::MTF::RegisterOp(Side, OpHash, MoveTemp(Handler));
		return true;
	}();
};

template <uint64 OpHash, typename TLambda, auto DebugSource = UE::MTF::TFixedString("")>
using TAutoRegisteredServerOp = TAutoRegisteredOp<UE::MTF::EOpSide::Server, OpHash, TLambda, DebugSource>;

template <uint64 OpHash, typename TLambda, auto DebugSource = UE::MTF::TFixedString("")>
using TAutoRegisteredClientOp = TAutoRegisteredOp<UE::MTF::EOpSide::Client, OpHash, TLambda, DebugSource>;
