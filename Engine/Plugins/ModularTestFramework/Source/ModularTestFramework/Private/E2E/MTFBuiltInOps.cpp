// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFBuiltInOps.h"

#include "E2E/MTFActorHandle.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFObjectHandle.h"
#include "E2E/MTFOpDispatcher.h"
#include "E2E/MTFOpMacros.h"

#include "Engine/Engine.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "Iris/ReplicationSystem/NetRefHandle.h"
#include "Iris/ReplicationSystem/ObjectReplicationBridge.h"
#include "Iris/ReplicationSystem/ReplicationSystem.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "VerseVM/VVMNames.h"

namespace
{
	// Verse @editable fields are CRC-mangled at the UPROPERTY level; UEPropToVerseName undoes that and no-ops on unmangled names.
	FObjectProperty* FindObjectPropertyByVerseName(const UClass* Class, const FString& PropertyName)
	{
		for (TFieldIterator<FObjectProperty> PropertyIterator(Class); PropertyIterator; ++PropertyIterator)
		{
			if (Verse::Names::UEPropToVerseName(PropertyIterator->GetFName()) == PropertyName)
			{
				return *PropertyIterator;
			}
		}

		return nullptr;
	}
}

MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, LoadMap, const FString&, PackagePath)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, UnloadMap)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, SetCVar, const FString&, Name, const FString&, Value)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FString, GetCVarString, const FString&, Name)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FActorHandle, SpawnActor, TSubclassOf<AActor>, ActorClass, const FTransform&, Transform)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, DestroyActor, const FActorHandle&, Handle)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, TArray<FActorHandle>, FindActorsOfClass, TSubclassOf<AActor>, ActorClass)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, ActorExists, const FActorHandle&, Handle)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, float, GetWorldTimeSeconds)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, int32, GetConnectedClientCount)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FVector, GetActorLocation, const FActorHandle&, Handle)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FTransform, GetActorTransform, const FActorHandle&, Handle)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FVector, GetActorVelocity, const FActorHandle&, Handle)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FRotator, GetActorRotation, const FActorHandle&, Handle)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, SetActorLocation, const FActorHandle&, Handle, FVector, Location)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, SetActorTransform, const FActorHandle&, Handle, const FTransform&, Transform)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, SetActorObjectProperty, const FActorHandle&, Handle, const FString&, PropertyName, const FActorHandle&, Value)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FActorHandle, GetActorObjectProperty, const FActorHandle&, Handle, const FString&, PropertyName)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, SetActorAssetProperty, const FActorHandle&, Handle, const FString&, PropertyName, const FSoftObjectPath&, Value)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FSoftObjectPath, GetActorAssetProperty, const FActorHandle&, Handle, const FString&, PropertyName)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, TeleportActor, const FActorHandle&, Handle, FVector, Location, FRotator, Rotation)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, TSubclassOf<AActor>, GetActorClass, const FActorHandle&, Handle)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, CollectGarbageNow)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, int64, GetWorldFrameCounter)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, int32, GetWorldNetMode)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FActorHandle, GetFirstPlayerController)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FVector, GetClientViewLocation, int32, ClientIndex)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, MovePlayerToLocation, int32, ClientIndex, FVector, Location)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, SetCVarInt, const FString&, Name, int32, Value)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, bool, SetCVarFloat, const FString&, Name, float, Value)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, int32, GetCVarInt, const FString&, Name)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, float, GetCVarFloat, const FString&, Name)
MTF_DEFINE_SERVER_OPERATION(UMTFBuiltInServerOps, FMTFObjectHandle, RefreshHandle, const FMTFObjectHandle&, Handle)

bool UMTFBuiltInServerOps::LoadMap_Impl(const FString& PackagePath)
{
	UWorld* World = GetHandlerWorld();
	if (World == nullptr || GEngine == nullptr)
	{
		return false;
	}
	FWorldContext* Ctx = GEngine->GetWorldContextFromWorld(World);
	if (Ctx == nullptr)
	{
		return false;
	}
	FURL NewURL(nullptr, *PackagePath, TRAVEL_Absolute);
	FString Error;
	return GEngine->Browse(*Ctx, NewURL, Error) == EBrowseReturnVal::Success;
}

bool UMTFBuiltInServerOps::UnloadMap_Impl()
{
	// Engine/Maps/Entry is the engine-stock empty map; cooked in every worker boot to satisfy AutomationDefaultMap fallback.
	return LoadMap_Impl(TEXT("/Engine/Maps/Entry"));
}

