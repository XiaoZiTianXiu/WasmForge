// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Math/Abstraction/TweenModelRegistry.h"

#include "Math/Abstraction/TweenModelDisplayInfo.h"
#include "Math/Models/TweenModel.h"

namespace UE::TweeningUtilsEditor
{
FTweenModelRegistry& FTweenModelRegistry::Get()
{
	static FTweenModelRegistry Registry;
	return Registry;
}

void FTweenModelRegistry::RegisterModel(FName InId, EBlendFunction InBlendFunction, FCreateTweenModelDelegate InFactory)
{
	UnregisterModel(InId);
	Registrations.Add({ InId, InBlendFunction, MoveTemp(InFactory) });
}

void FTweenModelRegistry::UnregisterModel(FName InId)
{
	Registrations.RemoveAll([InId](const FRegistration& InRegistration){ return InRegistration.Id == InId; });
}

void FTweenModelRegistry::AppendRegisteredModels(
	FName InHostIdentifier, const TAttribute<TWeakPtr<FCurveEditor>>& InCurveEditorAttr, TArray<FTweenModelUIEntry>& OutEntries
	) const
{
	for (const FRegistration& Registration : Registrations)
	{
		TUniquePtr<FTweenModel> TweenModel = Registration.Factory.IsBound()
			? Registration.Factory.Execute(InHostIdentifier, InCurveEditorAttr)
			: nullptr;
		if (TweenModel)
		{
			OutEntries.Emplace(MoveTemp(TweenModel), FTweenModelDisplayInfo(Registration.BlendFunction));
		}
	}
}
}
