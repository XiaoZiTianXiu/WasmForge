// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/AnimData/AnimDataModel.h"
#include "Features/IModularFeatures.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IAnimationDataModel)

namespace UE::Anim::DataModel
{
	UClass* IAnimationDataModels::FindClassForAnimationAsset(UAnimSequenceBase* AnimSequenceBase)	
	{
		TArray<IAnimationDataModels*> DataModels = IModularFeatures::Get().GetModularFeatureImplementations<IAnimationDataModels>(IAnimationDataModels::GetModularFeatureName());
		UClass* TargetClass = UAnimDataModel::StaticClass();

		for (const IAnimationDataModels* Model : DataModels)
		{
			if (Model)
			{
				if (UClass* SubClass = Model->GetModelClass(AnimSequenceBase))
				{
					TargetClass = SubClass;
				}
			}
		}

		return TargetClass;
	}	
}
