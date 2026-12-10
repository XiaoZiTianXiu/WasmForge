// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ShallowWaterRiverActor.h"

#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraDataInterfaceArrayFunctionLibrary.h"

#include "WaterBodyActor.h"
#include "WaterBodyRiverComponent.h"
#include "BuoyancySubsystem.h"
#include "Chaos/HeightField.h"
#include "Chaos/ImplicitObjectTransformed.h"
#include "Chaos/ShapeInstance.h"
#include "Physics/PhysicsFiltering.h"
#include "Physics/PhysicsInterfaceCore.h"
#include "Physics/PhysicsInterfaceScene.h"
#include "PhysicsPublic.h"
#include "PhysicsProxy/SingleParticlePhysicsProxy.h"
#include "PhysicalMaterials/PhysicalMaterial.h"
#include "Engine/Engine.h"
#include "WaterSplineComponent.h"
#include "WaterSubsystem.h"

#include "BakedShallowWaterSimulationComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/TextureRenderTarget2DArray.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Engine/Canvas.h"
#include "Components/SplineMeshComponent.h"
#include "PhysicsEngine/ConvexElem.h"
#include "PhysicsEngine/BodySetup.h"
#include "Engine/OverlapResult.h"

#include "TextureResource.h"
#include "Misc/ScopedSlowTask.h"
#include "ShallowWaterCommon.h"
#include "FFTOceanPatchSubsystem.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "UObject/StrongObjectPtr.h"
#include "Math/Float16Color.h"
#include "Kismet/GameplayStatics.h"
#include "Landscape.h"
#include "LandscapeStreamingProxy.h"
#include "LevelInstance/LevelInstanceActor.h"
#include "LevelInstance/LevelInstanceSubsystem.h"

#include "EngineUtils.h"

#if WITH_EDITOR
#include "Editor.h"
#endif


#include UE_INLINE_GENERATED_CPP_BY_NAME(ShallowWaterRiverActor)

bool bShallowWaterRiverDebugVisualize = false;
FAutoConsoleVariableRef CVarShallowWaterRiverDebugVisualize(TEXT("r.ShallowWater.RiverDebugVisualize"), bShallowWaterRiverDebugVisualize, TEXT(""));

bool bShallowWaterDebugHeightfieldCollision = false;
FAutoConsoleVariableRef CVarShallowWaterDebugHeightfieldCollision(TEXT("r.Water.DebugHeightfieldCollision"), bShallowWaterDebugHeightfieldCollision, TEXT("Draw debug wireframe for water heightfield collision surfaces."));

UShallowWaterRiverComponent::UShallowWaterRiverComponent(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
	PrimaryComponentTick.bCanEverTick = true;	

	bIsInitialized = false;
	bTickInitialize = false;
	bRenderStateTickInitialize = false;

	bCollisionBuiltThisSession = false;

	ResolutionMaxAxis = 512;
	SourceSize = 1000;
	
#if WITH_EDITORONLY_DATA
	bTickInEditor = true;

	// Initialize landscape array with all landscapes.
	// Guard with IsInGameThread() because TActorIterator asserts game-thread access,
	// and this constructor can run on the async loading thread. During async loading
	// the serialized BottomContourLandscapeActors will be restored from disk anyway.
	if (IsInGameThread() && GetWorld())
	{
		for (TActorIterator<ALandscape> It(GetWorld(), ALandscape::StaticClass()); It; ++It)
		{
			BottomContourLandscapeActors.Add(*It);
		}

		for (TActorIterator<ALandscapeStreamingProxy> It(GetWorld(), ALandscapeStreamingProxy::StaticClass()); It; ++It)
		{
			BottomContourLandscapeActors.Add(*It);
		}
	}
#endif // WITH_EDITORONLY_DATA
}

TObjectPtr<UTextureRenderTarget2D> UShallowWaterRiverComponent::GetSharedFFTOceanPatchNormalRTFromSubsystem(UWorld* World)
{
	if (World != nullptr)
	{
		UFFTOceanPatchSubsystem *OceanPatchSubsystem = World->GetSubsystem<UFFTOceanPatchSubsystem>();

		if (OceanPatchSubsystem != nullptr)
		{
			return OceanPatchSubsystem->GetOceanNormalRT(World);
		}
		else
		{
			UE_LOGF(LogShallowWater, Warning, "No valid FFT ocean patch subsystem.");	
		}
	}
	else
	{
		UE_LOGF(LogShallowWater, Warning, "No valid World.");
	}

	return nullptr;
}

#if WITH_EDITOR
FBoxSphereBounds UShallowWaterRiverComponent::InitializeCaptureDI(const FName& DIName, TArray<AActor*> RawActorPtrArray, bool bExclusionMode)
{
	UNiagaraFunctionLibrary::SetSceneCapture2DDataInterfaceManagedMode(RiverSimSystem, DIName,
				ESceneCaptureSource::SCS_SceneDepth,
				FIntPoint(ResolutionMaxAxis, ResolutionMaxAxis),
				ETextureRenderTargetFormat::RTF_R32f,
				ECameraProjectionMode::Orthographic,
				90.0f,
				FMath::Max(WorldGridSize.X, WorldGridSize.Y),
				!bCaptureOnlyOnReset,
				false,
				RawActorPtrArray,
				SceneCaptureLODDistanceFactor,
				bExclusionMode);

	// accumulate bounding box for river water bodies
	FBoxSphereBounds::Builder BottomContourCombinedWorldBoundsBuilder;
	for (AActor *BottomContourActor : RawActorPtrArray)
	{
		if (BottomContourActor != nullptr)
		{
			// accumulate bounds
			FBoxSphereBounds WorldBounds;
			BottomContourActor->GetActorBounds(false, WorldBounds.Origin, WorldBounds.BoxExtent);

			BottomContourCombinedWorldBoundsBuilder += WorldBounds;
		}
		else
		{
			UE_LOGF(LogShallowWater, Verbose, "UShallowWaterRiverComponent::Rebuild() - skipping null bottom contour boundary actor found");
			continue;
		}
	}
	return FBoxSphereBounds(BottomContourCombinedWorldBoundsBuilder);	
}
#endif // WITH_EDITOR

void UShallowWaterRiverComponent::ConvertToVirtualTextures()
{
#if WITH_EDITOR
	bool HasChanged = false;

	bUseVirtualTextures = true;

	if (BakedWaterSurfaceTexture != NULL && !BakedWaterSurfaceTexture->VirtualTextureStreaming && bUseVirtualTextures)
	{	
		SimRes = FVector2D(BakedWaterSurfaceTexture->Source.GetSizeX(), BakedWaterSurfaceTexture->Source.GetSizeY());
		RiverSimSystem->SetVariableVec2(FName("SimRes"), SimRes);

		InitializeVirtualTexture(BakedWaterSurfaceTexture);
		UE_LOGF(LogShallowWater, Warning, "Baked water surface texture was not virtual- converting.  Recommended resave.");

		HasChanged = true;
	}
	else if (BakedWaterSurfaceTexture != NULL && BakedWaterSurfaceTexture->VirtualTextureStreaming && 
		BakedWaterSurfaceTexture->PowerOfTwoMode != ETexturePowerOfTwoSetting::StretchToPowerOfTwo && bUseVirtualTextures)
	{
		InitializeVirtualTexture(BakedWaterSurfaceTexture);
		UE_LOGF(LogShallowWater, Warning, "Baked water surface texture wrong power of two mode - converting.  Recommended resave.");

		HasChanged = true;
	}
	
	if (bUseNormalMapVirtualTexture)
	{
		if (BakedWaterSurfaceNormalTexture != NULL && !BakedWaterSurfaceNormalTexture->VirtualTextureStreaming && bUseVirtualTextures)
		{
			InitializeVirtualTexture(BakedWaterSurfaceNormalTexture);
			UE_LOGF(LogShallowWater, Warning, "Baked water surface normal texture was not virtual- converting.  Recommended resave.");

			HasChanged = true;
		}
		else if (BakedWaterSurfaceNormalTexture != NULL && BakedWaterSurfaceNormalTexture->VirtualTextureStreaming &&
			BakedWaterSurfaceNormalTexture->PowerOfTwoMode != ETexturePowerOfTwoSetting::StretchToPowerOfTwo && bUseVirtualTextures)
		{
			InitializeVirtualTexture(BakedWaterSurfaceNormalTexture);
			UE_LOGF(LogShallowWater, Warning, "Baked water surface normal texture wrong power of two mode - converting.  Recommended resave.");

			HasChanged = true;
		}
	}

	if (BakedFoamTexture != NULL && !BakedFoamTexture->VirtualTextureStreaming && bUseVirtualTextures)
	{
		InitializeVirtualTexture(BakedFoamTexture);
		UE_LOGF(LogShallowWater, Warning, "Baked foam texture was not virtual- converting.  Recommended resave.");

		HasChanged = true;
	}
	else if (BakedFoamTexture != NULL && BakedFoamTexture->VirtualTextureStreaming && 
		BakedFoamTexture->PowerOfTwoMode != ETexturePowerOfTwoSetting::StretchToPowerOfTwo && bUseVirtualTextures)
	{
		InitializeVirtualTexture(BakedFoamTexture);
		UE_LOGF(LogShallowWater, Warning, "Baked water surface foam texture wrong power of two mode - converting.  Recommended resave.");

		HasChanged = true;
	}

	if (HasChanged)
	{
		PostEditChange();
	}
#endif
}

void UShallowWaterRiverComponent::PostLoad()
{
	Super::PostLoad();	


	// ensure all baked textures are virtual for backwards compatibility
	ConvertToVirtualTextures();

	if (RenderState == EShallowWaterRenderState::LiveSim || RiverSimSystem == nullptr)
	{
	#if WITH_EDITOR
		bIsInitialized = false;
		bTickInitialize = false;

		Rebuild();
	#endif
	}
	else
	{
		RiverSimSystem->ReinitializeSystem();
		RiverSimSystem->Activate();
	}

	bRenderStateTickInitialize = false;
}

void UShallowWaterRiverComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	// nothing to do on a server
	if (!FApp::CanEverRender() || IsRunningDedicatedServer())
	{
		return;
	}
	else if (UWorld* World = GetWorld()) // PIE server
	{
		if (World->IsNetMode(NM_DedicatedServer))
		{
			return;
		}
	}

#if WITH_EDITOR
	// lots of tick ordering issues, so we try to initialize on the first tick too
	if (!bTickInitialize && (RiverSimSystem == nullptr || (RenderState == EShallowWaterRenderState::LiveSim && !bIsInitialized)))
	{
		bTickInitialize = true;
		Rebuild();
	}
	else if (bIsInitialized)
	{
		if (RiverSimSystem)
		{
			RiverSimSystem->Activate();	
		}
		else
		{
			UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::TickComponent() - null Niagara sim when trying to activate. Please reset.");
		}
	}
	else
	{
		// System is in a bad state
		// UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::TickComponent() - null Niagara sim when trying to activate. Please reset.");
	}
#endif

	if (!bRenderStateTickInitialize)
	{
		UpdateRenderState();
	}

#if WITH_EDITOR
	// Build heightfield collision on first tick in editor (covers level load).
	if (!bCollisionBuiltThisSession && bUseHeightfieldCollision && BakedSim != nullptr)
	{		
		BuildCollision();
	}

#if ENABLE_DRAW_DEBUG
	// Draw the heightfield collision wireframe from the baked sim's cached geometry.	
	if (bShallowWaterDebugHeightfieldCollision && bUseHeightfieldCollision && CachedHeightField.IsValid())
	{
		const FColor WireColor = FColor::Cyan;
		const FVector Origin = CachedHeightFieldOrigin;

		// Query bounds covering the entire heightfield in local space
		const Chaos::FAABB3 LocalQueryBounds = CachedHeightField->BoundingBox();
		const Chaos::FRigidTransform3 ShapeTransform(Chaos::FRigidTransform3::Identity);

		CachedHeightField->VisitTriangles(LocalQueryBounds, ShapeTransform,
			[&](const Chaos::FTriangle& Tri, const int32 TriangleIndex, const int32 VertexIndex0, const int32 VertexIndex1, const int32 VertexIndex2)
			{
				const FVector A = Origin + FVector(Tri[0]);
				const FVector B = Origin + FVector(Tri[1]);
				const FVector C = Origin + FVector(Tri[2]);
				DrawDebugLine(GetWorld(), A, B, WireColor);
				DrawDebugLine(GetWorld(), B, C, WireColor);
				DrawDebugLine(GetWorld(), C, A, WireColor);
			});
	}
#endif
#endif
}

void UShallowWaterRiverComponent::BeginPlay()
{
	Super::BeginPlay();

	// Nothing to do on a dedicated server
	// Always build heightfield collision — needed on dedicated servers for
	// gameplay traces, swimming detection, and buoyancy.
	if (bUseHeightfieldCollision)
	{
		BuildHeightfieldGeometry(HeightfieldCollisionResolution);
		CreateHeightfieldPhysicsActor();
	}

	// Skip rendering setup on dedicated servers
	const bool bIsDedicatedServer = !FApp::CanEverRender() || IsRunningDedicatedServer()
		|| (GetWorld() && GetWorld()->IsNetMode(NM_DedicatedServer));

	if (bIsDedicatedServer)
	{
		return;
	}

	bRenderStateTickInitialize = false;

	UpdateRenderState();

	// make sure the simulation is not going to be run in case of various initialization edge cases
	bool bReadBakedSim = RenderState == EShallowWaterRenderState::BakedSim || RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim || RenderState == EShallowWaterRenderState::WaterComponent;
	if (RiverSimSystem != nullptr && bReadBakedSim)
	{
		RiverSimSystem->SetVariableBool(FName("ReadCachedSim"), bReadBakedSim);
		RiverSimSystem->ReinitializeSystem();
		RiverSimSystem->Activate();
	}
}

void UShallowWaterRiverComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Clear bExternalCollisionActive on water bodies so they aren't left with
	// suppressed collision after this ShallowWaterRiver goes away. The flag is
	// just set to false — no PostEditChange or physics rebuild. The water body's
	// next natural UpdateSplineMesh call (from property change, spline edit, or
	// level reload) will recreate convex physics.
	for (const TSoftObjectPtr<AWaterBody>& WaterBody : AllWaterBodies)
	{
		if (!WaterBody.IsValid())
		{
			continue;
		}
		else if (UWaterBodyRiverComponent* WaterBodyComponent = Cast<UWaterBodyRiverComponent>(WaterBody->GetWaterBodyComponent()))
		{
			WaterBodyComponent->SetExternalCollisionActive(false);
		}
	}

	Super::EndPlay(EndPlayReason);
}

