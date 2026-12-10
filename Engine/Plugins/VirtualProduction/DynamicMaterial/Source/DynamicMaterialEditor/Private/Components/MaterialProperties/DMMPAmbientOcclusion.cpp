// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialProperties/DMMPAmbientOcclusion.h"
#include "Model/DynamicMaterialModelEditorOnlyData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMPAmbientOcclusion)

UDMMaterialPropertyAmbientOcclusion::UDMMaterialPropertyAmbientOcclusion()
	: UDMMaterialProperty(
		EDMMaterialPropertyType(EDMMaterialPropertyType::AmbientOcclusion),
		EDMValueType::VT_Float1)
{
}

UMaterialExpression* UDMMaterialPropertyAmbientOcclusion::GetDefaultInput(
	const TSharedRef<FDMMaterialBuildState>& InBuildState) const
{
	return CreateConstant(InBuildState, FVector::ZeroVector);
}
