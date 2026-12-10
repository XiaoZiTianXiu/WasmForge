// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EntitySystem/MovieSceneEntityMutations.h"

namespace UE
{
namespace MovieScene
{


void FAddSingleMutation::CreateMutation(FEntityManager* EntityManager, FComponentMask* InOutEntityComponentTypes) const
{
	InOutEntityComponentTypes->Set(ComponentToAdd);
}

void FRemoveSingleMutation::CreateMutation(FEntityManager* EntityManager, FComponentMask* InOutEntityComponentTypes) const
{
	InOutEntityComponentTypes->Remove(ComponentToRemove);
}

void FAddMultipleMutation::CreateMutation(FEntityManager* EntityManager, FComponentMask* InOutEntityComponentTypes) const
{
	InOutEntityComponentTypes->CombineWithBitwiseOR(MaskToAdd, EBitwiseOperatorFlags::MaintainSize);
}

void FRemoveMultipleMutation::RemoveComponent(FComponentTypeID InComponentType)
{
	checkSlow(InComponentType);
	MaskToRemove.PadToNum(InComponentType.BitIndex() + 1, true);
	MaskToRemove.Remove(InComponentType);
}

void FRemoveMultipleMutation::CreateMutation(FEntityManager* EntityManager, FComponentMask* InOutEntityComponentTypes) const
{
	InOutEntityComponentTypes->CombineWithBitwiseAND(MaskToRemove, EBitwiseOperatorFlags::MaintainSize | EBitwiseOperatorFlags::OneFillMissingBits);
}


} // namespace MovieScene
} // namespace UE