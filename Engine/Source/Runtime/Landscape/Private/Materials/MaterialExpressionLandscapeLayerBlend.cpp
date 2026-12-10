// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Materials/MaterialExpressionLandscapeLayerBlend.h"
#include "Engine/Engine.h"
#include "Engine/Texture.h"
#include "EngineGlobals.h"
#include "MaterialCompiler.h"
#include "DataDrivenShaderPlatformInfo.h"
#include "LandscapeUtilsPrivate.h"
#include "Materials/MaterialAttributeDefinitionMap.h"
#include "Materials/MaterialAggregate.h"
#include "Materials/MaterialExpressionShadingModel.h"
#include "Materials/MIR/MIREmitter.h"
#include "Materials/MIR/MIRTypes.h"
#include "UObject/ObjectSaveContext.h"

#if WITH_EDITOR
#include "MaterialGraph/MaterialGraphNode.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(MaterialExpressionLandscapeLayerBlend)

#define LOCTEXT_NAMESPACE "Landscape"

namespace UE::Landscape::Private
{
static TAutoConsoleVariable<int32> CVarUseLegacyLayerBlendMaterialExpressionBehavior(
	TEXT("landscape.UseLegacyLayerBlendMaterialExpressionBehavior"),
	1,
	TEXT("Enable in order to revert to the legacy behavior for the Landscape Layer Blend node, where the WeightBlended layers would not get normalized (only added), \n"
		"assuming that they were normalized at the source data level, which is not always true (e.g. non-weight-blended layers). Also, in the new behavior, normalization \n"
		"only occurs when the weight sum is above 1, allowing layer weights to be slowly increased when growing from 0 to 1 (instead of the final value going straight to 1). \n"
		"Finally, in legacy mode, if the shading model is blended, it picks the last shading model for a layer whose weight is >= 0.5, while in non-legacy mode, the shading model \n"
		"whose layer weight is >= 0.5 and superior to all other layers' weights is picked. \n"
		"In legacy mode, Material Attributes are also blended against a zero base instead of against each attribute's default value, so that when all layer weights are 0, the output \n"
		"is 0 (e.g. for specular, whose default value is 0.5), like in the non-Material Attributes path.\n"
		" 0 - Force use the new behavior everywhere.\n"
		" 1 - Let the user decide whether to use the new behavior (existing materials will keep on using the legacy behavior by default, new materials will use the new behavior by default).\n"
		" >= 2 - Force use the legacy behavior everywhere.\n"),
	ECVF_ReadOnly | ECVF_GeneralShaderChange);

// Compiles a zero value of the material attribute's own value type. Returns INDEX_NONE for the value types that have no meaningful zero (shading model, substrate, material attributes).
static int32 CompileZeroValue(FMaterialCompiler* InCompiler, const FGuid& InAttributeID)
{
	switch (FMaterialAttributeDefinitionMap::GetValueType(InAttributeID))
	{
	case MCT_Float:
	case MCT_Float1: return InCompiler->Constant(0.0f);
	case MCT_Float2: return InCompiler->Constant2(0.0f, 0.0f);
	case MCT_Float3: return InCompiler->Constant3(0.0f, 0.0f, 0.0f);
	case MCT_Float4: return InCompiler->Constant4(0.0f, 0.0f, 0.0f, 0.0f);
	default: return INDEX_NONE;
}
}

// Attributes blended against their default even in the legacy behavior : texture coordinates default to the vertex UVs, so zeroing them would invalidate all UVs
static bool ShouldUseDefaultValueInLegacyBehavior(EMaterialProperty InProperty)
{
	return (InProperty >= MP_CustomizedUVs0) && (InProperty <= MP_CustomizedUVs7);
}

} // namespace UE::Landscape::Private


///////////////////////////////////////////////////////////////////////////////
// UMaterialExpressionLandscapeLayerBlend
///////////////////////////////////////////////////////////////////////////////
UMaterialExpressionLandscapeLayerBlend::UMaterialExpressionLandscapeLayerBlend(const FObjectInitializer& ObjectInitializer)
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
}

void UMaterialExpressionLandscapeLayerBlend::Serialize(FStructuredArchive::FRecord Record)
{
	Super::Serialize(Record);
	FArchive& UnderlyingArchive = Record.GetUnderlyingArchive();

	if (UnderlyingArchive.IsLoading() && UnderlyingArchive.UEVer() < VER_UE4_ADD_LB_WEIGHTBLEND)
	{
		// convert any LB_AlphaBlend entries to LB_WeightBlend
		for (FLayerBlendInput& LayerInput : Layers)
		{
			if (LayerInput.BlendType == LB_AlphaBlend)
			{
				LayerInput.BlendType = LB_WeightBlend;
			}
		}
	}
}

void UMaterialExpressionLandscapeLayerBlend::PostLoad()
{
	Super::PostLoad();

	// If this is unset at load-time, that's because we're loading data that predates when LegacyBlendBehavior was introduced, so that means the material expression used the legaxy behavior then :
	if (LegacyBlendBehavior == ELandscapeLayerBlendLegacyBehavior::Unset)
	{
		LegacyBlendBehavior = ELandscapeLayerBlendLegacyBehavior::UseLegacy;
	}
}

void UMaterialExpressionLandscapeLayerBlend::PreSave(FObjectPreSaveContext ObjectSaveContext)
{
	Super::PreSave(ObjectSaveContext);

	// If this is unset at save-time, that's because it's a material expression that is new (hasn't been loaded or copied from another landscape expression that did), so we want to default to the new behavior then :
	//  This has to happen before the properties are serialized, hence PreSave and not Serialize :
	if (LegacyBlendBehavior == ELandscapeLayerBlendLegacyBehavior::Unset)
	{
		LegacyBlendBehavior = ELandscapeLayerBlendLegacyBehavior::UseNew;
	}
}

#if WITH_EDITOR

TArrayView<FExpressionInput*> UMaterialExpressionLandscapeLayerBlend::GetInputsView()
{
	CachedInputs.Empty();
	CachedInputs.Reserve(Layers.Num() * 2 + 1);

	// The first input is reserved for DefaultInput
	CachedInputs.Add(&DefaultInput);
	for (int32 LayerIdx = 0; LayerIdx<Layers.Num(); LayerIdx++)
	{
		CachedInputs.Add(&Layers[LayerIdx].LayerInput);
		if (Layers[LayerIdx].BlendType == LB_HeightBlend)
		{
			CachedInputs.Add(&Layers[LayerIdx].HeightInput);
		}
	}
	return CachedInputs;
}


FExpressionInput* UMaterialExpressionLandscapeLayerBlend::GetInput(int32 InputIndex)
{
	// The first input is reserved for DefaultInput
	if (InputIndex == 0)
	{
		return &DefaultInput;
	}

	int32 Idx = 1;
	for (int32 LayerIdx = 0; LayerIdx<Layers.Num(); LayerIdx++)
	{
		if (InputIndex == Idx++)
		{
			return &Layers[LayerIdx].LayerInput;
		}
		if (Layers[LayerIdx].BlendType == LB_HeightBlend)
		{
			if (InputIndex == Idx++)
			{
				return &Layers[LayerIdx].HeightInput;
			}
		}
	}
	return nullptr;
}


