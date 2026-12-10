// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StaticMeshToolset.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "Editor.h"
#include "EditorToolsetHelpers.h"
#include "Engine/StaticMesh.h"
#include "InterchangeGenericAnimationPipeline.h"
#include "InterchangeGenericAssetsPipeline.h"
#include "InterchangeGenericAssetsPipelineSharedSettings.h"
#include "InterchangeGenericMeshPipeline.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInterface.h"
#include "Rendering/NaniteResources.h"
#include "StaticMeshEditorSubsystem.h"
#include "StaticMeshEditorSubsystemHelpers.h"
#include "ToolsetRegistry/AssetHelpers.h"

namespace
{
	// Sentinel accepted by SetQualityLevelMinLod to clear a quality level's override.
	constexpr int32 GClearQualityLevelMinLod = -1;
}

UAsyncImportResult* UStaticMeshToolset::ImportFile(
	const FString& FolderPath, const FString& AssetName, const FString& SourceFile,
	bool bImportMaterials, bool bImportTextures, bool bCombineMeshes,
	bool bReplaceExisting, bool bSave, float ImportUniformScale, bool bRecomputeNormals, bool bImportCollision)
{
	using namespace UE::AsyncFunctionResult;

	if (!FMath::IsFinite(ImportUniformScale) || ImportUniformScale <= 0.0f)
	{
		return MakeErrorResult<UAsyncImportResult>(FString::Printf(
			TEXT("ImportUniformScale must be a finite number greater than zero, not %g."), ImportUniformScale));
	}

	return UE::EditorToolset::ImportMeshFile(FolderPath, AssetName, SourceFile, bImportMaterials, bImportTextures,
		bReplaceExisting, bSave, UStaticMesh::StaticClass(),
		[bCombineMeshes, ImportUniformScale, bRecomputeNormals, bImportCollision](UInterchangeGenericAssetsPipeline& Pipeline)
		{
			Pipeline.ImportOffsetUniformScale = ImportUniformScale;
			// Forces the mesh type the way UInterchangeGenericMeshPipeline does for a custom LOD
			// import, so the project's mesh-type gates cannot leave the import with no StaticMesh.
			if (Pipeline.CommonMeshesProperties)
			{
				Pipeline.CommonMeshesProperties->ForceAllMeshAsType = EInterchangeForceMeshType::IFMT_StaticMesh;
				Pipeline.CommonMeshesProperties->bConvertStaticsWithAnimatedTransformToSkeletals = false;
				Pipeline.CommonMeshesProperties->bRecomputeNormals = bRecomputeNormals;
			}
			if (Pipeline.MeshPipeline)
			{
				Pipeline.MeshPipeline->bCollision = bImportCollision;
				Pipeline.MeshPipeline->bImportStaticMeshes = true;
				Pipeline.MeshPipeline->bImportSkeletalMeshes = false;
				Pipeline.MeshPipeline->CombineStaticMeshesBehavior = bCombineMeshes
					? EInterchangeCombineStaticMeshesBehavior::All
					: EInterchangeCombineStaticMeshesBehavior::DoNotCombine;
			}
			if (Pipeline.CommonSkeletalMeshesAndAnimationsProperties)
			{
				// The pipeline turns off static mesh import when importing only animations.
				Pipeline.CommonSkeletalMeshesAndAnimationsProperties->bImportOnlyAnimations = false;
			}
			if (Pipeline.AnimationPipeline)
			{
				Pipeline.AnimationPipeline->bImportAnimations = false;
			}
		});
}

int32 UStaticMeshToolset::GetLodCount(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return 0;
	}
	return Mesh->GetNumLODs();
}

int32 UStaticMeshToolset::GetTriangleCount(UStaticMesh* Mesh, int32 LodIndex)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return 0;
	}
	if (!ValidateLodIndex(Mesh, LodIndex))
	{
		return 0;
	}
	return Mesh->GetNumTriangles(LodIndex);
}

int32 UStaticMeshToolset::GetVertexCount(UStaticMesh* Mesh, int32 LodIndex)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return 0;
	}
	if (!ValidateLodIndex(Mesh, LodIndex))
	{
		return 0;
	}
	return Mesh->GetNumVertices(LodIndex);
}

FBox UStaticMeshToolset::GetBounds(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return FBox(ForceInit);
	}
	return Mesh->GetBoundingBox();
}

TArray<FString> UStaticMeshToolset::GetMaterialSlots(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return {};
	}
	TArray<FString> Result;
	Result.Reserve(Mesh->GetStaticMaterials().Num());
	for (const FStaticMaterial& Material : Mesh->GetStaticMaterials())
	{
		Result.Add(Material.MaterialSlotName.ToString());
	}
	return Result;
}

