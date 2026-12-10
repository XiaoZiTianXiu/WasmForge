// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Trail.h"

//MZ TODO LOOK AT REIMPLEMENTING CONSTANT TRAILS
namespace UE
{
namespace SequencerAnimTools
{
bool FTrail::HandleObjectsChanged(const TMap<UObject*, UObject*>& ReplacementMap)
{
	if (UObject*const* NewObject = ReplacementMap.Find(Owner.Get()))
	{
		Owner = *NewObject;
		return true;
	}
	return false;
}
}
}