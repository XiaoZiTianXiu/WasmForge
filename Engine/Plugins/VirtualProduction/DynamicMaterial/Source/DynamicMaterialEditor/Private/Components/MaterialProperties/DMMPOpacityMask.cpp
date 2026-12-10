// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Components/MaterialProperties/DMMPOpacityMask.h"

#include "Components/MaterialProperties/DMMPOpacity.h"
#include "Model/DynamicMaterialModelEditorOnlyData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMMPOpacityMask)

UDMMaterialPropertyOpacityMask::UDMMaterialPropertyOpacityMask()
	: UDMMaterialProperty(
		EDMMaterialPropertyType(EDMMaterialPropertyType::OpacityMask),
		EDMValueType::VT_Float1)
{
}

UMaterialExpression* UDMMaterialPropertyOpacityMask::GetDefaultInput(
	const TSharedRef<FDMMaterialBuildState>& InBuildState) const
{
	return CreateConstant(InBuildState, 1.f);
}

TEnumAsByte<EMaterialSamplerType> UDMMaterialPropertyOpacityMask::GetTextureSamplerType() const
{
	return EMaterialSamplerType::SAMPLERTYPE_Masks;
}
