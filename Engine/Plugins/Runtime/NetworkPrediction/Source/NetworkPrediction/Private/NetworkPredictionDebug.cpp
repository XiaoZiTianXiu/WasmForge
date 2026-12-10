// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NetworkPredictionDebug.h"
#include "EngineUtils.h"
#include "DrawDebugHelpers.h"
#include "NetworkPredictionWorldManager.h"
#include "NetworkPredictionLog.h"
#include "Engine/NetConnection.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "UObject/UObjectIterator.h"

namespace NetworkPredictionDebug
{
	void DrawDebugOutline(FTransform Transform, FBox BoundingBox, FColor DrawColor, float LifetimeSeconds)
	{
		static constexpr float Thickness = 2.f;

		npCheck(UNetworkPredictionWorldManager::ActiveInstance != nullptr);
		UWorld* World = UNetworkPredictionWorldManager::ActiveInstance->GetWorld();

		FVector ActorOrigin;
		FVector ActorExtent;
		BoundingBox.GetCenterAndExtents(ActorOrigin, ActorExtent);
		ActorExtent *= Transform.GetScale3D();
		
		DrawDebugBox(World, Transform.GetLocation(), ActorExtent, Transform.GetRotation(), DrawColor, false, LifetimeSeconds, 0, Thickness);
	}

	void DrawDebugText3D(const TCHAR* Str, FTransform Transform, FColor DrawColor, float Lifetime)
	{	
		npCheck(UNetworkPredictionWorldManager::ActiveInstance != nullptr);
		UWorld* World = UNetworkPredictionWorldManager::ActiveInstance->GetWorld();

		DrawDebugString(World, Transform.GetLocation(), Str, nullptr, DrawColor, Lifetime, false);
	}

	FNetworkGUID FindObjectNetGUID(UObject* Obj)
	{
		FNetworkGUID NetGUID;
		if (UWorld* World = Obj->GetWorld())
		{
			if (UNetDriver* NetDriver = World->GetNetDriver())
			{
				if (UNetConnection* NetConnection = NetDriver->ServerConnection)
				{
					NetGUID = NetConnection->PackageMap->GetNetGUIDFromObject(Obj);
				}
				else if (NetDriver->ClientConnections.Num() > 0)
				{
					NetGUID = NetDriver->ClientConnections[0]->PackageMap->GetNetGUIDFromObject(Obj);
				}
			}
		}
		return NetGUID;
	}

	UObject* FindReplicatedObjectOnPIEServer(UObject* ClientObject)
	{
		if (ClientObject == nullptr)
		{
			return nullptr;
		}

		UObject* ServerObject = nullptr;

#if WITH_EDITOR
		FNetworkGUID NetGUID = FindObjectNetGUID(ClientObject);
		if (NetGUID.IsValid())
		{
			// Find the PIE server world
			for (TObjectIterator<UWorld> It; It; ++It)
			{
				if (It->WorldType == EWorldType::PIE && It->GetNetMode() != NM_Client)
				{
					if (UNetDriver* ServerNetDriver = It->GetNetDriver())
					{
						if (ServerNetDriver->ClientConnections.Num() > 0)
						{
							UPackageMap* ServerPackageMap = ServerNetDriver->ClientConnections[0]->PackageMap;
							ServerObject = ServerPackageMap->GetObjectFromNetGUID(NetGUID, true);
							break;
						}
					}
				}
			}
		}
#endif

		return ServerObject;
	}

	
};


// -------------------------------------------------------------------------------------------------------

namespace UE::NetworkPrediction::Private
{
#if ENABLE_DRAW_DEBUG
	static TWeakObjectPtr<UWorld> DrawServerPrimitivesServerWorld;
	static FDelegateHandle DrawServerPrimitivesHandle;

	static void DrawServerPrimitives(UWorld* InWorld, ELevelTick InLevelTick, float InDeltaSeconds)
	{
		const ENetMode NetMode = InWorld->GetNetMode();
		if (NetMode == NM_DedicatedServer || NetMode == NM_ListenServer)
		{
			DrawServerPrimitivesServerWorld = InWorld;
			return;
		}

		if (NetMode != NM_Client || !DrawServerPrimitivesServerWorld.IsValid())
		{
			return;
		}

		for (TActorIterator<AActor> It(DrawServerPrimitivesServerWorld.Get()); It; ++It)
		{
			if (UPrimitiveComponent* PrimitiveComponent = It->FindComponentByClass<UPrimitiveComponent>())
			{
				AActor* Actor = PrimitiveComponent->GetOwner();

				FBox LocalSpaceBox = Actor->CalculateComponentsBoundingBoxInLocalSpace();
				const float Thickness = 2.f;

				FVector ActorOrigin;
				FVector ActorExtent;
				LocalSpaceBox.GetCenterAndExtents(ActorOrigin, ActorExtent);
				ActorExtent *= Actor->GetActorScale3D();
				DrawDebugBox(InWorld, Actor->GetActorTransform().TransformPosition(ActorOrigin), ActorExtent, Actor->GetActorQuat(), FColor::Purple, false, -1.f, 0, Thickness);
			}
		}
	}

	static void OnDrawServerPrimitivesChanged(IConsoleVariable* Variable)
	{
		const bool bEnable = Variable->GetBool();
		if (bEnable == DrawServerPrimitivesHandle.IsValid())
		{
			return;
		}

		if (bEnable)
		{
			DrawServerPrimitivesHandle = FWorldDelegates::OnWorldTickStart.AddStatic(&DrawServerPrimitives);
		}
		else
		{
			FWorldDelegates::OnWorldTickStart.Remove(DrawServerPrimitivesHandle);
			DrawServerPrimitivesHandle.Reset();
			DrawServerPrimitivesServerWorld.Reset();
		}

		UE_LOGF(LogNetworkPrediction, Display, "np.Debug.DrawServerPrimitives.Enabled %ls.", bEnable ? TEXT("enabled") : TEXT("disabled"));
	}
#endif // ENABLE_DRAW_DEBUG

	static void PrintState()
	{
		UE_LOGF(LogNetworkPrediction, Display, "Network Prediction state:");

		bool bFoundWorld = false;
		for (TObjectIterator<UNetworkPredictionWorldManager> It; It; ++It)
		{
			const UNetworkPredictionWorldManager* WorldManager = *It;
			const UWorld* World = WorldManager->GetWorld();
			if (WorldManager->IsTemplate() || !IsValid(WorldManager) || !IsValid(World) || World->bIsTearingDown)
			{
				continue;
			}

			bFoundWorld = true;

			TStringBuilder<256> Simulations;
			for (const TPair<FString, int32>& Count : WorldManager->GetActiveSimulationCounts())
			{
				Simulations.Appendf(TEXT("%s%s=%d"), Simulations.Len() > 0 ? TEXT(", ") : TEXT(""), *Count.Key, Count.Value);
			}

			UE_LOGF(LogNetworkPrediction, Display, "\tWorld %ls (%ls): simulations: %ls", *World->GetName(), *ToString(World->GetNetMode()), Simulations.Len() > 0 ? Simulations.ToString() : TEXT("none"));
		}

		if (!bFoundWorld)
		{
			UE_LOGF(LogNetworkPrediction, Display, "\tNo world has a Network Prediction world manager.");
		}

		TArray<TPair<FString, FString>> Variables;
		IConsoleManager::Get().ForEachConsoleObjectThatStartsWith(FConsoleObjectVisitor::CreateLambda([&Variables](const TCHAR* Name, IConsoleObject* Object)
		{
			if (const IConsoleVariable* Variable = Object->AsVariable())
			{
				Variables.Emplace(Name, Variable->GetString());
			}
		}), TEXT("np."));
		Variables.Sort([](const TPair<FString, FString>& A, const TPair<FString, FString>& B) { return A.Key < B.Key; });

		for (const TPair<FString, FString>& Variable : Variables)
		{
			UE_LOGF(LogNetworkPrediction, Display, "\t%ls = %ls", *Variable.Key, *Variable.Value);
		}
	}
}

#if ENABLE_DRAW_DEBUG
static int32 GNetworkPredictionDrawServerPrimitives = 0;
static FAutoConsoleVariableRef CVarNetworkPredictionDrawServerPrimitives(
	TEXT("np.Debug.DrawServerPrimitives.Enabled"),
	GNetworkPredictionDrawServerPrimitives,
	TEXT("1 draws a purple box in each client world around every server actor with a primitive component. Needs the server and client worlds in the same process, such as PIE. 0 stops. np.Debug.DrawServerPrimitives toggles it."),
	FConsoleVariableDelegate::CreateStatic(&UE::NetworkPrediction::Private::OnDrawServerPrimitivesChanged),
	ECVF_Cheat);

static FAutoConsoleCommand NetworkPredictionDrawServerPrimitivesCmd(
	TEXT("np.Debug.DrawServerPrimitives"),
	TEXT("Toggles np.Debug.DrawServerPrimitives.Enabled."),
	FConsoleCommandDelegate::CreateLambda([]()
	{
		CVarNetworkPredictionDrawServerPrimitives->Set(GNetworkPredictionDrawServerPrimitives == 0 ? 1 : 0, ECVF_SetByConsole);
	}));
#endif // ENABLE_DRAW_DEBUG

static FAutoConsoleCommand NetworkPredictionPrintStateCmd(
	TEXT("np.Debug.PrintState"),
	TEXT("Logs every world's active Network Prediction simulations per ModelDef (0 once all of a ModelDef's simulations have unregistered) and the current value of every np.* console variable. np.* variables that are compiled out (Shipping and Test) are not listed."),
	FConsoleCommandDelegate::CreateStatic(&UE::NetworkPrediction::Private::PrintState));