bool UMTFBuiltInServerOps::SetCVar_Impl(const FString& Name, const FString& Value)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
	if (CVar == nullptr)
	{
		return false;
	}
	CVar->Set(*Value, ECVF_SetByCode);
	return true;
}

FString UMTFBuiltInServerOps::GetCVarString_Impl(const FString& Name)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
	return CVar != nullptr ? CVar->GetString() : FString();
}

FActorHandle UMTFBuiltInServerOps::SpawnActor_Impl(TSubclassOf<AActor> ActorClass, const FTransform& Transform)
{
	UWorld* World = GetHandlerWorld();
	UClass* RawClass = ActorClass.Get();
	if (World == nullptr || RawClass == nullptr)
	{
		return FActorHandle();
	}
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor(RawClass, &Transform, Params);
	return FActorHandle::FromActor(Actor, EMTFRoleMask::Server | EMTFRoleMask::Client);
}

bool UMTFBuiltInServerOps::DestroyActor_Impl(const FActorHandle& Handle)
{
	UWorld* World = GetHandlerWorld();
	if (World == nullptr)
	{
		return false;
	}
	AActor* Actor = Handle.Resolve<AActor>(World);
	return Actor != nullptr && World->DestroyActor(Actor);
}

TArray<FActorHandle> UMTFBuiltInServerOps::FindActorsOfClass_Impl(TSubclassOf<AActor> ActorClass)
{
	TArray<FActorHandle> Out;
	UWorld* World = GetHandlerWorld();
	UClass* RawClass = ActorClass.Get();
	if (World == nullptr || RawClass == nullptr)
	{
		return Out;
	}
	for (TActorIterator<AActor> It(World, RawClass); It; ++It)
	{
		Out.Add(FActorHandle::FromActor(*It, EMTFRoleMask::Server));
	}
	return Out;
}

bool UMTFBuiltInServerOps::ActorExists_Impl(const FActorHandle& Handle)
{
	return Handle.Resolve<AActor>(GetHandlerWorld()) != nullptr;
}

float UMTFBuiltInServerOps::GetWorldTimeSeconds_Impl()
{
	UWorld* World = GetHandlerWorld();
	return World != nullptr ? World->GetTimeSeconds() : 0.0f;
}

int32 UMTFBuiltInServerOps::GetConnectedClientCount_Impl()
{
	UWorld* World = GetHandlerWorld();
	if (World == nullptr)
	{
		return 0;
	}

	UNetDriver* NetDriver = World->GetNetDriver();
	if (NetDriver == nullptr)
	{
		return 0;
	}

	return NetDriver->ClientConnections.Num();
}

FVector UMTFBuiltInServerOps::GetActorLocation_Impl(const FActorHandle& Handle)
{
	AActor* Actor = Handle.Resolve<AActor>(GetHandlerWorld());
	return Actor != nullptr ? Actor->GetActorLocation() : FVector::ZeroVector;
}

FTransform UMTFBuiltInServerOps::GetActorTransform_Impl(const FActorHandle& Handle)
{
	AActor* Actor = Handle.Resolve<AActor>(GetHandlerWorld());
	return Actor != nullptr ? Actor->GetActorTransform() : FTransform::Identity;
}

FVector UMTFBuiltInServerOps::GetActorVelocity_Impl(const FActorHandle& Handle)
{
	AActor* Actor = Handle.Resolve<AActor>(GetHandlerWorld());
	return Actor != nullptr ? Actor->GetVelocity() : FVector::ZeroVector;
}

FRotator UMTFBuiltInServerOps::GetActorRotation_Impl(const FActorHandle& Handle)
{
	AActor* Actor = Handle.Resolve<AActor>(GetHandlerWorld());
	return Actor != nullptr ? Actor->GetActorRotation() : FRotator::ZeroRotator;
}

bool UMTFBuiltInServerOps::SetActorLocation_Impl(const FActorHandle& Handle, FVector Location)
{
	AActor* Actor = Handle.Resolve<AActor>(GetHandlerWorld());
	return Actor != nullptr && Actor->SetActorLocation(Location);
}

bool UMTFBuiltInServerOps::SetActorTransform_Impl(const FActorHandle& Handle, const FTransform& Transform)
{
	AActor* Actor = Handle.Resolve<AActor>(GetHandlerWorld());
	if (Actor == nullptr)
	{
		return false;
	}

	return Actor->SetActorTransform(Transform);
}

