// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/PCGTestsCommon.h"

#if WITH_EDITOR && WITH_RECAST && WITH_AUTOMATION_TESTS

#include "PCGComponent.h"
#include "PCGContext.h"
#include "PCGPin.h"
#include "Data/PCGBasePointData.h"
#include "Data/PCGVolumeData.h"
#include "Elements/PCGNavigationMeshSampler.h"
#include "Elements/PCGSurfaceSampler.h"
#include "Metadata/PCGMetadata.h"
#include "Metadata/PCGMetadataAttributeTpl.h"

#include "NavigationSystem.h"
#include "ActorFactories/ActorFactory.h"
#include "Builders/CubeBuilder.h"
#include "Components/BoxComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "Misc/ConfigCacheIni.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavMesh/RecastNavMesh.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UObjectIterator.h"

namespace PCGNavigationMeshSamplerTest
{
	const FName NavAreaAttributeName = TEXT("NavArea");
	const FName NavIslandIdAttributeName = TEXT("NavIslandID");
	const FName NavIslandAreaAttributeName = TEXT("NavIslandArea");
	const FName NavEdgeDistanceAttributeName = TEXT("NavEdgeDistance");
	const FName NavEdgeDirectionAttributeName = TEXT("NavEdgeDirection");

	struct FFloor
	{
		FVector Center = FVector::ZeroVector;
		FVector HalfExtent = FVector::ZeroVector;
		FRotator Rotation = FRotator::ZeroRotator;
	};

	/** 20 m and 10 m square floors with a 20 m gap between them, so the navmesh has two islands. */
	const FFloor MainFloor{ FVector::ZeroVector, FVector(1000.0, 1000.0, 10.0) };
	const FFloor SideFloor{ FVector(3500.0, 0.0, 0.0), FVector(500.0, 500.0, 10.0) };
	constexpr double FloorTopZ = 10.0;
	constexpr double GapCenterX = 2000.0;

	const FBox MainFloorInnerBox(FVector(-500.0, -500.0, -100.0), FVector(500.0, 500.0, 200.0));
	const FBox MainFloorBox(FVector(-1100.0, -1100.0, -100.0), FVector(1100.0, 1100.0, 200.0));
	const FBox BothFloorsBox(FVector(-1100.0, -1100.0, -100.0), FVector(4100.0, 1100.0, 200.0));

	/** Transient world, separate from the editor world, holding the given floors and a built navmesh. The navigation config it changes is restored on destruction. */
	class FNavMeshWorld
	{
	public:
		~FNavMeshWorld()
		{
			if (World)
			{
				// Without it, the crowd manager tries to rebuild when the navmesh unregisters and warns that it found none.
				World->BeginTearingDown();
				World->DestroyWorld(/*bInformEngineOfWorld=*/false);
			}

			for (int32 Index = SavedConfigValues.Num() - 1; Index >= 0; --Index)
			{
				const FSavedConfigValue& Saved = SavedConfigValues[Index];
				if (Saved.bExisted)
				{
					GConfig->SetString(*Saved.Section, *Saved.Key, *Saved.Value, GEngineIni);
				}
				else
				{
					GConfig->RemoveKey(*Saved.Section, *Saved.Key, GEngineIni);
				}
			}
		}

		bool Setup(FAutomationTestBase& Test, TConstArrayView<FFloor> Floors)
		{
			const TCHAR* NavigationSystemSection = TEXT("/Script/NavigationSystem.NavigationSystemV1");
			const TCHAR* RecastNavMeshSection = TEXT("/Script/NavigationSystem.RecastNavMesh");
			SetConfig(NavigationSystemSection, TEXT("DefaultAgentName"), TEXT("Default"));
			SetConfig(NavigationSystemSection, TEXT("SupportedAgents"),
				TEXT("(Name=\"Default\",Color=(R=38,G=75,B=0,A=164),DefaultQueryExtent=(X=50,Y=50,Z=250),")
				TEXT("NavDataClass=/Script/NavigationSystem.RecastNavMesh,AgentRadius=35.0,AgentHeight=144.0,AgentStepHeight=-1.0)"));
			SetConfig(RecastNavMeshSection, TEXT("RuntimeGeneration"), TEXT("Dynamic"));

			UWorld::InitializationValues InitializationValues;
			InitializationValues.InitializeScenes(false)
				.AllowAudioPlayback(false)
				.RequiresHitProxies(false)
				.CreatePhysicsScene(false)
				.CreateNavigation(true)
				.CreateAISystem(false)
				.SetTransactional(false);

			const FName WorldName = MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("PCGNavigationMeshSamplerTestWorld"));
			World = UWorld::CreateWorld(EWorldType::Editor, /*bInformEngineOfWorld=*/false, WorldName, GetTransientPackage(), /*bAddToRoot=*/true, ERHIFeatureLevel::Num, &InitializationValues);

			// InitWorld only creates the navigation system; initialize it for the editor like UEditorEngine::NewMap does.
			FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::EditorMode);

			NavigationSystem = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			if (!NavigationSystem)
			{
				Test.AddError(TEXT("The new map has no navigation system."));
				return false;
			}

			if (Floors.IsEmpty())
			{
				return true;
			}

			FBox FloorsBounds(EForceInit::ForceInit);
			for (const FFloor& Floor : Floors)
			{
				if (!SpawnFloor(Floor))
				{
					Test.AddError(TEXT("Failed to spawn a floor."));
					return false;
				}

				FloorsBounds += FBox(-Floor.HalfExtent, Floor.HalfExtent).TransformBy(FTransform(Floor.Rotation, Floor.Center));
			}

			const FBox VolumeBounds = FloorsBounds.ExpandBy(FVector(100.0, 100.0, 300.0));
			ANavMeshBoundsVolume* BoundsVolume = World->SpawnActor<ANavMeshBoundsVolume>(VolumeBounds.GetCenter(), FRotator::ZeroRotator);
			if (!BoundsVolume)
			{
				Test.AddError(TEXT("Failed to spawn the navmesh bounds volume."));
				return false;
			}

			UCubeBuilder* CubeBuilder = NewObject<UCubeBuilder>();
			const FVector VolumeSize = VolumeBounds.GetSize();
			CubeBuilder->X = static_cast<float>(VolumeSize.X);
			CubeBuilder->Y = static_cast<float>(VolumeSize.Y);
			CubeBuilder->Z = static_cast<float>(VolumeSize.Z);
			UActorFactory::CreateBrushForVolumeActor(BoundsVolume, CubeBuilder);

			constexpr uint8 AllBuildLocks = ENavigationBuildLock::NoUpdateInEditor
				| ENavigationBuildLock::NoUpdateInPIE
				| ENavigationBuildLock::InitialLock
				| ENavigationBuildLock::Custom
				| ENavigationBuildLock::AsyncLoadLock;
			NavigationSystem->RemoveNavigationBuildLock(AllBuildLocks, UNavigationSystemV1::ELockRemovalRebuildAction::NoRebuild);

			// The navigation system only flushes deferred component registration when it ticks on a new frame.
			GFrameCounter++;
			NavigationSystem->Tick(0.01f);

			for (TObjectIterator<ARecastNavMesh> It; It; ++It)
			{
				if (It->GetWorld() == World)
				{
					NavMesh = *It;
					break;
				}
			}

			if (!NavMesh)
			{
				Test.AddError(TEXT("No Recast navmesh was created."));
				return false;
			}

			NavigationSystem->Build();

			if (NavMesh->GetNumActiveTiles() == 0)
			{
				Test.AddError(TEXT("The navmesh has no tiles after the build."));
				return false;
			}

