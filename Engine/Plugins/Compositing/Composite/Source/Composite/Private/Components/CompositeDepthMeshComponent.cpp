// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/CompositeDepthMeshComponent.h"

#include "CompositeMediaProfileSource.h"
#include "CompositeModule.h"
#include "CompositeActor.h"
#include "CompositeWorldSubsystem.h"
#include "Engine/StaticMesh.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "Engine/Texture.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "HDRHelper.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Passes/CompositePassDistortion.h"
#include "Passes/CompositePassMaterial.h"
#include "UObject/UObjectHash.h"
#include "UObject/ConstructorHelpers.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UE5ReleaseStreamObjectVersion.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetUtils/CreateStaticMeshUtil.h"
#include "CompositeDepthGridLayout.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Misc/TransactionObjectEvent.h"
#endif

#define LOCTEXT_NAMESPACE "CompositingUtilities"

namespace UE
{
	namespace Composite
	{
		namespace Private
		{
			static FLazyName CompositeDepthTextureName(TEXT("CompositeDepthTexture"));
			static FLazyName CompositeScaleFactorName(TEXT("ScaleFactor"));

			static const TCHAR* DefaultDepthMeshAssetPath = TEXT("/Composite/Meshes/SM_DepthGrid_960_540.SM_DepthGrid_960_540");

			/**
			 * Cell counts of the mesh at DefaultDepthMeshAssetPath. Keep the two in sync: generation treats this
			 * resolution as already shipped, so if they drift it hands back a mesh built for another layout and
			 * IsGridMeshUpToDate() reports it stale forever.
			 */
			static const FIntVector2 DefaultGridResolution{1920 / 2, 1080 / 2};

			UStaticMesh* LoadDefaultDepthMesh()
			{
				UStaticMesh* DefaultMesh = LoadObject<UStaticMesh>(nullptr, DefaultDepthMeshAssetPath);
				ensureMsgf(DefaultMesh, TEXT("Failed to load default composite depth mesh at %s"), DefaultDepthMeshAssetPath);

				return DefaultMesh;
			}

#if WITH_EDITOR
			/** Prefix of a generated pixel-center aligned grid. */
			static const TCHAR* GridAssetPrefix = TEXT("SM_DepthGrid_");

			/** Prefix of the uniform lattices generated before pixel-center alignment. */
			static const TCHAR* LegacyGridAssetPrefix = TEXT("SM_Grid_");

			/**
			 * Asset name for a grid resolution, shared by generation and the staleness check so a mesh's name
			 * identifies the layout it was built for. Named after the clamped cell counts, the ones the geometry is
			 * actually built from, so a non-positive resolution cannot name a layout the mesh does not have and then
			 * read as up to date forever. The prefix separates the pixel-center aligned layout from legacy uniform
			 * grids, which generation would load instead of rebuilding.
			 */
			FString MakeAssetName(const FIntVector2& InGridResolution)
			{
				const FIntVector2 NumCells = DepthGrid::GetClampedCellCounts(InGridResolution);

				return FString::Printf(TEXT("%s%d_%d"), GridAssetPrefix, NumCells.X, NumCells.Y);
			}

			FString GetAssetPath(const UCompositeDepthMeshComponent& InCompositeDepthMesh)
			{
				return TEXT("/Game/_Composure/Generated/") + MakeAssetName(InCompositeDepthMesh.GridResolution);
			}

			UStaticMesh* CreateStaticMeshAsset(UE::Geometry::FDynamicMesh3* Mesh, const FString& AssetPath)
			{
				UStaticMesh* NewStaticMesh = nullptr;

				UE::AssetUtils::FStaticMeshAssetOptions AssetOptions;

				AssetOptions.NewAssetPath = AssetPath;
				AssetOptions.NumSourceModels = 1;

				AssetOptions.bEnableRecomputeNormals = false;
				AssetOptions.bEnableRecomputeTangents = false;
				AssetOptions.bGenerateNaniteEnabledMesh = false;
				AssetOptions.NaniteSettings.FallbackPercentTriangles = 1.0;

				AssetOptions.bCreatePhysicsBody = true;
				AssetOptions.CollisionType = ECollisionTraceFlag::CTF_UseComplexAsSimple;

				AssetOptions.SourceMeshes.DynamicMeshes.Add(Mesh);

				UE::AssetUtils::FStaticMeshResults ResultData;
				UE::AssetUtils::ECreateStaticMeshResult AssetResult = UE::AssetUtils::CreateStaticMeshAsset(AssetOptions, ResultData);

				if (AssetResult == UE::AssetUtils::ECreateStaticMeshResult::Ok)
				{
					NewStaticMesh = ResultData.StaticMesh;
					NewStaticMesh->MarkPackageDirty();
					FAssetRegistryModule::AssetCreated(NewStaticMesh);
				}

				return NewStaticMesh;
			}
#endif
		}
	}
}

