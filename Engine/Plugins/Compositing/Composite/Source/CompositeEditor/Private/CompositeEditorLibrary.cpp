// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeEditorLibrary.h"

#include "ActorFactories/ActorFactory.h"
#include "Camera/CameraComponent.h"
#include "Components/PrimitiveComponent.h"
#include "CompositeActor.h"
#include "CompositeCleanPlateCaptureSession.h"
#include "CompositeCoreSettings.h"
#include "CompositeEditorUtils.h"
#include "CompositeAnalytics.h"
#include "CompositeDepthMeshActor.h"
#include "Components/CompositeDepthMeshComponent.h"
#include "CompositeMaterialOverrideAssetUserData.h"
#include "CompositeMeshActor.h"
#include "CompositeModule.h"
#include "CompositeSkySphereActor.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "ISequencer.h"
#include "LevelEditorSequencerIntegration.h"
#include "LevelEditorSubsystem.h"
#include "LevelSequence.h"
#include "Layers/CompositeLayerBase.h"
#include "Layers/CompositeLayerMainRender.h"
#include "Layers/CompositeLayerPlate.h"
#include "Layers/CompositeLayerShadowReflection.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Passes/CompositePassBase.h"
#include "ScopedTransaction.h"
#include "UI/CompositeEditorPanelWorld.h"
#include "UI/CompositeEditorPanelSettings.h"
#include "UI/CompositeLayerPassListOwner.h"
#include "UI/CompositePlatePassListOwner.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CompositeEditorLibrary)

#define LOCTEXT_NAMESPACE "CompositeEditorLibrary"

namespace UE::CompositeEditor::Private
{
	/**
	 * Gets the single-list owner of one of a layer's pass lists. Every layer has its Layer passes; only plates have Media passes.
	 * Both owners keep one list each, addressed with group INDEX_NONE.
	 */
	static TSharedPtr<ICompositePassListOwner> MakePassListOwner(UCompositeLayerBase* Layer, ECompositeEditorPassGroup Group)
	{
		switch (Group)
		{
		case ECompositeEditorPassGroup::Layer:
			return MakeShared<FCompositeLayerPassListOwner>(Layer);
		case ECompositeEditorPassGroup::Media:
			if (UCompositeLayerPlate* Plate = Cast<UCompositeLayerPlate>(Layer))
			{
				return MakeShared<FCompositePlatePassListOwner>(Plate);
			}
			return nullptr;
		default:
			// Scripts can pass any byte; an unknown group has no list
			return nullptr;
		}
	}

	/** Finds the pass list holding a pass and its index there, returning that list's owner */
	static TSharedPtr<ICompositePassListOwner> FindPass(
		UCompositeLayerBase* Layer,
		const UCompositePassBase* Pass,
		ECompositeEditorPassGroup& OutGroup,
		int32& OutPassIndex)
	{
		for (ECompositeEditorPassGroup Group : { ECompositeEditorPassGroup::Layer, ECompositeEditorPassGroup::Media })
		{
			TSharedPtr<ICompositePassListOwner> Owner = MakePassListOwner(Layer, Group);
			if (!Owner.IsValid())
			{
				continue;
			}

			const int32 PassIndex = Owner->GetPassesForGroup(INDEX_NONE).IndexOfByKey(Pass);
			if (PassIndex != INDEX_NONE)
			{
				OutGroup = Group;
				OutPassIndex = PassIndex;
				return Owner;
			}
		}
		return nullptr;
	}

	/** Allowed component classes, such as Text3D, may create their primitives after the actor joins a plate. */
	static bool HasAllowedDeferredPrimitiveComponent(const AActor& Actor)
	{
		const UCompositeCorePluginSettings* Settings = GetDefault<UCompositeCorePluginSettings>();
		const TInlineComponentArray<USceneComponent*> Components(&Actor);
		return Components.ContainsByPredicate([Settings](const USceneComponent* Component)
			{
				return IsValid(Component) && Settings->IsAllowedComponentClass(Component);
			});
	}
}

ACompositeActor* UCompositeEditorLibrary::CreateDefaultCompositeActor()
{
	UWorld* World = CompositeEditorPanelWorld::GetEditorWorld();
	if (!World)
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("CreateDefaultCompositeActor", "Add Composite Actor"));
	ACompositeActor* CompositeActor = nullptr;
	if (GEditor)
	{
		if (UActorFactory* ActorFactory = GEditor->FindActorFactoryForActorClass(ACompositeActor::StaticClass()))
		{
			CompositeActor = Cast<ACompositeActor>(
				ActorFactory->CreateActor(ACompositeActor::StaticClass(), World->GetCurrentLevel(), FTransform::Identity));
		}
	}

	if (!CompositeActor)
	{
		CompositeActor = World->SpawnActor<ACompositeActor>();
		if (CompositeActor)
		{
			UCompositeLayerMainRender* MainRender = NewObject<UCompositeLayerMainRender>(
				CompositeActor, TEXT("MainRenderLayer"), RF_Transactional);
			UCompositeLayerShadowReflection* ShadowReflection = NewObject<UCompositeLayerShadowReflection>(
				CompositeActor, TEXT("ShadowReflectionLayer"), RF_Transactional);
			UCompositeLayerPlate* Plate = NewObject<UCompositeLayerPlate>(
				CompositeActor, TEXT("PlateLayer"), RF_Transactional);
			ShadowReflection->SetIsEnabled(false);
			CompositeActor->SetCompositeLayers({ MainRender, ShadowReflection, Plate });
		}
	}

	return CompositeActor;
}