			return true;
		}

		UWorld* World = nullptr;
		UNavigationSystemV1* NavigationSystem = nullptr;
		ARecastNavMesh* NavMesh = nullptr;

	private:
		void SetConfig(const TCHAR* Section, const TCHAR* Key, const TCHAR* Value)
		{
			FSavedConfigValue& Saved = SavedConfigValues.Emplace_GetRef();
			Saved.Section = Section;
			Saved.Key = Key;
			Saved.bExisted = GConfig->GetString(Section, Key, Saved.Value, GEngineIni);
			GConfig->SetString(Section, Key, Value, GEngineIni);
		}

		bool SpawnFloor(const FFloor& Floor)
		{
			AActor* FloorActor = World->SpawnActor<AActor>();
			if (!FloorActor)
			{
				return false;
			}

			UBoxComponent* Box = NewObject<UBoxComponent>(FloorActor, TEXT("Floor"));
			Box->SetBoxExtent(Floor.HalfExtent);
			Box->SetWorldLocationAndRotation(Floor.Center, Floor.Rotation);
			Box->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
			Box->SetMobility(EComponentMobility::Static);
			FloorActor->SetRootComponent(Box);
			Box->RegisterComponent();
			return true;
		}

		struct FSavedConfigValue
		{
			FString Section;
			FString Key;
			FString Value;
			bool bExisted = false;
		};

		TArray<FSavedConfigValue> SavedConfigValues;
	};

	/** PCG component on an actor whose bounds are InBounds. Its box neither collides nor affects navigation. */
	UPCGComponent* SpawnSourceComponent(UWorld* World, const FBox& InBounds)
	{
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.ObjectFlags = RF_Transient;
		AActor* Actor = World->SpawnActor<AActor>(SpawnParameters);
		check(Actor);

		UBoxComponent* Box = NewObject<UBoxComponent>(Actor, TEXT("Bounds"), RF_Transient);
		Box->SetBoxExtent(InBounds.GetExtent());
		Box->SetWorldLocation(InBounds.GetCenter());
		Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Box->SetCanEverAffectNavigation(false);
		Actor->SetRootComponent(Box);
		Box->RegisterComponent();

		UPCGComponent* Component = NewObject<UPCGComponent>(Actor, TEXT("PCG"), RF_Transient);
		// Parsed, the box would become primitive data, which samples through collision; unparsed, the self data is the actor bounds.
		Component->bParseActorComponents = false;
		Actor->AddInstanceComponent(Component);
		Component->RegisterComponent();
		Component->SetIsPartitioned(false);
		return Component;
	}

	UPCGVolumeData* MakeBoxShape(const FBox& InBounds)
	{
		UPCGVolumeData* VolumeData = NewObject<UPCGVolumeData>();
		VolumeData->Initialize(InBounds);
		return VolumeData;
	}

	UPCGNavigationMeshSamplerSettings* MakeSettings()
	{
		UPCGNavigationMeshSamplerSettings* Settings = NewObject<UPCGNavigationMeshSamplerSettings>();
		Settings->Seed = 42;
		return Settings;
	}

	FPCGDataCollection MakeInputData(UPCGSettings* InSettings, const UPCGData* InBoundingShape)
	{
		FPCGDataCollection InputData;

		FPCGTaggedData& SettingsData = InputData.TaggedData.Emplace_GetRef();
		SettingsData.Data = InSettings;
		SettingsData.Pin = FName(TEXT("Settings"));

		if (InBoundingShape)
		{
			FPCGTaggedData& BoundingShapeData = InputData.TaggedData.Emplace_GetRef();
			BoundingShapeData.Data = InBoundingShape;
			BoundingShapeData.Pin = PCGSurfaceSamplerConstants::BoundingShapeLabel;
		}

		return InputData;
	}

	/** Keeps the context alive, as it owns the output data. */
	struct FRun
	{
		FPCGDataCollection InputData;
		FPCGElementPtr Element;
		TUniquePtr<FPCGContext> Context;
		int32 NumOutputs = 0;
		const UPCGBasePointData* Output = nullptr;
	};

	TUniquePtr<FRun> Run(UPCGNavigationMeshSamplerSettings* InSettings, UPCGComponent* InSourceComponent, const UPCGData* InBoundingShape = nullptr)
	{
		TUniquePtr<FRun> Result = MakeUnique<FRun>();
		Result->InputData = MakeInputData(InSettings, InBoundingShape);
		Result->Element = InSettings->GetElement();
		Result->Context = PCGTestsCommon::InitializeTestContext(Result->Element.Get(), Result->InputData, InSourceComponent, nullptr);

		while (!Result->Element->Execute(Result->Context.Get()))
		{
		}

		const TArray<FPCGTaggedData>& Outputs = Result->Context->OutputData.GetAllInputs();
		Result->NumOutputs = Outputs.Num();
		Result->Output = Outputs.Num() == 1 ? Cast<UPCGBasePointData>(Outputs[0].Data) : nullptr;
		return Result;
	}

	TArray<FVector> GetPositions(const UPCGBasePointData* PointData)
	{
		const TConstPCGValueRange<FTransform> Transforms = PointData->GetConstTransformValueRange();
		TArray<FVector> Positions;
		Positions.Reserve(Transforms.Num());
		for (int32 Index = 0; Index < Transforms.Num(); ++Index)
		{
			Positions.Add(Transforms[Index].GetLocation());
		}

		return Positions;
	}

	/** Empty when the attribute does not exist. */
	template <typename T>
	TArray<T> GetAttributeValues(const UPCGBasePointData* PointData, FName AttributeName)
	{
		TArray<T> Values;
		const FPCGMetadataAttribute<T>* Attribute = PointData->ConstMetadata()->GetConstTypedAttribute<T>(AttributeName);
		if (!Attribute)
		{
			return Values;
		}

		const TConstPCGValueRange<PCGMetadataEntryKey> EntryKeys = PointData->GetConstMetadataEntryValueRange();
		Values.Reserve(EntryKeys.Num());
		for (int32 Index = 0; Index < EntryKeys.Num(); ++Index)
		{
			Values.Add(Attribute->GetValueFromItemKey(EntryKeys[Index]));
		}

		return Values;
	}

	/** Walkable area of a square floor, in square meters, once Recast has eroded its border by the agent radius. */
	double GetErodedFloorArea(const FFloor& Floor, double AgentRadius)
	{
		return FMath::Square(2.0 * (Floor.HalfExtent.X - AgentRadius)) / 10000.0;
	}
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_Pins, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.Pins", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_Pins::RunTest(const FString& Parameters)
{
	const UPCGNavigationMeshSamplerSettings* Settings = GetDefault<UPCGNavigationMeshSamplerSettings>();

	const TArray<FPCGPinProperties> InputPins = Settings->AllInputPinProperties();
	const FPCGPinProperties* BoundingShapePin = InputPins.FindByPredicate([](const FPCGPinProperties& Pin) { return Pin.Label == PCGSurfaceSamplerConstants::BoundingShapeLabel; });
	UTEST_NOT_NULL("Bounding Shape input pin", BoundingShapePin);
	UTEST_TRUE("Bounding Shape pin accepts spatial data", BoundingShapePin->AllowedTypes == EPCGDataType::Spatial);
	UTEST_TRUE("Bounding Shape pin accepts multiple connections", BoundingShapePin->AllowsMultipleConnections());

	const TArray<FPCGPinProperties> OutputPins = Settings->AllOutputPinProperties();
	UTEST_EQUAL("Output pin count", OutputPins.Num(), 1);
	UTEST_TRUE("Output pin label", OutputPins[0].Label == PCGPinConstants::DefaultOutputLabel);
	UTEST_TRUE("Output pin type", OutputPins[0].AllowedTypes == EPCGDataType::Point);

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_Flags, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.Flags", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_Flags::RunTest(const FString& Parameters)
{
	UPCGNavigationMeshSamplerSettings* Settings = PCGNavigationMeshSamplerTest::MakeSettings();

	UTEST_TRUE("Uses the seed", Settings->UseSeed());
	UTEST_FALSE("Not culled when unwired, the execution source bounds are used instead", Settings->CanCullTaskIfUnwired());

	const FPCGElementPtr Element = Settings->GetElement();
	UTEST_FALSE("Not cacheable, the navmesh is not part of the settings CRC", Element->IsCacheable(Settings));

	UPCGPin* BoundingShapePin = NewObject<UPCGPin>();
	BoundingShapePin->Properties.Label = PCGSurfaceSamplerConstants::BoundingShapeLabel;
	UTEST_TRUE("Bounding Shape pin is used when bounded", Settings->IsPinUsedByNodeExecution(BoundingShapePin));

	Settings->bUnbounded = true;
	UTEST_FALSE("Bounding Shape pin is unused when unbounded", Settings->IsPinUsedByNodeExecution(BoundingShapePin));

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_NoWorld, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.NoWorld", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_NoWorld::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	AddExpectedMessagePlain(TEXT("Skipped - no world to sample."), ELogVerbosity::Warning);

	const TUniquePtr<FRun> Result = Run(MakeSettings(), /*InSourceComponent=*/nullptr, MakeBoxShape(MainFloorInnerBox));

	UTEST_EQUAL("Output count", Result->NumOutputs, 1);
	UTEST_NOT_NULL("Output is point data", Result->Output);
	UTEST_EQUAL("Point count", Result->Output->GetNumPoints(), 0);

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_NoNavMesh, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.NoNavMesh", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_NoNavMesh::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("World setup", NavMeshWorld.Setup(*this, {}));

	AddExpectedMessagePlain(TEXT("no Recast navmesh found in the world"), ELogVerbosity::Warning);

	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorInnerBox);
	const TUniquePtr<FRun> Result = Run(MakeSettings(), SourceComponent);

	UTEST_EQUAL("Output count", Result->NumOutputs, 1);
	UTEST_NOT_NULL("Output is point data", Result->Output);
	UTEST_EQUAL("Point count", Result->Output->GetNumPoints(), 0);

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_InvalidBounds, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.InvalidBounds", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_InvalidBounds::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("World setup", NavMeshWorld.Setup(*this, {}));

	AddExpectedMessagePlain(TEXT("the bounding shape has no valid bounds"), ELogVerbosity::Warning);

	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorInnerBox);
	const TUniquePtr<FRun> Result = Run(MakeSettings(), SourceComponent, PCGTestsCommon::CreateEmptyBasePointData());

	UTEST_EQUAL("Output count", Result->NumOutputs, 1);
	UTEST_NOT_NULL("Output is point data", Result->Output);
	UTEST_EQUAL("Point count", Result->Output->GetNumPoints(), 0);

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_SamplesInsideBoundingShape, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.SamplesInsideBoundingShape", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_SamplesInsideBoundingShape::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor, SideFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	Settings->PointsPerSquareMeter = 4.0;

	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorInnerBox);
	const TUniquePtr<FRun> Result = Run(Settings, SourceComponent, MakeBoxShape(MainFloorInnerBox));

	UTEST_EQUAL("Output count", Result->NumOutputs, 1);
	UTEST_NOT_NULL("Output is point data", Result->Output);

	const double ExpectedCount = Settings->PointsPerSquareMeter * MainFloorInnerBox.GetSize().X * MainFloorInnerBox.GetSize().Y / 10000.0;
	const int32 NumPoints = Result->Output->GetNumPoints();
	UTEST_TRUE(*FString::Printf(TEXT("Point count %d is within 15%% of density x area (%.0f)"), NumPoints, ExpectedCount), FMath::Abs(NumPoints - ExpectedCount) <= 0.15 * ExpectedCount);

	int32 NumOutsideShape = 0;
	int32 NumOffSurface = 0;
	for (const FVector& Position : GetPositions(Result->Output))
	{
		if (!MainFloorInnerBox.IsInsideOrOnXY(Position))
		{
			++NumOutsideShape;
		}

		if (Position.Z < FloorTopZ - 20.0 || Position.Z > FloorTopZ + 60.0)
		{
			++NumOffSurface;
		}
	}

	UTEST_EQUAL("Points outside the bounding shape", NumOutsideShape, 0);
	UTEST_EQUAL("Points away from the floor surface", NumOffSurface, 0);

	const TConstPCGValueRange<float> Densities = Result->Output->GetConstDensityValueRange();
	int32 NumNotFullDensity = 0;
	for (int32 Index = 0; Index < Densities.Num(); ++Index)
	{
		if (!FMath::IsNearlyEqual(Densities[Index], 1.0f))
		{
			++NumNotFullDensity;
		}
	}

	UTEST_EQUAL("Points with a density other than the box shape's", NumNotFullDensity, 0);

	const TArray<int32> AreaIds = GetAttributeValues<int32>(Result->Output, NavAreaAttributeName);
	UTEST_EQUAL("NavArea value count", AreaIds.Num(), NumPoints);
	UTEST_TRUE("The flat floor is a single non-null area", AreaIds.Num() > 0 && AreaIds[0] != 0 && !AreaIds.ContainsByPredicate([&AreaIds](int32 AreaId) { return AreaId != AreaIds[0]; }));

	const TArray<double> EdgeDistances = GetAttributeValues<double>(Result->Output, NavEdgeDistanceAttributeName);
	UTEST_EQUAL("NavEdgeDistance value count", EdgeDistances.Num(), NumPoints);
	UTEST_FALSE("Edge distances lie in [0, MaxEdgeSearchDistance]", EdgeDistances.ContainsByPredicate([Settings](double Distance) { return Distance < 0.0 || Distance > Settings->MaxEdgeSearchDistance; }));
	UTEST_FALSE("Edge direction is off by default", Result->Output->ConstMetadata()->HasAttribute(NavEdgeDirectionAttributeName));

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_Deterministic, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.Deterministic", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_Deterministic::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorBox);
	UPCGVolumeData* BoundingShape = MakeBoxShape(MainFloorBox);

	const TUniquePtr<FRun> FirstResult = Run(Settings, SourceComponent, BoundingShape);
	const TUniquePtr<FRun> SecondResult = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("First output", FirstResult->Output);
	UTEST_NOT_NULL("Second output", SecondResult->Output);

	const TArray<FVector> FirstPositions = GetPositions(FirstResult->Output);
	UTEST_TRUE("Points were generated", FirstPositions.Num() > 0);
	UTEST_TRUE("Same seed gives the same points", FirstPositions == GetPositions(SecondResult->Output));
	UTEST_TRUE("Same seed gives the same edge distances", GetAttributeValues<double>(FirstResult->Output, NavEdgeDistanceAttributeName) == GetAttributeValues<double>(SecondResult->Output, NavEdgeDistanceAttributeName));

	Settings->Seed = 1234;
	const TUniquePtr<FRun> OtherSeedResult = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("Other seed output", OtherSeedResult->Output);
	UTEST_FALSE("A different seed gives different points", FirstPositions == GetPositions(OtherSeedResult->Output));

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_ZeroDensityKeepsSchema, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.ZeroDensityKeepsSchema", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_ZeroDensityKeepsSchema::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	Settings->PointsPerSquareMeter = 0.0;

	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorBox);
	const TUniquePtr<FRun> Result = Run(Settings, SourceComponent, MakeBoxShape(MainFloorBox));

	UTEST_EQUAL("Output count", Result->NumOutputs, 1);
	UTEST_NOT_NULL("Output is point data", Result->Output);
	UTEST_EQUAL("Point count", Result->Output->GetNumPoints(), 0);

	const UPCGMetadata* Metadata = Result->Output->ConstMetadata();
	UTEST_TRUE("NavArea exists", Metadata->HasAttribute(NavAreaAttributeName));
	UTEST_TRUE("NavEdgeDistance exists", Metadata->HasAttribute(NavEdgeDistanceAttributeName));
	UTEST_TRUE("NavIslandID exists", Metadata->HasAttribute(NavIslandIdAttributeName));
	UTEST_TRUE("NavIslandArea exists", Metadata->HasAttribute(NavIslandAreaAttributeName));
	UTEST_FALSE("NavEdgeDirection is off by default", Metadata->HasAttribute(NavEdgeDirectionAttributeName));

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_ExecutionSourceBounds, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.ExecutionSourceBounds", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_ExecutionSourceBounds::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	Settings->PointsPerSquareMeter = 4.0;

	const FBox SourceBounds(FVector(-100.0, -300.0, -100.0), FVector(500.0, 300.0, 200.0));
	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, SourceBounds);
	const TUniquePtr<FRun> Result = Run(Settings, SourceComponent);

	UTEST_EQUAL("Output count", Result->NumOutputs, 1);
	UTEST_NOT_NULL("Output is point data", Result->Output);

	const double ExpectedCount = Settings->PointsPerSquareMeter * SourceBounds.GetSize().X * SourceBounds.GetSize().Y / 10000.0;
	const int32 NumPoints = Result->Output->GetNumPoints();
	UTEST_TRUE(*FString::Printf(TEXT("Point count %d is within 25%% of density x source area (%.0f)"), NumPoints, ExpectedCount), FMath::Abs(NumPoints - ExpectedCount) <= 0.25 * ExpectedCount);
	UTEST_FALSE("No point outside the execution source bounds", GetPositions(Result->Output).ContainsByPredicate([&SourceBounds](const FVector& Position) { return !SourceBounds.IsInsideOrOnXY(Position); }));

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_Islands, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.Islands", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_Islands::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor, SideFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	Settings->PointsPerSquareMeter = 0.5;

	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, BothFloorsBox);
	UPCGVolumeData* BoundingShape = MakeBoxShape(BothFloorsBox);
	const TUniquePtr<FRun> Result = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("Output is point data", Result->Output);

	const TArray<FVector> Positions = GetPositions(Result->Output);
	const TArray<int32> IslandIds = GetAttributeValues<int32>(Result->Output, NavIslandIdAttributeName);
	const TArray<double> IslandAreas = GetAttributeValues<double>(Result->Output, NavIslandAreaAttributeName);
	UTEST_EQUAL("NavIslandID value count", IslandIds.Num(), Positions.Num());
	UTEST_EQUAL("NavIslandArea value count", IslandAreas.Num(), Positions.Num());

	TSet<int32> MainIslandIds;
	TSet<int32> SideIslandIds;
	TArray<double> MainIslandAreas;
	TArray<double> SideIslandAreas;
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		if (Positions[Index].X < GapCenterX)
		{
			MainIslandIds.Add(IslandIds[Index]);
			MainIslandAreas.Add(IslandAreas[Index]);
		}
		else
		{
			SideIslandIds.Add(IslandIds[Index]);
			SideIslandAreas.Add(IslandAreas[Index]);
		}
	}

	UTEST_EQUAL("The main floor is a single island", MainIslandIds.Num(), 1);
	UTEST_EQUAL("The side floor is a single island", SideIslandIds.Num(), 1);
	UTEST_FALSE("Disconnected floors are different islands", MainIslandIds.Includes(SideIslandIds));

	const double AgentRadius = NavMeshWorld.NavMesh->AgentRadius;
	const double ExpectedMainArea = GetErodedFloorArea(MainFloor, AgentRadius);
	const double ExpectedSideArea = GetErodedFloorArea(SideFloor, AgentRadius);
	UTEST_EQUAL_TOLERANCE("Main island area in m2", MainIslandAreas[0], ExpectedMainArea, 0.05 * ExpectedMainArea);
	UTEST_EQUAL_TOLERANCE("Side island area in m2", SideIslandAreas[0], ExpectedSideArea, 0.05 * ExpectedSideArea);

	Settings->bComputeIslands = false;
	const TUniquePtr<FRun> NoIslandsResult = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("Output without islands", NoIslandsResult->Output);
	UTEST_FALSE("No NavIslandID without islands", NoIslandsResult->Output->ConstMetadata()->HasAttribute(NavIslandIdAttributeName));
	UTEST_FALSE("No NavIslandArea without islands", NoIslandsResult->Output->ConstMetadata()->HasAttribute(NavIslandAreaAttributeName));

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_IslandAreaBeyondBounds, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.IslandAreaBeyondBounds", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_IslandAreaBeyondBounds::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor }));

	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorInnerBox);
	const TUniquePtr<FRun> Result = Run(MakeSettings(), SourceComponent, MakeBoxShape(MainFloorInnerBox));
	UTEST_NOT_NULL("Output is point data", Result->Output);

	const TArray<double> IslandAreas = GetAttributeValues<double>(Result->Output, NavIslandAreaAttributeName);
	UTEST_TRUE("Points were generated", IslandAreas.Num() > 0);

	// The connectivity margin reaches the whole floor, so the island is measured beyond the sampled 10 m square.
	const double ExpectedArea = GetErodedFloorArea(MainFloor, NavMeshWorld.NavMesh->AgentRadius);
	UTEST_EQUAL_TOLERANCE("Island area is the whole floor", IslandAreas[0], ExpectedArea, 0.05 * ExpectedArea);

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_EdgeDistanceAndDirection, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.EdgeDistanceAndDirection", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_EdgeDistanceAndDirection::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	Settings->PointsPerSquareMeter = 1.0;
	Settings->bComputeEdgeDirection = true;

	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorBox);
	UPCGVolumeData* BoundingShape = MakeBoxShape(MainFloorBox);
	const TUniquePtr<FRun> Result = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("Output is point data", Result->Output);

	const TArray<FVector> Positions = GetPositions(Result->Output);
	const TArray<double> EdgeDistances = GetAttributeValues<double>(Result->Output, NavEdgeDistanceAttributeName);
	const TArray<FVector> EdgeDirections = GetAttributeValues<FVector>(Result->Output, NavEdgeDirectionAttributeName);
	UTEST_TRUE("Points were generated", Positions.Num() > 0);
	UTEST_EQUAL("NavEdgeDistance value count", EdgeDistances.Num(), Positions.Num());
	UTEST_EQUAL("NavEdgeDirection value count", EdgeDirections.Num(), Positions.Num());

	// The eroded navmesh border is a square; its corners are rounded by the erosion, so points near them are skipped.
	const double BorderHalfSize = MainFloor.HalfExtent.X - NavMeshWorld.NavMesh->AgentRadius;
	constexpr double DistanceTolerance = 60.0;
	constexpr double CornerMargin = 150.0;
	constexpr double DiagonalMargin = 100.0;

	int32 NumDistancesChecked = 0;
	int32 NumWrongDistances = 0;
	int32 NumDirectionsChecked = 0;
	int32 NumWrongDirections = 0;
	for (int32 Index = 0; Index < Positions.Num(); ++Index)
	{
		const FVector& Position = Positions[Index];
		const double AbsX = FMath::Abs(Position.X);
		const double AbsY = FMath::Abs(Position.Y);
		if (AbsX > BorderHalfSize - CornerMargin && AbsY > BorderHalfSize - CornerMargin)
		{
			continue;
		}

		++NumDistancesChecked;
		const double ExpectedDistance = BorderHalfSize - FMath::Max(AbsX, AbsY);
		if (FMath::Abs(EdgeDistances[Index] - ExpectedDistance) > DistanceTolerance)
		{
			++NumWrongDistances;
		}

		if (FMath::Abs(AbsX - AbsY) < DiagonalMargin)
		{
			continue;
		}

		++NumDirectionsChecked;
		const FVector Outward = AbsX > AbsY ? FVector(FMath::Sign(Position.X), 0.0, 0.0) : FVector(0.0, FMath::Sign(Position.Y), 0.0);
		const FVector& Direction = EdgeDirections[Index];
		if (!FMath::IsNearlyZero(Direction.Z) || !FMath::IsNearlyEqual(Direction.Size(), 1.0, 1e-3) || FVector::DotProduct(Direction, Outward) < 0.9)
		{
			++NumWrongDirections;
		}
	}

	UTEST_TRUE("Edge distances were checked", NumDistancesChecked > 0);
	UTEST_EQUAL("Points whose edge distance is not the distance to the floor border", NumWrongDistances, 0);
	UTEST_TRUE("Edge directions were checked", NumDirectionsChecked > 0);
	UTEST_EQUAL("Points whose edge direction does not point to the nearest border", NumWrongDirections, 0);

	Settings->MaxEdgeSearchDistance = 200.0;
	const TUniquePtr<FRun> CappedResult = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("Capped output", CappedResult->Output);

	const TArray<FVector> CappedPositions = GetPositions(CappedResult->Output);
	const TArray<double> CappedDistances = GetAttributeValues<double>(CappedResult->Output, NavEdgeDistanceAttributeName);
	const TArray<FVector> CappedDirections = GetAttributeValues<FVector>(CappedResult->Output, NavEdgeDirectionAttributeName);
	UTEST_EQUAL("Capped NavEdgeDistance value count", CappedDistances.Num(), CappedPositions.Num());
	UTEST_EQUAL("Capped NavEdgeDirection value count", CappedDirections.Num(), CappedPositions.Num());

	int32 NumFarPoints = 0;
	int32 NumWrongFarPoints = 0;
	for (int32 Index = 0; Index < CappedPositions.Num(); ++Index)
	{
		const double ExpectedDistance = BorderHalfSize - FMath::Max(FMath::Abs(CappedPositions[Index].X), FMath::Abs(CappedPositions[Index].Y));
		if (ExpectedDistance > Settings->MaxEdgeSearchDistance + DistanceTolerance)
		{
			++NumFarPoints;
			if (!FMath::IsNearlyEqual(CappedDistances[Index], Settings->MaxEdgeSearchDistance) || !CappedDirections[Index].IsZero())
			{
				++NumWrongFarPoints;
			}
		}
	}

	UTEST_TRUE("Some points are beyond the search distance", NumFarPoints > 0);
	UTEST_EQUAL("Points beyond the search distance that do not report the cap and a zero direction", NumWrongFarPoints, 0);

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_CustomAgentRadius, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.CustomAgentRadius", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_CustomAgentRadius::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	Settings->PointsPerSquareMeter = 1.0;

	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorBox);
	UPCGVolumeData* BoundingShape = MakeBoxShape(MainFloorBox);

	Settings->CustomAgentRadius = NavMeshWorld.NavMesh->AgentRadius;
	const TUniquePtr<FRun> BaselineResult = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("Baseline output", BaselineResult->Output);
	const int32 BaselineCount = BaselineResult->Output->GetNumPoints();
	UTEST_TRUE("A radius up to the navmesh agent radius reaches the navmesh border", GetAttributeValues<double>(BaselineResult->Output, NavEdgeDistanceAttributeName).ContainsByPredicate([](double Distance) { return Distance < 50.0; }));

	constexpr double ExtraRadius = 200.0;
	Settings->CustomAgentRadius = NavMeshWorld.NavMesh->AgentRadius + ExtraRadius;
	const TUniquePtr<FRun> ErodedResult = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("Eroded output", ErodedResult->Output);

	UTEST_FALSE("No point closer to the border than the extra radius", GetAttributeValues<double>(ErodedResult->Output, NavEdgeDistanceAttributeName).ContainsByPredicate([ExtraRadius](double Distance) { return Distance < ExtraRadius; }));

	const double BorderHalfSize = MainFloor.HalfExtent.X - NavMeshWorld.NavMesh->AgentRadius;
	const double ExpectedRatio = FMath::Square((BorderHalfSize - ExtraRadius) / BorderHalfSize);
	const double Ratio = BaselineCount > 0 ? static_cast<double>(ErodedResult->Output->GetNumPoints()) / BaselineCount : 0.0;
	UTEST_EQUAL_TOLERANCE("Eroded to baseline point ratio follows the eroded area", Ratio, ExpectedRatio, 0.1);

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_Unbounded, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.Unbounded", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_Unbounded::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor, SideFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	Settings->PointsPerSquareMeter = 0.5;
	Settings->bUnbounded = true;

	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorInnerBox);
	const TUniquePtr<FRun> Result = Run(Settings, SourceComponent, MakeBoxShape(MainFloorInnerBox));
	UTEST_NOT_NULL("Output is point data", Result->Output);

	const TArray<FVector> Positions = GetPositions(Result->Output);
	UTEST_TRUE("The ignored bounding shape does not limit the points", Positions.ContainsByPredicate([](const FVector& Position) { return !MainFloorInnerBox.IsInsideOrOnXY(Position); }));
	UTEST_TRUE("The side floor is sampled", Positions.ContainsByPredicate([](const FVector& Position) { return Position.X > GapCenterX; }));

	const double AgentRadius = NavMeshWorld.NavMesh->AgentRadius;
	const double ExpectedCount = Settings->PointsPerSquareMeter * (GetErodedFloorArea(MainFloor, AgentRadius) + GetErodedFloorArea(SideFloor, AgentRadius));
	UTEST_TRUE(*FString::Printf(TEXT("Point count %d is within 20%% of density x navmesh area (%.0f)"), Positions.Num(), ExpectedCount), FMath::Abs(Positions.Num() - ExpectedCount) <= 0.2 * ExpectedCount);

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_AlignToNavMesh, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.AlignToNavMesh", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_AlignToNavMesh::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	const FFloor SlopedFloor{ FVector::ZeroVector, FVector(800.0, 800.0, 10.0), FRotator(20.0, 0.0, 0.0) };
	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { SlopedFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	Settings->PointsPerSquareMeter = 1.0;
	Settings->bAlignToNavMesh = true;

	const FBox SampleBox(FVector(-400.0, -400.0, -400.0), FVector(400.0, 400.0, 400.0));
	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, SampleBox);
	UPCGVolumeData* BoundingShape = MakeBoxShape(SampleBox);

	const TUniquePtr<FRun> AlignedResult = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("Aligned output", AlignedResult->Output);

	const FVector SlopeNormal = SlopedFloor.Rotation.RotateVector(FVector::UpVector);
	const TConstPCGValueRange<FTransform> AlignedTransforms = AlignedResult->Output->GetConstTransformValueRange();
	UTEST_TRUE("Points were generated", AlignedTransforms.Num() > 0);

	int32 NumMisaligned = 0;
	for (int32 Index = 0; Index < AlignedTransforms.Num(); ++Index)
	{
		if (FVector::DotProduct(AlignedTransforms[Index].GetRotation().GetUpVector(), SlopeNormal) < 0.98)
		{
			++NumMisaligned;
		}
	}

	UTEST_EQUAL("Aligned points whose up vector is not the slope normal", NumMisaligned, 0);

	Settings->bAlignToNavMesh = false;
	const TUniquePtr<FRun> UnalignedResult = Run(Settings, SourceComponent, BoundingShape);
	UTEST_NOT_NULL("Unaligned output", UnalignedResult->Output);

	const TConstPCGValueRange<FTransform> UnalignedTransforms = UnalignedResult->Output->GetConstTransformValueRange();
	int32 NumRotated = 0;
	for (int32 Index = 0; Index < UnalignedTransforms.Num(); ++Index)
	{
		if (!UnalignedTransforms[Index].GetRotation().IsIdentity())
		{
			++NumRotated;
		}
	}

	UTEST_EQUAL("Unaligned points with a rotation", NumRotated, 0);

	return true;
}

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(FPCGNavigationMeshSamplerTest_MainThreadOnlyForGather, FPCGTestBaseClass, "Plugins.PCG.NavigationMeshSampler.MainThreadOnlyForGather", PCGTestsCommon::TestFlags)