UMaterialInterface* UStaticMeshToolset::GetMaterial(UStaticMesh* Mesh, const FString& SlotName)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return nullptr;
	}
	const int32 SlotIndex = GetMaterialSlotIndex(Mesh, SlotName);
	if (SlotIndex == INDEX_NONE)
	{
		return nullptr;
	}
	UMaterialInterface* Material = Mesh->GetMaterial(SlotIndex);
	if (!Material)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("No material assigned to slot \"%s\" on %s."), *SlotName, *Mesh->GetName()));
		return nullptr;
	}
	return Material;
}

bool UStaticMeshToolset::SetMaterial(UStaticMesh* Mesh, const FString& SlotName, UMaterialInterface* Material)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	const int32 SlotIndex = GetMaterialSlotIndex(Mesh, SlotName);
	if (SlotIndex == INDEX_NONE)
	{
		return false;
	}
	Mesh->Modify();
	Mesh->SetMaterial(SlotIndex, Material);
	return Mesh->GetMaterial(SlotIndex) == Material;
}

TArray<float> UStaticMeshToolset::GetLodThresholds(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return {};
	}
	UStaticMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return {};
	}
	return Smes->GetLodScreenSizes(Mesh);
}

bool UStaticMeshToolset::SetLodThresholds(UStaticMesh* Mesh, const TArray<float>& Thresholds)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	const int32 LodCount = Mesh->GetNumLODs();
	if (Thresholds.Num() != LodCount)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Expected %d threshold(s) (one per LOD), got %d."), LodCount, Thresholds.Num()));
		return false;
	}
	UStaticMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return false;
	}
	const int32 SourceModelCount = Smes->GetLodCount(Mesh);
	if (SourceModelCount < LodCount)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("%s has no editable LOD source data resident (built LODs: %d, editable source ")
			TEXT("models: %d); cannot set LOD thresholds on this asset."),
			*Mesh->GetName(), LodCount, SourceModelCount));
		return false;
	}
	for (int32 Index = 0; Index < Thresholds.Num(); ++Index)
	{
		if (Thresholds[Index] <= 0.0f)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Threshold at index %d must be greater than 0.0, got %f."), Index, Thresholds[Index]));
			return false;
		}
	}
	for (int32 Index = 1; Index < Thresholds.Num(); ++Index)
	{
		if (Thresholds[Index] >= Thresholds[Index - 1])
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Thresholds must be in strictly descending order. threshold[%d]=%f is not less ")
				TEXT("than threshold[%d]=%f."),
				Index, Thresholds[Index], Index - 1, Thresholds[Index - 1]));
			return false;
		}
	}
	return Smes->SetLodScreenSizes(Mesh, Thresholds);
}

int32 UStaticMeshToolset::GenerateLods(UStaticMesh* Mesh, const TArray<float>& TrianglePercents)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return 0;
	}
	if (!ValidateTrianglePercents(TrianglePercents))
	{
		return 0;
	}
	UStaticMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return 0;
	}

	// ReductionSettings is 1-indexed: the first entry specifies LOD0 (base mesh, no reduction),
	// and subsequent entries create LOD1, LOD2, etc.
	FStaticMeshReductionOptions Options;
	Options.bAutoComputeLODScreenSize = true;
	Options.ReductionSettings.Reserve(TrianglePercents.Num() + 1);
	{
		FStaticMeshReductionSettings Lod0;
		Lod0.PercentTriangles = 1.0f;
		Options.ReductionSettings.Add(Lod0);
	}
	for (float Percent : TrianglePercents)
	{
		FStaticMeshReductionSettings Setting;
		Setting.PercentTriangles = Percent;
		Options.ReductionSettings.Add(Setting);
	}
	return Smes->SetLods(Mesh, Options);
}

bool UStaticMeshToolset::RemoveLods(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	UStaticMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return false;
	}
	return Smes->RemoveLods(Mesh);
}

bool UStaticMeshToolset::GenerateConvexCollisions(
	UStaticMesh* Mesh, int32 HullCount, int32 MaxHullVerts, int32 HullPrecision)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	UStaticMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return false;
	}
	return Smes->SetConvexDecompositionCollisions(Mesh, HullCount, MaxHullVerts, HullPrecision);
}

bool UStaticMeshToolset::RemoveCollisions(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	UStaticMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return false;
	}
	return Smes->RemoveCollisions(Mesh);
}

TEnumAsByte<ECollisionTraceFlag> UStaticMeshToolset::GetCollisionComplexity(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return ECollisionTraceFlag::CTF_UseDefault;
	}
	UStaticMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return ECollisionTraceFlag::CTF_UseDefault;
	}
	return Smes->GetCollisionComplexity(Mesh);
}

void UStaticMeshToolset::SetCollisionComplexity(UStaticMesh* Mesh, TEnumAsByte<ECollisionTraceFlag> Complexity)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return;
	}
	UStaticMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return;
	}
	if (!Smes->SetCollisionComplexity(Mesh, Complexity))
	{
		UKismetSystemLibrary::RaiseScriptError(
			FString::Printf(TEXT("Failed to set collision complexity on %s."), *Mesh->GetName()));
	}
}