UMaterialInterface* UCompositeEditorLibrary::ResolveDefaultCompositeMeshMaterial()
{
	const UCompositeEditorPanelSettings* Settings = GetDefault<UCompositeEditorPanelSettings>();
	if (!Settings || !Settings->bAutoApplyCompositeMeshMaterial)
	{
		return nullptr;
	}

	switch (Settings->CompositeMeshMaterialType)
	{
	case ECompositeMeshAppliedMaterialType::LitMaskedMaterial:
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Composite/Materials/M_CompositeMesh_Lit_Masked.M_CompositeMesh_Lit_Masked"));

	case ECompositeMeshAppliedMaterialType::UnlitAlphaMaterial:
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Composite/Materials/M_CompositeMesh_Unlit_AlphaComposite.M_CompositeMesh_Unlit_AlphaComposite"));

	case ECompositeMeshAppliedMaterialType::CustomMaterial:
		return Settings->CustomCompositeMeshMaterial.LoadSynchronous();
	}

	return nullptr;
}

bool UCompositeEditorLibrary::ApplyCompositeMeshMaterialWithEditorDefaults(UCompositeLayerPlate* Plate, AActor* Actor)
{
	if (!IsValid(Plate) || !IsValid(Actor))
	{
		UE_LOGF(LogComposite, Warning, "Cannot apply the default composite mesh material to '%ls': the plate or actor is invalid.", *GetNameSafe(Actor));
		return false;
	}

	const UCompositeEditorPanelSettings* Settings = GetDefault<UCompositeEditorPanelSettings>();
	if (!Settings || !Settings->bAutoApplyCompositeMeshMaterial)
	{
		return true;
	}

	// Depth mesh actors manage their own specialized material.
	if (Actor->IsA<ACompositeDepthMeshActor>())
	{
		return true;
	}

	UMaterialInterface* Material = ResolveDefaultCompositeMeshMaterial();
	if (!IsValid(Material))
	{
		if (Settings->CompositeMeshMaterialType == ECompositeMeshAppliedMaterialType::CustomMaterial
			&& Settings->CustomCompositeMeshMaterial.IsNull())
		{
			UE_LOGF(LogComposite, Warning, "Cannot apply the default composite mesh material to '%ls': no custom material asset is set.", *Actor->GetActorNameOrLabel());
		}
		else
		{
			UE_LOGF(LogComposite, Warning, "Cannot apply the default composite mesh material to '%ls': the configured material could not be resolved.", *Actor->GetActorNameOrLabel());
		}
		return false;
	}

	const TArray<UPrimitiveComponent*> Primitives = Plate->GetPrimitivesForActor(Actor);
	if (Primitives.IsEmpty())
	{
		if (UE::CompositeEditor::Private::HasAllowedDeferredPrimitiveComponent(*Actor))
		{
			// Nothing to apply until the allowed component creates its primitives.
			return true;
		}
		UE_LOGF(LogComposite, Warning, "Cannot apply the default composite mesh material to '%ls': the actor has no supported primitive components registered with the plate.", *Actor->GetActorNameOrLabel());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("ApplyCompositeMeshMaterialWithEditorDefaults", "Apply Composite Mesh Material"));
	for (UPrimitiveComponent* Primitive : Primitives)
	{
		if (IsValid(Primitive))
		{
			UCompositeMaterialOverrideAssetUserData::ApplyMaterial(*Primitive, Material);
		}
	}

	// Replacing materials discards the MIDs carrying the plate texture and projection parameters.
	Plate->UpdateCompositeMeshes();

	return true;
}

bool UCompositeEditorLibrary::GetAutoApplyCompositeMeshMaterial()
{
	return GetDefault<UCompositeEditorPanelSettings>()->bAutoApplyCompositeMeshMaterial;
}

void UCompositeEditorLibrary::SetAutoApplyCompositeMeshMaterial(bool bAutoApply)
{
	UCompositeEditorPanelSettings* Settings = GetMutableDefault<UCompositeEditorPanelSettings>();
	Settings->bAutoApplyCompositeMeshMaterial = bAutoApply;
	Settings->SaveConfig();
}

ECompositeMeshAppliedMaterialType UCompositeEditorLibrary::GetCompositeMeshMaterialType()
{
	return GetDefault<UCompositeEditorPanelSettings>()->CompositeMeshMaterialType;
}

void UCompositeEditorLibrary::SetCompositeMeshMaterialType(ECompositeMeshAppliedMaterialType MaterialType)
{
	UCompositeEditorPanelSettings* Settings = GetMutableDefault<UCompositeEditorPanelSettings>();
	Settings->CompositeMeshMaterialType = MaterialType;
	Settings->SaveConfig();
}

