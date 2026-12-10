// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MaterialExpressionLandscapeLayerWeight.h"

#include "Engine/Engine.h"
#include "Engine/Texture.h"
#include "EngineGlobals.h"
#include "MaterialCompiler.h"
#include "Materials/Material.h"
#include "Materials/MaterialAggregate.h"
#include "Materials/MIR/MIREmitter.h"
#include "Materials/MIR/MIRTypes.h"
#include "LandscapeUtilsPrivate.h"
#include "Materials/MaterialAttributeDefinitionMap.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionLandscapeLayerWeight)

#define LOCTEXT_NAMESPACE "Landscape"


///////////////////////////////////////////////////////////////////////////////
// UMaterialExpressionLandscapeLayerWeight
///////////////////////////////////////////////////////////////////////////////

UMaterialExpressionLandscapeLayerWeight::UMaterialExpressionLandscapeLayerWeight(const FObjectInitializer& ObjectInitializer)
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
#endif

	PreviewWeight = 0.0f;
	ConstBase = FVector(0.f, 0.f, 0.f);
}

void UMaterialExpressionLandscapeLayerWeight::PostLoad()
{
	Super::PostLoad();

	if (GetLinkerUEVersion() < VER_UE4_FIXUP_TERRAIN_LAYER_NODES)
	{
		UpdateParameterGuid(true, true);
	}
}

#if WITH_EDITOR
bool UMaterialExpressionLandscapeLayerWeight::IsResultMaterialAttributes(int32 OutputIndex)
{
	bool bLayerIsMaterialAttributes = Layer.Expression != nullptr && Layer.Expression->IsResultMaterialAttributes(Layer.OutputIndex);
	bool bBaseIsMaterialAttributes = Base.Expression != nullptr && Base.Expression->IsResultMaterialAttributes(Base.OutputIndex);
	return bLayerIsMaterialAttributes || bBaseIsMaterialAttributes;
}

int32 UMaterialExpressionLandscapeLayerWeight::Compile(class FMaterialCompiler* Compiler, int32 OutputIndex)
{
	const bool bTextureArrayEnabled = UE::Landscape::Private::UseWeightmapTextureArray(Compiler->GetShaderPlatform());

	int32 BaseCode = INDEX_NONE;
	if (Base.Expression)
	{
		BaseCode = Base.Compile(Compiler);
	}
	else if (IsResultMaterialAttributes(OutputIndex))
	{
		const EMaterialProperty Property = FMaterialAttributeDefinitionMap::GetProperty(Compiler->GetMaterialAttribute());
		if (Property != MP_MAX)
		{
			BaseCode = FMaterialAttributeDefinitionMap::CompileDefaultExpression(Compiler, Compiler->GetMaterialAttribute());
		}
		else
		{
			BaseCode = Compiler->Constant(0);
		}
	}
	else
	{
		BaseCode = Compiler->Constant3(static_cast<float>(ConstBase.X), static_cast<float>(ConstBase.Y), static_cast<float>(ConstBase.Z));
	}

	const int32 WeightCode = Compiler->StaticTerrainLayerWeight(ParameterName, Compiler->Constant(PreviewWeight), bTextureArrayEnabled);

	int32 ReturnCode = INDEX_NONE;
	if (WeightCode == INDEX_NONE)
	{
		ReturnCode = BaseCode;
	}
	else
	{
		const int32 LayerCode = Layer.Compile(Compiler);
		ReturnCode = Compiler->Add(BaseCode, Compiler->Mul(LayerCode, WeightCode));
	}

	if (ReturnCode != INDEX_NONE && //If we've already failed for some other reason don't bother with this check. It could have been the reentrant check causing this to loop infinitely!
		Layer.Expression != nullptr && Base.Expression != nullptr &&
		Layer.Expression->IsResultMaterialAttributes(Layer.OutputIndex) != Base.Expression->IsResultMaterialAttributes(Base.OutputIndex))
	{
		Compiler->Error(TEXT("Cannot mix MaterialAttributes and non MaterialAttributes nodes"));
	}

	return ReturnCode;
}

