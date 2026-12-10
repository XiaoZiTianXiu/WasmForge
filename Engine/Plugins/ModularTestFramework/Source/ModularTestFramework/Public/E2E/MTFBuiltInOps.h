// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SubclassOf.h"
#include "UObject/SoftObjectPath.h"

#include "E2E/MTFActorHandle.h"
#include "E2E/MTFObjectHandle.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFOpRegistry.h"

#include "MTFBuiltInOps.generated.h"

class AActor;

// Framework-provided op handlers. Tests pull these off a role via Server->GetOps<UMTFBuiltInServerOps>(); final to prevent author shadowing of built-in op names.
// Getters return zero/identity/0.0/0 on resolve-miss; if that default could be a legitimate value, call ActorExists / GetCVarString first.

UCLASS(MinimalAPI)
class UMTFBuiltInServerOps final : public UMTFServerOpHandler
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool LoadMap(const FString& PackagePath);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool UnloadMap();

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool SetCVar(const FString& Name, const FString& Value);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FString GetCVarString(const FString& Name);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FActorHandle SpawnActor(TSubclassOf<AActor> ActorClass, const FTransform& Transform);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool DestroyActor(const FActorHandle& Handle);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API TArray<FActorHandle> FindActorsOfClass(TSubclassOf<AActor> ActorClass);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool ActorExists(const FActorHandle& Handle);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API float GetWorldTimeSeconds();

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API int32 GetConnectedClientCount();

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FVector GetActorLocation(const FActorHandle& Handle);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FTransform GetActorTransform(const FActorHandle& Handle);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FVector GetActorVelocity(const FActorHandle& Handle);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FRotator GetActorRotation(const FActorHandle& Handle);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool SetActorLocation(const FActorHandle& Handle, FVector Location);

	// AActor::TeleportTo with bNoCheck=true; lands at the requested position regardless of collision. RunInline for the collision-resolved variant.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool TeleportActor(const FActorHandle& Handle, FVector Location, FRotator Rotation);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool SetActorTransform(const FActorHandle& Handle, const FTransform& Transform);

	// Direct FObjectProperty only, written by raw reflection: no replication dirtying, no PostEditChange, no write on failure.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool SetActorObjectProperty(const FActorHandle& Handle, const FString& PropertyName, const FActorHandle& Value);

	// Read-back for SetActorObjectProperty; invalid handle when the property is missing, null, or holds a non-actor.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FActorHandle GetActorObjectProperty(const FActorHandle& Handle, const FString& PropertyName);

	// Like SetActorObjectProperty but for non-actor UObject values (assets); Value is resolved via FSoftObjectPath::TryLoad. Direct FObjectProperty only (a class property also checks its MetaClass), no write on failure.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool SetActorAssetProperty(const FActorHandle& Handle, const FString& PropertyName, const FSoftObjectPath& Value);

	// Read-back for SetActorAssetProperty; empty path when the property is missing, null, or unresolvable.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FSoftObjectPath GetActorAssetProperty(const FActorHandle& Handle, const FString& PropertyName);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API TSubclassOf<AActor> GetActorClass(const FActorHandle& Handle);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FMTFObjectHandle RefreshHandle(const FMTFObjectHandle& Handle);

	// Full GC pass with standard test KEEPFLAGS; expect a multi-hundred-ms worker stall on large content sets.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool CollectGarbageNow();

	// Process-global GFrameCounter, not per-world.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API int64 GetWorldFrameCounter();

	// Underlying int of ENetMode (NM_Standalone, NM_DedicatedServer, etc.).
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API int32 GetWorldNetMode();

	// PlayerController at index 0 on the server world. Compose with TickUntilRolesReady so the client has had time to spawn one.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FActorHandle GetFirstPlayerController();

	// View-target location of client ClientIndex - the viewer Iris keys relevancy off. ZeroVector if unresolved; gate with GetConnectedClientCount.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API FVector GetClientViewLocation(int32 ClientIndex);

	// Teleports client ClientIndex's pawn (bNoCheck) to drive the relevancy viewer to a known location. False if the connection, PC, or pawn is unresolved.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool MovePlayerToLocation(int32 ClientIndex, FVector Location);

	// SetCVar* return true if the CVar exists; read-only CVars silently reject the write. Round-trip via GetCVar* when value acceptance matters.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool SetCVarInt(const FString& Name, int32 Value);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API bool SetCVarFloat(const FString& Name, float Value);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API int32 GetCVarInt(const FString& Name);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInServer")
	MODULARTESTFRAMEWORK_API float GetCVarFloat(const FString& Name);