UCompositeDepthMeshComponent::UCompositeDepthMeshComponent(const FObjectInitializer& ObjectInitializer)
	: UStaticMeshComponent(ObjectInitializer)
	, GridResolution{UE::Composite::Private::DefaultGridResolution}
	, DepthTexture{}
{
	struct FConstructorStatics
	{
		ConstructorHelpers::FObjectFinder<UMaterialInterface> DefaultDepthMaterial;
		FConstructorStatics()
			: DefaultDepthMaterial(TEXT("/Composite/Materials/M_CompositeDepthMesh_Lit_Masked.M_CompositeDepthMesh_Lit_Masked"))
		{
		}
	};

	static FConstructorStatics ConstructorStatics;
	if (ensure(ConstructorStatics.DefaultDepthMaterial.Object != nullptr))
	{
		SetMaterial(0, ConstructorStatics.DefaultDepthMaterial.Object);
	}

	SetEnableGravity(false);
	SetGenerateOverlapEvents(false);
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetCastShadow(false);
	SetEvaluateWorldPositionOffset(true);

	// Cleanup must also happen if the source Composite disappears or stops submitting frame work.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
	PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
	bTickInEditor = true;
}

void UCompositeDepthMeshComponent::PostLoad()
{
	Super::PostLoad();

	if (!IsTemplate())
	{
		const bool bLegacyPreCDOFix = GetLinkerCustomVersion(FUE5ReleaseStreamObjectVersion::GUID)
			< FUE5ReleaseStreamObjectVersion::CompositeDepthMeshDefaultRemovedFromCDO;

		if (bLegacyPreCDOFix && GetStaticMesh() == nullptr)
		{
			if (UStaticMesh* DefaultMesh = UE::Composite::Private::LoadDefaultDepthMesh())
			{
				SetStaticMesh(DefaultMesh);
			}
		}
	}

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		UpdateMaterial();
		UE::Composite::MediaProfileSource::RefreshOpenSources(this);
	}
}

void UCompositeDepthMeshComponent::GetActiveMediaProfileTextures(TArray<UTexture*>& OutTextures) const
{
	if (DepthTexture != nullptr)
	{
		OutTextures.Add(DepthTexture);
	}
}

void UCompositeDepthMeshComponent::BeginDestroy()
{
	UE::Composite::MediaProfileSource::TryClose(this);
	ProcessedDepthTexture = nullptr;

	Super::BeginDestroy();
}

void UCompositeDepthMeshComponent::OnComponentCreated()
{
	Super::OnComponentCreated();

	if (IsTemplate())
	{
		return;
	}

	if (GetStaticMesh() != nullptr)
	{
		// Respect an explicit override from a Blueprint subclass or external caller.
		return;
	}

	if (UStaticMesh* DefaultMesh = UE::Composite::Private::LoadDefaultDepthMesh())
	{
		SetStaticMesh(DefaultMesh);
	}
}

void UCompositeDepthMeshComponent::OnRegister()
{
	Super::OnRegister();

	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		if (UCompositeWorldSubsystem* Subsystem = UWorld::GetSubsystem<UCompositeWorldSubsystem>(GetWorld()))
		{
			Subsystem->RegisterDepthMesh(this);
		}
		UpdateMaterial();
	}
}

void UCompositeDepthMeshComponent::OnUnregister()
{
	if (UCompositeWorldSubsystem* Subsystem = UWorld::GetSubsystem<UCompositeWorldSubsystem>(GetWorld()))
	{
		Subsystem->UnregisterDepthMesh(this);
	}
	ResetDepthProcessing();
	Super::OnUnregister();
}

void UCompositeDepthMeshComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (ProcessedDepthTexture)
	{
		ACompositeActor* Context = ResolveCompositeActor();
		if (!Context || !Context->IsRendering() || Context != ProcessedCompositeActor.Get()
			|| DepthTexture != ProcessedSourceTexture.Get() || IsHDREnabled())
		{
			ResetDepthProcessing();
		}
	}
}

ACompositeActor* UCompositeDepthMeshComponent::ResolveCompositeActor() const
{
	ACompositeActor* Result = nullptr;
	const UCompositeWorldSubsystem* Subsystem = UWorld::GetSubsystem<UCompositeWorldSubsystem>(GetWorld());
	if (Subsystem)
	{
		for (const TWeakObjectPtr<ACompositeActor>& WeakActor : Subsystem->GetActors())
		{
			ACompositeActor* Actor = WeakActor.Get();
			if (!Actor || !Actor->GetIsActive())
			{
				continue;
			}
			if (Result)
			{
				// SetIsActive enforces exclusivity. Do not choose by registration order if
				// serialized state temporarily violates it during load or reconstruction.
				return nullptr;
			}
			Result = Actor;
		}
	}
	return Result;
}

bool UCompositeDepthMeshComponent::IsDepthPassClassSupported(const UClass* InClass)
{
	return InClass && InClass->IsChildOf(UCompositePassBase::StaticClass())
		&& !InClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists)
		&& InClass->GetDefaultObject<UCompositePassBase>()->SupportsDepthProcessing();
}

TArray<UClass*> UCompositeDepthMeshComponent::GetAllowedDepthPassClasses() const
{
	TArray<UClass*> Classes;
	GetDerivedClasses(UCompositePassBase::StaticClass(), Classes);
	Classes.RemoveAll([](const UClass* Class) { return !IsDepthPassClassSupported(Class); });
	return Classes;
}

void UCompositeDepthMeshComponent::ResetDepthProcessing(const ACompositeActor* InCompositeActor)
{
	if (InCompositeActor && ProcessedCompositeActor.Get() != InCompositeActor)
	{
		return;
	}

	if (ProcessedDepthTexture)
	{
		ProcessedDepthTexture = nullptr;
		UpdateMaterial();
	}
	ProcessedSourceTexture.Reset();
	ProcessedCompositeActor.Reset();
}