void UShallowWaterRiverComponent::OnUnregister()
{
	DestroyHeightfieldPhysicsActor();
	Super::OnUnregister();
}

#if WITH_EDITOR

void UShallowWaterRiverComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	FName PropertyName;
	if (PropertyChangedEvent.Property)
	{
		PropertyName = PropertyChangedEvent.Property->GetFName();
	}
			
	// this should go before rebuild not after...something is wrong
	if (PropertyName == GET_MEMBER_NAME_CHECKED(UShallowWaterRiverComponent, RenderState) && RiverSimSystem != nullptr && RiverSimSystem->IsActive())
	{
		bool bReadBakedSim = RenderState == EShallowWaterRenderState::BakedSim || RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim || RenderState == EShallowWaterRenderState::WaterComponent;	
		RiverSimSystem->SetVariableBool(FName("ReadCachedSim"), bReadBakedSim);
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UShallowWaterRiverComponent, bUseHeightfieldCollision)
		|| PropertyName == GET_MEMBER_NAME_CHECKED(UShallowWaterRiverComponent, HeightfieldCollisionResolution))
	{
		BuildCollision();
		return;
	}
	else
	{
		bIsInitialized = false;
		bTickInitialize = false;
	}

	bRenderStateTickInitialize = false;

	Rebuild();
	UpdateRenderState();
	ReregisterComponent();

#if WITH_EDITOR
	// While painting, any property edit (incl. RenderState) reassigns the water-body materials back to
	// normal via the Rebuild()/UpdateRenderState() above, wiping the live preview swap. The preview also
	// only renders in WaterComponent, so pin the render state there and re-apply the swap so leaving the
	// preview is impossible until the user exits paint mode.
	if (bInputPaintPreviewActive)
	{
		if (RenderState != EShallowWaterRenderState::WaterComponent)
		{
			RenderState = EShallowWaterRenderState::WaterComponent;
			UpdateRenderState();
		}
		ApplyInputPaintPreview();
	}
#endif
}

bool UShallowWaterRiverComponent::ComputeSimTransform(FVector& OutOrigin, FVector2D& OutWorldSize, FIntPoint& OutRes) const
{
	if (ResolutionMaxAxis <= 0)
	{
		return false;
	}

	// Accumulate bounds over the valid source and sink water bodies. This mirrors Rebuild()'s
	// accumulation over AllWaterBodies (which is the union of valid sources and sinks), but is
	// self-contained and const so it can run before any sim exists. NOTE: TSoftObjectPtr's
	// operator bool() tests whether the object is loaded, not whether a path is set, so an
	// unloaded body is simply skipped here.
	FBoxSphereBounds::Builder CombinedWorldBoundsBuilder;
	auto AccumulateBody = [&CombinedWorldBoundsBuilder](const TSoftObjectPtr<AWaterBody>& CurrWaterBody)
	{
		if (CurrWaterBody && CurrWaterBody->GetWaterBodyComponent() != nullptr)
		{
			FBoxSphereBounds WorldBounds;
			CurrWaterBody->GetActorBounds(true, WorldBounds.Origin, WorldBounds.BoxExtent);
			CombinedWorldBoundsBuilder += WorldBounds;
		}
	};

	for (const TSoftObjectPtr<AWaterBody>& CurrWaterBody : SourceRiverWaterBodies)
	{
		AccumulateBody(CurrWaterBody);
	}
	for (const TSoftObjectPtr<AWaterBody>& CurrWaterBody : SinkRiverWaterBodies)
	{
		AccumulateBody(CurrWaterBody);
	}

	const FBoxSphereBounds CombinedBounds(CombinedWorldBoundsBuilder);
	if (CombinedBounds.BoxExtent.Length() < SMALL_NUMBER)
	{
		return false;
	}

	const FVector Origin = CombinedBounds.Origin - FVector(0, 0, CombinedBounds.BoxExtent.Z);
	const FVector2D WorldSize = 2.0f * FVector2D(CombinedBounds.BoxExtent.X, CombinedBounds.BoxExtent.Y);
	if (WorldSize.X < SMALL_NUMBER || WorldSize.Y < SMALL_NUMBER)
	{
		return false;
	}

	// Resolution along each axis, scaled to the longest axis. Mirrors the SimRes math in Rebuild().
	const double CellSize = FMath::Max(WorldSize.X, WorldSize.Y) / ResolutionMaxAxis;
	FIntPoint Res(ResolutionMaxAxis, FMath::FloorToInt(ResolutionMaxAxis * WorldSize.Y / WorldSize.X));
	if (WorldSize.Y > WorldSize.X)
	{
		Res = FIntPoint(FMath::FloorToInt(ResolutionMaxAxis * WorldSize.X / WorldSize.Y), ResolutionMaxAxis);
	}
	if (WorldSize.X > WorldSize.Y && FMath::Abs(CellSize * Res.Y - WorldSize.Y) > SMALL_NUMBER)
	{
		Res.Y++;
	}
	if (WorldSize.X < WorldSize.Y && FMath::Abs(CellSize * Res.X - WorldSize.X) > SMALL_NUMBER)
	{
		Res.X++;
	}

	OutOrigin = Origin;
	OutWorldSize = WorldSize;
	OutRes = Res;
	return true;
}

void UShallowWaterRiverComponent::Rebuild()
{	
	bIsInitialized = false;
	bTickInitialize = false;

	if (NiagaraRiverSimulation == nullptr)
	{
		NiagaraRiverSimulation = LoadObject<UNiagaraSystem>(nullptr, TEXT("/WaterAdvanced/Niagara/Systems/Grid2D_SW_River.Grid2D_SW_River"));
	}

	if (OceanPatchSystem == nullptr)
	{
		OceanPatchSystem = LoadObject<UNiagaraSystem>(nullptr, TEXT("/WaterAdvanced/Niagara/Systems/Grid2D_OceanPatch.Grid2D_OceanPatch"));
	}

	if (RiverSimSystem != nullptr)
	{
		RiverSimSystem->SetActive(false);
		RiverSimSystem->DestroyComponent();
		RiverSimSystem = nullptr;
	}
	
	if (ResolutionMaxAxis <= 0)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - resolution must be greater than 0");
		return;
	}

	if (NumSteps <= 0)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - num steps must be greater than 0");
		return;
	}

	if (SimSpeed <= 1e-8)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - speed must be greater than zero");
		return;
	}

	if (NiagaraRiverSimulation == nullptr)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - null Niagara system asset");
		return;
	}

	AllWaterBodies.Empty();

	// collect all the water bodies	
	if (SourceRiverWaterBodies.Num() != 0)
	{
		for (TSoftObjectPtr<AWaterBody > CurrWaterBody : SourceRiverWaterBodies)
		{
			if (CurrWaterBody)
			{
				AllWaterBodies.Add(CurrWaterBody);
			}
			else 
			{
				UE_LOGF(LogShallowWater, Verbose, "UShallowWaterRiverComponent::Rebuild() - skipping null water body actor found");
				continue;
			}
		}
	}
	else	
	{
		UE_LOGF(LogShallowWater, Verbose, "UShallowWaterRiverComponent::Rebuild() - No source water bodies specified");
		return;
	}
	
	if (AllWaterBodies.Num() == 0)
	{
		UE_LOGF(LogShallowWater, Verbose, "UShallowWaterRiverComponent::Rebuild() - No valid source water bodies specified");
		return;
	}

	bool HasValidSinks = false;
	for (TSoftObjectPtr<AWaterBody> CurrWaterBody : SinkRiverWaterBodies)
	{
		if (CurrWaterBody != nullptr)
		{
			HasValidSinks = true;
			AllWaterBodies.Add(CurrWaterBody);			
		}
		else
		{
			UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - skipping null sink water body actor found");
			continue;
		}
	}

	// flush all debug draw lines
#if ENABLE_DRAW_DEBUG
	FlushPersistentDebugLines(GetWorld());
#endif

	if (!HasValidSinks)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - no valid sinks, using the first source as a sink");
		SinkRiverWaterBodies.Add(*AllWaterBodies.CreateConstIterator());
	}

	// accumulate bounding box for river water bodies
	FBoxSphereBounds::Builder CombinedWorldBoundsBuilder;
	for (TSoftObjectPtr<AWaterBody > CurrWaterBody : AllWaterBodies)
	{
		TObjectPtr<UWaterBodyComponent> CurrWaterBodyComponent = CurrWaterBody->GetWaterBodyComponent();

		if (CurrWaterBodyComponent != nullptr)
		{
			// accumulate bounds
			FBoxSphereBounds WorldBounds;
			CurrWaterBody->GetActorBounds(true, WorldBounds.Origin, WorldBounds.BoxExtent);				

			CombinedWorldBoundsBuilder += WorldBounds;
		}
	}
	FBoxSphereBounds CombinedBounds(CombinedWorldBoundsBuilder);

	if (CombinedBounds.BoxExtent.Length() < SMALL_NUMBER)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - river bodies have zero bounds");
		return;
	}

	// Derive the sim region (origin, world size, resolution) from ComputeSimTransform so the grid sizing math
	// lives in one place. CombinedBounds is still used below for the source box Z extent (FinalSourceHeight).
	FIntPoint SimResolution(ResolutionMaxAxis, ResolutionMaxAxis);
	
	if (!ComputeSimTransform(SystemPos, WorldGridSize, SimResolution))
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - Simulation grid has (0,0) size.");
		return;
	}	

	RiverSimSystem = NewObject<UNiagaraComponent>(this, NAME_None, RF_Public);
	RiverSimSystem->bUseAttachParentBound = false;
	RiverSimSystem->SetWorldLocation(SystemPos);

	bool bReadBakedSim = RenderState == EShallowWaterRenderState::BakedSim || RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim || RenderState == EShallowWaterRenderState::WaterComponent;

	if (GetWorld() && GetWorld()->bIsWorldInitialized)
	{
		if (!RiverSimSystem->IsRegistered())
		{
			RiverSimSystem->RegisterComponentWithWorld(GetWorld());
		}

		RiverSimSystem->SetVisibleFlag(true);
		RiverSimSystem->SetAsset(NiagaraRiverSimulation);
							
		// convert to raw ptr array for function library
		if (!bReadBakedSim && bUseCapture)
		{
			// Landscape capture is always ShowOnly/inclusive
			TArray<AActor*> LandscapeBottomContourActorsRawPtr;
			LandscapeBottomContourActorsRawPtr.Add(nullptr);
			for (TSoftObjectPtr<AActor> CurrLandscapeActor : BottomContourLandscapeActors)
			{
				// only accept Landscapes and LandscapeStreamingProxies
				if (!Cast<ALandscape>(CurrLandscapeActor.Get()) && !Cast<ALandscapeStreamingProxy>(CurrLandscapeActor.Get()))
				{
					UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - Landscape bottom contour actors can only be ALandscape actors or ALandscapeStreamingProxy actors");
					continue;
				}

				LandscapeBottomContourActorsRawPtr.Add(CurrLandscapeActor.Get());
			}
			FBoxSphereBounds LandscapeBottomContourBounds = InitializeCaptureDI("User.LandscapeBottomCapture", LandscapeBottomContourActorsRawPtr);
		
			// Dilated captures are always ShowOnly/inclusive
			TArray<AActor*> DilatedBottomContourActorsRawPtr;
			DilatedBottomContourActorsRawPtr.Add(nullptr);
			AddActorsToRawArray(DilatedBottomContourActors, DilatedBottomContourActorsRawPtr);
			AddTaggedActorsToArray(DilatedBottomContourTags, DilatedBottomContourActorsRawPtr);

			FBoxSphereBounds DilatedCombinedBottomContourBounds = InitializeCaptureDI("User.DilatedBottomCapture", DilatedBottomContourActorsRawPtr);
			FBoxSphereBounds DilatedCombinedBottomContourBoundsUnder = InitializeCaptureDI("User.DilatedBottomCaptureUnder", DilatedBottomContourActorsRawPtr);

			FBoxSphereBounds CombinedBottomContourBounds;
			FBoxSphereBounds CombinedBottomContourBoundsUnder;

			if (bBottomContourExclusionMode)
			{
				// Exclusion mode for bottom contour: capture full scene minus water bodies, landscapes, dilated actors, and explicit exclusions.
				// Water bodies, landscapes, and dilated actors are always excluded — they are handled by their own dedicated capture passes.
				TArray<AActor*> ActorsToExcludeArray;
				for (const TSoftObjectPtr<AWaterBody>& WaterBody : AllWaterBodies)
				{
					if (AActor* WaterActor = WaterBody.Get())
					{
						ActorsToExcludeArray.Add(WaterActor);
					}
				}
				for (const TSoftObjectPtr<AActor>& LandscapeActor : BottomContourLandscapeActors)
				{
					if (AActor* Actor = LandscapeActor.Get())
					{
						ActorsToExcludeArray.AddUnique(Actor);
					}
				}
				for (AActor* DilatedActor : DilatedBottomContourActorsRawPtr)
				{
					if (DilatedActor != nullptr)
					{
						ActorsToExcludeArray.AddUnique(DilatedActor);
					}
				}
				for (const TSoftObjectPtr<AActor>& ExcludedActor : ExcludedCaptureActors)
				{
					if (AActor* Actor = ExcludedActor.Get())
					{
						ActorsToExcludeArray.AddUnique(Actor);
					}
				}

				FBoxSphereBounds TmpUnused = InitializeCaptureDI("User.BottomCapture", ActorsToExcludeArray, /*bExclusionMode=*/ true);
				FBoxSphereBounds TmpUnusedUnder = InitializeCaptureDI("User.BottomCaptureUnder", ActorsToExcludeArray, /*bExclusionMode=*/ true);

				// override the combined bottom contour bounds to be that of the landscapes and water bodies since we don't have anything useful for excluded actors
				CombinedBottomContourBounds = LandscapeBottomContourBounds + CombinedBounds;
				CombinedBottomContourBoundsUnder = CombinedBottomContourBounds;

			}
			else
			{
				// ShowOnly mode for bottom contour: capture only specified actors
				TArray<AActor*> BottomContourActorsRawPtr;
				BottomContourActorsRawPtr.Add(nullptr);
				AddActorsToRawArray(BottomContourActors, BottomContourActorsRawPtr);
				AddTaggedActorsToArray(BottomContourTags, BottomContourActorsRawPtr);
				CombinedBottomContourBounds = InitializeCaptureDI("User.BottomCapture", BottomContourActorsRawPtr);
				CombinedBottomContourBoundsUnder = InitializeCaptureDI("User.BottomCaptureUnder", BottomContourActorsRawPtr);
			}

			// reinitialize and set variables on the system
			RiverSimSystem->ReinitializeSystem();

			RiverSimSystem->SetVariableFloat(FName("LandscapeCaptureOffset"), LandscapeBottomContourBounds.Origin.Z + LandscapeBottomContourBounds.BoxExtent.Z + BottomContourCaptureOffset);			

			RiverSimSystem->SetVariableFloat(FName("CaptureOffset"), CombinedBottomContourBounds.Origin.Z + CombinedBottomContourBounds.BoxExtent.Z + BottomContourCaptureOffset);
			RiverSimSystem->SetVariableFloat(FName("DilatedCaptureOffset"), DilatedCombinedBottomContourBounds.Origin.Z + DilatedCombinedBottomContourBounds.BoxExtent.Z + BottomContourCaptureOffset);

			RiverSimSystem->SetVariableFloat(FName("CaptureOffsetUnder"), CombinedBottomContourBoundsUnder.Origin.Z - CombinedBottomContourBoundsUnder.BoxExtent.Z - BottomContourCaptureOffset);
			RiverSimSystem->SetVariableFloat(FName("DilatedCaptureOffsetUnder"), DilatedCombinedBottomContourBounds.Origin.Z - DilatedCombinedBottomContourBounds.BoxExtent.Z - BottomContourCaptureOffset);
		}
		else
		{
			RiverSimSystem->ReinitializeSystem();
		}
	}
	else
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - World not initialized");
		return;
	}
	

	if (RiverSimSystem == nullptr)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - Cannot spawn river system");
		return;
	}

	// look for the water info texture
	for (TSoftObjectPtr<AWaterBody > CurrWaterBody : AllWaterBodies)
	{
		if (AWaterZone* WaterZone = CurrWaterBody->GetWaterBodyComponent()->GetWaterZone())
		{			
			const TObjectPtr<UTextureRenderTarget2DArray> NewWaterInfoTexture = WaterZone->WaterInfoTextureArray;
			if (NewWaterInfoTexture == nullptr)
			{
				WaterZone->GetOnWaterInfoTextureArrayCreated().RemoveDynamic(this, &UShallowWaterRiverComponent::OnWaterInfoTextureArrayCreated);
				WaterZone->GetOnWaterInfoTextureArrayCreated().AddDynamic(this, &UShallowWaterRiverComponent::OnWaterInfoTextureArrayCreated);
			}
			else
			{
				OnWaterInfoTextureArrayCreated(NewWaterInfoTexture);
			}			

			const int32 PlayerIndex = 0;
			FVector ZoneLocation;
			WaterZone->GetDynamicWaterInfoCenter(PlayerIndex, ZoneLocation);
			const FVector2D ZoneExtent = FVector2D(WaterZone->GetDynamicWaterInfoExtent());
			const FVector2D WaterHeightExtents = FVector2D(WaterZone->GetWaterHeightExtents());
			const float GroundZMin = WaterZone->GetGroundZMin();

			RiverSimSystem->SetVariableVec2(FName("WaterZoneLocation"), FVector2D(ZoneLocation));
			RiverSimSystem->SetVariableVec2(FName("WaterZoneExtent"), ZoneExtent);
			RiverSimSystem->SetVariableInt(FName("WaterZoneIdx"), WaterZone->GetWaterZoneIndex());
			
			break;
		}
	}

	RiverSimSystem->Activate();
	
	RiverSimSystem->SetVariableVec2(FName("WorldGridSize"), WorldGridSize);
	RiverSimSystem->SetVariableInt(FName("ResolutionMaxAxis"), ResolutionMaxAxis);

	// Resolution comes from ComputeSimTransform above (single source of the grid-sizing math).
	SimRes = FVector2D(SimResolution.X, SimResolution.Y);
	RiverSimSystem->SetVariableVec2(FName("SimRes"), SimRes);

	// pad out source's box height a so it intersects the sim plane.  This value doesn't matter much so we hardcode it
	float Overshoot = 1000.f;
	float FinalSourceHeight = 2. * CombinedBounds.BoxExtent.Z + Overshoot;

	// Get sources	
	TArray<FVector> SourcePosArray;
	TArray<FVector3f> FullSourceSizeArray;
	TArray<float> FullSourceAngleArray;
	for (TSoftObjectPtr<AWaterBody> CurrWaterBody : SourceRiverWaterBodies)
	{
		FVector CurrSourcePos;
		float CurrSourceWidth;
		float CurrSourceDepth;
		FVector CurrSourceDir;
		if (!QueryWaterAtSplinePoint(CurrWaterBody, 0, CurrSourcePos, CurrSourceDir, CurrSourceWidth, CurrSourceDepth))
		{
			UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - water source query failed");
			continue;
		}		
		
		FVector FullSourcePos = CurrSourcePos - FVector(0, 0, .5 * FinalSourceHeight) + FVector(CurrSourceDir.X, CurrSourceDir.Y, 0) * .5 * SourceSize;
		FVector FullSourceSize = FVector(CurrSourceWidth, SourceSize, FinalSourceHeight); 
		
		CurrSourceDir = FVector(CurrSourceDir.X, CurrSourceDir.Y, 0);
		CurrSourceDir.Normalize();
		
		FVector BaseVector = {0,1,0};	
		double FullSourceAngle =  FMath::Acos(FVector::DotProduct(BaseVector, CurrSourceDir));
		
		FVector AxisToUse = FVector::CrossProduct(BaseVector, CurrSourceDir);
		AxisToUse.Normalize();

#if ENABLE_DRAW_DEBUG
		if (bShallowWaterRiverDebugVisualize)
		{
			FQuat TmpQ = FQuat::MakeFromRotationVector(AxisToUse * FullSourceAngle);		
			DrawDebugBox(GetWorld() , (FVector) FullSourcePos, .5 * FullSourceSize, TmpQ, FColor::Green, true);		
		}
#endif

		// flip axis so we don't need to store the vector itself
		if (AxisToUse.Z < 0)
		{
			FullSourceAngle *= -1;
		}


		SourcePosArray.Add(FullSourcePos);
		FullSourceSizeArray.Add(FVector3f(FullSourceSize));
		FullSourceAngleArray.Add(FullSourceAngle);				
	}
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayPosition(RiverSimSystem, "User.SourcePosArray",SourcePosArray);
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayVector(RiverSimSystem, "User.SourceSizeArray", FullSourceSizeArray);
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayFloat(RiverSimSystem, "User.SourceAngleArray", FullSourceAngleArray);	

	// get sinks		
	TArray<FVector> SinkPosArray;
	TArray<FVector3f> FullSinkSizeArray;
	TArray<float> FullSinkAngleArray;

	for (TSoftObjectPtr<AWaterBody> CurrWaterBody : SinkRiverWaterBodies)
	{
		FVector SinkPos(0, 0, 0);
		float SinkWidth = 1;
		float SinkDepth = 1;
		FVector SinkDir(1, 0, 0);
		if (!QueryWaterAtSplinePoint(CurrWaterBody, -1, SinkPos, SinkDir, SinkWidth, SinkDepth))
		{
			UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - water sink query failed");
			continue;
		}

		// height of the sink box doesn't matter
		float SinkBoxHeight = 100000;
		FVector FullSinkSize = FVector(SinkWidth, SourceSize, SinkBoxHeight);
		
		SinkDir = FVector(SinkDir.X, SinkDir.Y, 0);
		SinkDir.Normalize();
		
		FVector BaseVector = {0,1,0};	
		double FullSinkAngle =  FMath::Acos(FVector::DotProduct(BaseVector, SinkDir));
		
		FVector AxisToUse = FVector::CrossProduct(BaseVector, SinkDir);
		AxisToUse.Normalize();

#if ENABLE_DRAW_DEBUG
		if (bShallowWaterRiverDebugVisualize)
		{
			FQuat TmpQ = FQuat::MakeFromRotationVector(AxisToUse * FullSinkAngle);		
			DrawDebugBox(GetWorld() , (FVector) SinkPos, .5 * FullSinkSize, TmpQ, FColor::Red, true);		
		}
#endif

		// flip axis so we don't need to store the vector itself
		if (AxisToUse.Z < 0)
		{
			FullSinkAngle *= -1;
		}
		
		SinkPosArray.Add(SinkPos);
		FullSinkSizeArray.Add(FVector3f(FullSinkSize));
		FullSinkAngleArray.Add(FullSinkAngle);				
	}
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayPosition(RiverSimSystem, "User.SinkPosArray",SinkPosArray);
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayVector(RiverSimSystem, "User.SinkSizeArray", FullSinkSizeArray);
	UNiagaraDataInterfaceArrayFunctionLibrary::SetNiagaraArrayFloat(RiverSimSystem, "User.SinkAngleArray", FullSinkAngleArray);		

	RiverSimSystem->SetVariableFloat(FName("SimSpeed"), SimSpeed);
	RiverSimSystem->SetVariableInt(FName("NumSteps"), NumSteps);

	RiverSimSystem->SetVariableBool(FName("MatchSpline"), bMatchSpline);
	RiverSimSystem->SetVariableFloat(FName("RemoveOutsideSplineAmount"), RemoveOutsideSplineAmount);
	RiverSimSystem->SetVariableFloat(FName("SplineHeightMatchingAmount"), MatchSplineHeightAmount);
	
	// Painted sim input (R=acceleration, G=drag, B=sink; alpha unused - additive canvas draws are CW_RGB),
	// sampled over the sim grid. Editor-only / editor-live-sim only; consumed at bake time.
	// See ClaudeProjects/WaterInputPainting.
#if WITH_EDITORONLY_DATA
	if (SimPaintTexture)
	{
		RiverSimSystem->SetVariableTexture(FName("SimPaintTexture"), SimPaintTexture);
	}
#endif
	
	BakedWaterSurfaceRT = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
	BakedWaterSurfaceRT->InitAutoFormat(1, 1);
	RiverSimSystem->SetVariableTextureRenderTarget(FName("SimGridRT"), BakedWaterSurfaceRT);
	
	BakedFoamRT = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
	BakedFoamRT->InitAutoFormat(1, 1);
	RiverSimSystem->SetVariableTextureRenderTarget(FName("FoamRT"), BakedFoamRT);
	
	BakedWaterSurfaceNormalRT = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
	BakedWaterSurfaceNormalRT->InitAutoFormat(1, 1);
	RiverSimSystem->SetVariableTextureRenderTarget(FName("NormalRT"), BakedWaterSurfaceNormalRT);

	RiverSimSystem->SetVariableBool(FName("ReadCachedSim"), bReadBakedSim);

	RiverSimSystem->SetVariableFloat(FName("BottomContourCollisionDilation"), BottomContourCollisionDilation);
	
	RiverSimSystem->SetVariableInt(FName("ExtrapolationHalfWidth"), SmoothingWidth);
	RiverSimSystem->SetVariableFloat(FName("SmoothingHeightCutoff"), SmoothingCutoff);

	if (BakedWaterSurfaceTexture != nullptr && BakedFoamTexture != nullptr && BakedWaterSurfaceNormalTexture != nullptr)
	{
		RiverSimSystem->SetVariableTexture(FName("BakedSimTexture"), BakedWaterSurfaceTexture);
		RiverSimSystem->SetVariableTexture(FName("BakedFoamTexture"), BakedFoamTexture);
		RiverSimSystem->SetVariableTexture(FName("BakedWaterSurfaceNormalTexture"), BakedWaterSurfaceNormalTexture);
	}

	TObjectPtr<UTextureRenderTarget2D>  OceanPatchNormalRT = GetSharedFFTOceanPatchNormalRTFromSubsystem(GetWorld());

	if (OceanPatchNormalRT == nullptr)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - ocean patch normal RT is not initialized");
		return;
	}

	NormalDetailRT = OceanPatchNormalRT;
	RiverSimSystem->SetVariableTextureRenderTarget(FName("NormalDetailRT"), NormalDetailRT);

#if WITH_EDITOR
	// run the live sim and make sure that we enable/disable cpu throttling	
	if (!bReadBakedSim)
	{		
		GEditor->ShouldDisableCPUThrottlingDelegates.Add(UEditorEngine::FShouldDisableCPUThrottling::CreateUObject(this, &UShallowWaterRiverComponent::ShouldDisableCPUThrottling));
		ShouldDisableCPUThrottlingDelegateHandle = GEditor->ShouldDisableCPUThrottlingDelegates.Last().GetHandle();
	}
	else
	{
		GEditor->ShouldDisableCPUThrottlingDelegates.RemoveAll([this](const UEditorEngine::FShouldDisableCPUThrottling& Delegate)
		{
			return Delegate.GetHandle() == ShouldDisableCPUThrottlingDelegateHandle;
		});
	}
#endif

	bIsInitialized = true;
}

void UShallowWaterRiverComponent::AddActorsToRawArray(const TArray<TSoftObjectPtr<AActor>> &ActorsArray, TArray<AActor*>& BottomContourActorsRawPtr)
{
	for (TSoftObjectPtr<AActor> CurrActor : ActorsArray)
	{
		AActor* CurrActorRawPtr = CurrActor.Get();

		// if we have a level instance, break it up and add each actor
		if (ALevelInstance* LevelInstancePtr = Cast<ALevelInstance>(CurrActorRawPtr))
		{
			const ULevelInstanceSubsystem* LevelInstanceSubsystem = GetWorld()->GetSubsystem<ULevelInstanceSubsystem>();

			LevelInstanceSubsystem->ForEachActorInLevelInstance(LevelInstancePtr, [&](AActor* SubActor)
				{
					BottomContourActorsRawPtr.Add(SubActor);
					return true;
				});
		}
		else if (bRecursivelyAddAttachedActors)
		{
			TArray<AActor*> Meshes;
			CurrActorRawPtr->GetAttachedActors(Meshes);
			for (AActor* AttachedMesh : Meshes)
			{
				BottomContourActorsRawPtr.Add(AttachedMesh);
			}
		}
		else
		{
			BottomContourActorsRawPtr.Add(CurrActorRawPtr);
		}
	}
}