UMaterialInterface* UCompositeEditorLibrary::GetCustomCompositeMeshMaterial()
{
	return GetDefault<UCompositeEditorPanelSettings>()->CustomCompositeMeshMaterial.LoadSynchronous();
}

void UCompositeEditorLibrary::SetCustomCompositeMeshMaterial(UMaterialInterface* Material)
{
	if (Material && (!IsValid(Material) || !Material->IsAsset()))
	{
		UE_LOGF(LogComposite, Warning, "Cannot set '%ls' as the custom composite mesh material: a valid material asset is required.", *GetPathNameSafe(Material));
		return;
	}
	UCompositeEditorPanelSettings* Settings = GetMutableDefault<UCompositeEditorPanelSettings>();
	Settings->CustomCompositeMeshMaterial = Material;
	Settings->SaveConfig();
}

TArray<FName> UCompositeEditorLibrary::GetCompositeMeshHiddenColumns()
{
	return GetDefault<UCompositeEditorPanelSettings>()->CompositeMeshTableHiddenColumns;
}

void UCompositeEditorLibrary::SetCompositeMeshHiddenColumns(const TArray<FName>& HiddenColumns)
{
	UCompositeEditorPanelSettings* Settings = GetMutableDefault<UCompositeEditorPanelSettings>();
	Settings->CompositeMeshTableHiddenColumns = HiddenColumns;
	Settings->SaveConfig();
}

bool UCompositeEditorLibrary::GetSyncActorSelection()
{
	return GetDefault<UCompositeEditorPanelSettings>()->bSyncActorSelection;
}

void UCompositeEditorLibrary::SetSyncActorSelection(bool bSyncSelection)
{
	UCompositeEditorPanelSettings* Settings = GetMutableDefault<UCompositeEditorPanelSettings>();
	Settings->bSyncActorSelection = bSyncSelection;
	Settings->SaveConfig();
}

ECompositeMeshVisualizationMode UCompositeEditorLibrary::GetMeshVisualizationMode()
{
	return GetDefault<UCompositeEditorPanelSettings>()->MeshVisualizationMode;
}

bool UCompositeEditorLibrary::SetMeshVisualizationMode(ECompositeMeshVisualizationMode Mode)
{
	if (Mode != ECompositeMeshVisualizationMode::Disabled
		&& Mode != ECompositeMeshVisualizationMode::EnabledWhenNotPiloting
		&& Mode != ECompositeMeshVisualizationMode::Enabled)
	{
		return false;
	}

	UWorld* World = CompositeEditorPanelWorld::ResolvePanelWorld();
	UMaterialParameterCollection* MPC = LoadObject<UMaterialParameterCollection>(
		nullptr, UE::CompositeEditor::Private::CompositeMPCPath);
	if (!World || !MPC)
	{
		return false;
	}

	bool bIsPilotingCompositeCamera = false;
	if (GEditor)
	{
		if (ULevelEditorSubsystem* LevelEditorSubsystem = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>())
		{
			AActor* PilotedActor = LevelEditorSubsystem->GetPilotLevelActor();
			for (TActorIterator<ACompositeActor> It(World); It; ++It)
			{
				if (PilotedActor && It->GetIsActive() && It->GetCameraActor().Get() == PilotedActor)
				{
					bIsPilotingCompositeCamera = true;
					break;
				}
			}
		}
	}

	const float Value = UE::CompositeEditor::Private::ResolveMeshVisualizationValue(Mode, bIsPilotingCompositeCamera);
	UCompositeEditorPanelSettings* Settings = GetMutableDefault<UCompositeEditorPanelSettings>();
	Settings->MeshVisualizationMode = Mode;
	Settings->SaveConfig();
	UKismetMaterialLibrary::SetScalarParameterValue(
		World, MPC, FName(UE::CompositeEditor::Private::MeshVisualizationParameterName), Value);
	return true;
}

bool UCompositeEditorLibrary::AddCompositeMeshWithEditorDefaults(UCompositeLayerPlate* Plate, AActor* Actor)
{
	if (!IsValid(Plate) || !IsValid(Actor))
	{
		UE_LOGF(LogComposite, Warning, "Cannot add composite mesh actor '%ls': the plate or actor is invalid.", *GetNameSafe(Actor));
		return false;
	}

	const UCompositeCorePluginSettings* Settings = GetDefault<UCompositeCorePluginSettings>();
	const TInlineComponentArray<UPrimitiveComponent*> Primitives(Actor);
	if (!Primitives.ContainsByPredicate([Settings](const UPrimitiveComponent* Primitive)
		{
			return IsValid(Primitive) && Settings->IsAllowedPrimitiveClass(Primitive);
		})
		&& !UE::CompositeEditor::Private::HasAllowedDeferredPrimitiveComponent(*Actor))
	{
		UE_LOGF(LogComposite, Warning, "Cannot add composite mesh actor '%ls': the actor has no supported primitive components.", *Actor->GetActorNameOrLabel());
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("AddCompositeMeshWithEditorDefaults", "Add Composite Mesh"));
	Plate->Modify();

	FProperty* CompositeMeshesProperty = FindFProperty<FProperty>(
		UCompositeLayerPlate::StaticClass(), GET_MEMBER_NAME_CHECKED(UCompositeLayerPlate, CompositeMeshes));
	check(CompositeMeshesProperty);
	Plate->PreEditChange(CompositeMeshesProperty);

	const bool bAlreadyRegistered = Plate->CompositeMeshes.Contains(Actor);
	if (!bAlreadyRegistered)
	{
		Plate->CompositeMeshes.Add(Actor);
	}

	// Apply after insertion so GetPrimitivesForActor can resolve the actor through plate membership.
	const bool bMaterialApplied = ApplyCompositeMeshMaterialWithEditorDefaults(Plate, Actor);
	if (!bMaterialApplied && !bAlreadyRegistered)
	{
		Plate->CompositeMeshes.Remove(Actor);
	}

	FPropertyChangedEvent ChangedEvent(
		CompositeMeshesProperty, bAlreadyRegistered || !bMaterialApplied ? EPropertyChangeType::ValueSet : EPropertyChangeType::ArrayAdd);
	Plate->PostEditChangeProperty(ChangedEvent);
	return bMaterialApplied && Plate->CompositeMeshes.Contains(Actor);
}

ACompositeMeshActor* UCompositeEditorLibrary::CreateAndAddCompositeMeshActor(UCompositeLayerPlate* Plate)
{
	if (!IsValid(Plate))
	{
		return nullptr;
	}

	ACompositeActor* CompositeActor = Plate->GetTypedOuter<ACompositeActor>();
	if (!IsValid(CompositeActor) || !CompositeActor->GetWorld())
	{
		return nullptr;
	}

	FTransform SpawnTransform = FTransform::Identity;
	if (UCameraComponent* CameraComponent = CompositeActor->GetCameraComponent())
	{
		constexpr float MeshSize = 1000.0f;
		const float FieldOfView = FMath::DegreesToRadians(CameraComponent->FieldOfView);
		const float Distance = 0.5f * MeshSize / FMath::Tan(0.5f * FieldOfView);
		const FVector MeshLocation = CameraComponent->GetComponentLocation()
			- 0.333f * MeshSize * CameraComponent->GetUpVector()
			+ (Distance - MeshSize) * CameraComponent->GetForwardVector();
		SpawnTransform.SetLocation(MeshLocation);

		FRotator Rotation = CameraComponent->GetComponentRotation();
		Rotation.Pitch = 0.0f;
		Rotation.Roll = 0.0f;
		Rotation.Yaw -= 45.0f;
		SpawnTransform.SetRotation(Rotation.Quaternion());
		SpawnTransform.SetScale3D(2.0f * FVector::One());
	}

	FScopedTransaction Transaction(LOCTEXT("CreateAndAddCompositeMeshActor", "Add Composite Mesh"));
	ACompositeMeshActor* MeshActor = CompositeActor->GetWorld()->SpawnActor<ACompositeMeshActor>(
		ACompositeMeshActor::StaticClass(), SpawnTransform);
	if (!MeshActor || !AddCompositeMeshWithEditorDefaults(Plate, MeshActor))
	{
		if (MeshActor)
		{
			MeshActor->Destroy();
		}
		return nullptr;
	}
	return MeshActor;
}

ACompositeDepthMeshActor* UCompositeEditorLibrary::CreateAndAddCompositeDepthMeshActor(UCompositeLayerPlate* Plate)
{
	if (!IsValid(Plate))
	{
		return nullptr;
	}

	ACompositeActor* CompositeActor = Plate->GetTypedOuter<ACompositeActor>();
	if (!IsValid(CompositeActor) || !CompositeActor->GetWorld())
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("CreateAndAddCompositeDepthMeshActor", "Add Composite Depth Mesh"));
	ACompositeDepthMeshActor* DepthMeshActor = CompositeActor->GetWorld()->SpawnActor<ACompositeDepthMeshActor>();
	if (!DepthMeshActor || !AddCompositeMeshWithEditorDefaults(Plate, DepthMeshActor))
	{
		if (DepthMeshActor)
		{
			DepthMeshActor->Destroy();
		}
		return nullptr;
	}
	return DepthMeshActor;
}

UCompositeCleanPlateCaptureSession* UCompositeEditorLibrary::CaptureCleanPlate(UCompositePassColorKeyer* Keyer)
{
	UCompositeCleanPlateCaptureSession* Session = NewObject<UCompositeCleanPlateCaptureSession>(GetTransientPackage());
	return Session->Capture(Keyer) ? Session : nullptr;
}

bool UCompositeEditorLibrary::IsDepthGridMeshUpToDate(const UCompositeDepthMeshComponent* Component)
{
	return IsValid(Component) && Component->IsGridMeshUpToDate();
}

bool UCompositeEditorLibrary::GenerateDepthGridMesh(UCompositeDepthMeshComponent* Component)
{
	if (!IsValid(Component))
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("GenerateDepthGridMesh", "Generate Depth Grid Mesh"));
	return Component->GenerateGridMesh();
}

