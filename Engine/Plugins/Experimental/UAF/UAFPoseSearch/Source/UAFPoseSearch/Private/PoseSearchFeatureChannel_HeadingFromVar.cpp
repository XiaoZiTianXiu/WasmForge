// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PoseSearchFeatureChannel_HeadingFromVar.h"
#include "Component/AnimNextComponent.h"
#include "UAFAssetInstance.h"
#include "PoseSearch/PoseSearchContext.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/FortniteMainBranchObjectVersion.h"
#include "Variables/AnimNextVariableReference.h"

void UPoseSearchFeatureChannel_HeadingFromVar::BuildQuery(UE::PoseSearch::FSearchContext& SearchContext) const
{
	using namespace UE::PoseSearch;
	FChooserEvaluationContext* Context = SearchContext.GetContext(SampleRole);
	
	FQuat BoneRotationWorld = FQuat::Identity;
	if (ensure(Context))
	{
		for (const FStructView& Param : Context->Params)
		{
			if (Param.GetScriptStruct() == FUAFAssetInstance::StaticStruct())
			{
				if (FUAFAssetInstance* Instance = Param.GetPtr<FUAFAssetInstance>())
				{
					FRotator BoneRotatorWorld;
					FTransform Transform;
					if (Instance->GetVariable(Variable, BoneRotatorWorld) == EPropertyBagResult::Success)
					{
						BoneRotationWorld = BoneRotatorWorld.Quaternion();
					}
					else if (Instance->GetVariable(Variable, Transform) == EPropertyBagResult::Success)
					{
						BoneRotationWorld = Transform.GetRotation();
					}
					else
					{
						UE_LOGF(LogPoseSearch, Error, "UPoseSearchFeatureChannel_HeadingFromVar::BuildQuery, couldn't find Variable '%ls'", *Variable.GetName().ToString());
					}
					break;
				}
			}
		}
	}
	
	if (!Offset.IsZero())
	{
		BoneRotationWorld = Offset.Quaternion() * BoneRotationWorld;
	}

	const FQuat BoneRotation = SearchContext.GetSampleRotation(SampleTimeOffset, OriginTimeOffset, SchemaBoneIdx, SchemaOriginBoneIdx, SampleRole, OriginRole, EPermutationTimeType::UseSampleTime, &BoneRotationWorld);
	FFeatureVectorHelper::EncodeVector(SearchContext.EditFeatureVector(), ChannelDataOffset, GetAxis(BoneRotation), ComponentStripping, true);
}