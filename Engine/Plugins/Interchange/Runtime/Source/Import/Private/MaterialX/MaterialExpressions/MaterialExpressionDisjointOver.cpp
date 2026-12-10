// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "MaterialExpressionDisjointOver.h"
#include "MaterialCompiler.h"
#include "Materials/MIR/MIREmitter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionDisjointOver)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXDisjointOver"

UMaterialExpressionMaterialXDisjointOver::UMaterialExpressionMaterialXDisjointOver(const FObjectInitializer& ObjectInitializer)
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
	MenuCategories.Add(ConstructorStatics.NAME_MaterialX);
#endif
}

#if WITH_EDITOR
int32 UMaterialExpressionMaterialXDisjointOver::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	if(!A.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX DisjointOver input A"));
	}

	if(!B.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX DisjointOver input B"));
	}

	int32 IndexAlpha = Alpha.GetTracedInput().Expression ? Alpha.Compile(Compiler) : Compiler->Constant(ConstAlpha);
	
	int32 IndexA = A.Compile(Compiler);
	int32 IndexB = B.Compile(Compiler);

	int32 IndexAlphaA = Compiler->ComponentMask(IndexA, false, false, false, true);
	int32 IndexAlphaB = Compiler->ComponentMask(IndexB, false, false, false, true);
	int32 IndexSumAlpha = Compiler->Add(IndexAlphaA, IndexAlphaB);

	int32 IndexRgbA = Compiler->ComponentMask(IndexA, true, true, true, false);
	int32 IndexRgbB = Compiler->ComponentMask(IndexB, true, true, true, false);
	int32 IndexSumRgb = Compiler->Add(IndexRgbA, IndexRgbB);
	
	int32 IndexOne = Compiler->Constant(1.f);
	int32 X = Compiler->Div(Compiler->Sub(IndexOne, IndexAlphaA), IndexAlphaB);
	int32 Disjoint = Compiler->Add(IndexRgbA, Compiler->Mul(IndexRgbB, X));

	int32 Result = Compiler->If(IndexSumAlpha, IndexOne, Disjoint, IndexSumRgb, IndexSumRgb, Compiler->Constant(0.00001f));
	int32 ResultAlpha = Compiler->Min(IndexSumAlpha, IndexOne);

	int32 IndexAppend = Compiler->AppendVector(Result, ResultAlpha);
	return Compiler->Lerp(IndexB, IndexAppend, IndexAlpha);
}

void UMaterialExpressionMaterialXDisjointOver::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef AValue = Em.Input(&A);
	MIR::FValueRef BValue = Em.Input(&B);
	MIR::FValueRef AlphaValue = Em.InputDefaultFloat(&Alpha, ConstAlpha);

	MIR::FValueRef AlphaA = Em.Swizzle(AValue, MIR::FSwizzleMask(false, false, false, true));
	MIR::FValueRef AlphaB = Em.Swizzle(BValue, MIR::FSwizzleMask(false, false, false, true));
	MIR::FValueRef SumAlpha = Em.Add(AlphaA, AlphaB);

	MIR::FValueRef RgbA = Em.Swizzle(AValue, MIR::FSwizzleMask(true, true, true, false));
	MIR::FValueRef RgbB = Em.Swizzle(BValue, MIR::FSwizzleMask(true, true, true, false));
	MIR::FValueRef SumRgb = Em.Add(RgbA, RgbB);

	MIR::FValueRef One = Em.ConstantFloat(1.f);
	MIR::FValueRef X = Em.Divide(Em.Subtract(One, AlphaA), AlphaB);
	MIR::FValueRef Disjoint = Em.Add(RgbA, Em.Multiply(RgbB, X));

	// Legacy semantics: If(SumAlpha, 1, Disjoint, SumRgb, SumRgb, 0.00001):
	//   SumAlpha < 1            -> SumRgb
	//   SumAlpha == 1 (eps)     -> SumRgb
	//   SumAlpha > 1            -> Disjoint
	MIR::FValueRef Threshold = Em.ConstantFloat(0.00001f);
	MIR::FValueRef LessCond = Em.LessThan(SumAlpha, One);
	MIR::FValueRef Result = Em.Branch(LessCond, SumRgb, Disjoint);
	MIR::FValueRef EqualsCond = Em.LessThanOrEquals(Em.Abs(Em.Subtract(SumAlpha, One)), Threshold);
	Result = Em.Branch(EqualsCond, SumRgb, Result);

	MIR::FValueRef ResultAlpha = Em.Min(SumAlpha, One);
	MIR::FValueRef Appended = Em.Vector(Result, ResultAlpha);
	Em.Output(0, Em.Lerp(BValue, Appended, AlphaValue));
}

void UMaterialExpressionMaterialXDisjointOver::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MaterialX DisjointOver"));
}

#endif

#undef LOCTEXT_NAMESPACE 