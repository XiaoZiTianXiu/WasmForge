// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MassStateTreeDependency.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MassStateTreeDependency)

namespace UE::MassBehavior
{

	FStateTreeDependencyBuilder::FStateTreeDependencyBuilder(TArray<FMassStateTreeDependency>& InDependencies)
		: Dependencies(InDependencies)
	{
	}

	void FStateTreeDependencyBuilder::Add(TNotNull<const UStruct*> Struct, FStateTreeDependencyBuilder::EAccessType Access)
	{
		static_assert((int32)EAccessType::ReadOnly == (int32)EMassFragmentAccess::ReadOnly);
		static_assert((int32)EAccessType::ReadWrite == (int32)EMassFragmentAccess::ReadWrite);

		const EMassFragmentAccess FragmentAccess = static_cast<EMassFragmentAccess>(Access);

		if (FMassStateTreeDependency* Found = Dependencies.FindByPredicate([Struct](const FMassStateTreeDependency& Other) { return Other.Type == Struct; }))
		{
			// set the worst case
			if (Found->Access != FragmentAccess && Access == EAccessType::ReadWrite)
			{
				Found->Access = EMassFragmentAccess::ReadWrite;
			}
		}
		else
		{
			Dependencies.Emplace(Struct, FragmentAccess);
		}
	}

} //namespace