private:
	MODULARTESTFRAMEWORK_API bool LoadMap_Impl(const FString& PackagePath);
	MODULARTESTFRAMEWORK_API bool UnloadMap_Impl();
	MODULARTESTFRAMEWORK_API bool SetCVar_Impl(const FString& Name, const FString& Value);
	MODULARTESTFRAMEWORK_API FString GetCVarString_Impl(const FString& Name);
	MODULARTESTFRAMEWORK_API FActorHandle SpawnActor_Impl(TSubclassOf<AActor> ActorClass, const FTransform& Transform);
	MODULARTESTFRAMEWORK_API bool DestroyActor_Impl(const FActorHandle& Handle);
	MODULARTESTFRAMEWORK_API TArray<FActorHandle> FindActorsOfClass_Impl(TSubclassOf<AActor> ActorClass);
	MODULARTESTFRAMEWORK_API bool ActorExists_Impl(const FActorHandle& Handle);
	MODULARTESTFRAMEWORK_API float GetWorldTimeSeconds_Impl();
	MODULARTESTFRAMEWORK_API int32 GetConnectedClientCount_Impl();
	MODULARTESTFRAMEWORK_API FVector GetActorLocation_Impl(const FActorHandle& Handle);
	MODULARTESTFRAMEWORK_API FTransform GetActorTransform_Impl(const FActorHandle& Handle);
	MODULARTESTFRAMEWORK_API FVector GetActorVelocity_Impl(const FActorHandle& Handle);
	MODULARTESTFRAMEWORK_API FRotator GetActorRotation_Impl(const FActorHandle& Handle);
	MODULARTESTFRAMEWORK_API bool SetActorLocation_Impl(const FActorHandle& Handle, FVector Location);
	MODULARTESTFRAMEWORK_API bool SetActorTransform_Impl(const FActorHandle& Handle, const FTransform& Transform);
	MODULARTESTFRAMEWORK_API bool SetActorObjectProperty_Impl(const FActorHandle& Handle, const FString& PropertyName, const FActorHandle& Value);
	MODULARTESTFRAMEWORK_API FActorHandle GetActorObjectProperty_Impl(const FActorHandle& Handle, const FString& PropertyName);
	MODULARTESTFRAMEWORK_API bool SetActorAssetProperty_Impl(const FActorHandle& Handle, const FString& PropertyName, const FSoftObjectPath& Value);
	MODULARTESTFRAMEWORK_API FSoftObjectPath GetActorAssetProperty_Impl(const FActorHandle& Handle, const FString& PropertyName);
	MODULARTESTFRAMEWORK_API bool TeleportActor_Impl(const FActorHandle& Handle, FVector Location, FRotator Rotation);
	MODULARTESTFRAMEWORK_API TSubclassOf<AActor> GetActorClass_Impl(const FActorHandle& Handle);
	MODULARTESTFRAMEWORK_API FMTFObjectHandle RefreshHandle_Impl(const FMTFObjectHandle& Handle);
	MODULARTESTFRAMEWORK_API bool CollectGarbageNow_Impl();
	MODULARTESTFRAMEWORK_API int64 GetWorldFrameCounter_Impl();
	MODULARTESTFRAMEWORK_API int32 GetWorldNetMode_Impl();
	MODULARTESTFRAMEWORK_API FActorHandle GetFirstPlayerController_Impl();
	MODULARTESTFRAMEWORK_API FVector GetClientViewLocation_Impl(int32 ClientIndex);
	MODULARTESTFRAMEWORK_API bool MovePlayerToLocation_Impl(int32 ClientIndex, FVector Location);
	MODULARTESTFRAMEWORK_API bool SetCVarInt_Impl(const FString& Name, int32 Value);
	MODULARTESTFRAMEWORK_API bool SetCVarFloat_Impl(const FString& Name, float Value);
	MODULARTESTFRAMEWORK_API int32 GetCVarInt_Impl(const FString& Name);
	MODULARTESTFRAMEWORK_API float GetCVarFloat_Impl(const FString& Name);
};

