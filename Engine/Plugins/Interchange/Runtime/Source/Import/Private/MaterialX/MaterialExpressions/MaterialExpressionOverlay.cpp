// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "MaterialExpressionOverlay.h"
#include "MaterialCompiler.h"
#include "Materials/MIR/MIREmitter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionOverlay)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXOverlay"

UMaterialExpressionMaterialXOverlay::UMaterialExpressionMaterialXOverlay(const FObjectInitializer& ObjectInitializer)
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
int32 UMaterialExpressionMaterialXOverlay::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	if(!A.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX Overlay input A"));
	}

	if(!B.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX Overlay input B"));
	}

	int32 IndexAlpha = Alpha.GetTracedInput().Expression ? Alpha.Compile(Compiler) : Compiler->Constant(ConstAlpha);

	int32 OneIndex = Compiler->Constant(1.f);
	int32 TwoIndex = Compiler->Constant(2.f);
	auto OneMinus = [&](int32 index)
	{
		return Compiler->Sub(OneIndex, index);
	};

	int32 IndexA = A.Compile(Compiler);
	int32 IndexB = B.Compile(Compiler);
	int32 Screen = OneMinus(Compiler->Mul(TwoIndex, Compiler->Mul(OneMinus(IndexA), OneMinus(IndexB))));

	int32 Overlay = Compiler->If(IndexB,
								 Compiler->Constant(0.5f),
								 Screen,
								 Screen,
								 Compiler->Mul(Compiler->Mul(TwoIndex, IndexA), IndexB),
								 Compiler->Constant(0.00001f));

	return Compiler->Lerp(IndexB, Overlay, IndexAlpha);
}

void UMaterialExpressionMaterialXOverlay::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef AValue = Em.Input(&A);
	MIR::FValueRef BValue = Em.Input(&B);
	MIR::FValueRef AlphaValue = Em.InputDefaultFloat(&Alpha, ConstAlpha);

	MIR::FValueRef One = Em.ConstantFloat(1.f);
	MIR::FValueRef Two = Em.ConstantFloat(2.f);
	MIR::FValueRef Half = Em.ConstantFloat(0.5f);

	// Screen = 1 - 2*(1-A)*(1-B)
	MIR::FValueRef ScreenValue = Em.Subtract(One,
		Em.Multiply(Two, Em.Multiply(Em.Subtract(One, AValue), Em.Subtract(One, BValue))));
	// MulValue = 2*A*B
	MIR::FValueRef MulValue = Em.Multiply(Em.Multiply(Two, AValue), BValue);

	// Legacy: If(B, 0.5, Screen, Screen, 2AB, threshold)
	//   B > 0.5 -> Screen, B == 0.5 -> Screen, B < 0.5 -> 2AB
	MIR::FValueRef Threshold = Em.ConstantFloat(0.00001f);
	MIR::FValueRef LessCond = Em.LessThan(BValue, Half);
	MIR::FValueRef OverlayValue = Em.Branch(LessCond, MulValue, ScreenValue);
	MIR::FValueRef EqualsCond = Em.LessThanOrEquals(Em.Abs(Em.Subtract(BValue, Half)), Threshold);
	OverlayValue = Em.Branch(EqualsCond, ScreenValue, OverlayValue);

	Em.Output(0, Em.Lerp(BValue, OverlayValue, AlphaValue));
}

void UMaterialExpressionMaterialXOverlay::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MaterialX Overlay"));
}

#endif

#undef LOCTEXT_NAMESPACE 