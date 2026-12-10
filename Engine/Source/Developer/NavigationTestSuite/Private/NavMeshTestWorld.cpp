// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NavMeshTestWorld.h"
#include "Misc/AutomationTest.h"

#if WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR

#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationData.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "Tests/AutomationEditorCommon.h"
#include "UObject/UObjectIterator.h"
#include "Misc/ConfigCacheIni.h"
#include "ActorFactories/ActorFactory.h"
#include "Builders/CubeBuilder.h"

namespace UE::Navigation::NavMeshTestUtils
{

FNavMeshTestEnvironment::~FNavMeshTestEnvironment()
{
	for (int32 i = SavedConfigValues.Num() - 1; i >= 0; --i)
	{
		const FSavedConfigEntry& Entry = SavedConfigValues[i];
		if (!Entry.bExisted)
		{
			GConfig->RemoveKey(*Entry.Section, *Entry.Key, GEngineIni);
		}
		else
		{
			GConfig->SetString(*Entry.Section, *Entry.Key, *Entry.OldValue, GEngineIni);
		}
	}
}

void FNavMeshTestEnvironment::SaveAndSetConfig(const FString& Section, const FString& Key, const FString& NewValue)
{
	FString OldValue;
	const bool bExisted = GConfig->GetString(*Section, *Key, OldValue, GEngineIni);
	SavedConfigValues.Add({ Section, Key, OldValue, bExisted });
	GConfig->SetString(*Section, *Key, *NewValue, GEngineIni);
}

bool FNavMeshTestEnvironment::SpawnTestGeometry(FAutomationTestBase& Test)
{
	// NavMeshBoundsVolume defines the generation area.
	UCubeBuilder* CubeBuilder = NewObject<UCubeBuilder>();
	CubeBuilder->X = static_cast<float>(FloorHalfExtent.X) * 2.f;
	CubeBuilder->Y = static_cast<float>(FloorHalfExtent.Y) * 2.f;
	CubeBuilder->Z = 400.f;
	
	ANavMeshBoundsVolume* BoundsVolume = World->SpawnActor<ANavMeshBoundsVolume>();
	if (!BoundsVolume)
	{
		Test.AddError(TEXT("Failed to spawn ANavMeshBoundsVolume"));
		return false;
	}
	UActorFactory::CreateBrushForVolumeActor(BoundsVolume, CubeBuilder);

	// Flat floor.
	AActor* FloorActor = World->SpawnActor<AActor>();
	if (!FloorActor)
	{
		Test.AddError(TEXT("Failed to spawn floor actor"));
		return false;
	}
	
	UBoxComponent* Floor = NewObject<UBoxComponent>(FloorActor, TEXT("FloorBox"));
	Floor->SetBoxExtent(FloorHalfExtent);
	Floor->SetWorldLocation(FVector::ZeroVector);
	Floor->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	Floor->SetMobility(EComponentMobility::Static);
	FloorActor->SetRootComponent(Floor);
	Floor->RegisterComponent();

	// Box obstacles.
	struct FObstacleDefinition
	{
		FVector Location;
		FRotator Rotation;
		FVector HalfExtent;
	};
	
	const FObstacleDefinition Obstacles[] =
	{
		{ FVector( 800.f,  800.f, 80.f), FRotator(0.f, 25.f, 0.f), FVector(200.f, 200.f, 80.f) },
		{ FVector(-900.f,  700.f, 80.f), FRotator(0.f, 50.f, 0.f), FVector(250.f, 150.f, 80.f) },
		{ FVector( 600.f, -900.f, 80.f), FRotator(0.f, 70.f, 0.f), FVector(180.f, 250.f, 80.f) },
		{ FVector(-700.f, -600.f, 80.f), FRotator(0.f, 15.f, 0.f), FVector(220.f, 180.f, 80.f) },
		{ FVector(1200.f,  400.f, 80.f), FRotator(0.f, 40.f, 0.f), FVector(300.f, 120.f, 80.f) },
	};
	
	for (const FObstacleDefinition& Definition : Obstacles)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		if (Actor)
		{
			UBoxComponent* Box = NewObject<UBoxComponent>(Actor, NAME_None);
			Box->SetBoxExtent(Definition.HalfExtent);
			Box->SetWorldLocationAndRotation(Definition.Location, Definition.Rotation);
			Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			Box->SetMobility(EComponentMobility::Static);
			Actor->SetRootComponent(Box);
			Box->RegisterComponent();
		}
	}

	// Capsule obstacles.
	struct FCylinderDefinition
	{
		FVector Location;
		float Radius;
		float HalfHeight;
	};
	