void UCompositeDepthMeshComponent::AddPreprocessingPasses(FCompositeTraversalContext& InContext, FSceneRenderingBulkObjectAllocator& InFrameAllocator)
{
	using namespace UE::CompositeCore;
	check(InContext.bCollectPreprocessingPasses);

	ACompositeActor* CompositeActor = ResolveCompositeActor();
	if (DepthPasses.IsEmpty() || !IsValid(DepthTexture) || !CompositeActor || !CompositeActor->IsRendering() || IsHDREnabled())
	{
		ResetDepthProcessing();
		return;
	}

	const FIntPoint Size(FMath::RoundToInt(DepthTexture->GetSurfaceWidth()), FMath::RoundToInt(DepthTexture->GetSurfaceHeight()));
	if (Size.X <= 0 || Size.Y <= 0)
	{
		ResetDepthProcessing();
		return;
	}

	FResourceMetadata Metadata;
	Metadata.Filter = DepthTextureFilter == ECompositeDepthTextureFilter::Nearest ? SF_Point : SF_Bilinear;
	const ResourceId SourceId = InContext.FindOrCreateExternalTexture(DepthTexture, Metadata);
	FPassInputDecl Input = MakeExternalInput(SourceId);
	FCompositeCorePassProxy* LastProxy = nullptr;

	TGuardValue<bool> PreprocessingGuard(InContext.bIsPreprocessing, true);
	TGuardValue<bool> DepthGuard(InContext.bIsDepthProcessing, true);
	TGuardValue<EPixelFormat> PrecisionGuard(InContext.DepthOutputFormat,
		DepthPrecision == ECompositeDepthPrecision::HalfFloat ? PF_FloatRGBA : PF_A32B32G32R32F);
	AActor* Camera = CompositeActor->GetCameraActor().Get();
	TGuardValue<TOptional<uint32>> CameraGuard(InContext.SourceCameraActorId, Camera ? TOptional<uint32>(Camera->GetUniqueID()) : TOptional<uint32>());

	// Explicit sub-pass edges keep consumers of the same source independent, including color plate processing.
	for (int32 Index = DepthPasses.Num() - 1; Index >= 0; --Index)
	{
		const UCompositePassBase* Pass = DepthPasses[Index];
		if (!IsValid(Pass) || !IsDepthPassClassSupported(Pass->GetClass()) || !Pass->GetIsActive())
		{
			continue;
		}
		if (const UCompositePassMaterial* Material = Cast<UCompositePassMaterial>(Pass); Material && !Material->CanProcessDepth())
		{
			continue;
		}
		if (FCompositeCorePassProxy* Proxy = Pass->GetProxy(Input, InContext, InFrameAllocator))
		{
			LastProxy = Proxy;
			Input = MakePassInput(Proxy);
		}
	}

	if (!LastProxy)
	{
		ResetDepthProcessing();
		return;
	}

	const ETextureRenderTargetFormat Format = DepthPrecision == ECompositeDepthPrecision::HalfFloat ? RTF_RGBA16f : RTF_RGBA32f;
	if (!IsValid(ProcessedDepthTexture) || ProcessedDepthTexture->SizeX != Size.X
		|| ProcessedDepthTexture->SizeY != Size.Y || ProcessedDepthTexture->RenderTargetFormat != Format)
	{
		// Old frame work may still write its output after a reset or resize. Never reassign that target.
		ProcessedDepthTexture = NewObject<UTextureRenderTarget2D>(GetTransientPackage(), NAME_None, RF_Transient);
		ProcessedDepthTexture->RenderTargetFormat = Format;
		ProcessedDepthTexture->bForceLinearGamma = true;
		ProcessedDepthTexture->bSupportsUAV = true;
		ProcessedDepthTexture->AddressX = TA_Clamp;
		ProcessedDepthTexture->AddressY = TA_Clamp;
		ProcessedDepthTexture->InitAutoFormat(Size.X, Size.Y);
	}
	// Frame work resolves external textures lazily, including after the component releases its binding.
	InFrameAllocator.Create<TStrongObjectPtr<UTextureRenderTarget2D>>(ProcessedDepthTexture.Get());
	const ResourceId OutputId = InContext.FindOrCreateExternalTexture(ProcessedDepthTexture, Metadata);
	LastProxy->DeclarePrimaryOutputOverride(OutputId);
	InContext.PreprocessingPasses.FindOrAdd(SourceId).Add(LastProxy);
	ProcessedSourceTexture = DepthTexture;
	ProcessedCompositeActor = CompositeActor;
	UpdateMaterial();
}

FText UCompositeDepthMeshComponent::GetDepthProcessingWarning() const
{
	if (DepthPasses.IsEmpty())
	{
		return FText::GetEmpty();
	}
	if (IsHDREnabled())
	{
		return LOCTEXT("DepthHDRUnsupported", "Composite rendering does not support HDR output. Depth processing is bypassed and the mesh uses the unprocessed source.");
	}
	ACompositeActor* Actor = ResolveCompositeActor();
	if (!Actor)
	{
		return LOCTEXT("DepthActiveCompositeMissing", "Depth processing requires exactly one active Composite in this world. Activate a Composite to supply its camera and processing graph. The mesh uses the unprocessed depth texture.");
	}
	if (!Actor->IsRendering())
	{
		return LOCTEXT("DepthActiveCompositeNotRendering", "The active Composite is not rendering. The mesh uses the unprocessed depth texture.");
	}
	if (!DepthTexture)
	{
		return LOCTEXT("DepthSourceMissing", "Assign a depth texture to enable depth processing.");
	}
	const UTextureRenderTarget2D* SourceTarget = Cast<UTextureRenderTarget2D>(DepthTexture);
	if (SourceTarget ? SourceTarget->IsSRGB() : DepthTexture->SRGB)
	{
		return LOCTEXT("DepthSourceSRGB", "Depth is numeric data. Disable sRGB on the source texture to avoid color decoding before depth processing.");
	}
	for (const UCompositePassBase* Pass : DepthPasses)
	{
		if (!IsValid(Pass) || !Pass->GetIsEnabled())
		{
			continue;
		}
		if (!IsDepthPassClassSupported(Pass->GetClass()))
		{
			return LOCTEXT("DepthUnsupportedPass", "The stack contains an incompatible pass. It is skipped; alpha masking and color operations are not depth operations.");
		}
		if (const UCompositePassDistortion* Distortion = Cast<UCompositePassDistortion>(Pass))
		{
			const AActor* Camera = Actor->GetCameraActor().Get();
			if (!Camera || !Distortion->HasCalibrationForCamera(Camera->GetUniqueID()))
			{
				return LOCTEXT("DepthCalibrationMissing", "The Composite camera has no lens calibration available for depth processing. Use the Temporal Super Resolution lens distortion mode. Distortion is bypassed; no viewport-camera fallback is used.");
			}
		}
		if (const UCompositePassMaterial* Material = Cast<UCompositePassMaterial>(Pass); Material && Material->GetIsActive() && !Material->CanProcessDepth())
		{
			return LOCTEXT("DepthMaterialUnsupported", "Depth materials must use a scene-color blendable location. Their base material must disable pre-exposure scaling unless it is after tonemapping. The incompatible material is skipped.");
		}
	}
	return FText::GetEmpty();
}