bool UMTFBuiltInServerOps::SetActorObjectProperty_Impl(const FActorHandle& Handle, const FString& PropertyName, const FActorHandle& Value)
{
	UWorld* World = GetHandlerWorld();
	AActor* TargetActor = Handle.Resolve<AActor>(World);
	if (TargetActor == nullptr)
	{
		return false;
	}

	FObjectProperty* Property = FindObjectPropertyByVerseName(TargetActor->GetClass(), PropertyName);
	if (Property == nullptr)
	{
		return false;
	}

	AActor* ValueActor = Value.Resolve<AActor>(World);
	if (ValueActor == nullptr)
	{
		return false;
	}

	if (!ValueActor->IsA(Property->PropertyClass))
	{
		return false;
	}

	Property->SetObjectPropertyValue_InContainer(TargetActor, ValueActor);
	return true;
}

FActorHandle UMTFBuiltInServerOps::GetActorObjectProperty_Impl(const FActorHandle& Handle, const FString& PropertyName)
{
	UWorld* World = GetHandlerWorld();
	AActor* TargetActor = Handle.Resolve<AActor>(World);
	if (TargetActor == nullptr)
	{
		return FActorHandle();
	}

	FObjectProperty* Property = FindObjectPropertyByVerseName(TargetActor->GetClass(), PropertyName);
	if (Property == nullptr)
	{
		return FActorHandle();
	}

	AActor* ValueActor = Cast<AActor>(Property->GetObjectPropertyValue_InContainer(TargetActor));
	if (ValueActor == nullptr)
	{
		return FActorHandle();
	}

	return FActorHandle::FromActor(ValueActor, EMTFRoleMask::Server);
}

bool UMTFBuiltInServerOps::SetActorAssetProperty_Impl(const FActorHandle& Handle, const FString& PropertyName, const FSoftObjectPath& Value)
{
	AActor* TargetActor = Handle.Resolve<AActor>(GetHandlerWorld());
	if (TargetActor == nullptr)
	{
		return false;
	}

	FObjectProperty* Property = FindObjectPropertyByVerseName(TargetActor->GetClass(), PropertyName);
	if (Property == nullptr)
	{
		return false;
	}

	UObject* ValueAsset = Value.TryLoad();
	if (ValueAsset == nullptr)
	{
		return false;
	}

	if (!ValueAsset->IsA(Property->PropertyClass))
	{
		return false;
	}

	// A class property (TSubclassOf) also requires the class to derive from its MetaClass
	if (const FClassProperty* ClassProperty = CastField<FClassProperty>(Property))
	{
		const UClass* ValueClass = Cast<UClass>(ValueAsset);
		if (ValueClass == nullptr || (ClassProperty->MetaClass != nullptr && !ValueClass->IsChildOf(ClassProperty->MetaClass)))
		{
			return false;
		}
	}

	Property->SetObjectPropertyValue_InContainer(TargetActor, ValueAsset);
	return true;
}

FSoftObjectPath UMTFBuiltInServerOps::GetActorAssetProperty_Impl(const FActorHandle& Handle, const FString& PropertyName)
{
	AActor* TargetActor = Handle.Resolve<AActor>(GetHandlerWorld());
	if (TargetActor == nullptr)
	{
		return FSoftObjectPath();
	}

	FObjectProperty* Property = FindObjectPropertyByVerseName(TargetActor->GetClass(), PropertyName);
	if (Property == nullptr)
	{
		return FSoftObjectPath();
	}

	UObject* ValueAsset = Property->GetObjectPropertyValue_InContainer(TargetActor);
	return ValueAsset != nullptr ? FSoftObjectPath(ValueAsset) : FSoftObjectPath();
}

bool UMTFBuiltInServerOps::TeleportActor_Impl(const FActorHandle& Handle, FVector Location, FRotator Rotation)
{
	AActor* Actor = Handle.Resolve<AActor>(GetHandlerWorld());
	if (Actor == nullptr)
	{
		return false;
	}

	return Actor->TeleportTo(Location, Rotation, /*bIsATest*/ false, /*bNoCheck*/ true);
}

TSubclassOf<AActor> UMTFBuiltInServerOps::GetActorClass_Impl(const FActorHandle& Handle)
{
	AActor* Actor = Handle.Resolve<AActor>(GetHandlerWorld());
	return Actor != nullptr ? Actor->GetClass() : nullptr;
}

FMTFObjectHandle UMTFBuiltInServerOps::RefreshHandle_Impl(const FMTFObjectHandle& Handle)
{
	FMTFObjectHandle Result = Handle;
	Result.Refresh(GetHandlerWorld());
	return Result;
}

bool UMTFBuiltInServerOps::CollectGarbageNow_Impl()
{
	::CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, /*bPerformFullPurge*/ true);
	return true;
}

int64 UMTFBuiltInServerOps::GetWorldFrameCounter_Impl()
{
	return static_cast<int64>(GFrameCounter);
}

