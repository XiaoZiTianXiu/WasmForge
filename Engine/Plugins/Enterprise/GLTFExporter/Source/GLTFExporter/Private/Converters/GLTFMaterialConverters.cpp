// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Converters/GLTFMaterialConverters.h"
#include "Converters/GLTFMaterialUtilities.h"
#include "Builders/GLTFConvertBuilder.h"
#include "Tasks/GLTFDelayedMaterialTasks.h"

void FGLTFMaterialConverter::Sanitize(const UMaterialInterface*& Material, const FGLTFMeshData*& MeshData, FGLTFIndexArray& SectionIndices)
{
	Material = Builder.ResolveProxy(Material);

	// Materials imported from glTF are re-exported from their import parameters rather than baked, so they
	// never consume mesh data. See FGLTFDelayedMaterialTask::HandleGLTFImported. Without this they would
	// needlessly build a mesh description, be duplicated once per mesh (MeshData is part of the converter
	// key) and have the mesh name appended to theirs.
	if (MeshData == nullptr ||
		Builder.ExportOptions->BakeMaterialInputs != EGLTFMaterialBakeMode::UseMeshData ||
		FGLTFMaterialUtilities::IsGLTFImportedMaterial(Material) ||
		!FGLTFMaterialUtilities::NeedsMeshData(Material))
	{
		MeshData = nullptr;
		SectionIndices = {};
	}

#if WITH_EDITOR
	if (MeshData != nullptr)
	{
		const FMeshDescription& MeshDescription = MeshData->GetParent()->Description;

		const float DegenerateUVPercentage = UVDegenerateChecker.GetOrAdd(&MeshDescription, SectionIndices, MeshData->BakeUsingTexCoord);
		if (FMath::IsNearlyEqual(DegenerateUVPercentage, 1))
		{
			FString SectionString = TEXT("mesh section");
			SectionString += SectionIndices.Num() > 1 ? TEXT("s ") : TEXT(" ");
			SectionString += FString::JoinBy(SectionIndices, TEXT(", "), FString::FromInt);

			Builder.LogWarning(FString::Printf(
				TEXT("Material %s uses mesh data from %s but the lightmap UVs (channel %d) are nearly 100%% degenerate (in %s). Simple baking will be used as fallback"),
				*Material->GetName(),
				*MeshData->GetParent()->Name,
				MeshData->BakeUsingTexCoord,
				*SectionString));

			MeshData = nullptr;
			SectionIndices = {};
		}
	}
#endif
}

FGLTFJsonMaterial* FGLTFMaterialConverter::Convert(const UMaterialInterface* Material, const FGLTFMeshData* MeshData, FGLTFIndexArray SectionIndices)
{
	if (Material != FGLTFMaterialUtilities::GetDefaultMaterial())
	{
		FGLTFJsonMaterial* JsonMaterial = Builder.AddMaterial();
		Builder.ScheduleSlowTask<FGLTFDelayedMaterialTask>(Builder, UVOverlapChecker, UVBoundsCalculator, Material, MeshData, SectionIndices, JsonMaterial);
		return JsonMaterial;
	}

	return nullptr; // use default gltf definition
}
