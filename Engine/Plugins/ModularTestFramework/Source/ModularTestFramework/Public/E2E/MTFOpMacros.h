// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "HAL/PreprocessorHelpers.h"
#include "Templates/Decay.h"
#include "Templates/UnrealTypeTraits.h"
#include "UObject/Class.h"
#include "UObject/NameTypes.h"
#include "UObject/UnrealType.h"

#include "E2E/MTFWireSafety.h"

#include <type_traits>

class UMTFServerOpHandler;
class UMTFClientOpHandler;

// =============================================================================
// MTF op authoring API
//
// Test authors write a custom op handler in two places: a UFUNCTION declaration
// plus a private _Impl declaration in the UCLASS body, and the _Impl definition
// in the cpp. The macro emits the stub that dispatches locally (InProcess / worker)
// or over the wire (MultiProcess controller). Same source, same test calling
// convention, both backends.
//
// Shape matches UE's own UFUNCTION(Server, Reliable) + Name_Implementation split -
// same idea, different transport (MessageBus instead of UActorChannel).
//
// Example - custom server op handler:
//
//   // MyOps.h
//   UCLASS()
//   class UMySGOps : public UMTFServerOpHandler
//   {
//       GENERATED_BODY()
//   public:
//       // UHT-visible stub declaration. The macro in the cpp emits the body.
//       UFUNCTION(BlueprintCallable, Category = "SG|Ops")
//       int32 SpawnEntity(EEntityLevelKind Kind);
//
//   private:
//       // Author writes the _Impl body in the cpp. NOT a UFUNCTION - the stub
//       // calls it directly, not through ProcessEvent. Same signature as the stub.
//       int32 SpawnEntity_Impl(EEntityLevelKind Kind);
//   };
//
//   // MyOps.cpp
//   MTF_DEFINE_SERVER_OPERATION(UMySGOps, int32, SpawnEntity, EEntityLevelKind, Kind)
//
//   int32 UMySGOps::SpawnEntity_Impl(EEntityLevelKind Kind)
//   {
//       UWorld* W = GetHandlerWorld();
//       // real work; runs on the world-owning process, identical on both backends
//       return /* entity id */;
//   }
//
// Test call-site (unchanged across backends):
//   Server->GetOps<UMySGOps>()->SpawnEntity(EEntityLevelKind::Persistent);
//
// Built-in ops (SpawnActor, SetCVar, FindActorsOfClass, ActorExists, etc.) live
// in UMTFBuiltInServerOps / UMTFBuiltInClientOps. Reach them the same way:
//   Server->GetOps<UMTFBuiltInServerOps>()->SpawnActor(Class, Transform);
//
// Arity: 0..3 args supported. For 4+ args, bundle into a USTRUCT and pass it as one arg:
//
//   USTRUCT()
//   struct FSpawnNPCArgs
//   {
//       GENERATED_BODY()
//       UPROPERTY() TSubclassOf<APawn> Class;
//       UPROPERTY() FTransform Xf;
//       UPROPERTY() int32 Team = 0;
//       UPROPERTY() FName Tag;
//   };
//   UFUNCTION() FActorHandle SpawnNPC(const FSpawnNPCArgs& Args);
//   ...
//   MTF_DEFINE_SERVER_OPERATION(UMyOps, FActorHandle, SpawnNPC, const FSpawnNPCArgs&, Args)
//
// Arg name convention: the macro argument name (e.g. `Kind`) must match the
// UFUNCTION parameter name exactly - the stub uses it as a key into the UFunction's
// property table (FProperty::FindPropertyByName).
//
// Wire-safety: op argument and return types must cross process boundaries cleanly.
// The macros static_assert each TOP-LEVEL type via TIsMTFWireSafe (see MTFWireSafety.h).
// Raw UObject* / TWeakObjectPtr<T> / TObjectPtr<T> are rejected at compile time;
// use FActorHandle for actor refs, FSoftObjectPath / FSoftClassPath for asset refs,
// TSubclassOf<T> for class refs, or wrap in a USTRUCT with wire-safe members.
// Nested USTRUCT fields are NOT recursively checked at compile time - a raw UObject*
// embedded inside a wrapper struct compiles and fails only at worker handshake time
// (by design).
//
// Dispatch helpers (DispatchServerOpRemote / DispatchClientOpRemote) live in
// MTFOpMacros.cpp alongside the MultiProcess wire layer. On the InProcess backend
// IsProxyMode() is always false, so the stubs never reach those helpers; the link
// dependency only matters when the MultiProcess wire layer is built.
// =============================================================================

