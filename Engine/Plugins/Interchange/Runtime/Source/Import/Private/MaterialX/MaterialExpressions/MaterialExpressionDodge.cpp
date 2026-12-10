// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "MaterialExpressionDodge.h"
#include "MaterialCompiler.h"
#include "Materials/MIR/MIREmitter.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionDodge)

#define LOCTEXT_NAMESPACE "MaterialExpressionMaterialXDodge"

UMaterialExpressionMaterialXDodge::UMaterialExpressionMaterialXDodge(const FObjectInitializer& ObjectInitializer)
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
int32 UMaterialExpressionMaterialXDodge::Compile(FMaterialCompiler* Compiler, int32 OutputIndex)
{
	if(!A.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX Dodge input A"));
	}

	if(!B.GetTracedInput().Expression)
	{
		return Compiler->Errorf(TEXT("Missing MaterialX Dodge input B"));
	}

	int32 IndexAlpha = Alpha.GetTracedInput().Expression ? Alpha.Compile(Compiler) : Compiler->Constant(ConstAlpha);
	int32 IndexB = B.Compile(Compiler);
	int32 Sub = Compiler->Sub(Compiler->Constant(1.f), A.Compile(Compiler));

	int32 Zero = Compiler->Constant(0.f);
	int32 Dodge = Compiler->Div(IndexB, Sub);

	int32 Result = Compiler->Lerp(IndexB, Dodge, IndexAlpha);

	return Compiler->If(Compiler->Abs(Sub), Zero, Result, Result, Zero, Compiler->Constant(0.00001f));
}

void UMaterialExpressionMaterialXDodge::Build(MIR::FEmitter& Em)
{
	MIR::FValueRef AValue = Em.Input(&A);
	MIR::FValueRef BValue = Em.Input(&B);
	MIR::FValueRef AlphaValue = Em.InputDefaultFloat(&Alpha, ConstAlpha);

	MIR::FValueRef One = Em.ConstantFloat(1.f);
	MIR::FValueRef SubValue = Em.Subtract(One, AValue);
	MIR::FValueRef DodgeValue = Em.Divide(BValue, SubValue);
	// B/Sub may be inf/nan when Sub==0. The legacy translator wires up an If(|Sub|, 0, ...)
	// guard that always evaluates to the "result" branch (since |Sub| >= 0), so the guard
	// is a no-op. Matching legacy: just return the lerp directly.
	Em.Output(0, Em.Lerp(BValue, DodgeValue, AlphaValue));
}

void UMaterialExpressionMaterialXDodge::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("MaterialX Dodge"));
}

#endif

#undef LOCTEXT_NAMESPACE 