bool FPCGNavigationMeshSamplerTest_MainThreadOnlyForGather::RunTest(const FString& Parameters)
{
	using namespace PCGNavigationMeshSamplerTest;

	FNavMeshWorld NavMeshWorld;
	UTEST_TRUE("Navmesh setup", NavMeshWorld.Setup(*this, { MainFloor }));

	UPCGNavigationMeshSamplerSettings* Settings = MakeSettings();
	UPCGComponent* SourceComponent = SpawnSourceComponent(NavMeshWorld.World, MainFloorInnerBox);

	const FPCGDataCollection InputData = MakeInputData(Settings, MakeBoxShape(MainFloorInnerBox));
	const FPCGElementPtr Element = Settings->GetElement();
	const TUniquePtr<FPCGContext> Context = PCGTestsCommon::InitializeTestContext(Element.Get(), InputData, SourceComponent, nullptr);

	UTEST_TRUE("Main thread without a context", Element->CanExecuteOnlyOnMainThread(nullptr));
	UTEST_TRUE("Main thread before the navmesh is gathered", Element->CanExecuteOnlyOnMainThread(Context.Get()));

	while (!Element->Execute(Context.Get()))
	{
	}

	UTEST_FALSE("Any thread once the navmesh is gathered", Element->CanExecuteOnlyOnMainThread(Context.Get()));

	return true;
}

#endif // WITH_EDITOR && WITH_RECAST && WITH_AUTOMATION_TESTS