namespace UE::MTF
{
	// Name+address pair for a single input arg. The dispatcher looks up the UFunction
	// property by Name and copies from Value into the alloca'd parm frame via
	// FProperty::CopyCompleteValue - no hand-written Parms struct, no layout dependency
	// on UHT (matches UE's dispatch paths in ScriptCore / PropertyValueFactory / etc.).
	struct FMTFOpArg
	{
		FName Name;
		const void* Value;
	};

	// Controller-side wire dispatch. Allocates a parm frame sized to Fn->ParmsSize with
	// Fn->MinAlignment, copies each Arg into its named property slot, marshals, ships,
	// unmarshals the return value, and copies it into ReturnValueOut (if non-null).
	// Wire ClassPath is derived from Handler->GetClass()->GetPathName() so abstract-base
	// op handlers dispatch to their concrete subclass on the worker.
	MODULARTESTFRAMEWORK_API bool DispatchServerOpRemote(
		UMTFServerOpHandler* Handler,
		FName FunctionName,
		const FMTFOpArg* Args,
		int32 ArgCount,
		void* ReturnValueOut);

	MODULARTESTFRAMEWORK_API bool DispatchClientOpRemote(
		UMTFClientOpHandler* Handler,
		FName FunctionName,
		const FMTFOpArg* Args,
		int32 ArgCount,
		void* ReturnValueOut);

	// Worker-side op execution. Allocates a parm frame, unmarshals inputs, ProcessEvents the
	// handler (which lands in the stub with bProxyMode=false, forwarding to _Impl), serializes
	// the return value into OutReplyBytes, destructs the parm frame.
	MODULARTESTFRAMEWORK_API bool ExecuteOpOnWorker(
		UObject* Handler,
		FName FunctionName,
		const TArray<uint8>& ArgBytes,
		TArray<uint8>& OutReplyBytes,
		FString& OutError);
}

// TDecay strips cv/ref so authors can pass `const FString&` through the macro.
#define MTF_OP_PARMS_FIELD_TYPE(T) typename TDecay<T>::Type

// Compile-time sanity checks shared across all MTF_DEFINE_*_OPERATION macros.
#define MTF_OP_ASSERT_SERVER_BASE(ClassName, OpName) \
	static_assert(std::is_base_of_v<UMTFServerOpHandler, ClassName>, \
		"MTF_DEFINE_SERVER_OPERATION for '" #OpName "': class '" #ClassName "' is not derived from " \
		"UMTFServerOpHandler. Use MTF_DEFINE_CLIENT_OPERATION for client-side handlers.");

#define MTF_OP_ASSERT_CLIENT_BASE(ClassName, OpName) \
	static_assert(std::is_base_of_v<UMTFClientOpHandler, ClassName>, \
		"MTF_DEFINE_CLIENT_OPERATION for '" #OpName "': class '" #ClassName "' is not derived from " \
		"UMTFClientOpHandler. Use MTF_DEFINE_SERVER_OPERATION for server-side handlers.");

// Return by value; a reference return would dangle when bound to the stub's local.
#define MTF_OP_ASSERT_RETURN_BY_VALUE(Ret, OpName) \
	static_assert(!std::is_reference_v<Ret>, \
		"MTF op '" #OpName "': return type must be by-value. `" #Ret "` is a reference, which " \
		"would dangle in the macro-emitted stub. Return by value instead.");

// Return type must be default-constructible; the stub value-initializes before dispatch.
#define MTF_OP_ASSERT_DEFAULT_CONSTRUCTIBLE(Ret, OpName) \
	static_assert(std::is_default_constructible_v<typename TDecay<Ret>::Type>, \
		"MTF op '" #OpName "': return type `" #Ret "` must be default-constructible. " \
		"Add a public default ctor, or wrap the type in a TOptional<T>.");