namespace UE::Landscape::Private {

MIR::FValueRef MulAdd(MIR::FEmitter& Em, const MIR::FType& InCommonType, const MIR::FValueRef& InBaseRef, const MIR::FValueRef& InLayerRef, const MIR::FValueRef& InWeightRef)
{
	if (InCommonType.IsAnyFloat())
	{
		return Em.Add(InBaseRef, Em.Multiply(InLayerRef, InWeightRef));
	}
	else if (InCommonType.IsInteger())
	{
		// "Blend" integer values by selecting A or B based on whether weight is less than 0.5.
		return Em.Select(Em.LessThan(InWeightRef, Em.ConstantFloat(0.5f)), InBaseRef, InLayerRef);
	}
	else if (InCommonType.AsAggregate())
	{
		// Arguments are aggregates, so recursively blend each attribute pair.
		const UMaterialAggregate* MaterialAggregate = InCommonType.AsAggregate();
		MIR::TTemporaryArray<MIR::FValueRef> AttributeValues{ MaterialAggregate->Attributes.Num() };

		for (int32 MaterialAggegateIndex = 0; MaterialAggegateIndex < MaterialAggregate->Attributes.Num(); ++MaterialAggegateIndex)
		{
			AttributeValues[MaterialAggegateIndex] = MulAdd(
				Em, 
				MIR::FType::FromMaterialValueType(MaterialAggregate->Attributes[MaterialAggegateIndex].ToMaterialValueType()),
				/*InBaseRef = */Em.Subscript(InBaseRef, MaterialAggegateIndex), 
				/*InLayerRef = */Em.Subscript(InLayerRef, MaterialAggegateIndex), 
				InWeightRef);
		}

		return Em.Aggregate(MaterialAggregate, {}, AttributeValues);
	}
	else if (InCommonType.IsSubstrateData())
	{
		// Ignore this attribute for now. FrontMaterial should be removed from MaterialAttributes. @massimo.tristano, @charles.derousiers, @sebastien.hillaire
		return Em.SubstrateDefaultSlab();
	}	
	else
	{
		Em.Errorf(TEXT("Cannot blend values of type '%s'."), *InCommonType.GetSpelling());
		return Em.Poison();
	}
}

} // namespace UE::Landscape::Private

void UMaterialExpressionLandscapeLayerWeight::Build(MIR::FEmitter& Em)
{
	using namespace UE::Landscape::Private;

	const bool bTextureArrayEnabled = UE::Landscape::Private::UseWeightmapTextureArray(Em.GetShaderPlatform());
	MIR::FValueRef BaseRef = Em.InputDefaultFloat3(&Base, FVector3f(ConstBase));

	const MIR::FValueRef DefaultWeightRef = Em.ConstantFloat(PreviewWeight);
	const MIR::FValueRef WeightRef = UE::Landscape::Private::BuildStaticTerrainLayerWeight(Em, ParameterName, DefaultWeightRef, bTextureArrayEnabled);

	MIR::FValueRef ReturnRef;
	if (WeightRef.IsValid())
	{
		MIR::FValueRef LayerRef = Em.Input(&Layer);

		// Try to find the common type between the blended inputs
		MIR::FType CommonType = Em.GetCommonType(LayerRef->Type, BaseRef->Type);

		UE_MIR_CHECKPOINT(Em);

		// Cast to common type.
		BaseRef = Em.Cast(BaseRef, CommonType);
		LayerRef = Em.Cast(LayerRef, CommonType);

		ReturnRef = MulAdd(Em, CommonType, BaseRef, LayerRef, WeightRef);
	}
	else
	{
		ReturnRef = BaseRef;
	}

	// TODO [jonathan.bard] : that should be taken care of above already, remove : 
	if (ReturnRef.IsValid() && // If we've already failed for some other reason don't bother with this check. It could have been the reentrant check causing this to loop infinitely!
		Layer.Expression != nullptr && Base.Expression != nullptr &&
		Layer.Expression->IsResultMaterialAttributes(Layer.OutputIndex) != Base.Expression->IsResultMaterialAttributes(Base.OutputIndex))
	{
		Em.Error(TEXT("Cannot mix MaterialAttributes and non MaterialAttributes nodes"));
	}

	Em.Output(0, ReturnRef);
}
#endif // WITH_EDITOR

UObject* UMaterialExpressionLandscapeLayerWeight::GetReferencedTexture() const
{
	return GEngine->WeightMapPlaceholderTexture;
}

UMaterialExpression::ReferencedTextureArray UMaterialExpressionLandscapeLayerWeight::GetReferencedTextures() const
{
	return { GEngine->WeightMapPlaceholderTexture, GEngine->WeightMapArrayPlaceholderTexture };
}

#if WITH_EDITOR
FString UMaterialExpressionLandscapeLayerWeight::GetEditableName() const
{
	return ParameterName.ToString();
}

void UMaterialExpressionLandscapeLayerWeight::SetEditableName(const FString& NewName)
{
	ParameterName = *NewName;
}

void UMaterialExpressionLandscapeLayerWeight::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(TEXT("Landscape Layer Weight"));
	OutCaptions.Add(FString::Printf(TEXT("'%s'"), *ParameterName.ToString()));
}

bool UMaterialExpressionLandscapeLayerWeight::MatchesSearchQuery(const TCHAR* SearchQuery)
{
	TArray<FString> Captions;
	GetCaption(Captions);
	for (const FString& Caption : Captions)
	{
		if (Caption.Contains(SearchQuery))
		{
			return true;
		}
	}

	return Super::MatchesSearchQuery(SearchQuery);
}

void UMaterialExpressionLandscapeLayerWeight::GetLandscapeLayerNames(TArray<FName>& OutLayers) const
{
	OutLayers.AddUnique(ParameterName);
}
#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE

