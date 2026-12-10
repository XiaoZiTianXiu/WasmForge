// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Expressions/Adjustment/TG_Expression_NormalFromHeightMap.h"
#include "Transform/Expressions/T_Conversions.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TG_Expression_NormalFromHeightMap)

void UTG_Expression_NormalFromHeightMap::Evaluate(FTG_EvaluationContext* InContext)
{
	Super::Evaluate(InContext);

	if (!Input)
	{
		Output = FTG_Texture::GetBlack();
		return;
	}

	auto DesiredDesc = Output.Descriptor;

	// if it is set to auto, we force it to be of a 4-channel format
	if(Output.Descriptor.TextureFormat == ETG_TextureFormat::Auto)
	{
		DesiredDesc.TextureFormat = ETG_TextureFormat::BGRA8;
	}

	Output = T_Conversions::CreateNormalFromHeightMap(InContext->Cycle, Input, Offset, Strength, InContext->TargetId, DesiredDesc);
}

bool UTG_Expression_NormalFromHeightMap::Validate(MixUpdateCyclePtr Cycle)
{
	if(Output.Descriptor.TextureFormat != ETG_TextureFormat::Auto && TextureHelper::GetNumChannelsFromTGTextureFormat(Output.Descriptor.TextureFormat) < 3)
	{
		UMixInterface* ParentMix = Cast<UMixInterface>(GetOutermostObject());
		auto ErrorType = static_cast<int32>(ETextureGraphErrorType::NODE_WARNING);

		TextureGraphEngine::GetErrorReporter(ParentMix)->ReportWarning(ErrorType, FString::Printf(TEXT("Output requires minimum 3 channels to display normal correctly")), GetParentNode());
	}
	return Super::Validate(Cycle);
}
