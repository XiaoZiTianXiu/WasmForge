// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearchFeatureChannel_PositionFromVar.h"
#include "Component/AnimNextComponent.h"
#include "UAFAssetInstance.h"
#include "PoseSearch/PoseSearchContext.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "Variables/AnimNextVariableReference.h"

void UPoseSearchFeatureChannel_PositionFromVar::BuildQuery(UE::PoseSearch::FSearchContext& SearchContext) const
{
	using namespace UE::PoseSearch;
	FChooserEvaluationContext* Context = SearchContext.GetContext(SampleRole);
	
	FVector BonePositionWorld = FVector::ZeroVector;
	if (ensure(Context))
	{
		for (const FStructView& Param : Context->Params)
		{
			if (Param.GetScriptStruct() == FUAFAssetInstance::StaticStruct())
			{
				if (FUAFAssetInstance* Instance = Param.GetPtr<FUAFAssetInstance>())
				{
					if (Instance->GetVariable(Variable, BonePositionWorld) != EPropertyBagResult::Success)
					{
						FTransform Transform;
						if (Instance->GetVariable(Variable, Transform) == EPropertyBagResult::Success)
						{
							BonePositionWorld = Transform.GetTranslation();
						}
						else
						{
							UE_LOGF(LogPoseSearch, Error, "UPoseSearchFeatureChannel_PositionFromVar::BuildQuery, couldn't find Variable '%ls'", *Variable.GetName().ToString());
						}
					}
					break;
				}
			}
		}
	}
	
	const FVector BonePosition = SearchContext.GetSamplePosition(SampleTimeOffset, OriginTimeOffset, SchemaBoneIdx, SchemaOriginBoneIdx, SampleRole, OriginRole, PermutationTimeType, &BonePositionWorld);
  	FFeatureVectorHelper::EncodeVector(SearchContext.EditFeatureVector(), ChannelDataOffset, BonePosition, ComponentStripping, false);
}