ACompositeSkySphereActor* UCompositeEditorLibrary::CreateSkySphereForPlate(UCompositeLayerPlate* Plate)
{
	if (!IsValid(Plate))
	{
		return nullptr;
	}

	ACompositeActor* CompositeActor = Plate->GetTypedOuter<ACompositeActor>();
	UWorld* World = IsValid(CompositeActor) ? CompositeActor->GetWorld() : nullptr;
	if (!World || !IsValid(Plate->GetTexture()))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("CreateSkySphereForPlate", "Place Composite Sky Sphere"));
	ACompositeSkySphereActor* SkySphereActor = World->SpawnActorDeferred<ACompositeSkySphereActor>(
		ACompositeSkySphereActor::StaticClass(), FTransform::Identity);
	if (SkySphereActor)
	{
		SkySphereActor->SetTexture(Plate->GetTexture());
		SkySphereActor->FinishSpawning(FTransform::Identity);
	}
	return SkySphereActor;
}

UCompositeLayerBase* UCompositeEditorLibrary::AddLayer(
	ACompositeActor* CompositeActor,
	TSubclassOf<UCompositeLayerBase> LayerClass,
	int32 Index)
{
	if (!IsValid(CompositeActor) || !IsValid(LayerClass.Get()) || LayerClass->HasAnyClassFlags(CLASS_Abstract))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("AddLayer", "Add Layer"));
	CompositeActor->Modify();
	FProperty* CompositeLayersProperty = FindFProperty<FProperty>(
		ACompositeActor::StaticClass(), GET_MEMBER_NAME_CHECKED(ACompositeActor, CompositeLayers));
	check(CompositeLayersProperty);
	CompositeActor->PreEditChange(CompositeLayersProperty);

	UCompositeLayerBase* NewLayer = NewObject<UCompositeLayerBase>(
		CompositeActor, LayerClass, NAME_None, RF_Transactional);
	TArray<UCompositeLayerBase*> Layers = CompositeActor->GetCompositeLayers();
	const int32 NewIndex = Index == INDEX_NONE ? Layers.Num() : FMath::Clamp(Index, 0, Layers.Num());
	Layers.Insert(NewLayer, NewIndex);

	TArray<TObjectPtr<UCompositeLayerBase>> NameSiblings;
	NameSiblings.Reserve(Layers.Num());
	for (UCompositeLayerBase* ExistingLayer : Layers)
	{
		NameSiblings.Add(ExistingLayer);
	}
	NewLayer->SetDisplayName(
		UCompositePassBase::MakeUniqueDisplayName(NewLayer->GetDisplayName(), MakeArrayView(NameSiblings), NewLayer));

	CompositeActor->SetCompositeLayers(MoveTemp(Layers));
	UE::CompositeEditor::Private::NotifyCompositeLayersChanged(*CompositeActor, CompositeLayersProperty, EPropertyChangeType::ArrayAdd);
	Composite::Analytics::RecordLayerAdded(*NewLayer);
	return NewLayer;
}

UCompositeLayerBase* UCompositeEditorLibrary::DuplicateLayer(
	ACompositeActor* DestinationActor, UCompositeLayerBase* SourceLayer, int32 Index)
{
	if (!IsValid(DestinationActor) || !IsValid(SourceLayer))
	{
		return nullptr;
	}

	ACompositeActor* SourceActor = SourceLayer->GetTypedOuter<ACompositeActor>();
	if (!IsValid(SourceActor) || !SourceActor->CompositeLayers.Contains(SourceLayer))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("DuplicateLayer", "Duplicate Layer"));
	return CopyLayer(*DestinationActor, *SourceLayer, Index);
}

UCompositeLayerBase* UCompositeEditorLibrary::CopyLayer(ACompositeActor& DestinationActor, UCompositeLayerBase& SourceLayer, int32 Index, bool bTransferPlateMeshes)
{
	DestinationActor.Modify();
	UCompositeLayerBase* NewLayer = DuplicateObject<UCompositeLayerBase>(&SourceLayer, &DestinationActor);
	if (!IsValid(NewLayer))
	{
		return nullptr;
	}
	NewLayer->SetFlags(RF_Transactional);
	UCompositeLayerPlate* NewPlate = Cast<UCompositeLayerPlate>(NewLayer);
	TArray<TSoftObjectPtr<AActor>> TransferredMeshes;
	TArray<FCompositeMeshPrimitiveReference> TransferredPrimitives;
	FCompositeSpawnableBindings TransferredBindings;
	if (NewPlate)
	{
		if (bTransferPlateMeshes)
		{
			TransferredMeshes = MoveTemp(NewPlate->CompositeMeshes);
			TransferredPrimitives = MoveTemp(NewPlate->CompositeMeshPrimitives);
			TransferredBindings = MoveTemp(NewPlate->SpawnableBindings);
		}

		// Clear copied ownership before registration, which applies plate materials to every assigned mesh,
		// and the setter would unregister the source plate's primitives.
		NewPlate->CompositeMeshes.Reset();
		NewPlate->CompositeMeshPrimitives.Reset();
		NewPlate->SpawnableBindings = FCompositeSpawnableBindings();
	}

	FProperty* CompositeLayersProperty = FindFProperty<FProperty>(
		ACompositeActor::StaticClass(), GET_MEMBER_NAME_CHECKED(ACompositeActor, CompositeLayers));
	check(CompositeLayersProperty);
	DestinationActor.PreEditChange(CompositeLayersProperty);

	TArray<UCompositeLayerBase*> Layers = DestinationActor.GetCompositeLayers();
	const int32 NewIndex = Index == INDEX_NONE ? Layers.Num() : FMath::Clamp(Index, 0, Layers.Num());
	Layers.Insert(NewLayer, NewIndex);
	TArray<TObjectPtr<UCompositeLayerBase>> NameSiblings;
	NameSiblings.Reserve(Layers.Num());
	for (UCompositeLayerBase* Layer : Layers)
	{
		NameSiblings.Add(Layer);
	}
	NewLayer->SetDisplayName(UE::CompositeEditor::Private::MakeUniqueCopiedDisplayName(
		NewLayer->GetDisplayName(), MakeArrayView(NameSiblings), NewLayer));
	DestinationActor.SetCompositeLayers(MoveTemp(Layers));
	UE::CompositeEditor::Private::NotifyCompositeLayersChanged(DestinationActor, CompositeLayersProperty, EPropertyChangeType::ArrayAdd);

	if (NewPlate && !TransferredMeshes.IsEmpty())
	{
		// Bindings are keyed by the original slots, so cache them before rejected slots are cleared.
		NewPlate->SpawnableBindings = MoveTemp(TransferredBindings);
		NewPlate->SpawnableBindings.CachePreEditState(TransferredMeshes);

		// Reject meshes another plate of this actor owns before they are assigned, so nothing touches that
		// owner's materials or primitive registration.
		const TArray<UCompositeLayerBase*> DestinationLayers = DestinationActor.GetCompositeLayers();
		for (TSoftObjectPtr<AActor>& Mesh : TransferredMeshes)
		{
			const bool bOwnedByOtherPlate = !Mesh.IsNull() && DestinationLayers.ContainsByPredicate(
				[NewPlate, &Mesh](const UCompositeLayerBase* Layer)
				{
					const UCompositeLayerPlate* OtherPlate = Cast<UCompositeLayerPlate>(Layer);
					return OtherPlate && OtherPlate != NewPlate && OtherPlate->CompositeMeshes.Contains(Mesh);
				});
			if (bOwnedByOtherPlate)
			{
				Mesh.Reset();
			}
		}

		NewPlate->CompositeMeshes = MoveTemp(TransferredMeshes);
		NewPlate->CompositeMeshPrimitives = MoveTemp(TransferredPrimitives);
		NewPlate->RefreshCompositeMeshActors(TConstArrayView<TSoftObjectPtr<AActor>>());
		NewPlate->SpawnableBindings.SyncOnPropertyChange(NewPlate->CompositeMeshes, NewPlate->GetWorld());
	}

	Composite::Analytics::RecordLayerAdded(*NewLayer);
	return NewLayer;
}

bool UCompositeEditorLibrary::MoveLayer(ACompositeActor* CompositeActor, UCompositeLayerBase* Layer, int32 NewIndex)
{
	if (!IsValid(CompositeActor) || !IsValid(Layer))
	{
		return false;
	}

	TArray<UCompositeLayerBase*> Layers = CompositeActor->GetCompositeLayers();
	const int32 OldIndex = Layers.IndexOfByKey(Layer);
	if (OldIndex == INDEX_NONE)
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("MoveLayer", "Move Layer"));
	CompositeActor->Modify();
	FProperty* CompositeLayersProperty = FindFProperty<FProperty>(
		ACompositeActor::StaticClass(), GET_MEMBER_NAME_CHECKED(ACompositeActor, CompositeLayers));
	check(CompositeLayersProperty);
	CompositeActor->PreEditChange(CompositeLayersProperty);
	Layers.RemoveAt(OldIndex);
	Layers.Insert(Layer, FMath::Clamp(NewIndex, 0, Layers.Num()));
	CompositeActor->SetCompositeLayers(MoveTemp(Layers));
	UE::CompositeEditor::Private::NotifyCompositeLayersChanged(*CompositeActor, CompositeLayersProperty, EPropertyChangeType::ArrayMove);
	return true;
}

bool UCompositeEditorLibrary::RemoveLayer(ACompositeActor* CompositeActor, UCompositeLayerBase* Layer)
{
	if (!IsValid(CompositeActor) || !IsValid(Layer))
	{
		return false;
	}

	return RemoveLayers(CompositeActor, { Layer }) == 1;
}

int32 UCompositeEditorLibrary::RemoveLayers(ACompositeActor* CompositeActor, const TArray<UCompositeLayerBase*>& Layers)
{
	if (!IsValid(CompositeActor))
	{
		return 0;
	}

	TArray<int32> LayerIndices;
	for (UCompositeLayerBase* Layer : Layers)
	{
		const int32 LayerIndex = IsValid(Layer) ? CompositeActor->CompositeLayers.IndexOfByKey(Layer) : INDEX_NONE;
		if (LayerIndex != INDEX_NONE)
		{
			LayerIndices.AddUnique(LayerIndex);
		}
	}

	if (LayerIndices.IsEmpty())
	{
		return 0;
	}

	FScopedTransaction Transaction(LayerIndices.Num() == 1
		? LOCTEXT("RemoveLayer", "Remove Layer")
		: LOCTEXT("RemoveLayers", "Remove Layers"));
	FProperty* CompositeLayersProperty = FindFProperty<FProperty>(
		ACompositeActor::StaticClass(), GET_MEMBER_NAME_CHECKED(ACompositeActor, CompositeLayers));
	check(CompositeLayersProperty);
	return UE::CompositeEditor::Private::RemoveLayersAtIndices(
		*CompositeActor, CompositeLayersProperty, CompositeActor->CompositeLayers, MoveTemp(LayerIndices));
}

UCompositePassBase* UCompositeEditorLibrary::AddPass(
	UCompositeLayerBase* Layer,
	TSubclassOf<UCompositePassBase> PassClass,
	ECompositeEditorPassGroup Group,
	int32 Index)
{
	if (!IsValid(Layer) || !IsValid(PassClass.Get()) || PassClass->HasAnyClassFlags(CLASS_Abstract)
		|| PassClass->IsChildOf<UCompositeLayerBase>())
	{
		return nullptr;
	}

	TSharedPtr<ICompositePassListOwner> Owner = UE::CompositeEditor::Private::MakePassListOwner(Layer, Group);
	constexpr int32 GroupIndex = INDEX_NONE;
	if (!Owner.IsValid())
	{
		return nullptr;
	}

	TArray<TObjectPtr<UCompositePassBase>>& Passes = Owner->GetPassesForGroup(GroupIndex);
	const int32 NewIndex = Index == INDEX_NONE ? Passes.Num() : FMath::Clamp(Index, 0, Passes.Num());
	if (!Owner->CanAddPass(PassClass, GroupIndex, NewIndex))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("AddPass", "Add Pass"));
	const int32 AddedIndex = UE::CompositeEditor::Private::AddUniquelyNamedPass(*Owner, PassClass, GroupIndex, NewIndex);
	return Owner->GetPass(GroupIndex, AddedIndex);
}

UCompositePassBase* UCompositeEditorLibrary::DuplicatePass(
	UCompositeLayerBase* DestinationLayer, UCompositePassBase* SourcePass,
	ECompositeEditorPassGroup Group, int32 Index)
{
	if (!IsValid(DestinationLayer) || !IsValid(SourcePass) || SourcePass->IsA<UCompositeLayerBase>())
	{
		return nullptr;
	}

	UCompositeLayerBase* SourceLayer = SourcePass->GetTypedOuter<UCompositeLayerBase>();
	ECompositeEditorPassGroup SourceGroup = ECompositeEditorPassGroup::Layer;
	int32 SourceIndex = INDEX_NONE;
	if (!IsValid(SourceLayer) || !UE::CompositeEditor::Private::FindPass(SourceLayer, SourcePass, SourceGroup, SourceIndex).IsValid())
	{
		return nullptr;
	}

	TSharedPtr<ICompositePassListOwner> DestinationOwner = UE::CompositeEditor::Private::MakePassListOwner(DestinationLayer, Group);
	constexpr int32 GroupIndex = INDEX_NONE;
	if (!DestinationOwner.IsValid())
	{
		return nullptr;
	}

	TArray<TObjectPtr<UCompositePassBase>>& Passes = DestinationOwner->GetPassesForGroup(GroupIndex);
	const int32 NewIndex = Index == INDEX_NONE ? Passes.Num() : FMath::Clamp(Index, 0, Passes.Num());
	if (!DestinationOwner->CanAddPass(SourcePass->GetClass(), GroupIndex, NewIndex))
	{
		return nullptr;
	}

	FScopedTransaction Transaction(LOCTEXT("DuplicatePass", "Duplicate Pass"));
	const TArray<int32> AddedIndices = DestinationOwner->CopyPasses({ SourcePass }, GroupIndex, NewIndex);
	return AddedIndices.Num() == 1 ? DestinationOwner->GetPass(GroupIndex, AddedIndices[0]) : nullptr;
}