int32 UMTFBuiltInServerOps::GetWorldNetMode_Impl()
{
	UWorld* World = GetHandlerWorld();
	return World != nullptr ? static_cast<int32>(World->GetNetMode()) : static_cast<int32>(NM_MAX);
}

FActorHandle UMTFBuiltInServerOps::GetFirstPlayerController_Impl()
{
	UWorld* World = GetHandlerWorld();
	if (World == nullptr)
	{
		return FActorHandle();
	}

	return FActorHandle::FromActor(World->GetFirstPlayerController(), EMTFRoleMask::Server | EMTFRoleMask::Client);
}

FVector UMTFBuiltInServerOps::GetClientViewLocation_Impl(int32 ClientIndex)
{
	UWorld* World = GetHandlerWorld();
	if (World == nullptr)
	{
		return FVector::ZeroVector;
	}

	UNetDriver* NetDriver = World->GetNetDriver();
	if (NetDriver == nullptr || !NetDriver->ClientConnections.IsValidIndex(ClientIndex))
	{
		return FVector::ZeroVector;
	}

	UNetConnection* Connection = NetDriver->ClientConnections[ClientIndex];
	APlayerController* ClientController = Connection != nullptr ? Connection->PlayerController.Get() : nullptr;
	if (ClientController == nullptr)
	{
		return FVector::ZeroVector;
	}

	AActor* ViewTarget = ClientController->GetViewTarget();
	return ViewTarget != nullptr ? ViewTarget->GetActorLocation() : FVector::ZeroVector;
}

bool UMTFBuiltInServerOps::MovePlayerToLocation_Impl(int32 ClientIndex, FVector Location)
{
	UWorld* World = GetHandlerWorld();
	if (World == nullptr)
	{
		return false;
	}

	UNetDriver* NetDriver = World->GetNetDriver();
	if (NetDriver == nullptr || !NetDriver->ClientConnections.IsValidIndex(ClientIndex))
	{
		return false;
	}

	UNetConnection* Connection = NetDriver->ClientConnections[ClientIndex];
	APlayerController* ClientController = Connection != nullptr ? Connection->PlayerController.Get() : nullptr;
	APawn* ClientPawn = ClientController != nullptr ? ClientController->GetPawn().Get() : nullptr;
	if (ClientPawn == nullptr)
	{
		return false;
	}

	return ClientPawn->TeleportTo(Location, ClientPawn->GetActorRotation(), /*bIsATest*/ false, /*bNoCheck*/ true);
}

bool UMTFBuiltInServerOps::SetCVarInt_Impl(const FString& Name, int32 Value)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
	if (CVar == nullptr)
	{
		return false;
	}

	CVar->Set(Value, ECVF_SetByCode);
	return true;
}

bool UMTFBuiltInServerOps::SetCVarFloat_Impl(const FString& Name, float Value)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
	if (CVar == nullptr)
	{
		return false;
	}

	CVar->Set(Value, ECVF_SetByCode);
	return true;
}

int32 UMTFBuiltInServerOps::GetCVarInt_Impl(const FString& Name)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
	return CVar != nullptr ? CVar->GetInt() : 0;
}

float UMTFBuiltInServerOps::GetCVarFloat_Impl(const FString& Name)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
	return CVar != nullptr ? CVar->GetFloat() : 0.0f;
}

MTF_DEFINE_CLIENT_OPERATION(UMTFBuiltInClientOps, bool, HasReplicated, const FActorHandle&, ServerHandle)
MTF_DEFINE_CLIENT_OPERATION(UMTFBuiltInClientOps, FActorHandle, ResolveActor, const FActorHandle&, ServerHandle)
MTF_DEFINE_CLIENT_OPERATION(UMTFBuiltInClientOps, bool, SetCVar, const FString&, Name, const FString&, Value)
MTF_DEFINE_CLIENT_OPERATION(UMTFBuiltInClientOps, FString, GetCVarString, const FString&, Name)
MTF_DEFINE_CLIENT_OPERATION(UMTFBuiltInClientOps, bool, ActorExists, const FActorHandle&, Handle)
MTF_DEFINE_CLIENT_OPERATION(UMTFBuiltInClientOps, bool, HasReplicatedObject, const FMTFObjectHandle&, ServerObject)
MTF_DEFINE_CLIENT_OPERATION(UMTFBuiltInClientOps, bool, HasReplicatedObjectByNetIdentity, const FMTFObjectHandle&, ServerObject)
MTF_DEFINE_CLIENT_OPERATION(UMTFBuiltInClientOps, FMTFObjectHandle, ResolveObject, const FMTFObjectHandle&, ServerObject)
MTF_DEFINE_CLIENT_OPERATION(UMTFBuiltInClientOps, bool, ObjectExists, const FMTFObjectHandle&, Handle)