UCLASS(MinimalAPI)
class UMTFBuiltInClientOps final : public UMTFClientOpHandler
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInClient")
	MODULARTESTFRAMEWORK_API bool HasReplicated(const FActorHandle& ServerHandle);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInClient")
	MODULARTESTFRAMEWORK_API FActorHandle ResolveActor(const FActorHandle& ServerHandle);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInClient")
	MODULARTESTFRAMEWORK_API bool SetCVar(const FString& Name, const FString& Value);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInClient")
	MODULARTESTFRAMEWORK_API FString GetCVarString(const FString& Name);

	// Liveness on the client world; false after a server-side DestroyActor replicates.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInClient")
	MODULARTESTFRAMEWORK_API bool ActorExists(const FActorHandle& Handle);

	// FMTFObjectHandle variants for non-AActor replicated UObjects (replicated subobjects).
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInClient")
	MODULARTESTFRAMEWORK_API bool HasReplicatedObject(const FMTFObjectHandle& ServerObject);

	// Use for "is NOT replicated" assertions: HasReplicatedObject resolves through name-based fallbacks that can match an unrelated live object and silently pass a negative check.
	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInClient")
	MODULARTESTFRAMEWORK_API bool HasReplicatedObjectByNetIdentity(const FMTFObjectHandle& ServerObject);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInClient")
	MODULARTESTFRAMEWORK_API FMTFObjectHandle ResolveObject(const FMTFObjectHandle& ServerObject);

	UFUNCTION(BlueprintCallable, Category = "MTF|BuiltInClient")
	MODULARTESTFRAMEWORK_API bool ObjectExists(const FMTFObjectHandle& Handle);

private:
	MODULARTESTFRAMEWORK_API bool HasReplicated_Impl(const FActorHandle& ServerHandle);
	MODULARTESTFRAMEWORK_API FActorHandle ResolveActor_Impl(const FActorHandle& ServerHandle);
	MODULARTESTFRAMEWORK_API bool SetCVar_Impl(const FString& Name, const FString& Value);
	MODULARTESTFRAMEWORK_API FString GetCVarString_Impl(const FString& Name);
	MODULARTESTFRAMEWORK_API bool ActorExists_Impl(const FActorHandle& Handle);
	MODULARTESTFRAMEWORK_API bool HasReplicatedObject_Impl(const FMTFObjectHandle& ServerObject);
	MODULARTESTFRAMEWORK_API bool HasReplicatedObjectByNetIdentity_Impl(const FMTFObjectHandle& ServerObject);
	MODULARTESTFRAMEWORK_API FMTFObjectHandle ResolveObject_Impl(const FMTFObjectHandle& ServerObject);
	MODULARTESTFRAMEWORK_API bool ObjectExists_Impl(const FMTFObjectHandle& Handle);
};

// InProcess-only. Suites using these ops MUST call Builder.RequireBackend(EMTFBackend::InProcess). Do not cache UWorld* across LoadMap calls.
UCLASS(MinimalAPI)
class UMTFInProcessServerWorldOps final : public UMTFServerOpHandler
{
	GENERATED_BODY()

public:
	// Not UFUNCTION: raw UWorld* is not wire-safe.
	MODULARTESTFRAMEWORK_API UWorld* GetServerWorld() const;
};

UCLASS(MinimalAPI)
class UMTFInProcessClientWorldOps final : public UMTFClientOpHandler
{
	GENERATED_BODY()

public:
	// Not UFUNCTION: raw UWorld* is not wire-safe.
	MODULARTESTFRAMEWORK_API UWorld* GetClientWorld() const;
};

namespace UE::MTF::Builtin
{
	extern MODULARTESTFRAMEWORK_API TServerOpToken<bool, FString, FString> SetCVarOp;
}
