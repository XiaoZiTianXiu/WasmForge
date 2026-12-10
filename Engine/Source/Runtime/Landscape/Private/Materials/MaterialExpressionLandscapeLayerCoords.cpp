// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MaterialExpressionLandscapeLayerCoords.h"

#include "LandscapePrivate.h"
#include "LandscapeUtilsPrivate.h"
#include "MaterialCompiler.h"
#include "Materials/MaterialExpressionsToMIRCommon.h"
#include "Materials/MIR/MIREmitter.h"
#include "Materials/MIR/MIRTypes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionLandscapeLayerCoords)

#define LOCTEXT_NAMESPACE "Landscape"


///////////////////////////////////////////////////////////////////////////////
// UMaterialExpressionLandscapeLayerCoords
///////////////////////////////////////////////////////////////////////////////

UMaterialExpressionLandscapeLayerCoords::UMaterialExpressionLandscapeLayerCoords(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Structure to hold one-time initialization
	struct FConstructorStatics
	{
		FText NAME_Landscape;
		FConstructorStatics()
			: NAME_Landscape(LOCTEXT("Landscape", "Landscape"))
		{
		}
	};
	static FConstructorStatics ConstructorStatics;

#if WITH_EDITORONLY_DATA
	MenuCategories.Add(ConstructorStatics.NAME_Landscape);

	bCollapsed = false;
#endif
}

#if WITH_EDITOR
int32 UMaterialExpressionLandscapeLayerCoords::Compile(class FMaterialCompiler* Compiler, int32 OutputIndex)
{
	switch (CustomUVType)
	{
	case LCCT_CustomUV0:
		return Compiler->TextureCoordinate(0, false, false);
	case LCCT_CustomUV1:
		return Compiler->TextureCoordinate(1, false, false);
	case LCCT_CustomUV2:
		return Compiler->TextureCoordinate(2, false, false);
	case LCCT_WeightMapUV:
		return Compiler->TextureCoordinate(3, false, false);
	default:
		break;
	}

	int32 BaseUV;

	switch (MappingType)
	{
	case TCMT_Auto:
	case TCMT_XY: BaseUV = Compiler->TextureCoordinate(0, false, false); break;
	case TCMT_XZ: BaseUV = Compiler->TextureCoordinate(1, false, false); break;
	case TCMT_YZ:
		{
			int Y = Compiler->ComponentMask(Compiler->TextureCoordinate(0, false, false), 0, 1, 0, 0);
			int Z = Compiler->ComponentMask(Compiler->TextureCoordinate(1, false, false), 0, 1, 0, 0);

			BaseUV = Compiler->AppendVector(Y, Z);
		}
		break;
	default:
		UE_LOGF(LogLandscape, Fatal, "Invalid mapping type %u", (uint8)MappingType);
		return INDEX_NONE;
	};

	float Scale = (MappingScale == 0.0f) ? 1.0f : 1.0f / MappingScale;
	const float RotX = FMath::Cos(MappingRotation * PI / 180.0f) * Scale;
	const float RotY = FMath::Sin(MappingRotation * PI / 180.0f) * Scale;

	int32 TransformedUV = Compiler->Add(
		Compiler->AppendVector(
			Compiler->Dot(BaseUV, Compiler->Constant2(+RotX, +RotY)),
			Compiler->Dot(BaseUV, Compiler->Constant2(-RotY, +RotX))),
		Compiler->Constant2(MappingPanU, MappingPanV)
	);
	
	return TransformedUV;
}

void UMaterialExpressionLandscapeLayerCoords::Build(MIR::FEmitter& Em)
{
	if (CustomUVType != LCCT_None)
	{
		switch (CustomUVType)
		{
		case LCCT_CustomUV0:
		{
			Em.Output(0, MaterialToMIR::EmitTexCoord(Em, 0));
		}
		break;
		case LCCT_CustomUV1:
		{
			Em.Output(0, MaterialToMIR::EmitTexCoord(Em, 1));
		}
		break;
		case LCCT_CustomUV2:
		{
			Em.Output(0, MaterialToMIR::EmitTexCoord(Em, 2));
		}
		break;
		case LCCT_WeightMapUV:
		{
			Em.Output(0, MaterialToMIR::EmitTexCoord(Em, 3));
		}
		break;
		default:
			checkNoEntry();
		}

		return;
	}

	MIR::FValueRef BaseUVRef;

	switch (MappingType)
	{
	case TCMT_Auto:
	case TCMT_XY:
	{
		BaseUVRef = MaterialToMIR::EmitTexCoord(Em, 0);
	}
	break;
	case TCMT_XZ:
	{
		BaseUVRef = MaterialToMIR::EmitTexCoord(Em, 1);
	}
	break;
	case TCMT_YZ:
	{
		const MIR::FValueRef YRef = Em.Subscript(MaterialToMIR::EmitTexCoord(Em, 0), 1);
		const MIR::FValueRef ZRef = Em.Subscript(MaterialToMIR::EmitTexCoord(Em, 1), 1);
		BaseUVRef = Em.Vector2(YRef, ZRef);
	}
	break;
	default:
		checkNoEntry();
	};

	const float Scale = (MappingScale == 0.0f) ? 1.0f : 1.0f / MappingScale;
	const float RotX = FMath::Cos(MappingRotation * PI / 180.0f) * Scale;
	const float RotY = FMath::Sin(MappingRotation * PI / 180.0f) * Scale;

	const MIR::FValueRef TransformedUVRef = Em.Add(
		Em.Vector2(
			Em.Dot(BaseUVRef, Em.ConstantFloat2(FVector2f(+RotX, +RotY))),
			Em.Dot(BaseUVRef, Em.ConstantFloat2(FVector2f(-RotY, +RotX)))),
		Em.ConstantFloat2(FVector2f(MappingPanU, MappingPanV)));

	Em.Output(0, TransformedUVRef);
}

void UMaterialExpressionLandscapeLayerCoords::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(FString("Landscape Coords"));
}

#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE
