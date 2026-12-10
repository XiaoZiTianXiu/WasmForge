// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "MaterialExpressionScreen.h"
#include "MaterialCompiler.h"
#include "Materials/MIR/MIREmitter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionScreen)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXScreen"

UMaterialExpressionMaterialXScreen::UMaterialExpressionMaterialXScreen(const FObjectInitializer& ObjectInitializer)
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
int32 UMaterialExpressionMaterialXScreen::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	if(!A.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX Screen input A"));
	}

	if(!B.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX Screen input B"));
	}

	int32 IndexAlpha = Alpha.GetTracedInput().Expression ? Alpha.Compile(Compiler) : Compiler->Constant(ConstAlpha);

	int32 OneIndex = Compiler->Constant(1.f);
	auto OneMinus = [&](int32 index)
	{
		return Compiler->Sub(OneIndex, index);
	};

	int32 IndexA = A.Compile(Compiler);
	int32 IndexB = B.Compile(Compiler);
	int32 Screen = OneMinus(Compiler->Mul(OneMinus(IndexA), OneMinus(IndexB)));

	return Compiler->Lerp(IndexB, Screen, IndexAlpha);
}

void UMaterialExpressionMaterialXScreen::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef AValue = Em.Input(&A);
	MIR::FValueRef BValue = Em.Input(&B);
	MIR::FValueRef AlphaValue = Em.InputDefaultFloat(&Alpha, ConstAlpha);

	MIR::FValueRef One = Em.ConstantFloat(1.f);
	// 1 - (1-A) * (1-B)
	MIR::FValueRef ScreenValue = Em.Subtract(One, Em.Multiply(Em.Subtract(One, AValue), Em.Subtract(One, BValue)));
	Em.Output(0, Em.Lerp(BValue, ScreenValue, AlphaValue));
}

void UMaterialExpressionMaterialXScreen::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MaterialX Screen"));
}

#endif

#undef LOCTEXT_NAMESPACE 