bool UCompositeEditorLibrary::MovePass(
	UCompositeLayerBase* Layer,
	UCompositePassBase* Pass,
	ECompositeEditorPassGroup NewGroup,
	int32 NewIndex)
{
	if (!IsValid(Layer) || !IsValid(Pass))
	{
		return false;
	}

	ECompositeEditorPassGroup SourceGroup = ECompositeEditorPassGroup::Layer;
	int32 SourceIndex = INDEX_NONE;
	TSharedPtr<ICompositePassListOwner> SourceOwner = UE::CompositeEditor::Private::FindPass(Layer, Pass, SourceGroup, SourceIndex);
	TSharedPtr<ICompositePassListOwner> DestinationOwner = UE::CompositeEditor::Private::MakePassListOwner(Layer, NewGroup);
	if (!SourceOwner.IsValid() || !DestinationOwner.IsValid())
	{
		return false;
	}

	const bool bSameList = SourceGroup == NewGroup;
	TArray<TObjectPtr<UCompositePassBase>>& DestinationPasses = DestinationOwner->GetPassesForGroup(INDEX_NONE);
	const int32 ClampedIndex = FMath::Clamp(NewIndex, 0, DestinationPasses.Num() - (bSameList ? 1 : 0));
	// A reorder keeps the pass in its own list, so only a move into the other list checks what that list accepts
	if (!bSameList && !DestinationOwner->CanAddPass(Pass->GetClass(), INDEX_NONE, ClampedIndex))
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("MovePass", "Move Pass"));
	if (bSameList)
	{
		SourceOwner->MovePass(INDEX_NONE, SourceIndex, INDEX_NONE, ClampedIndex);
		return true;
	}

	// Moving between a plate's two lists: the pass keeps its outer, so it leaves one array and joins the other
	auto GetListProperty = [Layer](ECompositeEditorPassGroup InGroup)
	{
		return Layer->GetClass()->FindPropertyByName(InGroup == ECompositeEditorPassGroup::Media
			? GET_MEMBER_NAME_CHECKED(UCompositeLayerPlate, MediaPasses)
			: GET_MEMBER_NAME_CHECKED(UCompositeLayerBase, LayerPasses));
	};
	FProperty* SourceProperty = GetListProperty(SourceGroup);
	FProperty* DestinationProperty = GetListProperty(NewGroup);
	TArray<TObjectPtr<UCompositePassBase>>& SourcePasses = SourceOwner->GetPassesForGroup(INDEX_NONE);

	// Change both arrays before notifying either, so listeners never see the pass missing from both lists
	Layer->Modify();
	Layer->PreEditChange(SourceProperty);
	Layer->PreEditChange(DestinationProperty);
	SourcePasses.RemoveAt(SourceIndex);
	DestinationPasses.Insert(Pass, ClampedIndex);

	FPropertyChangedEvent SourceChangedEvent(SourceProperty, EPropertyChangeType::ArrayRemove);
	Layer->PostEditChangeProperty(SourceChangedEvent);
	FPropertyChangedEvent DestinationChangedEvent(DestinationProperty, EPropertyChangeType::ArrayAdd);
	Layer->PostEditChangeProperty(DestinationChangedEvent);
	return true;
}

bool UCompositeEditorLibrary::RemovePass(UCompositeLayerBase* Layer, UCompositePassBase* Pass)
{
	if (!IsValid(Layer) || !IsValid(Pass))
	{
		return false;
	}

	ECompositeEditorPassGroup Group = ECompositeEditorPassGroup::Layer;
	int32 PassIndex = INDEX_NONE;
	TSharedPtr<ICompositePassListOwner> Owner = UE::CompositeEditor::Private::FindPass(Layer, Pass, Group, PassIndex);
	if (!Owner.IsValid())
	{
		return false;
	}

	FScopedTransaction Transaction(LOCTEXT("RemovePass", "Remove Pass"));
	Owner->RemovePasses(INDEX_NONE, { PassIndex });
	return true;
}

FGuid UCompositeEditorLibrary::BindCompositeObjectToOpenSequencer(ULevelSequence* Sequence, UObject* Object)
{
	if (!IsValid(Sequence) || !IsValid(Object))
	{
		return FGuid();
	}

	if (UCompositeLayerBase* Layer = Cast<UCompositeLayerBase>(Object))
	{
		ACompositeActor* Actor = Layer->GetTypedOuter<ACompositeActor>();
		if (!IsValid(Actor) || !Actor->CompositeLayers.Contains(Layer))
		{
			return FGuid();
		}
	}
	else if (UCompositePassBase* Pass = Cast<UCompositePassBase>(Object))
	{
		UCompositeLayerBase* ParentLayer = Pass->GetTypedOuter<UCompositeLayerBase>();
		if (!IsValid(ParentLayer))
		{
			return FGuid();
		}
		ACompositeActor* Actor = ParentLayer->GetTypedOuter<ACompositeActor>();
		if (!IsValid(Actor) || !Actor->CompositeLayers.Contains(ParentLayer))
		{
			return FGuid();
		}
		ECompositeEditorPassGroup Group = ECompositeEditorPassGroup::Layer;
		int32 PassIndex = INDEX_NONE;
		if (!UE::CompositeEditor::Private::FindPass(ParentLayer, Pass, Group, PassIndex).IsValid())
		{
			return FGuid();
		}
	}
	else if (!Object->IsA<ACompositeActor>())
	{
		return FGuid();
	}

	for (const TWeakPtr<ISequencer>& WeakSequencer : FLevelEditorSequencerIntegration::Get().GetSequencers())
	{
		TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
		if (Sequencer.IsValid() && Sequencer->GetFocusedMovieSceneSequence() == Sequence)
		{
			FScopedTransaction Transaction(LOCTEXT("BindCompositeObjectToSequencer", "Bind Composite Object to Sequencer"));
			return Sequencer->GetHandleToObject(Object);
		}
	}
	return FGuid();
}

#undef LOCTEXT_NAMESPACE