#define MTF_OP_RET_ASSERTS(Ret, OpName) \
	MTF_OP_ASSERT_WIRE_SAFE(Ret, OpName) \
	MTF_OP_ASSERT_RETURN_BY_VALUE(Ret, OpName) \
	MTF_OP_ASSERT_DEFAULT_CONSTRUCTIBLE(Ret, OpName)

// Author-facing API: dispatches by counting total macro args via UE_APPEND_VA_ARG_COUNT.
// ClassName + Ret + Name = 3 args (arity 0); each (T, N) pair adds 2. VOID variants drop Ret,
// so ClassName + Name = 2 args, +2 per (T, N) pair. The function-body impls live below in the
// per-arity MTF_PRIVATE_DEFINE_*_BY_COUNT_N macros.
#define MTF_DEFINE_SERVER_OPERATION(...) UE_APPEND_VA_ARG_COUNT(MTF_PRIVATE_DEFINE_SERVER_OPERATION_BY_COUNT_, __VA_ARGS__)(__VA_ARGS__)
#define MTF_DEFINE_SERVER_OPERATION_VOID(...) UE_APPEND_VA_ARG_COUNT(MTF_PRIVATE_DEFINE_SERVER_OPERATION_VOID_BY_COUNT_, __VA_ARGS__)(__VA_ARGS__)
#define MTF_DEFINE_CLIENT_OPERATION(...) UE_APPEND_VA_ARG_COUNT(MTF_PRIVATE_DEFINE_CLIENT_OPERATION_BY_COUNT_, __VA_ARGS__)(__VA_ARGS__)
#define MTF_DEFINE_CLIENT_OPERATION_VOID(...) UE_APPEND_VA_ARG_COUNT(MTF_PRIVATE_DEFINE_CLIENT_OPERATION_VOID_BY_COUNT_, __VA_ARGS__)(__VA_ARGS__)

// Two implementations per dispatcher: one for WITH_AUTOMATION_WORKER (calls _Impl locally or marshals
// over the wire in proxy mode), and a stub variant that returns a default-constructed value without
// calling _Impl. The stub lets test authors put MTF_DEFINE_*_OPERATION outside any #if and gate only
// the _Impl bodies under WITH_AUTOMATION_WORKER, eliminating per-file stub walls.
#if WITH_AUTOMATION_WORKER

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_BY_COUNT_3(ClassName, Ret, Name) \
	Ret ClassName::Name() \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		if (!IsProxyMode()) { return Name##_Impl(); } \
		MTF_OP_PARMS_FIELD_TYPE(Ret) MTF_Ret__{}; \
		UE::MTF::DispatchServerOpRemote(this, FName(TEXT(#Name)), nullptr, 0, &MTF_Ret__); \
		return MTF_Ret__; \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_BY_COUNT_5(ClassName, Ret, Name, T1, N1) \
	Ret ClassName::Name(T1 N1) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		if (!IsProxyMode()) { return Name##_Impl(N1); } \
		MTF_OP_PARMS_FIELD_TYPE(Ret) MTF_Ret__{}; \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 } }; \
		UE::MTF::DispatchServerOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), &MTF_Ret__); \
		return MTF_Ret__; \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_BY_COUNT_7(ClassName, Ret, Name, T1, N1, T2, N2) \
	Ret ClassName::Name(T1 N1, T2 N2) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		if (!IsProxyMode()) { return Name##_Impl(N1, N2); } \
		MTF_OP_PARMS_FIELD_TYPE(Ret) MTF_Ret__{}; \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 }, { FName(TEXT(#N2)), &N2 } }; \
		UE::MTF::DispatchServerOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), &MTF_Ret__); \
		return MTF_Ret__; \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_BY_COUNT_9(ClassName, Ret, Name, T1, N1, T2, N2, T3, N3) \
	Ret ClassName::Name(T1 N1, T2 N2, T3 N3) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T3, Name) \
		if (!IsProxyMode()) { return Name##_Impl(N1, N2, N3); } \
		MTF_OP_PARMS_FIELD_TYPE(Ret) MTF_Ret__{}; \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 }, { FName(TEXT(#N2)), &N2 }, { FName(TEXT(#N3)), &N3 } }; \
		UE::MTF::DispatchServerOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), &MTF_Ret__); \
		return MTF_Ret__; \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_VOID_BY_COUNT_2(ClassName, Name) \
	void ClassName::Name() \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		if (!IsProxyMode()) { Name##_Impl(); return; } \
		UE::MTF::DispatchServerOpRemote(this, FName(TEXT(#Name)), nullptr, 0, nullptr); \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_VOID_BY_COUNT_4(ClassName, Name, T1, N1) \
	void ClassName::Name(T1 N1) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		if (!IsProxyMode()) { Name##_Impl(N1); return; } \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 } }; \
		UE::MTF::DispatchServerOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), nullptr); \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_VOID_BY_COUNT_6(ClassName, Name, T1, N1, T2, N2) \
	void ClassName::Name(T1 N1, T2 N2) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		if (!IsProxyMode()) { Name##_Impl(N1, N2); return; } \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 }, { FName(TEXT(#N2)), &N2 } }; \
		UE::MTF::DispatchServerOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), nullptr); \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_VOID_BY_COUNT_8(ClassName, Name, T1, N1, T2, N2, T3, N3) \
	void ClassName::Name(T1 N1, T2 N2, T3 N3) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T3, Name) \
		if (!IsProxyMode()) { Name##_Impl(N1, N2, N3); return; } \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 }, { FName(TEXT(#N2)), &N2 }, { FName(TEXT(#N3)), &N3 } }; \
		UE::MTF::DispatchServerOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), nullptr); \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_BY_COUNT_3(ClassName, Ret, Name) \
	Ret ClassName::Name() \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		if (!IsProxyMode()) { return Name##_Impl(); } \
		MTF_OP_PARMS_FIELD_TYPE(Ret) MTF_Ret__{}; \
		UE::MTF::DispatchClientOpRemote(this, FName(TEXT(#Name)), nullptr, 0, &MTF_Ret__); \
		return MTF_Ret__; \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_BY_COUNT_5(ClassName, Ret, Name, T1, N1) \
	Ret ClassName::Name(T1 N1) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		if (!IsProxyMode()) { return Name##_Impl(N1); } \
		MTF_OP_PARMS_FIELD_TYPE(Ret) MTF_Ret__{}; \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 } }; \
		UE::MTF::DispatchClientOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), &MTF_Ret__); \
		return MTF_Ret__; \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_BY_COUNT_7(ClassName, Ret, Name, T1, N1, T2, N2) \
	Ret ClassName::Name(T1 N1, T2 N2) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		if (!IsProxyMode()) { return Name##_Impl(N1, N2); } \
		MTF_OP_PARMS_FIELD_TYPE(Ret) MTF_Ret__{}; \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 }, { FName(TEXT(#N2)), &N2 } }; \
		UE::MTF::DispatchClientOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), &MTF_Ret__); \
		return MTF_Ret__; \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_BY_COUNT_9(ClassName, Ret, Name, T1, N1, T2, N2, T3, N3) \
	Ret ClassName::Name(T1 N1, T2 N2, T3 N3) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T3, Name) \
		if (!IsProxyMode()) { return Name##_Impl(N1, N2, N3); } \
		MTF_OP_PARMS_FIELD_TYPE(Ret) MTF_Ret__{}; \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 }, { FName(TEXT(#N2)), &N2 }, { FName(TEXT(#N3)), &N3 } }; \
		UE::MTF::DispatchClientOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), &MTF_Ret__); \
		return MTF_Ret__; \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_VOID_BY_COUNT_2(ClassName, Name) \
	void ClassName::Name() \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		if (!IsProxyMode()) { Name##_Impl(); return; } \
		UE::MTF::DispatchClientOpRemote(this, FName(TEXT(#Name)), nullptr, 0, nullptr); \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_VOID_BY_COUNT_4(ClassName, Name, T1, N1) \
	void ClassName::Name(T1 N1) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		if (!IsProxyMode()) { Name##_Impl(N1); return; } \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 } }; \
		UE::MTF::DispatchClientOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), nullptr); \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_VOID_BY_COUNT_6(ClassName, Name, T1, N1, T2, N2) \
	void ClassName::Name(T1 N1, T2 N2) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		if (!IsProxyMode()) { Name##_Impl(N1, N2); return; } \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 }, { FName(TEXT(#N2)), &N2 } }; \
		UE::MTF::DispatchClientOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), nullptr); \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_VOID_BY_COUNT_8(ClassName, Name, T1, N1, T2, N2, T3, N3) \
	void ClassName::Name(T1 N1, T2 N2, T3 N3) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T3, Name) \
		if (!IsProxyMode()) { Name##_Impl(N1, N2, N3); return; } \
		const UE::MTF::FMTFOpArg MTF_Args__[] = { { FName(TEXT(#N1)), &N1 }, { FName(TEXT(#N2)), &N2 }, { FName(TEXT(#N3)), &N3 } }; \
		UE::MTF::DispatchClientOpRemote(this, FName(TEXT(#Name)), MTF_Args__, UE_ARRAY_COUNT(MTF_Args__), nullptr); \
	}

#else // !WITH_AUTOMATION_WORKER -- stub-only variants. No _Impl call, no wire dispatch.

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_BY_COUNT_3(ClassName, Ret, Name) \
	Ret ClassName::Name() \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		return MTF_OP_PARMS_FIELD_TYPE(Ret){}; \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_BY_COUNT_5(ClassName, Ret, Name, T1, N1) \
	Ret ClassName::Name(T1) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		return MTF_OP_PARMS_FIELD_TYPE(Ret){}; \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_BY_COUNT_7(ClassName, Ret, Name, T1, N1, T2, N2) \
	Ret ClassName::Name(T1, T2) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		return MTF_OP_PARMS_FIELD_TYPE(Ret){}; \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_BY_COUNT_9(ClassName, Ret, Name, T1, N1, T2, N2, T3, N3) \
	Ret ClassName::Name(T1, T2, T3) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T3, Name) \
		return MTF_OP_PARMS_FIELD_TYPE(Ret){}; \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_VOID_BY_COUNT_2(ClassName, Name) \
	void ClassName::Name() \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_VOID_BY_COUNT_4(ClassName, Name, T1, N1) \
	void ClassName::Name(T1) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_VOID_BY_COUNT_6(ClassName, Name, T1, N1, T2, N2) \
	void ClassName::Name(T1, T2) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
	}

#define MTF_PRIVATE_DEFINE_SERVER_OPERATION_VOID_BY_COUNT_8(ClassName, Name, T1, N1, T2, N2, T3, N3) \
	void ClassName::Name(T1, T2, T3) \
	{ \
		MTF_OP_ASSERT_SERVER_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T3, Name) \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_BY_COUNT_3(ClassName, Ret, Name) \
	Ret ClassName::Name() \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		return MTF_OP_PARMS_FIELD_TYPE(Ret){}; \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_BY_COUNT_5(ClassName, Ret, Name, T1, N1) \
	Ret ClassName::Name(T1) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		return MTF_OP_PARMS_FIELD_TYPE(Ret){}; \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_BY_COUNT_7(ClassName, Ret, Name, T1, N1, T2, N2) \
	Ret ClassName::Name(T1, T2) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		return MTF_OP_PARMS_FIELD_TYPE(Ret){}; \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_BY_COUNT_9(ClassName, Ret, Name, T1, N1, T2, N2, T3, N3) \
	Ret ClassName::Name(T1, T2, T3) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_RET_ASSERTS(Ret, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T3, Name) \
		return MTF_OP_PARMS_FIELD_TYPE(Ret){}; \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_VOID_BY_COUNT_2(ClassName, Name) \
	void ClassName::Name() \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_VOID_BY_COUNT_4(ClassName, Name, T1, N1) \
	void ClassName::Name(T1) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_VOID_BY_COUNT_6(ClassName, Name, T1, N1, T2, N2) \
	void ClassName::Name(T1, T2) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
	}

#define MTF_PRIVATE_DEFINE_CLIENT_OPERATION_VOID_BY_COUNT_8(ClassName, Name, T1, N1, T2, N2, T3, N3) \
	void ClassName::Name(T1, T2, T3) \
	{ \
		MTF_OP_ASSERT_CLIENT_BASE(ClassName, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T1, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T2, Name) \
		MTF_OP_ASSERT_WIRE_SAFE(T3, Name) \
	}

#endif // WITH_AUTOMATION_WORKER
