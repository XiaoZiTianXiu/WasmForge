// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Options/GLTFExportOptions.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GLTFExportOptions)

UGLTFExportOptions::UGLTFExportOptions(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ResetToDefault();
}

void UGLTFExportOptions::ResetToDefault()
{
	ExportUniformScale = 0.01f;
	bExportPreviewMesh = true;
	bSkipNearDefaultValues = true;
	bIncludeCopyrightNotice = false;
	bExportProxyMaterials = true;
	bUseImporterMaterialMapping = true;
	bExportUnlitMaterials = true;
	bExportClearCoatMaterials = true;
	bExportClothMaterials = true;
	bExportThinTranslucentMaterials = false;
	bExportEmissiveStrength = true;
	bExportSpecularGlossinessMaterials = true;
	BakeMaterialInputs = EGLTFMaterialBakeMode::UseMeshData;
	DefaultMaterialBakeSize = FGLTFMaterialBakeSize::Default;
	DefaultMaterialBakeFilter = TF_Trilinear;
	DefaultMaterialBakeTiling = TA_Wrap;
	DefaultLevelOfDetail = 0;
	bExportSourceModel = false;
	bExportVertexColors = false;
	bExportVertexSkinWeights = true;
	bMakeSkinnedMeshesRoot = true;
	bUseMeshQuantization = false;
	bExportMorphTargets = true;
	bExportLevelSequences = true;
	bExportAnimationSequences = true;
	TextureImageFormat = EGLTFTextureImageFormat::PNG;
	TextureImageQuality = 0;
	bExportTextureTransforms = true;
	bExportLightmaps = false;
	bAdjustNormalmaps = true;
	bExportHiddenInGame = false;
	bExportLights = true;
	bExportCameras = true;
	ExportMaterialVariants = EGLTFMaterialVariantMode::UseMeshData;
}