bool UMTFBuiltInClientOps::HasReplicated_Impl(const FActorHandle& ServerHandle)
{
	return ServerHandle.Resolve<AActor>(GetHandlerWorld()) != nullptr;
}

FActorHandle UMTFBuiltInClientOps::ResolveActor_Impl(const FActorHandle& ServerHandle)
{
	if (!HasReplicated_Impl(ServerHandle))
	{
		return FActorHandle();
	}
	FActorHandle Out = ServerHandle;
	Out.RoleMask = EMTFRoleMask::Client;
	return Out;
}

bool UMTFBuiltInClientOps::SetCVar_Impl(const FString& Name, const FString& Value)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
	if (CVar == nullptr)
	{
		return false;
	}
	CVar->Set(*Value, ECVF_SetByCode);
	return true;
}

FString UMTFBuiltInClientOps::GetCVarString_Impl(const FString& Name)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
	return CVar != nullptr ? CVar->GetString() : FString();
}

bool UMTFBuiltInClientOps::ActorExists_Impl(const FActorHandle& Handle)
{
	// Direct Handle.Resolve here (not the base-class ResolveActor<T> helper): UMTFBuiltInClientOps
	// has a `ResolveActor` UFUNCTION that shadows the template helper in derived scope.
	return Handle.Resolve<AActor>(GetHandlerWorld()) != nullptr;
}

bool UMTFBuiltInClientOps::HasReplicatedObject_Impl(const FMTFObjectHandle& ServerObject)
{
	return ServerObject.ResolveBase(GetHandlerWorld()) != nullptr;
}

bool UMTFBuiltInClientOps::HasReplicatedObjectByNetIdentity_Impl(const FMTFObjectHandle& ServerObject)
{
	UWorld* ClientWorld = GetHandlerWorld();
	if (ClientWorld == nullptr)
	{
		return false;
	}

	UObject* Resolved = ServerObject.ResolveByNetIdentity(ClientWorld);
	if (Resolved == nullptr || Resolved->GetWorld() != ClientWorld)
	{
		return false;
	}

	UNetDriver* ClientNetDriver = ClientWorld->GetNetDriver();
	UReplicationSystem* ClientRepSystem = ClientNetDriver != nullptr ? ClientNetDriver->GetReplicationSystem() : nullptr;
	UObjectReplicationBridge* ClientBridge = ClientRepSystem != nullptr ? ClientRepSystem->GetReplicationBridgeAs<UObjectReplicationBridge>() : nullptr;
	if (ClientBridge == nullptr)
	{
		return false;
	}

	return ClientBridge->GetReplicatedRefHandle(Resolved).IsValid();
}

FMTFObjectHandle UMTFBuiltInClientOps::ResolveObject_Impl(const FMTFObjectHandle& ServerObject)
{
	if (!HasReplicatedObject_Impl(ServerObject))
	{
		return FMTFObjectHandle();
	}

	FMTFObjectHandle Out = ServerObject;
	Out.RoleMask = EMTFRoleMask::Client;
	return Out;
}

bool UMTFBuiltInClientOps::ObjectExists_Impl(const FMTFObjectHandle& Handle)
{
	return Handle.ResolveBase(GetHandlerWorld()) != nullptr;
}

UWorld* UMTFInProcessServerWorldOps::GetServerWorld() const
{
	UWorld* World = GetHandlerWorld();
	checkf(World != nullptr, TEXT("UMTFInProcessServerWorldOps requires Builder.RequireBackend(EMTFBackend::%ls) on the suite."), LexToString(EMTFBackend::InProcess));
	return World;
}

UWorld* UMTFInProcessClientWorldOps::GetClientWorld() const
{
	UWorld* World = GetHandlerWorld();
	checkf(World != nullptr, TEXT("UMTFInProcessClientWorldOps requires Builder.RequireBackend(EMTFBackend::%ls) on the suite."), LexToString(EMTFBackend::InProcess));
	return World;
}

namespace UE::MTF::Builtin
{
	TServerOpToken<bool, FString, FString> SetCVarOp = ::MTF::DefineServerOp<+[](UWorld* World, FString Name, FString Value) -> bool
	{
		IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(*Name);
		if (CVar == nullptr)
		{
			return false;
		}

		CVar->Set(*Value, ECVF_SetByCode);
		return true;
	}>(TEXT("Builtin.SetCVar"));
}
