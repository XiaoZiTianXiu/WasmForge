// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if WITH_EDITORONLY_DATA

#include "StructUtils/InstancedStruct.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	struct FUAFAnimNodeDesc;
	struct FUAFAnimNodeDescEx;
	struct FUAFModifierAnimNodeDesc;

	/**
	 * Replaces every descriptor in a stored tree that asks to be replaced, and returns whether any did.
	 *
	 * Walks the children stored on the descriptors, children before their parent, and does not walk a replacement. An
	 * authored anim tree graph node does not store its children that way - it keeps them as pin links - and upgrades
	 * itself from UUAFAnimTreeEdGraphNode::PostLoad instead.
	 *
	 * Walks into nested FUAFAnimNodeDescEx as well, so run it only on a tree that did not come through serialization.
	 * A loaded tree has already upgraded, and a second walk would ask each replacement to upgrade again.
	 */
	UE_API bool UpgradeDescTree(TInstancedStruct<FUAFAnimNodeDesc>& InOutDesc);

	/**
	 * UpgradeDescTree for a FUAFAnimNodeDescEx, which rebakes once its authored halves are upgraded.
	 * It rebakes only when it returns true, so a caller that must rebake anyway can skip its own rebake then.
	 *
	 * FUAFAnimNodeDescEx calls this from its own serialization, so every container that stores one is covered: an anim
	 * tree, a chooser result, a State Tree task, a layer, a system factory asset, and a Run Anim Node pin default.
	 *
	 * Stops at a nested FUAFAnimNodeDescEx. Serialization reaches the nested one first, and it has already upgraded
	 * itself. Walking into it again would ask its replacement to upgrade as well, so a descriptor would convert a
	 * different number of times depending on how deep it is.
	 *
	 * Nothing records that an asset has been converted, so this runs on every editor load of every descriptor. The
	 * same saved data always loads to the same result: a replacement is not asked again during the load, and
	 * Upgrade must decide from the descriptor's own members, with no side effects.
	 */
	UE_API bool UpgradeDescEx(FUAFAnimNodeDescEx& InOutDescEx);

	/**
	 * UpgradeDescEx for a list of modifiers that a container stores outside any FUAFAnimNodeDescEx.
	 *
	 * Call it from the container's own serialization, as FUAFAnimNodeDescEx does: from PostSerialize when loading, and
	 * from ImportTextItem. It stops at a nested FUAFAnimNodeDescEx for the same reason.
	 */
	UE_API bool UpgradeModifierList(TArray<TInstancedStruct<FUAFModifierAnimNodeDesc>>& InOutModifiers);
}

#undef UE_API

#endif // WITH_EDITORONLY_DATA
