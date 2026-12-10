// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MaterialExpressionFractal.h"
#include "MaterialCompiler.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionsToMIRCommon.h"
#include "Materials/MIR/MIREmitter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionFractal)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXFractal"

UMaterialExpressionMaterialXFractal::UMaterialExpressionMaterialXFractal(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// Structure to hold one-time initialization
	struct FConstructorStatics
	{
		FText NAME_MaterialX;
		FConstructorStatics()
			: NAME_MaterialX(LOCTEXT("MaterialX", "MaterialX"))
		{}
	};
	static FConstructorStatics ConstructorStatics;

#if WITH_EDITORONLY_DATA
	Outputs.Reset();
	Outputs.Add(FExpressionOutput(TEXT("R"), 1, 1, 0, 0, 0));
	Outputs.Add(FExpressionOutput(TEXT("RG"), 1, 1, 1, 0, 0));
	Outputs.Add(FExpressionOutput(TEXT("RGB"), 1, 1, 1, 1, 0));
	Outputs.Add(FExpressionOutput(TEXT("RGBA"), 1, 1, 1, 1, 1));
	bShowOutputNameOnPin = true;
	bShowMaskColorsOnPin = false;

	MenuCategories.Add(ConstructorStatics.NAME_MaterialX);
#endif
}

#if WITH_EDITOR
int32 UMaterialExpressionMaterialXFractal::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	int32 IndexPosition = Position.GetTracedInput().Expression ? Position.Compile(Compiler) : Compiler->LocalPosition(EPositionIncludedOffsets::IncludeOffsets, ELocalPositionOrigin::Instance);

	if (IndexPosition == INDEX_NONE)
	{
		return Compiler->Errorf(TEXT("Failed to compile Position input."));
	}

	bFractal2dType = Compiler->GetType(IndexPosition) == EMaterialValueType::MCT_Float2;
	if (bFractal2dType)
	{
		IndexPosition = Compiler->AppendVector(IndexPosition, Compiler->Constant(0.));
	}

	UMaterialExpressionCustom* MaterialExpressionCustom = NewObject<UMaterialExpressionCustom>();
	MaterialExpressionCustom->Inputs[0].InputName = TEXT("Position");
	MaterialExpressionCustom->Inputs.Add({ TEXT("Octaves") });
	MaterialExpressionCustom->Inputs.Add({ TEXT("Lacunarity") });
	MaterialExpressionCustom->Inputs.Add({ TEXT("Diminish") });
	
	FString Result = TEXT("float result = 0.0;");
	FString Noise = TEXT("result.x += amplitude * GradientNoise3D_TEX(Position, bTiling, RepeatSize);\n");

	// Decorrelating offsets for multi-channel Perlin noise.
	// Chosen to avoid lattice alignment and visible correlation in grid-based noise.
	// Follows common practice used in MaterialX and Perlin-style implementations.
	switch (OutputIndex)
	{
	case 1:
		MaterialExpressionCustom->OutputType = ECustomMaterialOutputType::CMOT_Float2;
		Result = TEXT("float2 result = float2(0.0, 0.0);\n");
		Noise += TEXT("result.y += amplitude * GradientNoise3D_TEX(Position + float3(19,193,") + FString{ bFractal2dType ? TEXT("0") : TEXT("17") } + TEXT("), bTiling, RepeatSize);\n");
		break;
	case 2:
		MaterialExpressionCustom->OutputType = ECustomMaterialOutputType::CMOT_Float3;
		Result = TEXT("float3 result = float3(0.0, 0.0, 0.0);\n");
		Noise += TEXT("result.y += amplitude * GradientNoise3D_TEX(Position + float3(19,193,") + FString{ bFractal2dType ? TEXT("0") : TEXT("17") } + TEXT("), bTiling, RepeatSize);\n");
		Noise += TEXT("result.z += amplitude * GradientNoise3D_TEX(Position + float3(73,27,") + FString{ bFractal2dType ? TEXT("0") : TEXT("101") } + TEXT("), bTiling, RepeatSize);\n");
		break;
	case 3:
		MaterialExpressionCustom->OutputType = ECustomMaterialOutputType::CMOT_Float4;
		Result = TEXT("float4 result = float4(0.0, 0.0, 0.0, 0.0);\n");
		Noise += TEXT("result.y += amplitude * GradientNoise3D_TEX(Position + float3(19,193,") + FString{ bFractal2dType ? TEXT("0")  : TEXT("17") } + TEXT("), bTiling, RepeatSize);\n");
		Noise += TEXT("result.z += amplitude * GradientNoise3D_TEX(Position + float3(73,27,") + FString{ bFractal2dType ? TEXT("0") : TEXT("101") } + TEXT("), bTiling, RepeatSize);\n ");
		Noise += TEXT("result.w += amplitude * GradientNoise3D_TEX(Position + float3(151,89,") + FString{ bFractal2dType ? TEXT("0") : TEXT("7") } + TEXT("), bTiling, RepeatSize);\n");

		break;
	default:
		MaterialExpressionCustom->OutputType = ECustomMaterialOutputType::CMOT_Float1;
		break;
	}
	
	MaterialExpressionCustom->Code =
		TEXT(R"(const bool bTiling = false;
        const float RepeatSize = 512;
	    )")
		+ Result +
TEXT(R"(float amplitude = 1.0;
		for (int i = 0;  i < Octaves; ++i)
		{
         )") 
		 + Noise +
TEXT(R"(
			amplitude *= Diminish;
			Position *= Lacunarity;
		}
		return result;)");

	int32 IndexOctaves = Octaves.GetTracedInput().Expression ? Octaves.Compile(Compiler) : Compiler->Constant(ConstOctaves);
	int32 IndexLacunarity = Lacunarity.GetTracedInput().Expression ? Lacunarity.Compile(Compiler) : Compiler->Constant(ConstLacunarity);
	int32 IndexDiminish = Diminish.GetTracedInput().Expression ? Diminish.Compile(Compiler) : Compiler->Constant(ConstDiminish);

	TArray<int32> Inputs{ IndexPosition, IndexOctaves, IndexLacunarity, IndexDiminish };
	int32 IndexFractal = Compiler->CustomExpression(MaterialExpressionCustom, 0, Inputs);

	int32 IndexAmplitude = Amplitude.GetTracedInput().Expression ? Amplitude.Compile(Compiler) : Compiler->Constant(ConstAmplitude);
	
	return Compiler->Mul(IndexFractal, IndexAmplitude);
}

namespace
{
	// Builds the HLSL body for a fractal-noise function that accumulates exactly Dim channels per octave.
	// For Dim > 1 the Y/Z component of each decorrelation offset is 0 in the 2D variant (so noise stays planar) and non-zero in the 3D variant.
	FString MakeFractalHlsl(int32 Dim, bool b2D)
	{
		const TCHAR* OffsetY = b2D ? TEXT("0") : TEXT("17");
		const TCHAR* OffsetZ = b2D ? TEXT("0") : TEXT("101");
		const TCHAR* OffsetW = b2D ? TEXT("0") : TEXT("7");

		FString Code = TEXT(
			"const bool bTiling = false;\n"
			"const float RepeatSize = 512;\n");
		switch (Dim)
		{
			case 1: Code += TEXT("float result = 0.0;\n"); break;
			case 2: Code += TEXT("float2 result = float2(0.0, 0.0);\n"); break;
			case 3: Code += TEXT("float3 result = float3(0.0, 0.0, 0.0);\n"); break;
			case 4: Code += TEXT("float4 result = float4(0.0, 0.0, 0.0, 0.0);\n"); break;
		}
		Code += TEXT(
			"float amplitude = 1.0;\n"
			"for (int i = 0; i < Octaves; ++i)\n"
			"{\n");
		// The X channel uses the bare Position; only emit the .x suffix when there's actually a vector.
		Code += FString::Printf(TEXT("\tresult%s += amplitude * GradientNoise3D_TEX(Position, bTiling, RepeatSize);\n"), Dim > 1 ? TEXT(".x") : TEXT(""));
		if (Dim >= 2)
		{
			Code += FString::Printf(TEXT("\tresult.y += amplitude * GradientNoise3D_TEX(Position + float3(19,193,%s), bTiling, RepeatSize);\n"), OffsetY);
		}
		if (Dim >= 3)
		{
			Code += FString::Printf(TEXT("\tresult.z += amplitude * GradientNoise3D_TEX(Position + float3(73,27,%s), bTiling, RepeatSize);\n"), OffsetZ);
		}
		if (Dim >= 4)
		{
			Code += FString::Printf(TEXT("\tresult.w += amplitude * GradientNoise3D_TEX(Position + float3(151,89,%s), bTiling, RepeatSize);\n"), OffsetW);
		}
		Code += TEXT(
			"\tamplitude *= Diminish;\n"
			"\tPosition *= Lacunarity;\n"
			"}\n"
			"return result;\n");
		return Code;
	}
}

void UMaterialExpressionMaterialXFractal::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef PositionValue;
	if (Position.GetTracedInput().Expression)
	{
		PositionValue = Em.Input(&Position);
	}
	else
	{
		PositionValue = MaterialToMIR::EmitLocalPosition(Em, ELocalPositionOrigin::Instance, EPositionIncludedOffsets::IncludeOffsets);
	}
	UE_MIR_CHECKPOINT(Em);

	// Pick the 2D HLSL variant only for a genuine float2 input (so the decorrelation offsets stay planar).
	// Any other dimensionality is coerced to a float3 via the standard primitive cast.
	// Scalars broadcast, float3 passes through, float4 truncates.
	bFractal2dType = PositionValue->Type.IsVector(2);
	if (bFractal2dType)
	{
		PositionValue = Em.Vector(PositionValue, Em.ConstantFloat(0.0f));
	}
	else
	{
		PositionValue = Em.CastToFloat(PositionValue, 3);
	}

	MIR::FValueRef OctavesValue = Em.InputDefaultInt(&Octaves, ConstOctaves);
	MIR::FValueRef LacunarityValue = Em.InputDefaultFloat(&Lacunarity, ConstLacunarity);
	MIR::FValueRef DiminishValue = Em.InputDefaultFloat(&Diminish, ConstDiminish);
	MIR::FValueRef AmplitudeValue = Em.InputDefaultFloat(&Amplitude, ConstAmplitude);

	// Emit one HLSL function per output pin (1/2/3/4 channels). 
	static const TCHAR* const FunctionNames[4] = {
		TEXT("MaterialXFractal1"),
		TEXT("MaterialXFractal2"),
		TEXT("MaterialXFractal3"),
		TEXT("MaterialXFractal4"),
	};

	for (int32 Dim = 1; Dim <= 4; ++Dim)
	{
		FString Code = MakeFractalHlsl(Dim, bFractal2dType);

		MIR::FFunctionHLSLDesc FuncDesc;
		FuncDesc.Name = FunctionNames[Dim - 1];
		FuncDesc.ReturnType = (Dim == 1) ? MIR::FType::MakeFloatScalar() : MIR::FType::MakeFloatVector(Dim);
		FuncDesc.Code = Code;
		const bool bPushedAll =
			FuncDesc.PushInputOnlyParameter(TEXT("Position"), PositionValue->Type)
			&& FuncDesc.PushInputOnlyParameter(TEXT("Octaves"), OctavesValue->Type)
			&& FuncDesc.PushInputOnlyParameter(TEXT("Lacunarity"), LacunarityValue->Type)
			&& FuncDesc.PushInputOnlyParameter(TEXT("Diminish"), DiminishValue->Type);
		if (!bPushedAll)
		{
			Em.Errorf(TEXT("Internal error pushing Fractal HLSL parameters for dim %d."), Dim);
			return;
		}

		UE_MIR_CHECKPOINT(Em);
		MIR::FFunction* Func = Em.FunctionHLSL(FuncDesc);
		UE_MIR_CHECKPOINT(Em);

		const MIR::FValueRef CallArgs[] = { PositionValue, OctavesValue, LacunarityValue, DiminishValue };
		MIR::FValueRef CallResult = Em.Call(Func, CallArgs);
		Em.Output(Dim - 1, Em.Multiply(CallResult, AmplitudeValue));
	}
}

void UMaterialExpressionMaterialXFractal::GetCaption(TArray<FString>& OutCaptions) const
{
	if (bFractal2dType)
	{
		OutCaptions.Add(TEXT("MaterialX Fractal2D"));
	}
	else
	{
		OutCaptions.Add(TEXT("MaterialX Fractal3D"));
	}
}

FName UMaterialExpressionMaterialXFractal::GetInputName(int32 InputIndex) const
{
	// caveat : bFractal2dType is set during Compile, but the editor doesn't refresh the pins after it.
	// it will only work at creation-time or if the Material Editor is completely refreshed
	if (InputIndex == 0 && bFractal2dType)
	{
		return TEXT("Coordinates");
	}
	return Super::GetInputName(InputIndex);
}

void UMaterialExpressionMaterialXFractal::GetConnectorToolTip(int32 InputIndex, int32 OutputIndex, TArray<FString>& OutToolTip)
{
	if (InputIndex == 0 && bFractal2dType)
	{
		OutToolTip.Add(TEXT("The 2D texture coordinate at which the noise is evaluated."));
	}
	else
	{
		Super::GetConnectorToolTip(InputIndex, OutputIndex, OutToolTip);
	}
}
#endif

#undef LOCTEXT_NAMESPACE 