FBoxSphereBounds UCompositeDepthMeshComponent::CalcBounds(const FTransform& LocalToWorld) const
{
	const FVector Origin = LocalToWorld.TransformPosition(FVector::ZeroVector);
	return FBoxSphereBounds(FBox::BuildAABB(Origin, FVector::One() * UE_LARGE_HALF_WORLD_MAX));
}

void UCompositeDepthMeshComponent::SetDepthTexture(UTexture* InValue)
{
	// Property writes can bypass this setter. Validate the processed source as well as the current property.
	if (DepthTexture != InValue || (ProcessedDepthTexture && (!InValue || ProcessedSourceTexture.Get() != InValue)))
	{
		DepthTexture = InValue;
		ResetDepthProcessing();
	}
	UE::Composite::MediaProfileSource::RefreshOpenSources(this);
	UpdateMaterial();
}

void UCompositeDepthMeshComponent::SetScaleFactor(float InValue)
{
	ScaleFactor = InValue;
	UpdateMaterial();
}

void UCompositeDepthMeshComponent::UpdateMaterial()
{
	UMaterialInterface* MaterialInterface = GetMaterial(0);
	if (!IsValid(MaterialInterface))
	{
		return;
	}

	TArray<FMaterialParameterInfo> ParameterInfo;
	TArray<FGuid> ParameterIds;
	MaterialInterface->GetAllTextureParameterInfo(ParameterInfo, ParameterIds);

	// Avoid conversion to MID if parameter doesn't exist
	const bool bHasTextureParameter = ParameterInfo.ContainsByPredicate([](const FMaterialParameterInfo& ParamInfo)
		{
			return ParamInfo.Name.IsEqual(UE::Composite::Private::CompositeDepthTextureName);
		}
	);

	if (bHasTextureParameter)
	{
		UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(MaterialInterface);
		if (!MID)
		{
			MID = CreateAndSetMaterialInstanceDynamic(0);
		}
		else if (MID->GetOuter() != this)
		{
			// The depth binding is component-specific even when callers assign a shared MID.
			UMaterialInstanceDynamic* OwnedMID = UMaterialInstanceDynamic::Create(MID->Parent, this);
			OwnedMID->CopyParameterOverrides(MID);
			SetMaterial(0, OwnedMID);
			MID = OwnedMID;
		}

		if (ensureMsgf(MID, TEXT("Expected a material instance dynamic")))
		{
			UTexture* MaterialDepthTexture = ProcessedDepthTexture ? static_cast<UTexture*>(ProcessedDepthTexture.Get()) : DepthTexture.Get();
			if (!MaterialDepthTexture)
			{
				// SetTextureParameterValue ignores null. Restore the parent's default rather than leaving a
				// stale media texture (or a pooled target that another consumer can overwrite) bound.
				if (MID->Parent)
				{
					MID->Parent->GetTextureParameterValue(FMaterialParameterInfo(UE::Composite::Private::CompositeDepthTextureName), MaterialDepthTexture);
				}
				if (!MaterialDepthTexture && GEngine)
				{
					MaterialDepthTexture = GEngine->DefaultTexture;
				}
			}
			MID->SetTextureParameterValue(UE::Composite::Private::CompositeDepthTextureName, MaterialDepthTexture);
			MID->SetScalarParameterValue(UE::Composite::Private::CompositeScaleFactorName, ScaleFactor);
		}
	}
}

#if WITH_EDITOR
void UCompositeDepthMeshComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	ResetDepthProcessing();

	// A GridResolution edit deliberately does not rebuild the mesh: generation writes a million-triangle
	// asset, too slow for every spinbox edit. GenerateGridMesh() is the explicit trigger.

	if (PropertyChangedEvent.GetMemberPropertyName() == GET_MEMBER_NAME_CHECKED(ThisClass, DepthTexture))
	{
		UE::Composite::MediaProfileSource::RefreshOpenSources(this);
	}

	// To be safe, we update the material on any mesh change
	UpdateMaterial();
}

void UCompositeDepthMeshComponent::PostTransacted(const FTransactionObjectEvent& InTransactionEvent)
{
	Super::PostTransacted(InTransactionEvent);

	if (InTransactionEvent.HasPropertyChanges())
	{
		ResetDepthProcessing();
		if (InTransactionEvent.GetEventType() == ETransactionObjectEventType::UndoRedo
			&& InTransactionEvent.GetChangedProperties().Contains(GET_MEMBER_NAME_CHECKED(ThisClass, DepthTexture)))
		{
			UE::Composite::MediaProfileSource::RefreshOpenSources(this);
		}

		UpdateMaterial();
	}
}

bool UCompositeDepthMeshComponent::IsGridMeshUpToDate() const
{
	using namespace UE::Composite::Private;

	const UStaticMesh* AssignedMesh = GetStaticMesh();
	if (AssignedMesh == nullptr)
	{
		return false;
	}

	const FString MeshName = AssignedMesh->GetName();
	if (MeshName == MakeAssetName(GridResolution))
	{
		return true;
	}

	// Only a grid is claimed to be stale. Anything else is an intentional override, whose layout this
	// component has no say over, so reporting it would be a warning the user cannot act on.
	return !MeshName.StartsWith(GridAssetPrefix) && !MeshName.StartsWith(LegacyGridAssetPrefix);
}

bool UCompositeDepthMeshComponent::GenerateGridMesh()
{
	using namespace UE::Composite::Private;

	UStaticMesh* NewStaticMesh = nullptr;

	if (GridResolution == DefaultGridResolution)
	{
		// The plugin ships this layout, so generating would only duplicate it into the project.
		NewStaticMesh = LoadDefaultDepthMesh();
	}
	else
	{
		const FString AssetPath = GetAssetPath(*this);

		// Do we already have this mesh?
		NewStaticMesh = Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, *AssetPath));

		if (!IsValid(NewStaticMesh))
		{
			using namespace UE::Composite::DepthGrid;

			UE::Geometry::FDynamicMesh3 GridMesh;
			if (!BuildGridMesh(GridResolution, GridMesh))
			{
				UE_LOG(LogComposite, Warning,
					TEXT("Depth grid resolution %dx%d needs %lld vertices, over the %lld the editor can build. Lower GridResolution."),
					GridResolution.X, GridResolution.Y, GetTotalVertexCount(GridResolution), MaxNumVertices);

				return false;
			}

			NewStaticMesh = CreateStaticMeshAsset(&GridMesh, AssetPath);
		}
	}

	if (!IsValid(NewStaticMesh))
	{
		// Keep whatever is assigned rather than clearing it, so a failure is recoverable.
		UE_LOG(LogComposite, Warning, TEXT("Failed to obtain a depth grid mesh for resolution %dx%d"),
			GridResolution.X, GridResolution.Y);

		return false;
	}

	// The details panel button opens a transaction but does not mark the component itself.
	Modify();

	SetStaticMesh(NewStaticMesh);

	return true;
}
#endif

#undef LOCTEXT_NAMESPACE
