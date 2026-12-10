// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CompositeCleanPlateCaptureSession.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "CompositeActor.h"
#include "Editor.h"
#include "EditorAssetLibrary.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Layers/CompositeLayerPlate.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MediaTexture.h"
#include "Misc/App.h"
#include "Misc/PackageName.h"
#include "Passes/CompositePassColorKeyer.h"
#include "ScopedTransaction.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "CompositeCleanPlateCaptureSession"

bool UCompositeCleanPlateCaptureSession::Capture(UCompositePassColorKeyer* InKeyer)
{
	Cancel();
	if (!IsValid(InKeyer))
	{
		return false;
	}

	UCompositeLayerPlate* Plate = InKeyer->GetTypedOuter<UCompositeLayerPlate>();
	ACompositeActor* CompositeActor = InKeyer->GetTypedOuter<ACompositeActor>();
	UWorld* World = IsValid(CompositeActor) ? CompositeActor->GetWorld() : nullptr;
	UMediaTexture* MediaTexture = Plate ? Cast<UMediaTexture>(Plate->GetTexture()) : nullptr;
	UMaterial* CaptureMaterial = LoadObject<UMaterial>(
		nullptr, TEXT("/Composite/Materials/M_Composite_CleanPlateCapture.M_Composite_CleanPlateCapture"));
	if (!IsValid(World) || !FApp::CanEverRender() || !MediaTexture
		|| MediaTexture->GetWidth() <= 0 || MediaTexture->GetHeight() <= 0 || !CaptureMaterial)
	{
		return false;
	}

	UMaterialInstanceDynamic* MaterialInstance = UMaterialInstanceDynamic::Create(CaptureMaterial, this);
	if (!MaterialInstance)
	{
		return false;
	}
	MaterialInstance->SetTextureParameterValue(TEXT("MediaTexture"), MediaTexture);

	UTextureRenderTarget2D* RenderTarget = NewObject<UTextureRenderTarget2D>(this);
	RenderTarget->InitCustomFormat(MediaTexture->GetWidth(), MediaTexture->GetHeight(), PF_FloatRGBA, true);
	UKismetRenderingLibrary::ClearRenderTarget2D(World, RenderTarget, FLinearColor::Black);
	UKismetRenderingLibrary::DrawMaterialToRenderTarget(World, RenderTarget, MaterialInstance);
	RenderTarget->UpdateResourceImmediate(false);

	Keyer = InKeyer;
	CapturedTarget = RenderTarget;
	return true;
}

bool UCompositeCleanPlateCaptureSession::IsReady() const
{
	return Keyer.IsValid() && IsValid(CapturedTarget);
}

bool UCompositeCleanPlateCaptureSession::Cancel()
{
	const bool bWasReady = IsReady();
	CapturedTarget = nullptr;
	Keyer = nullptr;
	return bWasReady;
}

UTexture2D* UCompositeCleanPlateCaptureSession::SaveAsset(const FString& PackageName)
{
	if (!IsReady() || !FPackageName::IsValidLongPackageName(PackageName))
	{
		return nullptr;
	}

	// The editor asset queries refuse to run during PIE, so an existing asset would read as missing and
	// a new one could be created but neither saved nor deleted again.
	if (GEditor && GEditor->PlayWorld)
	{
		return nullptr;
	}

	const FString AssetName = FPackageName::GetLongPackageAssetName(PackageName);
	if (AssetName.IsEmpty())
	{
		return nullptr;
	}

	UTexture2D* CleanPlate = nullptr;
	bool bCreatedNewAsset = false;
	bool bWasPackageDirty = false;
	TArray<uint8> ExistingTextureSnapshot;
	FObjectWriter SnapshotWriter(ExistingTextureSnapshot);
	if (UEditorAssetLibrary::DoesAssetExist(PackageName))
	{
		CleanPlate = Cast<UTexture2D>(UEditorAssetLibrary::LoadAsset(PackageName));
		if (!CleanPlate)
		{
			return nullptr;
		}
		bWasPackageDirty = CleanPlate->GetPackage()->IsDirty();
		// Transaction serialization includes texture source bulk data, which a plain memory archive skips.
		SnapshotWriter.SetIsTransacting(true);
		SnapshotWriter.ArNoDelta = true;
		CleanPlate->Serialize(SnapshotWriter);
		// UpdateTexture returns false only before modifying the texture, so that failure needs no rollback.
		if (SnapshotWriter.IsError() || !CapturedTarget->UpdateTexture(CleanPlate))
		{
			return nullptr;
		}
	}
	else
	{
		UPackage* Package = CreatePackage(*PackageName);
		CleanPlate = CapturedTarget->ConstructTexture2D(Package, AssetName, RF_Public | RF_Standalone | RF_Transactional);
		if (!CleanPlate)
		{
			return nullptr;
		}
		FAssetRegistryModule::AssetCreated(CleanPlate);
		bCreatedNewAsset = true;
	}

	CleanPlate->UpdateResource();
	CleanPlate->MarkPackageDirty();
	if (!UEditorAssetLibrary::SaveLoadedAsset(CleanPlate))
	{
		if (bCreatedNewAsset)
		{
			UEditorAssetLibrary::DeleteLoadedAsset(CleanPlate);
		}
		else
		{
			CleanPlate->PreEditChange(nullptr);
			FObjectReader SnapshotReader(ExistingTextureSnapshot);
			SnapshotReader.SetIsTransacting(true);
			SnapshotReader.SetCustomVersions(SnapshotWriter.GetCustomVersions());
			CleanPlate->Serialize(SnapshotReader);
			CleanPlate->PostEditChange();
			CleanPlate->GetPackage()->SetDirtyFlag(bWasPackageDirty || SnapshotReader.IsError());
		}
		return nullptr;
	}

	// Saving can process editor events, so the keyer may have gone away since the readiness check.
	if (!Keyer.IsValid())
	{
		Cancel();
		return CleanPlate;
	}

	FScopedTransaction Transaction(LOCTEXT("AssignCleanPlate", "Assign Clean Plate"));
	Keyer->Modify();
	FProperty* CleanPlateProperty = FindFProperty<FProperty>(
		UCompositePassColorKeyer::StaticClass(), GET_MEMBER_NAME_CHECKED(UCompositePassColorKeyer, CleanPlate));
	check(CleanPlateProperty);
	Keyer->PreEditChange(CleanPlateProperty);
	Keyer->SetCleanPlate(CleanPlate);
	const UObject* ChangedObjects[] = { Keyer.Get() };
	FPropertyChangedEvent ChangedEvent(CleanPlateProperty, EPropertyChangeType::ValueSet, ChangedObjects);
	Keyer->PostEditChangeProperty(ChangedEvent);
	Cancel();
	return CleanPlate;
}

#undef LOCTEXT_NAMESPACE
