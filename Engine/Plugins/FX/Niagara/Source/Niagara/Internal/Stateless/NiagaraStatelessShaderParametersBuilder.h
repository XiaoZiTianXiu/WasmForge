// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraStatelessCommon.h"
#include "ShaderParameterMetadataBuilder.h"

class FNiagaraStatelessShaderParametersBuilder
{
public:
	explicit FNiagaraStatelessShaderParametersBuilder(FShaderParametersMetadataBuilder* OptionalMetadataBuilder = nullptr)
		: MetadataBuilder(OptionalMetadataBuilder)
	{
	}

	// Find the current size of the shader parameter structure
	int32 GetParametersStructSize() const
	{
		return ParameterOffset;
	}

	// Adds a shader parameters structure that is scoped to the data interface
	// i.e. if the structured contained "MyFloat" the shader variable would be "UniqueDataInterfaceName_MyFloat"
	template<typename T> void AddParameterNestedStruct()
	{
		using TParamTypeInfo = TShaderParameterStructTypeInfo<T>;

		const int32 StructOffset = Align(ParameterOffset, TParamTypeInfo::Alignment);
		if (MetadataBuilder)
		{
			MetadataBuilder->AddIncludedStruct(TParamTypeInfo::GetStructMetadata());
		}
		ParameterOffset = StructOffset + TParamTypeInfo::GetStructMetadata()->GetSize();
	}

	// Used to add the output components array, note : only call once
	void AddOutputComponentsArray(int32 NumComponents)
	{
		const int32 PackedSize = FMath::DivideAndRoundUp(NumComponents, 4);
		const int32 ArrayOffset = Align(ParameterOffset, SHADER_PARAMETER_ARRAY_ELEMENT_ALIGNMENT);
		if (MetadataBuilder)
		{
			MetadataBuilder->AddParamArray<FIntVector4>(TEXT("ParticleOutputComponents"), PackedSize);
		}
		ParameterOffset = ArrayOffset + sizeof(FIntVector4) * PackedSize;
	}

private:
	FShaderParametersMetadataBuilder*	MetadataBuilder = nullptr;
	int32								ParameterOffset = 0;
};