void UShallowWaterRiverComponent::AddTaggedActorsToArray(TArray<FName> &TagsToUse, TArray<AActor*>& BottomContourActorsRawPtr)
{
	// if we have a tag set
	// do an overlap test
	//  filter by tag and add to the bottomcontour actors list
	//  if a level instance is tagged, loop over the contained actors

	if (!TagsToUse.IsEmpty())
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ShallowWaterRiverActorQuery), false);

		TArray<FOverlapResult> Overlaps;
		GetWorld()->OverlapMultiByChannel(Overlaps, SystemPos, FQuat::Identity, ECollisionChannel::ECC_WorldStatic,
			FCollisionShape::MakeBox(0.5f * FVector(WorldGridSize.X, WorldGridSize.Y, 100000)), Params);

		for (const FOverlapResult& OverlapResult : Overlaps)
		{
			if (UPrimitiveComponent* PrimitiveComponent = OverlapResult.GetComponent())
			{
				if (AActor* ComponentActor = PrimitiveComponent->GetOwner())
				{
					if (TagsToUse.ContainsByPredicate([&](const FName& Tag) { return Tag == NAME_None || ComponentActor->Tags.Contains(Tag); }))
					{
						// if we have a level instance, break it up and add each actor
						if (ALevelInstance* LevelInstancePtr = Cast<ALevelInstance>(ComponentActor))
						{
							const ULevelInstanceSubsystem* LevelInstanceSubsystem = GetWorld()->GetSubsystem<ULevelInstanceSubsystem>();

							LevelInstanceSubsystem->ForEachActorInLevelInstance(LevelInstancePtr, [&](AActor* SubActor)
								{
									BottomContourActorsRawPtr.Add(SubActor);
									return true;
								});
						}
						else
						{
							BottomContourActorsRawPtr.Add(ComponentActor);
						}
					}
				}
			}
		}
	}
}

// ----------------------------------------------------------------------------------
// Convex collision expansion + Heightfield geometry building (editor-only)
// ----------------------------------------------------------------------------------

void UShallowWaterRiverComponent::ExpandConvexCollisionToWaterSurface()
{
	if (BakedSim == nullptr || BakedSim->BakedSimulationData == nullptr
		|| !BakedSim->BakedSimulationData->HasValidData())
	{
		return;
	}

	const UShallowWaterSimulationDataSparse* BakedSimulationData = Cast<UShallowWaterSimulationDataSparse>(BakedSim->BakedSimulationData);
	if (BakedSimulationData == nullptr)
	{
		return;
	}

	// Gather all convex elements from water body spline meshes
	struct FConvexInfo
	{
		FKConvexElem* Convex;
		FTransform Transform;
		FBox AABBox;
		USplineMeshComponent* SplineComponent;
	};
	TArray<FConvexInfo> AllConvexes;

	for (TSoftObjectPtr<AWaterBody> CurrWaterBody : AllWaterBodies)
	{
		if (TObjectPtr<UWaterBodyComponent> CurrWaterBodyComponent = CurrWaterBody->GetWaterBodyComponent())
		{
			TArray<UPrimitiveComponent*> CollisionComponents = CurrWaterBodyComponent->GetCollisionComponents();

			for (UPrimitiveComponent* CurrCollisionComponent : CollisionComponents)
			{
				if (USplineMeshComponent* CurrSplineComponent = Cast<USplineMeshComponent>(CurrCollisionComponent))
				{
					if (TObjectPtr<UBodySetup> CurrBodySetup = CurrSplineComponent->BodySetup)
					{
						const FTransform CurrMeshTransform = CurrCollisionComponent->GetComponentTransform();
						for (FKConvexElem& ConvexElem : CurrBodySetup->AggGeom.ConvexElems)
						{
							const FBox CurrBox = ConvexElem.CalcAABB(CurrMeshTransform, FVector(1, 1, 1));
							AllConvexes.Add({ &ConvexElem, CurrMeshTransform, CurrBox, CurrSplineComponent });
						}
					}
				}
			}
		}
	}

	if (AllConvexes.Num() == 0)
	{
		UE_LOGF(LogShallowWater, Warning,
			"ExpandConvexCollisionToWaterSurface: No convexes found to expand.  Broken convex collision state.");

		return;
	}

	// Map each convex to the maximum water height found within its bounds
	TMap<FKConvexElem*, float> ConvexToMaxHeight;

	for (const auto& BlockPair : BakedSimulationData->GridIndexToBlockIndex)
	{
		const FIntVector2 BlockIndex = BlockPair.Key;

		const int32 StartX = BlockIndex.X * UShallowWaterSimulationDataSparse::BlockSize;
		const int32 StartY = BlockIndex.Y * UShallowWaterSimulationDataSparse::BlockSize;
		const int32 EndX = FMath::Min(StartX + UShallowWaterSimulationDataSparse::BlockSize, BakedSimulationData->NumCells.X);
		const int32 EndY = FMath::Min(StartY + UShallowWaterSimulationDataSparse::BlockSize, BakedSimulationData->NumCells.Y);

		for (int32 y = StartY; y < EndY; ++y) {
		for (int32 x = StartX; x < EndX; ++x) {
			FVector WorldPos = BakedSimulationData->IndexToWorld(FIntVector2(x, y));

			FVector Vel;
			float Height, Depth;
			BakedSimulationData->QueryShallowWaterSimulationAtIndex(FIntVector2(x, y), Vel, Height, Depth);
			WorldPos.Z = Height;

			if (Depth > 1e-5)
			{
				for (const FConvexInfo& ConvexInfo : AllConvexes)
				{
					if (ConvexInfo.AABBox.IsInsideXY(FBox(WorldPos, WorldPos)))
					{
						float* TmpMaxHeight = ConvexToMaxHeight.Find(ConvexInfo.Convex);
						if (TmpMaxHeight == nullptr)
						{
							ConvexToMaxHeight.Emplace(ConvexInfo.Convex, WorldPos.Z);
						}
						else
						{
							*TmpMaxHeight = FMath::Max(*TmpMaxHeight, WorldPos.Z);
						}
					}
				}
			}
		}}
	}

	// Apply the maximum water heights to convex collision geometry
	TSet<USplineMeshComponent*> ModifiedSplineComponents;
	for (const FConvexInfo& ConvexInfo : AllConvexes)
	{
		if (const float* WorldMaxZForConvex = ConvexToMaxHeight.Find(ConvexInfo.Convex))
		{
			TArray<FVector>& VertexData = ConvexInfo.Convex->VertexData;

			int32 Idx = 0;
			for (FVector& Vertex : VertexData)
			{
				// Only top vertices are 4,5,6,7
				if (Idx >= 4)
				{
					FVector VWorld = ConvexInfo.Transform.TransformPosition(Vertex);
					VWorld.Z = FMath::Max(VWorld.Z, *WorldMaxZForConvex);

					const FVector VLocal = ConvexInfo.Transform.InverseTransformPosition(VWorld);
					Vertex.X = VLocal.X;
					Vertex.Y = VLocal.Y;
					Vertex.Z = VLocal.Z;
				}

#if ENABLE_DRAW_DEBUG
				if (bShallowWaterRiverDebugVisualize)
				{
					const FVector VWorld = ConvexInfo.Transform.TransformPosition(Vertex);
					const FColor DebugColor = FLinearColor::IntToDistinctColor(Idx).ToFColor(false);
					DrawDebugSphere(GetWorld(), VWorld, 10., Idx + 2, DebugColor, true);
				}
#endif
				Idx++;
			}

			ModifiedSplineComponents.Add(ConvexInfo.SplineComponent);
		}
	}

	for (USplineMeshComponent* SplineComponent : ModifiedSplineComponents)
	{
		SplineComponent->PostEditChange();
	}
}

void UShallowWaterRiverComponent::BuildCollision()
{
	bCollisionBuiltThisSession = true;

	if (bUseHeightfieldCollision)
	{
		// Tear down any existing heightfield and rebuild from baked sim data.
		DestroyHeightfieldPhysicsActor();
		CachedHeightField = nullptr;

		BuildHeightfieldGeometry(HeightfieldCollisionResolution);
		CreateHeightfieldPhysicsActor();


		// Set the flag and force spline meshes to re-evaluate collision.
		// PostEditChange triggers UpdateAll -> OnUpdateBody -> UpdateSplineMesh
		// which reads bExternalCollisionActive and disables collision via BodyInstance.
		for (const TSoftObjectPtr<AWaterBody>& WaterBody : AllWaterBodies)
		{			
			if (!WaterBody.IsValid())
			{	
				continue;
			}
			else if (UWaterBodyRiverComponent* WaterBodyComponent = Cast<UWaterBodyRiverComponent>(WaterBody->GetWaterBodyComponent()))
			{
				// Only notify when the flag actually changes. bExternalCollisionActive is
				// serialized, so on a clean level load it is already correct and an
				// unconditional PostEditChange would dirty the water body's package for no
				// reason (prompting users to save actors they never touched).
				if (!WaterBodyComponent->IsExternalCollisionActive())
				{
					WaterBodyComponent->SetExternalCollisionActive(true);
					WaterBodyComponent->PostEditChange();
				}
			}
		}
	
	}
	else
	{
		// Tear down heightfield if it was active, restore spline mesh convex
		// collision on water bodies, and expand convexes to match the water surface.
		DestroyHeightfieldPhysicsActor();
		CachedHeightField = nullptr;


		for (const TSoftObjectPtr<AWaterBody>& WaterBody : AllWaterBodies)
		{			
			if (!WaterBody.IsValid())
			{	
				continue;
			}
			else if (UWaterBodyRiverComponent* WaterBodyComponent = Cast<UWaterBodyRiverComponent>(WaterBody->GetWaterBodyComponent()))
			{
				// See note above: skip the redundant PostEditChange (and the dirtying it
				// causes) when the serialized flag is already in the desired state.
				if (WaterBodyComponent->IsExternalCollisionActive())
				{
					WaterBodyComponent->SetExternalCollisionActive(false);
					WaterBodyComponent->PostEditChange();
				}
			}
		}

		ExpandConvexCollisionToWaterSurface();
	}
}

#endif // WITH_EDITOR

// ----------------------------------------------------------------------------------
// Heightfield geometry + physics actor — available at runtime
// ----------------------------------------------------------------------------------

void UShallowWaterRiverComponent::BuildHeightfieldGeometry(float ResolutionMultiplier)
{
	CachedHeightField = nullptr;

	if (BakedSim == nullptr || BakedSim->BakedSimulationData == nullptr
		|| !BakedSim->BakedSimulationData->HasValidData())
	{
		return;
	}

	const UShallowWaterSimulationDataBase* SimData = BakedSim->BakedSimulationData;
	const int32 SrcNX = SimData->NumCells.X;
	const int32 SrcNY = SimData->NumCells.Y;

	if (SrcNX < 2 || SrcNY < 2)
	{
		return;
	}

	const FVector& SimPos = SimData->Position;
	const FVector2D& SimSz = SimData->Size;
	const float RM = FMath::Clamp(ResolutionMultiplier, 0.0f, 1.0f);
	int32 NX, NY;
	if (RM >= 1.0f) 
	{ 
		NX = SrcNX; NY = SrcNY; 
	}
	else
	{
		const float EM = FMath::Max(RM, 16.0f / static_cast<float>(FMath::Max(SrcNX, SrcNY)));
		NX = FMath::Max(2, FMath::RoundToInt32(SrcNX * EM));
		NY = FMath::Max(2, FMath::RoundToInt32(SrcNY * EM));
	}

	const Chaos::FReal SpX = SimSz.X / NX;
	const Chaos::FReal SpY = SimSz.Y / NY;
	TArray<Chaos::FReal> Heights;
	Heights.SetNumUninitialized(NX * NY);
	TArray<float> Depths;
	Depths.SetNumUninitialized(NX * NY);

	for (int32 y = 0; y < NY; ++y)
	{
		for (int32 x = 0; x < NX; ++x)
		{
			const FVector2D SI((static_cast<double>(x) + 0.5) * SrcNX / NX - 0.5,
				(static_cast<double>(y) + 0.5) * SrcNY / NY - 0.5);
			FVector V; float H, D;
			SimData->SampleShallowWaterSimulationAtIndex(SI, V, H, D);
			Heights[x + y * NX] = H;
			Depths[x + y * NX] = D;
		}
	}

	TArray<uint8> MI;
	MI.SetNumUninitialized((NX - 1) * (NY - 1));
	for (int32 y = 0; y < NY - 1; ++y)
	{
		for (int32 x = 0; x < NX - 1; ++x)
		{
			const bool bHole = (Depths[x+y*NX] < 0.01f || Depths[(x+1)+y*NX] < 0.01f ||
				Depths[x+(y+1)*NX] < 0.01f || Depths[(x+1)+(y+1)*NX] < 0.01f);
			MI[x + y * (NX - 1)] = bHole ? TNumericLimits<uint8>::Max() : 0;
		}
	}

	CachedHeightField = Chaos::FHeightFieldPtr(new Chaos::FHeightField(
		MoveTemp(Heights), MoveTemp(MI), NY, NX, Chaos::FVec3(1)));
	CachedHeightField->SetScale(Chaos::FVec3(SpX, SpY, 1.0));
	CachedHeightFieldOrigin = FVector(SimPos.X - SimSz.X*0.5 + SpX*0.5,
		SimPos.Y - SimSz.Y*0.5 + SpY*0.5, 0.0);

	UE_LOGF(LogShallowWater, Log, "Built heightfield (%dx%d, from %dx%d, mult %.2f)", NX, NY, SrcNX, SrcNY, RM);
}

void UShallowWaterRiverComponent::CreateHeightfieldPhysicsActor()
{
	if (bHeightfieldPhysicsActive)
	{
		return;
	}

	if (!CachedHeightField.IsValid())
	{
		UE_LOGF(LogShallowWater, Warning,
			"CreateHeightfieldPhysicsActor: No cached heightfield geometry. Was BuildHeightfieldGeometry called?");
		return;
	}

	UWorld* World = GetWorld();
	if (World == nullptr || World->GetPhysicsScene() == nullptr)
	{
		UE_LOGF(LogShallowWater, Warning,
			"CreateHeightfieldPhysicsActor: No valid world or physics scene");
		return;
	}

	// Find the first valid water body's river component for hit resolution wiring.
	// Traces/overlaps must resolve to AWaterBody, which means
	// BodyInstance.OwnerComponent must be a component owned by AWaterBody.
	// AllWaterBodies is serialized (populated during editor Rebuild).
	UWaterBodyRiverComponent* HitResolutionComponent = nullptr;
	for (const TSoftObjectPtr<AWaterBody>& WaterBody : AllWaterBodies)
	{			
		if (!WaterBody.IsValid())
		{	
			continue;
		}
		else if (UWaterBodyRiverComponent* WaterBodyComponent = Cast<UWaterBodyRiverComponent>(WaterBody->GetWaterBodyComponent()))
		{
			HitResolutionComponent = WaterBodyComponent;
			break;
		}
	}

	if (HitResolutionComponent == nullptr)
	{
		UE_LOGF(LogShallowWater, Warning,
			"CreateHeightfieldPhysicsActor: No valid WaterBodyRiverComponent found for hit resolution");
		return;
	}

	// Spline mesh convexes are cleared at bake time (serialized with empty AggGeom).
	// No runtime stripping needed — they load with no collision.

	// Create Chaos physics actor with query + probe.
	FActorCreationParams Params;
	Params.InitialTM = FTransform(CachedHeightFieldOrigin);
	Params.InitialTM.SetScale3D(FVector(1)); // actual scale is on the heightfield geometry
	Params.bQueryOnly = false; // need sim broadphase for probe overlaps
	Params.bStatic = true;
	Params.Scene = World->GetPhysicsScene();

	FPhysicsActorHandle PhysHandle;
	FPhysicsInterface::CreateActor(Params, PhysHandle);
	Chaos::FRigidBodyHandle_External& Body_External = PhysHandle->GetGameThreadAPI();

	// Wrap the heightfield in a transformed implicit object
	Chaos::FImplicitObjectPtr ImplicitHeightField(CachedHeightField);
	Chaos::FImplicitObjectPtr TransformedHeightField =
		MakeImplicitObjectPtr<Chaos::TImplicitObjectTransformed<Chaos::FReal, 3>>(
			ImplicitHeightField, Chaos::FRigidTransform3(FTransform::Identity));

	TUniquePtr<Chaos::FPerShapeData> NewShape =
		Chaos::FShapeInstanceProxy::Make(0, TransformedHeightField);

	// Build filter data using the water body's collision profile.
	FPhysicsFilterBuilder Builder;
	AActor* WaterBodyOwner = HitResolutionComponent->GetOwner();
	Builder.SetOwnerID(GetOwner() ? GetOwner()->GetUniqueID() : 0);
	Builder.SetComponentID(GetUniqueID());
	Builder.SetCollisionChannelIndex(HitResolutionComponent->BodyInstance.GetObjectType());
	Builder.SetResponses(HitResolutionComponent->BodyInstance.GetResponseToChannels());
	Builder.SetFlags(Chaos::EFilterFlags::SimpleCollision, true);
	Builder.SetFlags(Chaos::EFilterFlags::ComplexCollision, true);
	Builder.SetFlags(Chaos::EFilterFlags::CCD, HitResolutionComponent->BodyInstance.bUseCCD);
	Builder.SetFlags(Chaos::EFilterFlags::StaticShape, true);

	NewShape->SetShapeFilterData(Builder.BuildShapeFilterData());
	NewShape->SetFilterInstanceData(Builder.BuildInstanceData());

	// Query + Probe: responds to traces/sweeps AND generates probe contacts
	// for overlap detection without applying collision forces.
	NewShape->SetQueryEnabled(true);
	NewShape->SetSimEnabled(true);
	NewShape->SetIsProbe(true);

	// Physical material
	UPhysicalMaterial* PhysMat = HitResolutionComponent->BodyInstance.GetSimplePhysicalMaterial();
	if (PhysMat == nullptr) 
	{
		PhysMat = GEngine->DefaultPhysMaterial;
	}
	
	if (PhysMat)
	{
		TArray<Chaos::FMaterialHandle> Materials;
		Materials.Add(PhysMat->GetPhysicsMaterial());
		NewShape->SetMaterials(Materials);
	}

	Body_External.SetGeometry(TransformedHeightField);

	Chaos::FRigidTransform3 WorldTransform(Body_External.X(), Body_External.R());
	NewShape->UpdateShapeBounds(WorldTransform);

	Chaos::FShapesArray ShapeArray;
	ShapeArray.Emplace(MoveTemp(NewShape));
	Body_External.MergeShapesArray(MoveTemp(ShapeArray));

	// Body setup — transient, never needs cooking
	if (HeightfieldBodySetup == nullptr)
	{
		HeightfieldBodySetup = NewObject<UBodySetup>(GetTransientPackage(), NAME_None, RF_Transient);
		HeightfieldBodySetup->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		HeightfieldBodySetup->bNeverNeedsCookedCollisionData = true;
		HeightfieldBodySetup->bCreatedPhysicsMeshes = true;
	}

	// Wire HeightfieldBodyInstance (NOT the inherited BodyInstance) to the
	// heightfield physics actor. Using a separate FBodyInstance avoids conflicts
	// with the base class OnDestroyPhysicsState/OnCreatePhysicsState lifecycle
	// which would stomp on the inherited BodyInstance during re-registration.
	// OwnerComponent points to the water body for trace hit resolution
	// (FHitResult.GetActor() returns AWaterBody).
	HeightfieldBodyInstance.BodySetup = HeightfieldBodySetup;
	HeightfieldBodyInstance.PhysicsUserData = FPhysicsUserData(&HeightfieldBodyInstance);
	HeightfieldBodyInstance.OwnerComponent = HitResolutionComponent;
	HeightfieldBodyInstance.SetPhysicsActor(PhysHandle);
	Body_External.SetUserData(&HeightfieldBodyInstance.PhysicsUserData);

	// Add to physics scene
	FPhysScene* PhysScene = World->GetPhysicsScene();
	FPhysicsCommand::ExecuteWrite(PhysScene, [PhysHandle, PhysScene]()
	{
		TArray<FPhysicsActorHandle> Actors = { PhysHandle };
		constexpr bool bImmediateAccelStructureInsertion = true;
		PhysScene->AddActorsToScene_AssumesLocked(Actors, bImmediateAccelStructureInsertion);
	});

	// Map to the water body component so both traces and probe overlaps
	// resolve to AWaterBody consistently.
	PhysScene->AddToComponentMaps(HitResolutionComponent, PhysHandle);

	HeightfieldPhysicsActor = PhysHandle;
	bHeightfieldPhysicsActive = true;

	// Register with buoyancy subsystem so the heightfield is recognized as a
	// water surface during physics-thread mid-phase processing.
	if (UBuoyancySubsystem* BuoyancySub = World->GetSubsystem<UBuoyancySubsystem>())
	{
		BuoyancySub->RegisterExternalWaterCollision(&HeightfieldBodyInstance, HitResolutionComponent);
	}

	UE_LOGF(LogShallowWater, Log, "Heightfield collision active (resolves to: %ls)",
		WaterBodyOwner ? *WaterBodyOwner->GetActorNameOrLabel() : TEXT("(null)"));
}

void UShallowWaterRiverComponent::DestroyHeightfieldPhysicsActor()
{
	if (!bHeightfieldPhysicsActive)
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{	
		// unregister from buoyancy
		if (UBuoyancySubsystem* BuoyancySub = World->GetSubsystem<UBuoyancySubsystem>())
		{
			BuoyancySub->UnregisterExternalWaterCollision(&HeightfieldBodyInstance);
		}

		// Remove from component maps
		if (HeightfieldPhysicsActor != nullptr)
		{
			if (FPhysScene* PhysScene = World->GetPhysicsScene())
			{
				PhysScene->RemoveFromComponentMaps(HeightfieldPhysicsActor);
			}
		}
	}

	// Terminate the physics body
	if (HeightfieldBodyInstance.IsValidBodyInstance())
	{
		HeightfieldBodyInstance.TermBody(/*bNeverDeferRelease=*/true);
	}
	else if (HeightfieldPhysicsActor != nullptr)
	{
		// TermBody was skipped but the physics actor handle is still valid
		// release to avoid a leak
		UE_LOGF(LogShallowWater, Warning,
			"DestroyHeightfieldPhysicsActor: BodyInstance invalid but physics actor still exists. Releasing directly.");
		FPhysicsInterface::ReleaseActor(HeightfieldPhysicsActor, GetWorld() ? GetWorld()->GetPhysicsScene() : nullptr);
	}

	// Always reset state — never leave in a half-destroyed condition
	HeightfieldPhysicsActor = nullptr;
	bHeightfieldPhysicsActive = false;

	UE_LOGF(LogShallowWater, Log, "Heightfield collision destroyed");
}

#if WITH_EDITOR

void UShallowWaterRiverComponent::Bake()
{
	EObjectFlags TextureObjectFlags = EObjectFlags::RF_Public;

	if (!RiverSimSystem || !BakedWaterSurfaceRT || !BakedFoamRT || !BakedWaterSurfaceNormalRT)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Bake() - No simulation to bake");
		return;
	}

	if (RenderState != EShallowWaterRenderState::LiveSim)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Bake() - Must be in live sim mode to bake");
		return;
	}

	if (SourceRiverWaterBodies.Num() != 0)
	{
		for (TSoftObjectPtr<AWaterBody > CurrWaterBody : SourceRiverWaterBodies)
		{
			if (CurrWaterBody == nullptr)
			{			
				UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Bake() - Cannot bake with a null water body.  Please make sure all water bodies are loaded and that all entries on the actor are valid");
				return;
			}
		}
	}

	// Validation has passed and baking is about to begin. Drive a modal progress
	// dialog through the bake phases below. Bake() runs synchronously on the game
	// thread, so EnterProgressFrame is what pumps Slate to repaint the bar.
	constexpr float TotalSteps = 6.0f;
	FScopedSlowTask BakeTask(TotalSteps, NSLOCTEXT("ShallowWaterRiver", "BakeRiverTask", "Baking shallow water river..."));
	BakeTask.MakeDialog(); // No cancel button: bake mutates textures/collision/water bodies as an atomic unit.

	BakeTask.EnterProgressFrame(1.0f, NSLOCTEXT("ShallowWaterRiver", "BakePhaseTextures", "Preparing simulation textures..."));

	// Persist the painted input canvases (if any) alongside the sim bake so the material's
	// normal blend mask is kept in sync. No-ops when nothing has been painted this session.
	BakeInputPaintTextures();

	SimRes = FVector2D(BakedWaterSurfaceRT->SizeX, BakedWaterSurfaceRT->SizeY);
	RiverSimSystem->SetVariableVec2(FName("SimRes"), SimRes);

	if (WorldGridSize.X > WorldGridSize.Y)
	{
		SimDx = WorldGridSize.X / ResolutionMaxAxis;
	}
	else
	{
		SimDx = WorldGridSize.Y / ResolutionMaxAxis;
	}		

	BakedWaterSurfaceTexture = BakedWaterSurfaceRT->ConstructTexture2D(this, "BakedRiverTexture", TextureObjectFlags);
	
	if (bUseVirtualTextures)
	{
		InitializeVirtualTexture(BakedWaterSurfaceTexture);
	}

	RiverSimSystem->SetVariableTexture(FName("BakedSimTexture"), BakedWaterSurfaceTexture);

	BakeTask.EnterProgressFrame(1.0f, NSLOCTEXT("ShallowWaterRiver", "BakePhaseReadback", "Reading back simulation data..."));

	// Readback to get the river texture values as an array
	TArray<FFloat16Color> TmpShallowWaterSimArrayValues;
	BakedWaterSurfaceRT->GameThread_GetRenderTargetResource()->ReadFloat16Pixels(TmpShallowWaterSimArrayValues);

	BakeTask.EnterProgressFrame(1.0f, NSLOCTEXT("ShallowWaterRiver", "BakePhaseFoamNormal", "Constructing foam & normal textures..."));

	// bake foam and other data to texture
	BakedFoamTexture = BakedFoamRT->ConstructTexture2D(this, "BakedFoamTexture", TextureObjectFlags);
	
	if (bUseVirtualTextures)
	{		
		InitializeVirtualTexture(BakedFoamTexture);
	}
	
	RiverSimSystem->SetVariableTexture(FName("BakedFoamTexture"), BakedFoamTexture);
	
	// bake normal to texture
	BakedWaterSurfaceNormalTexture = BakedWaterSurfaceNormalRT->ConstructTexture2D(this, "BakedWaterSurfaceNormalTexture", TextureObjectFlags);

	if (bUseVirtualTextures && bUseNormalMapVirtualTexture)
	{
		InitializeVirtualTexture(BakedWaterSurfaceNormalTexture);
	}
	
	RiverSimSystem->SetVariableTexture(FName("BakedWaterSurfaceNormalTexture"), BakedWaterSurfaceNormalTexture);

	BakeTask.EnterProgressFrame(1.0f, NSLOCTEXT("ShallowWaterRiver", "BakePhaseSimData", "Building simulation data..."));

	// clear references to old baked sim on water body actors
	if (BakedSim != nullptr)
	{ 
		for (TSoftObjectPtr<AWaterBody > CurrWaterBody : BakedSim->WaterBodies)
		{
			if (CurrWaterBody != nullptr)
			{
				TObjectPtr<UWaterBodyComponent> CurrWaterBodyComponent = CurrWaterBody->GetWaterBodyComponent();

				if (CurrWaterBodyComponent != nullptr)
				{
					CurrWaterBodyComponent->SetBakedShallowWaterSimulation(nullptr);
					CurrWaterBodyComponent->PostEditChange();
				}
			}
		}
	}

	BakedSim = NewObject<UBakedShallowWaterSimulationComponent>(this, NAME_None, RF_Public);
	
	TObjectPtr<UShallowWaterSimulationDataSparse> BakedSimulationData = NewObject<UShallowWaterSimulationDataSparse>(BakedSim, NAME_None, RF_Public);	
	BakedSim->BakedSimulationData = BakedSimulationData;

	BakedSimulationData->Build(TmpShallowWaterSimArrayValues, FIntVector2(BakedWaterSurfaceRT->SizeX, BakedWaterSurfaceRT->SizeY));
	
	if (BakedSimulationData->GetTotalNumCells() > 0)
	{
		UE_LOGF(LogShallowWater, Log, "Baked Shallow Water Simulation: Sparseness: %f", ((float) BakedSimulationData->GetNumAllocatedCells()) / BakedSimulationData->GetTotalNumCells());
	}
	UE_LOGF(LogShallowWater, Log, "Baked Shallow Water Simulation: CPU Memory Usage: %d", BakedSimulationData->GetMemoryInBytes());

	BakedSimulationData->Position = SystemPos;
	BakedSimulationData->Size = WorldGridSize;
	BakedSimulationData->BakedTexture = BakedWaterSurfaceTexture;

	BakedSim->WaterBodies = AllWaterBodies;

	BakeTask.EnterProgressFrame(1.0f, NSLOCTEXT("ShallowWaterRiver", "BakePhaseCollision", "Building collision..."));

	if (!bUseHeightfieldCollision)
	{
		// Expand convex collision to match the baked water surface height.
		ExpandConvexCollisionToWaterSurface();
	}
	// Build collision BEFORE PostEditChange on water bodies — BuildCollision sets
	// bExternalCollisionActive, and PostEditChange triggers UpdateSplineMesh which
	// reads that flag to decide whether to skip convex physics.
	BuildCollision();

	BakeTask.EnterProgressFrame(1.0f, NSLOCTEXT("ShallowWaterRiver", "BakePhaseAssign", "Assigning to water bodies..."));

	// Set the sim texture on each water body
	for (TSoftObjectPtr<AWaterBody> CurrWaterBody : AllWaterBodies)
	{
		if (TObjectPtr<UWaterBodyComponent> CurrWaterBodyComponent = CurrWaterBody->GetWaterBodyComponent())
		{
			CurrWaterBodyComponent->SetBakedShallowWaterSimulation(BakedSim);
			CurrWaterBodyComponent->PostEditChange();
		}
	}
}