TMap<EPerQualityLevels, int32> UStaticMeshToolset::GetQualityLevelMinLod(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return {};
	}
	TMap<EPerQualityLevels, int32> Overrides;
	int32 Default = 0;
	Mesh->GetMinLODForQualityLevels(Overrides, Default);
	return Overrides;
}

int32 UStaticMeshToolset::GetQualityLevelMinLodDefault(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return 0;
	}
	TMap<EPerQualityLevels, int32> Overrides;
	int32 Default = 0;
	Mesh->GetMinLODForQualityLevels(Overrides, Default);
	return Default;
}

void UStaticMeshToolset::SetQualityLevelMinLod(UStaticMesh* Mesh, const TMap<EPerQualityLevels, int32>& Overrides)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return;
	}
	TMap<EPerQualityLevels, int32> Current;
	int32 Default = 0;
	Mesh->GetMinLODForQualityLevels(Current, Default);

	for (const TPair<EPerQualityLevels, int32>& Pair : Overrides)
	{
		if (Pair.Value == GClearQualityLevelMinLod)
		{
			Current.Remove(Pair.Key);
		}
		else
		{
			if (!ValidateMinLod(Pair.Value, GClearQualityLevelMinLod))
			{
				return;
			}
			Current.Add(Pair.Key, Pair.Value);
		}
	}
	Mesh->Modify();
	Mesh->SetMinLODForQualityLevels(Current, Default);
}

void UStaticMeshToolset::SetQualityLevelMinLodDefault(UStaticMesh* Mesh, int32 Default)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return;
	}
	if (!ValidateMinLod(Default))
	{
		return;
	}
	TMap<EPerQualityLevels, int32> Overrides;
	int32 CurrentDefault = 0;
	Mesh->GetMinLODForQualityLevels(Overrides, CurrentDefault);
	Mesh->Modify();
	Mesh->SetMinLODForQualityLevels(Overrides, Default);
}

bool UStaticMeshToolset::IsNaniteMesh(UStaticMesh* Mesh)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return false;
	}
	return Mesh->HasValidNaniteData();
}

void UStaticMeshToolset::SetNaniteEnabled(UStaticMesh* Mesh, bool bEnabled)
{
	if (!Mesh)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Mesh must not be null."));
		return;
	}
	UStaticMeshEditorSubsystem* Smes = GetSmes();
	if (!Smes)
	{
		return;
	}
	FMeshNaniteSettings Settings = Smes->GetNaniteSettings(Mesh);
	Settings.bEnabled = bEnabled;
	Smes->SetNaniteSettings(Mesh, Settings);
}

int32 UStaticMeshToolset::GetMaterialSlotIndex(const UStaticMesh* Mesh, const FString& SlotName)
{
	const int32 SlotIndex = Mesh->GetMaterialIndex(FName(*SlotName));
	if (SlotIndex < 0)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("Material slot \"%s\" not found on %s."), *SlotName, *Mesh->GetName()));
		return INDEX_NONE;
	}
	return SlotIndex;
}

bool UStaticMeshToolset::ValidateLodIndex(const UStaticMesh* Mesh, int32 LodIndex)
{
	const int32 LodCount = Mesh->GetNumLODs();
	if (LodIndex < 0 || LodIndex >= LodCount)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("LOD index %d is out of range. Mesh has %d LODs."), LodIndex, LodCount));
		return false;
	}
	return true;
}

bool UStaticMeshToolset::ValidateTrianglePercents(const TArray<float>& TrianglePercents)
{
	if (TrianglePercents.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("TrianglePercents must not be empty."));
		return false;
	}
	for (float Percent : TrianglePercents)
	{
		if (!(Percent > 0.0f && Percent <= 1.0f))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Triangle percent %f must be between 0.0 (exclusive) and 1.0 (inclusive)."), Percent));
			return false;
		}
	}
	return true;
}

bool UStaticMeshToolset::ValidateMinLod(int32 MinLod, TOptional<int32> ClearValue)
{
	if (MinLod >= 0 || (ClearValue.IsSet() && MinLod == ClearValue.GetValue()))
	{
		return true;
	}
	const FString ClearHint = ClearValue.IsSet()
		? FString::Printf(TEXT(" or %d to clear"), ClearValue.GetValue())
		: FString();
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Min LOD must be non-negative%s, got %d."), *ClearHint, MinLod));
	return false;
}

UStaticMeshEditorSubsystem* UStaticMeshToolset::GetSmes()
{
	UStaticMeshEditorSubsystem* Smes =
		GEditor ? GEditor->GetEditorSubsystem<UStaticMeshEditorSubsystem>() : nullptr;
	if (!Smes)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The static mesh editor subsystem is unavailable."));
	}
	return Smes;
}
