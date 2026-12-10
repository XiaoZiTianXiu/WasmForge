// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/PoseValueBundle.h"

namespace UE::UAF
{
	void FPoseValueBundle::InitPoseWithValueSpace(FValueSpace InValueSpace, FInitParams InitParams)
	{
		const EBoneTransformType TransformType = InitParams.TransformType;
		FBoundMapCollection& BoundValueMaps = GetBoundValueMaps();

		// Empty the bound values, unbound values are left unchanged
		ResetBoundMaps(GetNamedSet());

		const bool bIsAdditive = InValueSpace.IsAdditive();

		bool bIsInitialized = false;
		if (!bIsAdditive)
		{
			const EValueSpaceType SpaceType = InValueSpace.GetType();
			switch (SpaceType)
			{
			case EValueSpaceType::Local:
			{
				// From local space reference pose
				const FPoseValueBundle& DefaultValues = GetNamedSet().GetDefaultAttributeValues();

				const FBoundMapCollection& DefaultBoundValues = DefaultValues.GetBoundValueMaps();
				BoundValueMaps.Reset(GetNamedSet());
				BoundValueMaps.Reserve(DefaultBoundValues.Num());

				for (auto It = DefaultBoundValues.CreateConstIterator(); It; ++It)
				{
					if (const TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Cast<FBoneTransformAnimationAttribute>(It.GetMap()))
					{
						BoundValueMaps.Append(BoneTransforms->ConvertTo(TransformType, GetAllocator()));
					}
					else
					{
						BoundValueMaps.Append(It.GetMap()->Duplicate(GetAllocator()));
					}
				}

				bIsInitialized = true;
				break;
			}
			case EValueSpaceType::Component:
				// From component space reference pose
				checkf(false, TEXT("Not yet supported"));
				break;
			}
		}

		if (!bIsInitialized)
		{
			for (auto It = GetNamedSet().CreateTypedSetIterator(); It; ++It)
			{
				const FTypedSetSchema& TypedSet = *It;

				// By default, attributes map to values of their type
				const FAttributeMappingKey MappingKey = FAttributeMappingKey::MakeFromTo(TypedSet.GetType());

				FBoundValueMap* Copy;
				if (TypedSet.GetType() == FBoneTransformAnimationAttribute::StaticStruct())
				{
					Copy = BoundValueMaps.Add<FBoneTransformAnimationAttribute>(MappingKey, TransformType);
				}
				else
				{
					Copy = BoundValueMaps.Add(MappingKey);
				}

				Copy->FillWithIdentity(bIsAdditive);
			}
		}

		SetValueSpace(InValueSpace);
	}
}