	const FCylinderDefinition Cylinders[] =
	{
		{ FVector( 400.f,  600.f, 100.f), 120.f, 100.f },
		{ FVector(-500.f, -900.f,  60.f),  80.f,  60.f },
		{ FVector(1000.f, -500.f, 150.f), 200.f, 150.f },
		{ FVector(-1200.f, 300.f,  80.f), 100.f,  80.f },
		{ FVector( 300.f,-1300.f, 120.f), 150.f, 120.f },
	};
	
	for (const FCylinderDefinition& Definition : Cylinders)
	{
		AActor* Actor = World->SpawnActor<AActor>();
		if (Actor)
		{
			UCapsuleComponent* Cap = NewObject<UCapsuleComponent>(Actor, NAME_None);
			Cap->SetCapsuleSize(Definition.Radius, Definition.HalfHeight);
			Cap->SetWorldLocation(Definition.Location);
			Cap->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			Cap->SetMobility(EComponentMobility::Static);
			Actor->SetRootComponent(Cap);
			Cap->RegisterComponent();
		}
	}

	return true;
}

bool FNavMeshTestEnvironment::Setup(FAutomationTestBase& Test)
{
	const FString NavSysSection = TEXT("/Script/NavigationSystem.NavigationSystemV1");
	const FString NavMeshSection = TEXT("/Script/NavigationSystem.RecastNavMesh");
	SaveAndSetConfig(NavSysSection, TEXT("DefaultAgentName"), TEXT("Default"));
	SaveAndSetConfig(NavSysSection, TEXT("bAllowClientSideNavigation"), TEXT("true"));
	SaveAndSetConfig(NavSysSection, TEXT("SupportedAgents"),
		TEXT("(Name=\"Default\",Color=(R=38,G=75,B=0,A=164),DefaultQueryExtent=(X=50,Y=50,Z=250),")
		TEXT("NavDataClass=/Script/NavigationSystem.RecastNavMesh,AgentRadius=35.0,AgentHeight=144.0,AgentStepHeight=-1.0)"));
	SaveAndSetConfig(NavMeshSection, TEXT("RuntimeGeneration"), TEXT("Dynamic"));

	World = FAutomationEditorCommonUtils::CreateNewMap();
	if (!World)
	{
		Test.AddError(TEXT("CreateNewMap() returned null"));
		return false;
	}

	NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	if (!NavSys)
	{
		Test.AddError(TEXT("NavigationSystem is null"));
		return false;
	}

	// Add elements to the world.
	if (!SpawnTestGeometry(Test))
	{
		return false;
	}

	constexpr uint8 AllBuildLocks =
		ENavigationBuildLock::NoUpdateInEditor
		| ENavigationBuildLock::NoUpdateInPIE
		| ENavigationBuildLock::InitialLock
		| ENavigationBuildLock::Custom
		| ENavigationBuildLock::AsyncLoadLock;
	NavSys->RemoveNavigationBuildLock(AllBuildLocks, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);
	
	// Advance frame counter so deferred component registration flushes during tick.
	GFrameCounter++;
	NavSys->Tick(0.01f);

	NavMesh = nullptr;
	for (TObjectIterator<ARecastNavMesh> Iterator; Iterator; ++Iterator)
	{
		if (Iterator->GetWorld() == World)
		{
			NavMesh = *Iterator;
			break;
		}
	}
	if (!NavMesh)
	{
		Test.AddError(TEXT("No ARecastNavMesh found after tick"));
		return false;
	}

	NavSys->Build();

	if (NavMesh->GetNumActiveTiles() == 0)
	{
		Test.AddError(TEXT("NavMesh has 0 tiles"));
		return false;
	}

	// Find a deterministic walkable point.
	FNavLocation ProjectedOrigin;
	const FVector ProjectQuery(0.f, 0.f, static_cast<float>(FloorHalfExtent.Z) + 50.f);
	const FVector ProjectExtent(100.f, 100.f, 500.f);
	if (!NavMesh->ProjectPoint(ProjectQuery, ProjectedOrigin, ProjectExtent))
	{
		Test.AddError(TEXT("ProjectPoint failed at center - navmesh may not cover origin"));
		return false;
	}
	NavMeshOrigin = ProjectedOrigin.Location;

	return true;
}

bool FNavMeshTestEnvironment::IsPointOnNavMesh(const FVector& Point) const
{
	if (!NavMesh)
	{
		return false;
	}
	FNavLocation OutLocation;
	const FVector Extent(50.f, 50.f, 250.f);
	return NavMesh->ProjectPoint(Point, OutLocation, Extent);
}

} // namespace UE::Navigation::NavMeshTestUtils

#endif // WITH_AUTOMATION_TESTS && WITH_RECAST && WITH_EDITOR
