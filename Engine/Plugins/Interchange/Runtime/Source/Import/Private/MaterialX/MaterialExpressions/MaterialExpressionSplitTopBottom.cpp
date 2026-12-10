// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "MaterialExpressionSplitTopBottom.h"
#include "MaterialCompiler.h"
#include "Materials/MIR/MIREmitter.h"
#include "Materials/MaterialExpressionsToMIRCommon.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionSplitTopBottom)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXSplitLeftRight"

UMaterialExpressionMaterialXSplitTopBottom::UMaterialExpressionMaterialXSplitTopBottom(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer),
	ConstCenter(0.5f),
	ConstCoordinate(0)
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
	MenuCategories.Add(ConstructorStatics.NAME_MaterialX);
#endif
}

#if WITH_EDITOR
int32 UMaterialExpressionMaterialXSplitTopBottom::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	if(!A.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX SplitTB input A"));
	}

	if(!B.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX SplitTB input B"));
	}

	int32 CoordinateIndex = Coordinates.GetTracedInput().Expression ? Coordinates.Compile(Compiler) : Compiler->TextureCoordinate(ConstCoordinate, false, false);
	int32 CenterIndex = Center.GetTracedInput().Expression ? Center.Compile(Compiler) : Compiler->Constant(ConstCenter);

	int32 TexcoordYIndex = Compiler->ComponentMask(CoordinateIndex, false, true, false, false);
	int32 InvSqrt2 = Compiler->Constant(0.70710678118654757f);
	int32 AFWidth = Compiler->Mul(Compiler->Length(Compiler->AppendVector(Compiler->DDX(TexcoordYIndex), Compiler->DDY(TexcoordYIndex))), InvSqrt2);
	int32 AAStep = Compiler->SmoothStep(Compiler->Sub(CenterIndex, AFWidth), Compiler->Add(CenterIndex, AFWidth), TexcoordYIndex);

	return Compiler->Lerp(B.Compile(Compiler), A.Compile(Compiler), AAStep);
}

void UMaterialExpressionMaterialXSplitTopBottom::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef AValue = Em.Input(&A);
	MIR::FValueRef BValue = Em.Input(&B);

	MIR::FValueRef CoordsValue = Coordinates.GetTracedInput().Expression
		? Em.Input(&Coordinates)
		: MaterialToMIR::EmitTexCoord(Em, ConstCoordinate);
	MIR::FValueRef CenterValue = Em.InputDefaultFloat(&Center, ConstCenter);

	MIR::FValueRef V = Em.Swizzle(CoordsValue, MIR::FSwizzleMask(false, true, false, false));
	MIR::FValueRef InvSqrt2 = Em.ConstantFloat(0.70710678118654757f);
	MIR::FValueRef DDxV = Em.PartialDerivative(V, MIR::EDerivativeAxis::X);
	MIR::FValueRef DDyV = Em.PartialDerivative(V, MIR::EDerivativeAxis::Y);
	MIR::FValueRef AFWidth = Em.Multiply(Em.Length(Em.Vector(DDxV, DDyV)), InvSqrt2);
	MIR::FValueRef AAStep = Em.Smoothstep(Em.Subtract(CenterValue, AFWidth), Em.Add(CenterValue, AFWidth), V);

	Em.Output(0, Em.Lerp(BValue, AValue, AAStep));
}

void UMaterialExpressionMaterialXSplitTopBottom::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MaterialX SplitTB"));
}

#endif

#undef LOCTEXT_NAMESPACE 