// RGBA selector for a channel (1 in its canvas component, 0 elsewhere). Used both to tint the additive
// paint stamp and to build the channel-isolated modulate erase brush.
FLinearColor UShallowWaterRiverComponent::WaterInputPaintChannelMask(EWaterInputPaintChannel Channel)
{
	switch (Channel)
	{
	case EWaterInputPaintChannel::Acceleration: return FLinearColor(1, 0, 0, 0);
	case EWaterInputPaintChannel::Drag:         return FLinearColor(0, 1, 0, 0);
	case EWaterInputPaintChannel::Sink:         return FLinearColor(0, 0, 1, 0);
	case EWaterInputPaintChannel::NormalMask:   return FLinearColor(1, 0, 0, 0);
	default:                                    return FLinearColor(1, 0, 0, 0);
	}
}

void UShallowWaterRiverComponent::EnsureInputPaintCollision()
{
	// The paint brush finds the water surface by line-tracing against the river's collision
	// (see UWaterInputPaintTool::TraceToWater). Editor actions that re-register the component -
	// most notably a Render State edit (PostEditChangeProperty -> ReregisterComponent) or a PIE
	// round-trip - run OnUnregister -> DestroyHeightfieldPhysicsActor() but never rebuild it: there
	// is no OnRegister rebuild, and the first-tick build is latched off by bCollisionBuiltThisSession.
	// While heightfield collision is in use the water bodies' spline-mesh collision is suppressed, so
	// the river is then left with no traceable surface and the brush silently falls through to camera
	// navigation. Re-establish a traceable surface whenever paint mode starts.
	if (bUseHeightfieldCollision)
	{
		if (!bHeightfieldPhysicsActive)
		{
			BuildHeightfieldGeometry(HeightfieldCollisionResolution);
			if (CachedHeightField.IsValid())
			{
				CreateHeightfieldPhysicsActor();
			}
		}
	}
	else
	{
		// Spline-mesh convex collision is the trace target here; make sure a prior heightfield bake
		// hasn't left it suppressed. Only touch water bodies whose flag actually needs changing so we
		// don't dirty their packages (mirrors BuildCollision()).
		for (const TSoftObjectPtr<AWaterBody>& WaterBody : AllWaterBodies)
		{
			if (!WaterBody.IsValid())
			{
				continue;
			}
			else if (UWaterBodyRiverComponent* WaterBodyComponent = Cast<UWaterBodyRiverComponent>(WaterBody->GetWaterBodyComponent()))
			{
				if (WaterBodyComponent->IsExternalCollisionActive())
				{
					WaterBodyComponent->SetExternalCollisionActive(false);
					WaterBodyComponent->PostEditChange();
				}
			}
		}
	}
}

bool UShallowWaterRiverComponent::EnsureInputPaintCanvases()
{
	FVector Origin;
	FVector2D WorldSize;
	FIntPoint Res;
	if (!ComputeSimTransform(Origin, WorldSize, Res))
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::EnsureInputPaintCanvases() - invalid sim region (no valid water bodies?)");
		return false;
	}

	const int32 SizeX = FMath::Max(1, FMath::RoundToInt(Res.X * InputPaintResolutionScale));
	const int32 SizeY = FMath::Max(1, FMath::RoundToInt(Res.Y * InputPaintResolutionScale));

	auto EnsureCanvas = [&](TObjectPtr<UTextureRenderTarget2D>& RT, EPixelFormat Format, UTexture2D* SeedTexture)
	{
		const bool bNew = (RT == nullptr);
		if (bNew)
		{
			RT = NewObject<UTextureRenderTarget2D>(this, NAME_None, RF_Transient);
			// Clear fully to zero so every painted channel (R=accel, G=drag, B=sink) starts empty. Use
			// (0,0,0,0) rather than FLinearColor::Black (0,0,0,1) to keep alpha at 0 too; alpha is unused
			// (additive draws are CW_RGB) but a stray 1 there would be misleading.
			RT->ClearColor = FLinearColor(0, 0, 0, 0);
			RT->bAutoGenerateMips = false;
			RT->InitCustomFormat(SizeX, SizeY, Format, /*bForceLinearGamma=*/true);
			RT->UpdateResourceImmediate(true);
			UKismetRenderingLibrary::ClearRenderTarget2D(this, RT, FLinearColor(0, 0, 0, 0));

			// Seed from the previously baked texture so re-entering paint after a bake restores prior strokes.
			// A plain Canvas copy (BLEND_Opaque, stretched to the RT) suffices - no copy material needed. Callers
			// pass a non-VT seed (a VT can't be Canvas-sampled; the material mask uses MaterialPaintSeedTexture).
			if (SeedTexture)
			{
				UCanvas* Canvas = nullptr;
				FVector2D CanvasSize(0, 0);
				FDrawToRenderTargetContext Context;
				UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, RT, Canvas, CanvasSize, Context);
				if (Canvas)
				{
					Canvas->K2_DrawTexture(SeedTexture, FVector2D::ZeroVector, CanvasSize, FVector2D::ZeroVector, FVector2D(1, 1), FLinearColor::White, BLEND_Opaque);
				}
				UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Context);
			}
		}
		else if (RT->SizeX != SizeX || RT->SizeY != SizeY)
		{
			RT->ResizeTarget(SizeX, SizeY);
		}
	};

	EnsureCanvas(SimPaintRT, PF_FloatRGBA, SimPaintTexture);

	// MaterialPaintTexture is a VT under bUseVirtualTextures and can't be Canvas-sampled; seed from the
	// editor-only non-VT companion when it exists, else directly from the (non-VT) MaterialPaintTexture.
	const TObjectPtr<UTexture2D> MaterialSeed = MaterialPaintSeedTexture ? MaterialPaintSeedTexture : MaterialPaintTexture;
	EnsureCanvas(MaterialPaintRT, PF_R16F, MaterialSeed);
	return true;
}

// Lazily build a soft radial brush. A null canvas texture draws a hard square; this round, soft-edged
// alpha falloff makes circular stamps. Cached in a strong pointer (GC-safe) and reused for every stamp.
// Not reflected, so this remains a pure .cpp change (Live Coding friendly).
static UTexture2D* GetRadialPaintBrushTexture()
{
	static TStrongObjectPtr<UTexture2D> BrushTexture;
	if (BrushTexture.IsValid())
	{
		return BrushTexture.Get();
	}

	constexpr int32 Size = 64;
	UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = false;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	const double Center = (Size - 1) * 0.5;
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const double Dx = (X - Center) / Center;
			const double Dy = (Y - Center) / Center;
			const double Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);
			// 1 at the centre, smoothly to 0 at the unit radius, 0 outside -> round soft brush.
			double Falloff = FMath::Clamp(1.0 - Dist, 0.0, 1.0);
			Falloff = Falloff * Falloff * (3.0 - 2.0 * Falloff); // smoothstep
			const uint8 V = static_cast<uint8>(FMath::RoundToInt(Falloff * 255.0));
			uint8* Pixel = Data + (Y * Size + X) * 4;
			Pixel[0] = V; // B
			Pixel[1] = V; // G
			Pixel[2] = V; // R
			Pixel[3] = V; // A
		}
	}
	Mip.BulkData.Unlock();
	Texture->UpdateResource();

	BrushTexture.Reset(Texture);
	return BrushTexture.Get();
}

// Lazily build a channel-isolated MODULATE erase brush for the given channel/strength. Each texel is
// (1 - falloff*Strength) in the active channel and 1 in the others, so a BLEND_Modulate draw drives the
// active channel toward 0 while leaving the other packed channels untouched. Cached and rebuilt only when
// the channel or strength changes (both are constant within a single drag stroke). Mirrors the additive
// radial brush: procedural, not reflected, Live Coding friendly.
static UTexture2D* GetInputPaintEraseBrushTexture(EWaterInputPaintChannel Channel, const FLinearColor& Mask, float Strength)
{
	static TStrongObjectPtr<UTexture2D> EraseBrush;
	static EWaterInputPaintChannel CachedChannel = EWaterInputPaintChannel::Acceleration;
	static float CachedStrength = -1.0f;

	if (EraseBrush.IsValid() && CachedChannel == Channel && CachedStrength == Strength)
	{
		return EraseBrush.Get();
	}

	constexpr int32 Size = 64;
	UTexture2D* Texture = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
	if (!Texture)
	{
		return nullptr;
	}
	Texture->SRGB = false;
	Texture->Filter = TF_Bilinear;
	Texture->AddressX = TA_Clamp;
	Texture->AddressY = TA_Clamp;

	// Mask is 1 in the active channel's BGRA component, 0 elsewhere (Acceleration->R, Drag->G, Sink->B,
	// NormalMask->R; the material canvas is single-channel R, so R is correct there too).
	const float ClampedStrength = FMath::Clamp(Strength, 0.0f, 1.0f);

	FTexture2DMipMap& Mip = Texture->GetPlatformData()->Mips[0];
	uint8* Data = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
	const double Center = (Size - 1) * 0.5;
	for (int32 Y = 0; Y < Size; ++Y)
	{
		for (int32 X = 0; X < Size; ++X)
		{
			const double Dx = (X - Center) / Center;
			const double Dy = (Y - Center) / Center;
			const double Dist = FMath::Sqrt(Dx * Dx + Dy * Dy);
			double Falloff = FMath::Clamp(1.0 - Dist, 0.0, 1.0);
			Falloff = Falloff * Falloff * (3.0 - 2.0 * Falloff); // smoothstep, matches the paint brush

			// Per-channel modulate factor: active channel scaled toward 0 by falloff*strength, others = 1.
			auto FactorFor = [&](float ChannelMask) -> uint8
			{
				const double Factor = 1.0 - (Falloff * ClampedStrength * ChannelMask);
				return static_cast<uint8>(FMath::RoundToInt(FMath::Clamp(Factor, 0.0, 1.0) * 255.0));
			};

			uint8* Pixel = Data + (Y * Size + X) * 4;
			Pixel[0] = FactorFor(Mask.B); // B
			Pixel[1] = FactorFor(Mask.G); // G
			Pixel[2] = FactorFor(Mask.R); // R
			Pixel[3] = 255;               // A: modulate writes CW_RGB only, but keep alpha neutral (1)
		}
	}
	Mip.BulkData.Unlock();
	Texture->UpdateResource();

	EraseBrush.Reset(Texture);
	CachedChannel = Channel;
	CachedStrength = Strength;
	return EraseBrush.Get();
}

void UShallowWaterRiverComponent::StampInputPaint(EWaterInputPaintChannel Channel, const FVector2D& UV, const FVector2D& RadiusUV, float Strength, bool bErase)
{
	UTextureRenderTarget2D* RT = (Channel == EWaterInputPaintChannel::NormalMask) ? MaterialPaintRT : SimPaintRT;
	if (!RT)
	{
		return;
	}

	const FVector2D SizePx(RT->SizeX, RT->SizeY);
	const FVector2D ExtentPx = RadiusUV * SizePx;
	const FVector2D TopLeftPx = (UV * SizePx) - ExtentPx;
	const FVector2D QuadPx = 2.0 * ExtentPx;

	const FLinearColor Mask = WaterInputPaintChannelMask(Channel); // 1 in the active channel, 0 elsewhere

	UCanvas* Canvas = nullptr;
	FVector2D CanvasSize(0, 0);
	FDrawToRenderTargetContext Context;
	// BeginDrawCanvasToRenderTarget does NOT clear, so successive stamps accumulate.
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, RT, Canvas, CanvasSize, Context);
	if (Canvas)
	{
		if (bErase)
		{
			// Erase toward zero. The brush can't simply subtract (BLEND_Additive clamps at 0), so we
			// MODULATE (dest *= src): a channel-isolated brush carries (1 - falloff*Strength) in the active
			// channel and 1 in the others, so dest's active channel is driven toward 0 while the other packed
			// channels are left untouched. Overlapping stamps compound (1-f*s)^n -> 0 over a drag. Modulate
			// writes CW_RGB (alpha unwritten), which is fine - nothing reads the canvas alpha.
			UTexture2D* EraseBrush = GetInputPaintEraseBrushTexture(Channel, Mask, Strength);
			Canvas->K2_DrawTexture(EraseBrush, TopLeftPx, QuadPx, FVector2D::ZeroVector, FVector2D(1, 1), FLinearColor::White, BLEND_Modulate);
		}
		else
		{
			// Soft radial brush (procedural) tinted by the channel mask * strength, accumulated additively.
			// Its falloff makes a round, soft-edged stamp instead of the hard square a null texture would give.
			const FLinearColor StampColor = Mask * Strength;
			UTexture2D* BrushTexture = GetRadialPaintBrushTexture();
			Canvas->K2_DrawTexture(BrushTexture, TopLeftPx, QuadPx, FVector2D::ZeroVector, FVector2D(1, 1), StampColor, BLEND_Additive);
		}
	}
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Context);
}

void UShallowWaterRiverComponent::ClearInputPaintCanvas(EWaterInputPaintChannel Channel)
{
	UTextureRenderTarget2D* RT = (Channel == EWaterInputPaintChannel::NormalMask) ? MaterialPaintRT : SimPaintRT;
	if (RT)
	{
		// Clear all channels to 0 (R=accel, G=drag, B=sink); alpha unused. (0,0,0,0), not Black's (0,0,0,1).
		UKismetRenderingLibrary::ClearRenderTarget2D(this, RT, FLinearColor(0, 0, 0, 0));
	}
}

void UShallowWaterRiverComponent::BakeInputPaintTextures()
{
	const EObjectFlags TextureObjectFlags = RF_Public;

	if (SimPaintRT)
	{
		SimPaintTexture = SimPaintRT->ConstructTexture2D(this, TEXT("SimPaintTexture"), TextureObjectFlags);
		if (SimPaintTexture)
		{
			SimPaintTexture->SRGB = false;
			SimPaintTexture->CompressionSettings = TC_HDR;
			SimPaintTexture->MipGenSettings = TMGS_NoMipmaps;
			SimPaintTexture->UpdateResource();
			SimPaintTexture->PostEditChange();
		}
	}

	if (MaterialPaintRT)
	{
		MaterialPaintTexture = MaterialPaintRT->ConstructTexture2D(this, TEXT("MaterialPaintTexture"), TextureObjectFlags);
		if (MaterialPaintTexture)
		{
			MaterialPaintTexture->SRGB = false;
			MaterialPaintTexture->CompressionSettings = TC_HalfFloat;
			MaterialPaintTexture->MipGenSettings = TMGS_NoMipmaps;
			MaterialPaintTexture->UpdateResource();
			MaterialPaintTexture->PostEditChange();

			// The water material samples this at render time, so stream it as a virtual texture when the
			// component is using VTs (matches the baked surface/foam/normal textures). InitializeVirtualTexture
			// sets VirtualTextureStreaming + mip settings and rebuilds the resource.
			if (bUseVirtualTextures)
			{
				InitializeVirtualTexture(MaterialPaintTexture);

				// A VT can't be Canvas-sampled, so keep an editor-only non-VT copy to re-seed the paint canvas
				// when re-entering paint after a bake. (Not needed in the non-VT case - MaterialPaintTexture is
				// itself Canvas-seedable then, see EnsureInputPaintCanvases.)
				MaterialPaintSeedTexture = MaterialPaintRT->ConstructTexture2D(this, TEXT("MaterialPaintSeedTexture"), TextureObjectFlags);
				if (MaterialPaintSeedTexture)
				{
					MaterialPaintSeedTexture->SRGB = false;
					MaterialPaintSeedTexture->CompressionSettings = TC_HalfFloat;
					MaterialPaintSeedTexture->MipGenSettings = TMGS_NoMipmaps;
					MaterialPaintSeedTexture->UpdateResource();
					MaterialPaintSeedTexture->PostEditChange();
				}
			}
			else
			{
				MaterialPaintSeedTexture = nullptr; // non-VT: seed directly from MaterialPaintTexture
			}
		}
	}
}

bool UShallowWaterRiverComponent::IsPaintableWaterBody(const AActor* HitActor) const
{
	if (!HitActor)
	{
		return false;
	}

	for (const TSoftObjectPtr<AWaterBody>& WaterBody : SourceRiverWaterBodies)
	{
		if (static_cast<const AActor*>(WaterBody.Get()) == HitActor)
		{
			return true;
		}
	}
	for (const TSoftObjectPtr<AWaterBody>& WaterBody : SinkRiverWaterBodies)
	{
		if (static_cast<const AActor*>(WaterBody.Get()) == HitActor)
		{
			return true;
		}
	}
	return false;
}

void UShallowWaterRiverComponent::BeginInputPaintPreview(EWaterInputPaintChannel Channel)
{
	// Restore any existing preview first, then capture fresh restore state per water body.
	EndInputPaintPreview();
	InputPaintPreviewStates.Reset();

	// The preview works by swapping the water-body materials, which are only rendered in the
	// WaterComponent render state. Capture the current render state so we can restore it on exit, then
	// force WaterComponent so the swap is visible (capture the water-component material as the per-body
	// restore state below).
	InputPaintPriorRenderState = RenderState;
	if (RenderState != EShallowWaterRenderState::WaterComponent)
	{
		RenderState = EShallowWaterRenderState::WaterComponent;
		UpdateRenderState();
	}

	auto CaptureBody = [this](const TSoftObjectPtr<AWaterBody>& CurrWaterBody)
	{
		AWaterBody* WaterBodyActor = CurrWaterBody.Get();
		if (!WaterBodyActor)
		{
			return;
		}
		TObjectPtr<UWaterBodyComponent> CurrWaterBodyComponent = WaterBodyActor->GetWaterBodyComponent();
		if (!CurrWaterBodyComponent)
		{
			return;
		}
		for (const FWaterBodyPaintPreviewState& Existing : InputPaintPreviewStates)
		{
			if (Existing.WaterBodyComp.Get() == CurrWaterBodyComponent)
			{
				return; // dedup (a body can appear in both source and sink lists)
			}
		}
		FWaterBodyPaintPreviewState State;
		State.WaterBodyComp = CurrWaterBodyComponent;
		State.PriorMaterial = CurrWaterBodyComponent->GetWaterMaterial();
		State.bPriorVisible = CurrWaterBodyComponent->IsVisible();
		InputPaintPreviewStates.Add(State);
	};

	for (const TSoftObjectPtr<AWaterBody>& CurrWaterBody : SourceRiverWaterBodies)
	{
		CaptureBody(CurrWaterBody);
	}
	for (const TSoftObjectPtr<AWaterBody>& CurrWaterBody : SinkRiverWaterBodies)
	{
		CaptureBody(CurrWaterBody);
	}

	bInputPaintPreviewActive = true;
	InputPaintPreviewChannel = Channel;
	ApplyInputPaintPreview();
}

void UShallowWaterRiverComponent::SetInputPaintPreviewChannel(EWaterInputPaintChannel Channel)
{
	if (!bInputPaintPreviewActive)
	{
		return;
	}
	InputPaintPreviewChannel = Channel;
	ApplyInputPaintPreview();
}

void UShallowWaterRiverComponent::ApplyInputPaintPreview()
{
	// The preview material just samples its PaintRT texture parameter, so the same material previews either
	// canvas - we feed whichever the active channel routes to. The normal-mask channel lives on the material
	// canvas; accel/drag/source/sink on sim.
	const bool bMaterialChannel = (InputPaintPreviewChannel == EWaterInputPaintChannel::NormalMask);

	// Resolve the preview material: a user-assigned PaintPreviewMaterial wins; otherwise fall back to a
	// lazily-loaded default. The default is cached in a Transient member rather than written back into the
	// EditAnywhere PaintPreviewMaterial, so entering paint preview never dirties the user's level/actor.
	if (!PaintPreviewMaterial && !DefaultPaintPreviewMaterial)
	{
		DefaultPaintPreviewMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/WaterAdvanced/Materials/M_SW_PaintPreview.M_SW_PaintPreview"));
	}

	TObjectPtr<UMaterialInterface> PreviewMat = PaintPreviewMaterial ? PaintPreviewMaterial : DefaultPaintPreviewMaterial;
	TObjectPtr<UTextureRenderTarget2D> PaintRT = bMaterialChannel ? MaterialPaintRT : SimPaintRT;
	const int32 ChannelIndex = bMaterialChannel ? 0 : (int32)InputPaintPreviewChannel; // Accel=0,Drag=1,Sink=2 (B)

	if (!PreviewMat)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::ApplyInputPaintPreview() - PaintPreviewMaterial is not assigned");
		return;
	}

	FVector Origin;
	FVector2D WorldSize;
	FIntPoint Res;
	const bool bHaveTransform = ComputeSimTransform(Origin, WorldSize, Res);

	for (const FWaterBodyPaintPreviewState& State : InputPaintPreviewStates)
	{
		TObjectPtr<UWaterBodyComponent> CurrWaterBodyComponent = State.WaterBodyComp.Get();
		if (!CurrWaterBodyComponent)
		{
			continue;
		}

		CurrWaterBodyComponent->SetWaterMaterial(PreviewMat);
		CurrWaterBodyComponent->SetVisibility(true);

		if (TObjectPtr<UMaterialInstanceDynamic> MID = CurrWaterBodyComponent->GetWaterMaterialInstance())
		{
			MID->SetTextureParameterValue(FName("PaintRT"), PaintRT);
			MID->SetScalarParameterValue(FName("PreviewChannel"), (float)ChannelIndex);
			if (bHaveTransform)
			{
				// Same convention as SetWaterMIDParameters / the brush: Origin is the region centre.
				MID->SetVectorParameterValue(FName("BakedWaterSimLocation"), Origin);
				MID->SetDoubleVectorParameterValue(FName("BakedWaterSimLocationDouble"), Origin);
				MID->SetVectorParameterValue(FName("BakedWaterSimSize"), FVector(WorldSize.X, WorldSize.Y, 1.0));
			}
		}
	}
}

void UShallowWaterRiverComponent::EndInputPaintPreview()
{
	if (!bInputPaintPreviewActive)
	{
		return;
	}

	for (const FWaterBodyPaintPreviewState& State : InputPaintPreviewStates)
	{
		if (TObjectPtr<UWaterBodyComponent> CurrWaterBodyComponent = State.WaterBodyComp.Get())
		{
			CurrWaterBodyComponent->SetWaterMaterial(State.PriorMaterial.Get());
			CurrWaterBodyComponent->SetVisibility(State.bPriorVisible);
		}
	}

	InputPaintPreviewStates.Reset();
	bInputPaintPreviewActive = false;

	// Restore the render state that was active before painting forced WaterComponent. UpdateRenderState()
	// reassigns the correct water-body materials/visibility for that state (superseding the per-body restore
	// above, which only matters when the prior state was already WaterComponent). Clearing
	// bInputPaintPreviewActive first ensures PostEditChangeProperty's re-pin guard doesn't fight this.
	if (RenderState != InputPaintPriorRenderState)
	{
		RenderState = InputPaintPriorRenderState;
		UpdateRenderState();
	}
}

void UShallowWaterRiverComponent::InitializeVirtualTexture(TObjectPtr<UTexture2D> InTexture)
{	
	InTexture->Modify();
	InTexture->MipGenSettings = TextureMipGenSettings::TMGS_SimpleAverage;
	InTexture->PowerOfTwoMode = ETexturePowerOfTwoSetting::StretchToPowerOfTwo;
	InTexture->VirtualTextureStreaming = true;

	InTexture->UpdateResource();	
	InTexture->WaitForStreaming(UStreamableRenderAsset::ETickStreamingFlags::SendCompletionEvents);
	InTexture->BlockOnAnyAsyncBuild();
	InTexture->PostEditChange();
}

bool UShallowWaterRiverComponent::QueryWaterAtSplinePoint(TSoftObjectPtr<AWaterBody> WaterBody, int SplinePoint, FVector& OutPos, FVector& OutTangent, float& OutWidth, float& OutDepth)
{	
	if (WaterBody != nullptr)
	{
		TObjectPtr<UWaterBodyComponent> CurrWaterBodyComponent = WaterBody->GetWaterBodyComponent();

		UWaterSplineComponent* CurrSpline = WaterBody->GetWaterSpline();
		
		if (CurrSpline != nullptr)
		{
			// -1 means last spline point
			if (SplinePoint == -1)
			{
				SplinePoint = CurrSpline->GetNumberOfSplinePoints() - 1;
			}

			UWaterSplineMetadata* Metadata = WaterBody->GetWaterSplineMetadata();

			if (Metadata != nullptr)
			{
				OutPos = CurrSpline->GetLocationAtSplineInputKey(SplinePoint, ESplineCoordinateSpace::Local);
				OutPos = CurrSpline->GetComponentTransform().TransformPosition(OutPos);

				OutWidth = Metadata->RiverWidth.Points[SplinePoint].OutVal;
				OutDepth = Metadata->Depth.Points[SplinePoint].OutVal;

				OutTangent = CurrSpline->GetLeaveTangentAtSplinePoint(SplinePoint, ESplineCoordinateSpace::Local);

				OutTangent = CurrSpline->GetComponentTransform().TransformVector(OutTangent);
				OutTangent.Normalize();
			}
			else
			{
				UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::QueryWaterAtSplinePoint() - Water spline metadata is null");
				return false;
			}
		}
		else
		{
			UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::QueryWaterAtSplinePoint() - Water spline component is null");
			return false;
		}
	}
	else
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::QueryWaterAtSplinePoint() - Water actor is null");
		return false;
	}

	return true;
}

void UShallowWaterRiverComponent::OnWaterInfoTextureArrayCreated(const UTextureRenderTarget2DArray* InWaterInfoTexture)
{	
	if (InWaterInfoTexture == nullptr)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::OnWaterInfoTextureCreated was called with NULL WaterInfoTexture");
		return;
	}
	
	WaterInfoTexture = InWaterInfoTexture;
	if (RiverSimSystem)
	{
		UTexture* WITTextureArray = Cast<UTexture>(const_cast<UTextureRenderTarget2DArray*>(WaterInfoTexture.Get()));
		if (WITTextureArray == nullptr)
		{
			UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::OnWaterInfoTextureCreated was called with Water Info Texture that isn't valid");
			return;
		}

		RiverSimSystem->SetVariableTexture(FName("WaterInfoTexture"), WITTextureArray);
	}
	else
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::OnWaterInfoTextureCreated was called with NULL ShallowWaterNiagaraSimulation");
		return;
	}
}
#endif

void UShallowWaterRiverComponent::SetPaused(bool Pause)
{
	if (RiverSimSystem)
	{
		RiverSimSystem->SetPaused(Pause);
	}

	UFFTOceanPatchSubsystem *OceanPatchSubsystem = GetWorld()->GetSubsystem<UFFTOceanPatchSubsystem>();
	if (OceanPatchSubsystem != nullptr)
	{
		TObjectPtr<UNiagaraComponent> OceanSystem = OceanPatchSubsystem->GetOceanSystem();
		if (OceanSystem)
		{
			OceanSystem->SetPaused(Pause);
		}
	}
}

void UShallowWaterRiverComponent::GetBakedWaterSimTextureSampleParameters(FVector& OutSystemPos, FVector2D& OutWorldGridSize, UTexture2D*& OutBakedWaterSurfaceTexture) const
{
	OutSystemPos = SystemPos;
	OutWorldGridSize = WorldGridSize;
	OutBakedWaterSurfaceTexture = BakedWaterSurfaceTexture;
}

void UShallowWaterRiverComponent::SetBakedWaterSimTextureSampleParametersOnMID(UMaterialInstanceDynamic* MID) const
{
	if (MID == nullptr)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::SetBakedWaterSimTextureSampleParametersOnMID() - MID is null");
		return;
	}

	// Write the baked surface texture into the virtual or non-virtual slot to match this component's render path,
	// clearing the unused slot - mirrors SetWaterMIDParameters().
	if (bUseVirtualTextures)
	{
		MID->SetTextureParameterValue("BakedWaterSimTexVT", BakedWaterSurfaceTexture);

		UTexture2D* EmptyPtr = nullptr;
		MID->SetTextureParameterValue("BakedWaterSimTex", EmptyPtr);
	}
	else
	{
		MID->SetTextureParameterValue("BakedWaterSimTex", BakedWaterSurfaceTexture);

		UTexture2D* EmptyPtr = nullptr;
		MID->SetTextureParameterValue("BakedWaterSimTexVT", EmptyPtr);
	}

	MID->SetVectorParameterValue("BakedWaterSimLocation", SystemPos);
	MID->SetDoubleVectorParameterValue("BakedWaterSimLocationDouble", SystemPos);
	MID->SetVectorParameterValue("BakedWaterSimSize", FVector(WorldGridSize.X, WorldGridSize.Y, 1));
}

void UShallowWaterRiverComponent::UpdateRenderState()
{
	TObjectPtr<UTextureRenderTarget2D>  OceanPatchNormalRT = GetSharedFFTOceanPatchNormalRTFromSubsystem(GetWorld());

	if (OceanPatchNormalRT == nullptr)
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::Rebuild() - ocean patch normal RT is not initialized");
		return;
	}
	
	NormalDetailRT = OceanPatchNormalRT;

	if (BakedSimMaterial == nullptr)
	{
		BakedSimMaterial = LoadObject<UMaterialInstance>(nullptr, TEXT("/WaterAdvanced/Niagara/Materials/SW_Water_Material_River.SW_Water_Material_River"));
	}
	
	if (BakedSimUnderWaterMaterial == nullptr)
	{
		BakedSimUnderWaterMaterial = LoadObject<UMaterialInstance>(nullptr, TEXT("/WaterAdvanced/Materials/M_UnderWater_PostProcess_Volume_SW.M_UnderWater_PostProcess_Volume_SW"));
	}

	if (BakedSimRiverToLakeTransitionMaterial == nullptr)
	{
		BakedSimRiverToLakeTransitionMaterial = LoadObject<UMaterialInstance>(nullptr, TEXT("/WaterAdvanced/Niagara/Materials/SW_Water_Material_River_To_Lake_Transition.SW_Water_Material_River_To_Lake_Transition"));
	}

	if (BakedSimRiverToOceanTransitionMaterial == nullptr)
	{
		BakedSimRiverToOceanTransitionMaterial = LoadObject<UMaterialInstance>(nullptr, TEXT("/WaterAdvanced/Niagara/Materials/SW_Water_Material_River_To_Ocean_Transition.SW_Water_Material_River_To_Ocean_Transition"));
	}
	
	if (SplineRiverMaterial == nullptr)
	{
		SplineRiverMaterial = LoadObject<UMaterialInstance>(nullptr, TEXT("/WaterAdvanced/Niagara/Materials/SW_Water_Material_River_Spline.SW_Water_Material_River_Spline"));
	}

	if (SplineRiverToLakeTransitionMaterial == nullptr)
	{
		SplineRiverToLakeTransitionMaterial = LoadObject<UMaterialInstance>(nullptr, TEXT("/WaterAdvanced/Niagara/Materials/SW_Water_Material_River_To_Lake_Transition_Spline.SW_Water_Material_River_To_Lake_Transition_Spline"));
	}

	if (SplineRiverToOceanTransitionMaterial == nullptr)
	{
		SplineRiverToOceanTransitionMaterial = LoadObject<UMaterialInstance>(nullptr, TEXT("/WaterAdvanced/Niagara/Materials/SW_Water_Material_River_To_Ocean_Transition_Spline.SW_Water_Material_River_To_Ocean_Transition_Spline"));
	}

	if (SplineRiverUnderWaterMaterial == nullptr)
	{
		SplineRiverUnderWaterMaterial = LoadObject<UMaterialInstance>(nullptr, TEXT("/WaterAdvanced/Materials/M_UnderWater_PostProcess_Volume_Spline.M_UnderWater_PostProcess_Volume_Spline"));
	}

	bool bReadBakedSim = RenderState == EShallowWaterRenderState::BakedSim || RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim || RenderState == EShallowWaterRenderState::WaterComponent;
	bool RenderWaterBody = RenderState == EShallowWaterRenderState::WaterComponent || RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim;
	bool RenderSecondary = 
		RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim || 
		RenderState == EShallowWaterRenderState::BakedSim || RenderState == EShallowWaterRenderState::LiveSim;

	if (RiverSimSystem != nullptr)
	{		
		RiverSimSystem->SetVariableVec2(FName("SimRes"), SimRes);

		RiverSimSystem->SetVariableBool(FName("RenderWaterSurface"), !RenderWaterBody);
		RiverSimSystem->SetVariableBool(FName("RenderSecondary"), RenderSecondary);
		RiverSimSystem->SetVariableBool(FName("DebugRenderBottomContour"), RenderState == EShallowWaterRenderState::DebugRenderBottomContour);
		RiverSimSystem->SetVariableBool(FName("DebugRenderFoam"), RenderState == EShallowWaterRenderState::DebugRenderFoam);
		RiverSimSystem->SetVariableBool(FName("ReadCachedSim"), bReadBakedSim);
		
		RiverSimSystem->SetVariableTextureRenderTarget("OceanNormalRT", NormalDetailRT);
		RiverSimSystem->ReinitializeSystem();
	}

	if ((RenderState == EShallowWaterRenderState::BakedSim || RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim) && 
		(BakedWaterSurfaceTexture == nullptr || BakedWaterSurfaceTexture->GetSizeX() == 0 || BakedWaterSurfaceTexture->GetSizeY() == 0))
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::UpdateRenderState() - No baked sim to render");		
	}

	for (TSoftObjectPtr<AWaterBody > CurrWaterBody : AllWaterBodies)
	{
		if (!CurrWaterBody)
		{
			UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::UpdateRenderState() - Water Body Actor is null- skipping setting render state");
			continue;
		}

		TObjectPtr<UWaterBodyRiverComponent> CurrWaterBodyComponent = Cast<UWaterBodyRiverComponent>(CurrWaterBody->GetWaterBodyComponent());

		if (CurrWaterBodyComponent != nullptr)
		{
			CurrWaterBodyComponent->SetVisibility(RenderWaterBody);

			if (RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim)
			{				
				CurrWaterBodyComponent->SetWaterMaterial(BakedSimMaterial);
				UMaterialInstanceDynamic* WaterMID = CurrWaterBodyComponent->GetWaterMaterialInstance();			
				SetWaterMIDParameters(WaterMID);

				CurrWaterBodyComponent->SetUnderwaterPostProcessMaterial(BakedSimUnderWaterMaterial);
				UMaterialInstanceDynamic* UnderWaterMID = CurrWaterBodyComponent->GetUnderwaterPostProcessMaterialInstance();
				SetWaterMIDParameters(UnderWaterMID);

				CurrWaterBodyComponent->SetLakeTransitionMaterial(BakedSimRiverToLakeTransitionMaterial);
				UMaterialInstanceDynamic* WaterLakeTransitionMID = CurrWaterBodyComponent->GetRiverToLakeTransitionMaterialInstance();
				SetWaterMIDParameters(WaterLakeTransitionMID);

				CurrWaterBodyComponent->SetOceanTransitionMaterial(BakedSimRiverToOceanTransitionMaterial);
				UMaterialInstanceDynamic* WaterOceanTransitionMID = CurrWaterBodyComponent->GetRiverToOceanTransitionMaterialInstance();
				SetWaterMIDParameters(WaterOceanTransitionMID);
												
				UMaterialInstanceDynamic* WaterInfoMID = CurrWaterBodyComponent->GetWaterInfoMaterialInstance();
				if (WaterInfoMID)
				{
					WaterInfoMID->SetTextureParameterValue("BakedWaterSimTex", BakedWaterSurfaceTexture);
					WaterInfoMID->SetTextureParameterValue("FoamTex", BakedFoamTexture);
					WaterInfoMID->SetTextureParameterValue("BakedWaterSimNormalTex", BakedWaterSurfaceNormalTexture);
					WaterInfoMID->SetVectorParameterValue("BakedWaterSimLocation", SystemPos);
					WaterInfoMID->SetDoubleVectorParameterValue("BakedWaterSimLocationDouble", SystemPos);
					WaterInfoMID->SetVectorParameterValue("BakedWaterSimSize", FVector(WorldGridSize.X, WorldGridSize.Y, 1));
				}
				else
				{
					UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::UpdateRenderState() - Water Component Water Info MID is null");
					return;
				}
			}
			else if (RenderState == EShallowWaterRenderState::WaterComponent)
			{
				CurrWaterBodyComponent->SetWaterMaterial(SplineRiverMaterial);
				CurrWaterBodyComponent->SetLakeTransitionMaterial(SplineRiverToLakeTransitionMaterial);
				CurrWaterBodyComponent->SetOceanTransitionMaterial(SplineRiverToOceanTransitionMaterial);
				CurrWaterBodyComponent->SetUnderwaterPostProcessMaterial(SplineRiverUnderWaterMaterial);
			}

			CurrWaterBodyComponent->SetUseBakedSimulationForQueriesAndPhysics(
				RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim || RenderState == EShallowWaterRenderState::BakedSim);

			/*
			// #todo(dmp): I'd prefer if we could set an editor time only static switch to control using baked sims in the material or not
			TArray<FMaterialParameterInfo> OutMaterialParameterInfos;
			TArray<FGuid> Guids;
			WaterMID->GetAllStaticSwitchParameterInfo(OutMaterialParameterInfos, Guids);

			for (FMaterialParameterInfo& MaterialParameterInfo : OutMaterialParameterInfos)
			{
				if (MaterialParameterInfo.Name == "UseBakedSim")
				{
					WaterMID->SetStaticSwitchParameterValueEditorOnly(MaterialParameterInfo, RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim);
				}
			}
			*/			
		}
	}

	bRenderStateTickInitialize = true;
}

void UShallowWaterRiverComponent::SetWaterMIDParameters(UMaterialInstanceDynamic* WaterMID)
{
	if (WaterMID)
	{		
		if (bUseVirtualTextures)
		{
			WaterMID->SetTextureParameterValue("BakedWaterSimTexVT", BakedWaterSurfaceTexture);
			WaterMID->SetTextureParameterValue("FoamTexVT", BakedFoamTexture);

			UTexture2D *EmptyPtr = nullptr;
			WaterMID->SetTextureParameterValue("BakedWaterSimTex", EmptyPtr);
			WaterMID->SetTextureParameterValue("FoamTex", EmptyPtr);

			if (bUseNormalMapVirtualTexture)
			{
				WaterMID->SetTextureParameterValue("BakedWaterSimNormalTexVT", BakedWaterSurfaceNormalTexture);
				WaterMID->SetTextureParameterValue("BakedWaterSimNormalTex", EmptyPtr);
			}
			else // compute normals in the shader
			{
				WaterMID->SetTextureParameterValue("BakedWaterSimNormalTex", EmptyPtr);
				WaterMID->SetTextureParameterValue("BakedWaterSimNormalTexVT", EmptyPtr);
			}

			// Painted material mask is baked as a VT under bUseVirtualTextures, so bind it through the VT slot.
			WaterMID->SetTextureParameterValue("MaterialPaintTextureVT", MaterialPaintTexture);
			WaterMID->SetTextureParameterValue("MaterialPaintTexture", EmptyPtr);
		}
		else
		{
			WaterMID->SetTextureParameterValue("BakedWaterSimTex", BakedWaterSurfaceTexture);
			WaterMID->SetTextureParameterValue("FoamTex", BakedFoamTexture);
			WaterMID->SetTextureParameterValue("BakedWaterSimNormalTex", BakedWaterSurfaceNormalTexture);

			UTexture2D *EmptyPtr = nullptr;
			WaterMID->SetTextureParameterValue("BakedWaterSimTexVT", EmptyPtr);
			WaterMID->SetTextureParameterValue("FoamTexVT", EmptyPtr);
			WaterMID->SetTextureParameterValue("BakedWaterSimNormalTexVT", EmptyPtr);

			WaterMID->SetTextureParameterValue("MaterialPaintTexture", MaterialPaintTexture);
			WaterMID->SetTextureParameterValue("MaterialPaintTextureVT", EmptyPtr);
		}


		WaterMID->SetVectorParameterValue("BakedWaterSimLocation", SystemPos);
		WaterMID->SetDoubleVectorParameterValue("BakedWaterSimLocationDouble", SystemPos);
		WaterMID->SetVectorParameterValue("BakedWaterSimSize", FVector(WorldGridSize.X, WorldGridSize.Y, 1));

		WaterMID->SetTextureParameterValue("NormalDetailTex", NormalDetailRT);

		WaterMID->SetScalarParameterValue("BakedWaterSimDx", SimDx);

		WaterMID->SetScalarParameterValue("UseBakedSimHack", RenderState == EShallowWaterRenderState::WaterComponentWithBakedSim ? 1 : 0);

		WaterMID->SetVectorParameterValue("SimRes", FVector(SimRes.X, SimRes.Y, 0));

		// Note: the painted material mask (MaterialPaintTexture / ...VT) is bound in the VT/non-VT branches
		// above. It shares the baked sim transform (BakedWaterSimLocation / BakedWaterSimSize), so it needs
		// no extra transform params here.
	}
	else
	{
		UE_LOGF(LogShallowWater, Warning, "UShallowWaterRiverComponent::UpdateRenderState() - Water Component MID is null");
		return;
	}
}

AShallowWaterRiver::AShallowWaterRiver(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ShallowWaterRiverComponent = CreateDefaultSubobject<UShallowWaterRiverComponent>(TEXT("ShallowWaterRiverComponent"));
	RootComponent = ShallowWaterRiverComponent;

	PrimaryActorTick.bCanEverTick = true;
	SetHidden(false);
}