FName UMaterialExpressionLandscapeLayerBlend::GetInputName(int32 InputIndex) const
{
	// The first input is reserved for DefaultInput
	if (InputIndex == 0)
	{
		return TEXT("Default");
	}

	int32 Idx = 1;
	for (int32 LayerIdx = 0; LayerIdx<Layers.Num(); LayerIdx++)
	{
		if (InputIndex == Idx++)
		{
			return *FString::Printf(TEXT("Layer %s"), *Layers[LayerIdx].LayerName.ToString());
		}
		if (Layers[LayerIdx].BlendType == LB_HeightBlend)
		{
			if (InputIndex == Idx++)
			{
				return *FString::Printf(TEXT("Height %s"), *Layers[LayerIdx].LayerName.ToString());
			}
		}
	}
	return NAME_None;
}

EMaterialValueType UMaterialExpressionLandscapeLayerBlend::GetInputValueType(int32 InputIndex)
{
	// The first input is reserved for DefaultInput
	if (InputIndex == 0)
	{
		return static_cast<EMaterialValueType>(MCT_Float | MCT_MaterialAttributes | MCT_ShadingModel); // can accept pretty much anything including MaterialAttributes
	}

	int32 Idx = 1;
	for (int32 LayerIdx = 0; LayerIdx<Layers.Num(); LayerIdx++)
	{
		if (InputIndex == Idx++)
		{
			return static_cast<EMaterialValueType>(MCT_Float | MCT_MaterialAttributes | MCT_ShadingModel); // can accept pretty much anything including MaterialAttributes
		}
		if (Layers[LayerIdx].BlendType == LB_HeightBlend)
		{
			if (InputIndex == Idx++)
			{
				return MCT_Float1; // the height input must be float1
			}
		}
	}

	return MCT_Unknown;
}

bool UMaterialExpressionLandscapeLayerBlend::IsResultMaterialAttributes(int32 OutputIndex)
{
	for (int32 LayerIdx = 0; LayerIdx < Layers.Num(); LayerIdx++)
	{
		if (Layers[LayerIdx].LayerInput.Expression && Layers[LayerIdx].LayerInput.Expression->IsResultMaterialAttributes(Layers[LayerIdx].LayerInput.OutputIndex))
		{
			return true;
		}
	}

	if (DefaultInput.Expression && DefaultInput.Expression->IsResultMaterialAttributes(DefaultInput.OutputIndex))
	{
		return true;
	}

	return false;
}

int32 UMaterialExpressionLandscapeLayerBlend::Compile(class FMaterialCompiler* Compiler, int32 OutputIndex)
{
	// Support for the legacy behavior :
	const bool bUseLegacyBehavior = UseLegacyBlendBehavior();
	bool bNeedsRenormalizeInLegacyBehavior = false;

	int32 WeightSumCode = Compiler->Constant(0);
	// Temporary store for each layer's weight
	TArray<int32> WeightCodes;
	WeightCodes.Empty(Layers.Num());

	int32 MaxWeightCode = INDEX_NONE;
	const bool bTextureArrayEnabled = UE::Landscape::Private::UseWeightmapTextureArray(Compiler->GetShaderPlatform());

	for (int32 LayerIdx = 0; LayerIdx < Layers.Num(); LayerIdx++)
	{
		WeightCodes.Add(INDEX_NONE);

		FLayerBlendInput& Layer = Layers[LayerIdx];

		const int32 DefaultWeightCode = Layer.PreviewWeight > 0.0f ? Compiler->Constant(Layer.PreviewWeight) : INDEX_NONE;
		const int32 WeightCode = Compiler->StaticTerrainLayerWeight(Layer.LayerName, DefaultWeightCode, bTextureArrayEnabled);

		if (WeightCode != INDEX_NONE)
		{
			switch (Layer.BlendType)
			{
			case LB_AlphaBlend:
			{
				// alpha blend nodes are not weighted against others (i.e. don't include them in the weight sum)
				WeightCodes[LayerIdx] = WeightCode;
			}
			break;
			case LB_WeightBlend:
			{
				// Store the weight plus accumulate the sum of all weights so far
				WeightCodes[LayerIdx] = WeightCode;
				WeightSumCode = Compiler->Add(WeightSumCode, WeightCode);
			}
			break;
			case LB_HeightBlend:
			{
				int32 HeightCode = INDEX_NONE;
				if (Layer.HeightInput.Expression != nullptr)
				{
					HeightCode = Layer.HeightInput.Compile(Compiler);
				}
				// Fallback to ConstHeightInput in case compilation failed or the Height expression is not connected at all
				if (HeightCode == INDEX_NONE)
				{
					HeightCode = Compiler->Constant(Layer.ConstHeightInput);
				}
				// In the legacy behavior, only the height-blended layers were being re-normalized (which is wrong)
				bNeedsRenormalizeInLegacyBehavior = true;

				// Modify weight with height
				int32 ModifiedWeightCode = Compiler->Clamp(
					Compiler->Add(Compiler->Lerp(Compiler->Constant(-1.f), Compiler->Constant(1.f), WeightCode), HeightCode),
					Compiler->Constant(0.0001f), Compiler->Constant(1.f));

				// Store the final weight plus accumulate the sum of all weights so far
				WeightCodes[LayerIdx] = ModifiedWeightCode;
				WeightSumCode = Compiler->Add(WeightSumCode, ModifiedWeightCode);
			}
			break;
			default: checkNoEntry();
			}
			check(WeightCodes[LayerIdx] != INDEX_NONE);

			// Keep track of the max weight code in case we blend the shading model :
			MaxWeightCode = (MaxWeightCode == INDEX_NONE)
				? WeightCodes[LayerIdx]
				: Compiler->If(/*A = */WeightCodes[LayerIdx], /*B = */MaxWeightCode, /*AGreaterThanB = */WeightCodes[LayerIdx], /*AEqualsB = */INDEX_NONE, /*ALessThanB = */MaxWeightCode, /*Threshold = */INDEX_NONE);
		}
	}

	// Legacy behavior always normalizes weight sum.
	// New behavior is to normalize only when the weight sum is above 1.
	// Then: FinalWeight = Weight / max(WeightSum, 1) so that the added weights are in the [0, 1] range
	const int32 MinValueCode = bUseLegacyBehavior ? Compiler->Constant(UE_KINDA_SMALL_NUMBER) : Compiler->Constant(1.f);
	const int32 DividerCode = Compiler->Max(WeightSumCode, MinValueCode);
	// In legacy mode, normalization occurs only for height-blended layers. Just make the weight sum 1 to prevent normalization in the other cases
	const int32 InvWeightSumCode = (bUseLegacyBehavior && !bNeedsRenormalizeInLegacyBehavior)
		? Compiler->Constant(1.0f)
		: Compiler->Div(Compiler->Constant(1.f), DividerCode);

	auto TryCompileDefaultInputExpression = [Compiler](FExpressionInput& InDefaultInput) -> int32
		{
			// If the default is connected, use this as the default value :
			if (InDefaultInput.Expression != nullptr)
			{
				// Reserve the weightmap texture coordinate, which StaticTerrainLayerWeight would have allocated if any layer had a weightmap : the number of texture coordinates the material uses must not depend on
				//  which layers are currently painted, otherwise the material ends up with no texture coordinate at all (NUM_MATERIAL_TEXCOORDS_VERTEX == 0) and the customized UVs feeding DefaultInput don't get compiled
				Compiler->TextureCoordinate(/*CoordinateIndex = */3, /*UnMirrorU = */false, /*UnMirrorV = */false);

				return InDefaultInput.Compile(Compiler);
			}
			return INDEX_NONE;
		};

	// If the output has a ShadingModel type, regular arithmetic nodes (weight/blend) needs to be handled differently
	int32 OutputCode = INDEX_NONE;
	int32 DefaultCode = INDEX_NONE;
	EMaterialValueType LayerInputCastType = MCT_Unknown;
	bool bIsShadingModel = false;
	bool bHasUserDefaultInput = false;
	const EMaterialProperty Property = FMaterialAttributeDefinitionMap::GetProperty(Compiler->GetMaterialAttribute());
	if (Property == MP_ShadingModel)
	{
		// If the default is connected, use this as the default value :
		OutputCode = TryCompileDefaultInputExpression(DefaultInput);
		// If no user-provided default, initialize it to the most likely default value : 
		if (OutputCode == INDEX_NONE)
		{
			OutputCode = Compiler->ShadingModel(EMaterialShadingModel::MSM_DefaultLit);
		}
		bIsShadingModel = true;
	}
	else
	{
		// If the default is connected, use this as the default value :
		OutputCode = TryCompileDefaultInputExpression(DefaultInput);
		if (OutputCode != INDEX_NONE)
		{
			// If the default input is valid then set DefaultCode to it so as to accumulate deltas from the default (LayerCode - DefaultCode), this way the formula Default + Sum(delta * W * InvSum) gives the correct weighted average.
			DefaultCode = OutputCode;
			bHasUserDefaultInput = true;
		}

		// Ensure all MA properties have proper default values compiled
		if (IsResultMaterialAttributes(OutputIndex) && Property != MP_MAX)
		{
			// The value we blend against has the material attribute's own value type, while the layer inputs may have a different number of components so they need to be cast to it :
			const EMaterialValueType AttributeValueType = FMaterialAttributeDefinitionMap::GetValueType(Compiler->GetMaterialAttribute());
			if ((AttributeValueType & MCT_Float) != 0)
			{
				LayerInputCastType = AttributeValueType;
			}

			// If we haven't set a valid default value yet, find one now, in the context of material attributes :

			// Legacy behavior, use a zero value for every material attribute :
			//  Texture coordinates are excluded (see ShouldUseDefaultValueInLegacyBehavior)
			if ((OutputCode == INDEX_NONE) && bUseLegacyBehavior && !UE::Landscape::Private::ShouldUseDefaultValueInLegacyBehavior(Property))
			{
				// In the legacy behavior, material attributes were blended against a zero base, like the non-MA path. The attribute's value type is still honored, so that the blend
				//  operates on the proper number of components.
				OutputCode = UE::Landscape::Private::CompileZeroValue(Compiler, Compiler->GetMaterialAttribute());
				// Leave DefaultCode to INDEX_NONE : no need for the extra (LayerCode - DefaultCode) operation since we know DefaultCode is the 0 value
			}

			// Still no valid input, let's pick the material attribute's default value (new behavior)
			if (OutputCode == INDEX_NONE)
			{
				OutputCode = FMaterialAttributeDefinitionMap::CompileDefaultExpression(Compiler, Compiler->GetMaterialAttribute());
				// When blending MA, accumulate deltas from the default (LayerCode - DefaultCode) so that the formula Default + Sum(delta * W * InvSum) gives the correct weighted average.
				DefaultCode = OutputCode;
			}
		}
		else
		{
			// If DefaultInput's compilation failed, fallback to 0
			if (OutputCode == INDEX_NONE)
			{
				OutputCode = Compiler->Constant(0);
				// Leave DefaultCode to INDEX_NONE : no need for the extra (LayerCode - DefaultCode) operation since we know DefaultCode is the 0 value
			}
		}
	}
	check(OutputCode != INDEX_NONE);

	auto GetLayerCode = [Compiler, LayerInputCastType](FLayerBlendInput& InLayer)
		{
			const int32 LayerCode = InLayer.LayerInput.Expression
				? InLayer.LayerInput.Compile(Compiler)
				: Compiler->Constant3(static_cast<float>(InLayer.ConstLayerInput.X),
					static_cast<float>(InLayer.ConstLayerInput.Y),
					static_cast<float>(InLayer.ConstLayerInput.Z));
			return (LayerInputCastType != MCT_Unknown) ? Compiler->ValidCast(LayerCode, LayerInputCastType) : LayerCode;
		};

	// Shading model blending happens in a single loop so that all layers have an equal chance in case of a tie-break (and the last one takes priority)
	if (bIsShadingModel)
	{
		// If the max weight code is underneath the 0.5 threshold, it means that all layers will fail being considered "dominant". Therefore, we artificially increase the max weight 
		//  in order to make sure all layers fail the (weight > max weight) test
		const int32 AlteredMaxWeightCode = Compiler->If(/*A = */MaxWeightCode, /*B = */Compiler->Constant(0.5f), /*AGreaterThanB = */MaxWeightCode, /*AEqualsB = */INDEX_NONE, /*ALessThanB = */Compiler->Constant(TNumericLimits<float>::Max()), /*Threshold = */INDEX_NONE);

		// Both weight-blended and alpha-blended react the same way when it comes to shading model, so simply run the selection of the dominant layer on the full list 
		//  This way, in case of a tie-break, the last layer in the list wins : 
		for (int32 LayerIdx = 0; LayerIdx < Layers.Num(); LayerIdx++)
		{
			FLayerBlendInput& Layer = Layers[LayerIdx];
			const int32 WeightCode = WeightCodes[LayerIdx];
			if (WeightCode != INDEX_NONE)
			{
				// Layer input
				const int32 LayerCode = GetLayerCode(Layer);
				if (Compiler->GetType(LayerCode) == EMaterialValueType::MCT_ShadingModel)
				{
					if (bUseLegacyBehavior)
					{
						// In the legacy behavior, select the last layer that has a weight >= 0.5 (that's what CompileShadingModelBlendFunction is doing), which isn't ideal since 
						//  if a layer at the beginning of the list has a weight of 1.0 and a later one, 0.6, then the latter will get selected as the dominant layer
						OutputCode = CompileShadingModelBlendFunction(Compiler, OutputCode, LayerCode, WeightCode);
					}
					else
					{
						// New behavior : only select the layer if its weight is >= 0.5 and > MaxWeight. This way, if a layer at the beginning of the list has a weight of 1.0
						//  and a later one, 0.6, then the former will get selected as the dominant layer

						// Set the layer's weight to a minimal value if it's underneath the 0.5 threshold, so that it fails to be detected as the dominant layer no matter what :
						int32 AlteredLayerWeightCode = Compiler->If(/*A = */WeightCode, /*B = */Compiler->Constant(0.5f), /*AGreaterThanB = */WeightCode, /*AEqualsB = */INDEX_NONE, /*ALessThanB = */Compiler->Constant(TNumericLimits<float>::Lowest()), /*Threshold = */INDEX_NONE);
						OutputCode = Compiler->If(/*A = */AlteredLayerWeightCode, /*B = */AlteredMaxWeightCode, /*AGreaterThanB = */LayerCode, /*AEqualsB = */INDEX_NONE, /*ALessThanB = */OutputCode, /*Threshold = */INDEX_NONE);
					}
				}
			}
		}
	}
	// Any other type of blending is a 2-step thing : weight(/height) blended layers first, alpha blended layers one
	else
	{
		TArray<int32, TInlineAllocator<16>> LayerCodes;
		LayerCodes.Init(INDEX_NONE, Layers.Num());
		for (int32 LayerIdx = 0; LayerIdx < Layers.Num(); LayerIdx++)
		{
			if (WeightCodes[LayerIdx] != INDEX_NONE)
			{
				LayerCodes[LayerIdx] = GetLayerCode(Layers[LayerIdx]);
			}
		}

		// A displacement that is unconnected or a negative constant (the "not connected" sentinel) isn't provided. If no layer (nor the default input) provides one, keep the sentinel so that displacement
		//  stays disabled (and matches the cached expression data). Otherwise, the inputs that don't provide one count as 0 :
		bool bSkipBlend = false;
		if ((Property == MP_Displacement) && IsResultMaterialAttributes(OutputIndex))
		{
			const bool bDefaultProvidesDisplacement = bHasUserDefaultInput && Compiler->IsMaterialPropertyUsed(MP_Displacement, DefaultCode);
			bool bAnyLayerProvidesDisplacement = false;
			for (int32 LayerIdx = 0; LayerIdx < Layers.Num(); LayerIdx++)
			{
				bAnyLayerProvidesDisplacement |= (WeightCodes[LayerIdx] != INDEX_NONE) && Compiler->IsMaterialPropertyUsed(MP_Displacement, LayerCodes[LayerIdx]);
			}

			if (!bDefaultProvidesDisplacement && !bAnyLayerProvidesDisplacement)
			{
				OutputCode = FMaterialAttributeDefinitionMap::CompileDefaultExpression(Compiler, Compiler->GetMaterialAttribute());
				bSkipBlend = true;
			}
			else
			{
				if (!bDefaultProvidesDisplacement)
				{
					OutputCode = Compiler->Constant(0.0f);
					DefaultCode = INDEX_NONE;
				}
				for (int32 LayerIdx = 0; LayerIdx < Layers.Num(); LayerIdx++)
				{
					if ((WeightCodes[LayerIdx] != INDEX_NONE) && !Compiler->IsMaterialPropertyUsed(MP_Displacement, LayerCodes[LayerIdx]))
					{
						LayerCodes[LayerIdx] = Compiler->Constant(0.0f);
					}
				}
			}
		}

		// Blend weight and height blended layers first :
		if (!bSkipBlend)
		{
			for (int32 LayerIdx = 0; LayerIdx < Layers.Num(); LayerIdx++)
			{
				FLayerBlendInput& Layer = Layers[LayerIdx];
				const int32 WeightCode = WeightCodes[LayerIdx];
				if ((Layer.BlendType != LB_AlphaBlend) && (WeightCode != INDEX_NONE))
				{
					// Layer input
					const int32 LayerCode = LayerCodes[LayerIdx];
					const int32 ContributionCode = (DefaultCode != INDEX_NONE) ? Compiler->Sub(LayerCode, DefaultCode) : LayerCode;
					OutputCode = Compiler->Add(OutputCode, Compiler->Mul(ContributionCode, Compiler->Mul(InvWeightSumCode, WeightCode)));
				}
			}
		}

		// Blend in LB_AlphaBlend layers last
		if (!bSkipBlend)
		{
			for (int32 LayerIdx = 0; LayerIdx < Layers.Num(); LayerIdx++)
			{
				FLayerBlendInput& Layer = Layers[LayerIdx];
				const int32 WeightCode = WeightCodes[LayerIdx];
				if ((Layer.BlendType == LB_AlphaBlend) && (WeightCode != INDEX_NONE))
				{
					// Layer input
					const int32 LayerCode = LayerCodes[LayerIdx];
					// Blend in the layer using the alpha value
					OutputCode = Compiler->Lerp(OutputCode, LayerCode, WeightCode);
				}
			}
		}
	}

	if (OutputCode != INDEX_NONE)
	{
		// We've definitely passed the reentrant check here so we're good to call IsResultMaterialAttributes().
		const bool bBlendsMaterialAttributes = IsResultMaterialAttributes(OutputIndex);
		bool bFoundExpression = false;
		bool bIsResultMaterialAttributes = false;
		for (int32 LayerIdx = 0; LayerIdx < Layers.Num(); LayerIdx++)
		{
			if (Layers[LayerIdx].HeightInput.Expression)
			{
				bool bHeightIsMaterialAttributes = Layers[LayerIdx].HeightInput.Expression->IsResultMaterialAttributes(Layers[LayerIdx].HeightInput.OutputIndex);
				if (bHeightIsMaterialAttributes)
				{
					Compiler->Errorf(TEXT("Height input (%s) does not accept MaterialAttributes"), *(Layers[LayerIdx].LayerName.ToString()));
				}
			}
			if (Layers[LayerIdx].LayerInput.Expression)
			{
				bool bLayerIsMaterialAttributes = Layers[LayerIdx].LayerInput.Expression->IsResultMaterialAttributes(Layers[LayerIdx].LayerInput.OutputIndex);
				if (!bFoundExpression)
				{
					bFoundExpression = true;
					bIsResultMaterialAttributes = bLayerIsMaterialAttributes;
				}
				else if (bIsResultMaterialAttributes != bLayerIsMaterialAttributes)
				{
					Compiler->Error(TEXT("Cannot mix MaterialAttributes and non MaterialAttributes nodes"));
					break;
				}
			}
			else if (bBlendsMaterialAttributes)
			{
				// ConstLayerInput is a single constant color, which cannot describe a whole set of material attributes, so it cannot take part in a MaterialAttributes blend :
				Compiler->Errorf(TEXT("Incompatible input types for layer [%i] (%s) : ConstLayerInput cannot be used when blending MaterialAttributes"), LayerIdx, *(Layers[LayerIdx].LayerName.ToString()));
			}
		}

		// Validate DefaultInput too :
		if (bFoundExpression && DefaultInput.Expression)
		{
			bool bDefaultIsMaterialAttributes = DefaultInput.Expression->IsResultMaterialAttributes(DefaultInput.OutputIndex);
			if (bIsResultMaterialAttributes != bDefaultIsMaterialAttributes)
			{
				Compiler->Error(TEXT("Cannot mix MaterialAttributes and non MaterialAttributes nodes"));
			}
		}
	}

	return OutputCode;
}

namespace UE::Landscape::Private
{

// Returns the common type between the two types, allowing only what the legacy material translator allows : identical types, or scalar promotion (the scalar is replicated to the other type's number of
//  components). A narrower vector is never widened to a larger one, because FEmitter::Cast would silently zero the extra components, which would then be blended in as if they had been authored :
MIR::FType TryGetPromotedCommonType(MIR::FEmitter& Em, const MIR::FType& InTypeA, const MIR::FType& InTypeB)
{
	if (InTypeA == InTypeB)
	{
		return InTypeA;
	}

	if (InTypeA.IsScalar() || InTypeB.IsScalar())
	{
		return Em.TryGetCommonType(InTypeA, InTypeB);
	}

	return MIR::FType::MakePoison();
}

// Returns whether the displacement value is the constant negative "not connected" sentinel (see the displacement usage detection in MIRModuleBuilder.cpp)
bool IsUnconnectedDisplacement(const MIR::FValueRef& InValueRef)
{
	const MIR::FConstant* Constant = MIR::As<MIR::FConstant>(InValueRef);
	return (Constant != nullptr) && (Constant->Get<MIR::TFloat>() < 0.0f);
}

// Returns whether any layer provides a displacement, i.e. a value that isn't the constant negative "not connected" sentinel
bool AnyLayerProvidesDisplacement(MIR::FEmitter& Em, const TArrayView<MIR::FValueRef>& InLayerInputRefs, int32 InAttributeIndex)
{
	for (const MIR::FValueRef& LayerInputRef : InLayerInputRefs)
	{
		if (!IsUnconnectedDisplacement(Em.Subscript(LayerInputRef, InAttributeIndex)))
		{
			return true;
		}
	}
	return false;
}

// Returns whether every layer leaves this attribute to its default value (e.g. unconnected Make Material Attributes pin)
bool AllLayersUseDefaultAttributeValue(MIR::FEmitter& Em, const TArrayView<MIR::FValueRef>& InLayerInputRefs, const MIR::FValueRef& InDefaultAggregate, int32 InAttributeIndex)
{
	const MIR::FValueRef DefaultAttributeRef = Em.Subscript(InDefaultAggregate, InAttributeIndex);
	for (const MIR::FValueRef& LayerInputRef : InLayerInputRefs)
	{
		if (Em.Subscript(LayerInputRef, InAttributeIndex) != DefaultAttributeRef)
		{
			return false;
		}
	}
	return true;
}

MIR::FValueRef BlendMany(
	MIR::FEmitter& Em,
	const bool bInUseLegacyBehavior,
	const MIR::FType& InCommonType,
	const TArrayView<MIR::FValueRef>& InLayerWeightRefs,
	const TArrayView<MIR::FValueRef>& InLayerInputRefs,
	const TBitArray<>& InIsWeightBlendedLayer,
	const MIR::FValueRef& InInvWeightBlendedSumRef,
	const MIR::FValueRef& InMaxWeightRef,
	const MIR::FValueRef& InOptionalDefaultValue = MIR::FValueRef(),
	TOptional<TFunctionRef<MIR::FValueRef(const MIR::FValueRef& /*InLayerInputRef*/)>> InOptionalGetLayerInputRef = {})
{
	check(InLayerWeightRefs.Num() == InLayerInputRefs.Num());
	check(InLayerWeightRefs.Num() == InIsWeightBlendedLayer.Num());

	auto GetLayerInputRef = [&InOptionalGetLayerInputRef](const MIR::FValueRef& InLayerInputRef) -> MIR::FValueRef
		{
			return InOptionalGetLayerInputRef.IsSet() ? (*InOptionalGetLayerInputRef)(InLayerInputRef) : InLayerInputRef;
		};

	if (InCommonType.IsAnyFloat())
	{
		MIR::FValueRef OutputRef = InOptionalDefaultValue.IsValid() ? InOptionalDefaultValue : Em.Cast(Em.ConstantZero(MIR::EScalarKind::Float), InCommonType);

		// First, blend/renormalize the weight-blended layers
		for (int32 LayerIndex = 0; LayerIndex < InLayerWeightRefs.Num(); ++LayerIndex)
		{
			if (InIsWeightBlendedLayer[LayerIndex])
			{
				const MIR::FValueRef FinalLayerInputRef = GetLayerInputRef(InLayerInputRefs[LayerIndex]);
				// When a default is provided, accumulate the delta from it (V - Default).
				const MIR::FValueRef ContributionRef = InOptionalDefaultValue.IsValid() ? Em.Subtract(FinalLayerInputRef, InOptionalDefaultValue) : FinalLayerInputRef;
				OutputRef = Em.Add(OutputRef, Em.Multiply(ContributionRef, Em.Multiply(InInvWeightBlendedSumRef, InLayerWeightRefs[LayerIndex])));
			}
		}

		// Then blend in the alpha blended layers by lerp
		for (int32 LayerIndex = 0; LayerIndex < InLayerWeightRefs.Num(); ++LayerIndex)
		{
			if (!InIsWeightBlendedLayer[LayerIndex])
			{
				const MIR::FValueRef FinalLayerInputRef = GetLayerInputRef(InLayerInputRefs[LayerIndex]);
				OutputRef = Em.Lerp(OutputRef, FinalLayerInputRef, InLayerWeightRefs[LayerIndex]);
			}
		}

		return OutputRef;
	}
	else if (InCommonType.IsInteger())
	{
		// For now we will assume Integer => ShadingModel.
		// For ShadingModel, the fallback default value is non-zero: EMaterialShadingModel::MSM_DefaultLit=1.
		// TODO [jonathan.bard]: remove once massimo.tristano has implemented a proper ShadingModel type with default value.
		MIR::FValueRef OutputRef = InOptionalDefaultValue.IsValid() ? InOptionalDefaultValue : Em.ConstantInt(static_cast<int32>(EMaterialShadingModel::MSM_DefaultLit));

		// If the max weight code is underneath the 0.5 threshold, it means that all layers will fail being considered "dominant". Therefore, we artificially increase the max weight 
		//  in order to make sure all layers fail the (weight > max weight) test
		MIR::FValueRef AlteredMaxWeightRef = Em.Select(Em.GreaterThanOrEquals(InMaxWeightRef, Em.ConstantFloat(0.5f)), InMaxWeightRef, Em.ConstantFloat(TNumericLimits<float>::Max()));

		// Both weight-blended and alpha-blended react the same way when it comes to integer, so simply run the selection of the dominant layer on the full list 
		//  This way, in case of a tie-break, the last layer in the list wins : 
		for (int32 LayerIndex = 0; LayerIndex < InLayerWeightRefs.Num(); ++LayerIndex)
		{
			const MIR::FValueRef FinalLayerInputRef = GetLayerInputRef(InLayerInputRefs[LayerIndex]);

			if (bInUseLegacyBehavior)
			{
				// In the legacy behavior, select the last layer that has a weight >= 0.5 (that's what CompileShadingModelBlendFunction is doing), which isn't ideal since 
				//  if a layer at the beginning of the list has a weight of 1.0 and a later one, 0.6, then the latter will get selected as the dominant layer
				OutputRef = Em.Select(Em.GreaterThanOrEquals(InLayerWeightRefs[LayerIndex], Em.ConstantFloat(0.5f)), FinalLayerInputRef, OutputRef);
			}
			else
			{
				// New behavior : only select the layer if its weight is >= 0.5 and > MaxWeight. This way, if a layer at the beginning of the list has a weight of 1.0
				//  and a later one, 0.6, then the former will get selected as the dominant layer

				// Set the layer's weight to a minimal value if it's underneath the 0.5 threshold, so that it fails to be detected as the dominant layer no matter what :
				MIR::FValueRef AlteredLayerWeightRef = Em.Select(Em.GreaterThanOrEquals(InLayerWeightRefs[LayerIndex], Em.ConstantFloat(0.5f)), InLayerWeightRefs[LayerIndex], Em.ConstantFloat(TNumericLimits<float>::Lowest()));
				OutputRef = Em.Select(Em.GreaterThanOrEquals(AlteredLayerWeightRef, AlteredMaxWeightRef), FinalLayerInputRef, OutputRef);
			}
		}

		return OutputRef;
	}
	else if (const UMaterialAggregate* MaterialAggregate = InCommonType.AsAggregate())
	{
		// In the legacy behavior, material attributes were blended against a zero base instead of against each attribute's default value
		const bool bIsMaterialAttributes = (MaterialAggregate == MaterialAttributesAggregate::Get());
		const MIR::FValueRef DefaultAggregate = Em.Aggregate(MaterialAggregate);

		// Arguments are aggregates, so recursively blend each attribute pair.
		MIR::TTemporaryArray<MIR::FValueRef> AttributeValues{ MaterialAggregate->Attributes.Num() };

		for (int32 MaterialAggregateIndex = 0; MaterialAggregateIndex < MaterialAggregate->Attributes.Num(); ++MaterialAggregateIndex)
		{
			// Some attributes are blended against their default value even in the legacy behavior (see ShouldUseDefaultValueInLegacyBehavior)
			const EMaterialProperty AttributeProperty = bIsMaterialAttributes ? MaterialAttributesAggregate::AttributeIndexToMaterialProperty(MaterialAggregateIndex) : MP_MAX;

			// Pass the per-attribute default so the float accumulator can use delta blending. An invalid default makes the accumulator start from a typed zero and skip the delta blending behavior
			//  The provided default value (i.e. the node's default input) takes precedence over the attribute's own default value :
			MIR::FValueRef DefaultValue = InOptionalDefaultValue.IsValid() ? Em.Subscript(InOptionalDefaultValue, MaterialAggregateIndex) : MIR::FValueRef{};
			if (!DefaultValue.IsValid() && (!bInUseLegacyBehavior || UE::Landscape::Private::ShouldUseDefaultValueInLegacyBehavior(AttributeProperty)))
			{
				DefaultValue = Em.Subscript(DefaultAggregate, MaterialAggregateIndex);
			}

			// A displacement that is the negative "not connected" sentinel isn't provided. If no layer (nor the default input) provides one, keep the sentinel so that displacement stays disabled (and matches
			//  the cached expression data). Otherwise, the inputs that don't provide one count as 0 :
			bool bReplaceUnconnectedDisplacement = false;
			if (AttributeProperty == MP_Displacement)
			{
				const bool bDefaultProvidesDisplacement = InOptionalDefaultValue.IsValid() && !UE::Landscape::Private::IsUnconnectedDisplacement(Em.Subscript(InOptionalDefaultValue, MaterialAggregateIndex));
				if (!bDefaultProvidesDisplacement && !UE::Landscape::Private::AnyLayerProvidesDisplacement(Em, InLayerInputRefs, MaterialAggregateIndex))
				{
					AttributeValues[MaterialAggregateIndex] = Em.Subscript(DefaultAggregate, MaterialAggregateIndex);
					continue;
				}

				bReplaceUnconnectedDisplacement = true;
				if (DefaultValue.IsValid() && UE::Landscape::Private::IsUnconnectedDisplacement(DefaultValue))
				{
					DefaultValue = Em.ConstantFloat(0.0f);
				}
			}

			// The old translator doesn't blend an attribute that no layer provides (unconnected pins compile to nothing, so the attribute falls back to its default) : do the same rather than blending the defaults against the legacy zero base
			//  Non-float attributes (i.e. shading model) are left to the dominant layer selection
			const MIR::FType AttributeType = MIR::FType::FromMaterialValueType(MaterialAggregate->Attributes[MaterialAggregateIndex].ToMaterialValueType());
			if (!DefaultValue.IsValid() && bIsMaterialAttributes && (AttributeProperty != MP_CustomOutput) && AttributeType.IsAnyFloat() && UE::Landscape::Private::AllLayersUseDefaultAttributeValue(Em, InLayerInputRefs, DefaultAggregate, MaterialAggregateIndex))
			{
				AttributeValues[MaterialAggregateIndex] = Em.Subscript(DefaultAggregate, MaterialAggregateIndex);
				continue;
			}

			AttributeValues[MaterialAggregateIndex] = BlendMany(
				Em,
				bInUseLegacyBehavior,
				AttributeType,
				InLayerWeightRefs,
				InLayerInputRefs,
				InIsWeightBlendedLayer,
				InInvWeightBlendedSumRef,
				InMaxWeightRef,
				/*InOptionalDefaultValue = */DefaultValue,
				/*InOptionalGetLayerInputRef = */{ [SubscriptIndex = MaterialAggregateIndex, bReplaceUnconnectedDisplacement, &Em](const MIR::FValueRef& InLayerInputRef) -> MIR::FValueRef
				{
					const MIR::FValueRef AttributeRef = Em.Subscript(InLayerInputRef, SubscriptIndex);
					return (bReplaceUnconnectedDisplacement && UE::Landscape::Private::IsUnconnectedDisplacement(AttributeRef)) ? Em.ConstantFloat(0.0f) : AttributeRef;
				} });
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

void UMaterialExpressionLandscapeLayerBlend::Build(MIR::FEmitter& Em)
{
	const bool bUseLegacyBehavior = UseLegacyBlendBehavior();
	bool bNeedsRenormalizeInLegacyBehavior = false;

	const bool bTextureArrayEnabled = UE::Landscape::Private::UseWeightmapTextureArray(Em.GetShaderPlatform());

	// For renormalization (weight/height-blended)
	MIR::FValueRef WeightBlendedSumRef = Em.ConstantZero(MIR::EScalarKind::Float);
	// For integer blending, keep track of the max weight
	MIR::FValueRef MaxWeightRef = Em.ConstantZero(MIR::EScalarKind::Float);
	MIR::FValueRef DefaultInputRef = Em.TryInput(&DefaultInput);

	// Temporary store for each layer's weight and input
	TArray<MIR::FValueRef, TInlineAllocator<16>> ValidLayerWeightRefs, ValidLayerInputRefs;
	ValidLayerWeightRefs.Reserve(Layers.Num());
	ValidLayerInputRefs.Reserve(Layers.Num());
	// Indicates whether the layer is weight-blended (or height-blended, see comment underneath) (when true) or alpha-blended (when false)
	TBitArray<> IsWeightBlendedLayer;
	IsWeightBlendedLayer.Reserve(Layers.Num());

	MIR::FType CommonType = MIR::FType::MakeVoid();
	for (int32 LayerIndex = 0; LayerIndex < Layers.Num(); ++LayerIndex)
	{
		const FLayerBlendInput& Layer = Layers[LayerIndex];
		const MIR::FValueRef LayerInputRef = Em.InputDefaultFloat3(&Layer.LayerInput, FVector3f(Layer.ConstLayerInput));
		const MIR::FValueRef DefaultWeightRef = (Layer.PreviewWeight > 0.0f) ? Em.ConstantFloat(Layer.PreviewWeight) : MIR::FValueRef{};
		const MIR::FValueRef TerrainLayerWeightRef = UE::Landscape::Private::BuildStaticTerrainLayerWeight(Em, Layer.LayerName, DefaultWeightRef, bTextureArrayEnabled);

		// Deal with input types.
		if (CommonType.IsVoid())
		{
			CommonType = LayerInputRef->Type;
		}
		// Try to find the common type between the blended inputs.
		else
		{
			if (MIR::FType LocalCommonType = UE::Landscape::Private::TryGetPromotedCommonType(Em, LayerInputRef->Type, CommonType); !LocalCommonType.IsPoison())
			{
				CommonType = LocalCommonType;
			}
			else
			{
				Em.Errorf(TEXT("Incompatible input types for layer [%i] (%s) : %s vs. %s"), LayerIndex, *Layer.LayerName.ToString(), *LayerInputRef->Type.GetSpelling(), *CommonType.GetSpelling());
			}
		}

		if (TerrainLayerWeightRef.IsValid())
		{
			MIR::FValueRef FinalLayerWeightRef = TerrainLayerWeightRef;
			switch (Layer.BlendType)
			{
			case LB_WeightBlend:
			{
				ValidLayerWeightRefs.Add(TerrainLayerWeightRef);
				ValidLayerInputRefs.Add(LayerInputRef);
				WeightBlendedSumRef = Em.Add(WeightBlendedSumRef, TerrainLayerWeightRef);
				IsWeightBlendedLayer.Add(true);
			}
			break;
			case LB_HeightBlend:
			{
				// In the legacy behavior, only the height-blended layers were being re-normalized (which is wrong)
				bNeedsRenormalizeInLegacyBehavior = true;

				// Height input
				const MIR::FValueRef HeightRef = Em.InputDefaultFloat(&Layer.HeightInput, Layer.ConstHeightInput);
				FinalLayerWeightRef = Em.Clamp(
					Em.Add(Em.Lerp(Em.ConstantFloat(-1.0f), Em.ConstantFloat(1.0f), TerrainLayerWeightRef), HeightRef),
					Em.ConstantFloat(0.0001f), Em.ConstantFloat(1.0f));

				ValidLayerWeightRefs.Add(FinalLayerWeightRef);
				ValidLayerInputRefs.Add(LayerInputRef);
				WeightBlendedSumRef = Em.Add(WeightBlendedSumRef, FinalLayerWeightRef);
				// LB_HeightBlend is kind of a misnomer because it's actually weight-blended but with a weight that has been adjusted by another input.
				IsWeightBlendedLayer.Add(true);
			}
			break;
			case LB_AlphaBlend:
			{
				ValidLayerWeightRefs.Add(TerrainLayerWeightRef);
				ValidLayerInputRefs.Add(LayerInputRef);
				IsWeightBlendedLayer.Add(false);
			}
			break;
			default:
				checkNoEntry();
			}
			MaxWeightRef = Em.Max(MaxWeightRef, FinalLayerWeightRef);
		}
	}

	check((ValidLayerWeightRefs.Num() == ValidLayerInputRefs.Num()) && (ValidLayerWeightRefs.Num() == IsWeightBlendedLayer.Num()));

	// The default input takes part in the type inference, like the layers do, so that it can be promoted to their common type (and vice-versa) :
	if (DefaultInputRef.IsValid())
	{
		if (CommonType.IsVoid())
		{
			CommonType = DefaultInputRef->Type;
		}
		else if (MIR::FType LocalCommonType = UE::Landscape::Private::TryGetPromotedCommonType(Em, DefaultInputRef->Type, CommonType); !LocalCommonType.IsPoison())
		{
			CommonType = LocalCommonType;
		}
		else
		{
			Em.Errorf(TEXT("Incompatible input types between layers and default input : %s vs. %s"), *CommonType.GetSpelling(), *DefaultInputRef->Type.GetSpelling());
		}
	}

	// Defer if any static terrain layer weight is still building; type errors above flow as poison values.
	UE_MIR_CHECKPOINT(Em);

	// Cast the default input to the common type if necessary (the layer inputs are cast further below) :
	if (DefaultInputRef.IsValid() && (DefaultInputRef->Type != CommonType))
	{
		DefaultInputRef = Em.Cast(DefaultInputRef, CommonType);
	}

	// Early-out when nothing to blend : return the best "default value" possible 
	if (ValidLayerWeightRefs.IsEmpty())
	{
		MIR::FValueRef DefaultValueRef;
		// for backwards-compatibility, return a valid default even when there's no input, even if it doesn't make much sense
		if (CommonType.IsVoid())
		{
			DefaultValueRef = Em.ConstantZero(MIR::EScalarKind::Float);
		}
		else if (CommonType.IsAnyFloat())
		{
			DefaultValueRef = DefaultInputRef.IsValid() ? DefaultInputRef : Em.ConstantDefault(CommonType);
		}
		else if (CommonType.IsInteger())
		{
			// For now we will assume Integer => ShadingModel.
			// For ShadingModel, the default value is non-zero: EMaterialShadingModel::MSM_DefaultLit=1.
			// TODO [jonathan.bard]: remove once massimo.tristano has implemented a proper ShadingModel type with default value.
			DefaultValueRef = DefaultInputRef.IsValid() ? DefaultInputRef : Em.ConstantInt(static_cast<int32>(EMaterialShadingModel::MSM_DefaultLit));
		}
		else if (const UMaterialAggregate* MaterialAggregate = CommonType.AsAggregate())
		{
			if (DefaultInputRef.IsValid())
			{
				DefaultValueRef = DefaultInputRef;
			}
			else
			{
				// In the legacy behavior, zero out the attributes that have a meaningful zero, leaving the others (shading model, substrate) to their default value.
				if (bUseLegacyBehavior)
				{
					const bool bIsMaterialAttributes = (MaterialAggregate == MaterialAttributesAggregate::Get());
					MIR::TTemporaryArray<MIR::FValueRef> AttributeValues{ MaterialAggregate->Attributes.Num() };
					for (int32 MaterialAggregateIndex = 0; MaterialAggregateIndex < MaterialAggregate->Attributes.Num(); ++MaterialAggregateIndex)
					{
						const MIR::FType AttributeType = MIR::FType::FromMaterialValueType(MaterialAggregate->Attributes[MaterialAggregateIndex].ToMaterialValueType());
						const EMaterialProperty AttributeProperty = bIsMaterialAttributes ? MaterialAttributesAggregate::AttributeIndexToMaterialProperty(MaterialAggregateIndex) : MP_MAX;
						// Leave the custom outputs unassigned : giving them a value would mark them as being authored. Attributes that keep their default in the legacy behavior are left unassigned
						//  as well, so that they resolve to their default value (see ShouldUseDefaultValueInLegacyBehavior). So is displacement, since no layer provides one here : its default (-1) means "not connected"
						const bool bLeaveUnassigned = (AttributeProperty == MP_CustomOutput) || (AttributeProperty == MP_Displacement) || UE::Landscape::Private::ShouldUseDefaultValueInLegacyBehavior(AttributeProperty);
						AttributeValues[MaterialAggregateIndex] = (!bLeaveUnassigned && AttributeType.IsAnyFloat()) ? Em.ConstantZero(AttributeType) : MIR::FValueRef{};
					}
					DefaultValueRef = Em.Aggregate(MaterialAggregate, DefaultValueRef, AttributeValues);
				}
				else
				{
					DefaultValueRef = Em.Aggregate(MaterialAggregate);
				}
			}
		}
		else if (CommonType.IsSubstrateData())
		{
			// Ignore this attribute for now. FrontMaterial should be removed from MaterialAttributes. @massimo.tristano, @charles.derousiers, @sebastien.hillaire
			DefaultValueRef = Em.SubstrateDefaultSlab();
		}
		else
		{
			Em.Errorf(TEXT("Unhandled type '%s'."), *CommonType.GetSpelling());
			DefaultValueRef = Em.Poison();
		}

		Em.Output(0, DefaultValueRef);
		return;
	}

	// At this point, we should have a valid type
	check(!CommonType.IsVoid());

	// Cast all arguments to the common type if necessary:
	for (MIR::FValueRef& LayerInputRef : ValidLayerInputRefs)
	{
		if (LayerInputRef->Type != CommonType)
		{
			LayerInputRef = Em.Cast(LayerInputRef, CommonType);
		}
	}

	// Legacy behavior always normalizes weight sum.
	// New behavior is to normalize only when the weight sum is above 1.
	// Then: FinalWeight = Weight / max(WeightSum, 1) so that the added weights are in the [0, 1] range
	const MIR::FValueRef MinValueRef = bUseLegacyBehavior ? Em.ConstantFloat(UE_KINDA_SMALL_NUMBER) : Em.ConstantFloat(1.f);
	const MIR::FValueRef DividerRef = Em.Max(WeightBlendedSumRef, MinValueRef);
	// In legacy mode, normalization occurs only for height-blended layers. Just make the weight sum 1 to prevent normalization in the other cases
	const MIR::FValueRef InvWeightBlendedSumRef = (bUseLegacyBehavior && !bNeedsRenormalizeInLegacyBehavior)
		? Em.ConstantOne(MIR::EScalarKind::Float)
		: Em.Divide(Em.ConstantOne(MIR::EScalarKind::Float), DividerRef);

	const MIR::FValueRef OutputRef = UE::Landscape::Private::BlendMany(
		Em,
		bUseLegacyBehavior,
		CommonType,
		ValidLayerWeightRefs, ValidLayerInputRefs, IsWeightBlendedLayer,
		InvWeightBlendedSumRef, MaxWeightRef,
		/*InOptionalDefaultValue = */DefaultInputRef);

	Em.Output(0, OutputRef);
}

#endif // WITH_EDITOR

UObject* UMaterialExpressionLandscapeLayerBlend::GetReferencedTexture() const
{
	return GEngine->WeightMapPlaceholderTexture;
}

UMaterialExpression::ReferencedTextureArray UMaterialExpressionLandscapeLayerBlend::GetReferencedTextures() const
{
	return { GEngine->WeightMapPlaceholderTexture, GEngine->WeightMapArrayPlaceholderTexture };
}

bool UMaterialExpressionLandscapeLayerBlend::IsLegacyBlendBehaviorUserOverridable()
{
	return UE::Landscape::Private::CVarUseLegacyLayerBlendMaterialExpressionBehavior.GetValueOnGameThread() == 1;
}

bool UMaterialExpressionLandscapeLayerBlend::UseLegacyBlendBehavior() const
{
	const int32 UseLegacyBehaviorCVarValue = UE::Landscape::Private::CVarUseLegacyLayerBlendMaterialExpressionBehavior.GetValueOnGameThread();
	if (UseLegacyBehaviorCVarValue == 0)
	{
		// Force the new behavior
		return false;
	}
	else if (UseLegacyBehaviorCVarValue == 1)
	{
		// Let the user decide whether the new behavior is desired
		return (LegacyBlendBehavior == ELandscapeLayerBlendLegacyBehavior::UseLegacy);
	}
	
	// Force the old behavior
	return true;
}

#if WITH_EDITOR
void UMaterialExpressionLandscapeLayerBlend::GetCaption(TArray<FString>& OutCaptions) const
{
	OutCaptions.Add(FString("Landscape Layer Blend"));
}

void UMaterialExpressionLandscapeLayerBlend::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Clear out any height expressions for layers not using height blending
	for (int32 LayerIdx = 0; LayerIdx<Layers.Num(); LayerIdx++)
	{
		if (Layers[LayerIdx].BlendType != LB_HeightBlend)
		{
			Layers[LayerIdx].HeightInput.Expression = nullptr;
		}
	}

	if (PropertyChangedEvent.MemberProperty)
	{
		const FName PropertyName = PropertyChangedEvent.MemberProperty->GetFName();
		if (PropertyName == GET_MEMBER_NAME_CHECKED(UMaterialExpressionLandscapeLayerBlend, Layers))
		{
			if (UMaterialGraphNode* MatGraphNode = Cast<UMaterialGraphNode>(GraphNode))
			{
				MatGraphNode->RecreateAndLinkNode();
			}
		}
	}
}

void UMaterialExpressionLandscapeLayerBlend::GetLandscapeLayerNames(TArray<FName>& OutLayers) const
{
	for (const FLayerBlendInput& Layer : Layers)
	{
		OutLayers.AddUnique(Layer.LayerName);
	}
}
#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE
