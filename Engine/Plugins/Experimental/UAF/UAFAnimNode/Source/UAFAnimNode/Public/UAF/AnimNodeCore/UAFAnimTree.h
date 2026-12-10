// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "Variables/AnimNextSharedVariables.h"

#include "UAFAnimTree.generated.h"

#define UE_API UAFANIMNODE_API

struct FAssetData;

namespace UE::UAF
{

/**
 * The input kind of an anim tree.
 * GetAnimTreePlayer maps it to the node that can play the tree.
 */
UENUM()
enum class EUAFAnimTreeInputKind : uint8
{
	/**
	 * The tree has no Modifier Input node.
	 * Only an Anim Tree node can play the tree.
	 */
	Standalone,

	/**
	 * The tree is a modifier chain that ends at one Modifier Input node.
	 * The Modifier Input node reads the input pose of the host.
	 * Only a Modifier Tree node can play the tree.
	 */
	Modifier,

	/**
	 * The tree has Modifier Input nodes, but it is not a modifier chain that ends at one of them.
	 * No node can play the tree.
	 */
	Invalid,
};

/** The node that can play an anim tree. */
enum class EUAFAnimTreePlayer : uint8
{
	/** No node can play the tree. */
	None,

	/** The Anim Tree node, which gives the tree no input pose. */
	AnimTreeNode,

	/** The Modifier Tree node, which gives the tree its input pose. */
	ModifierTreeNode,
};

/**
 * Returns the node that can play an anim tree of the specified input kind.
 * Desc validation, the Anim Tree node and the Modifier Tree node all call it, so they agree.
 */
[[nodiscard]] constexpr EUAFAnimTreePlayer GetAnimTreePlayer(EUAFAnimTreeInputKind InputKind)
{
	switch (InputKind)
	{
	case EUAFAnimTreeInputKind::Standalone:
		return EUAFAnimTreePlayer::AnimTreeNode;

	case EUAFAnimTreeInputKind::Modifier:
		return EUAFAnimTreePlayer::ModifierTreeNode;

	case EUAFAnimTreeInputKind::Invalid:
	default:
		return EUAFAnimTreePlayer::None;
	}
}

UCLASS()
class UUAFAnimTree : public UUAFSharedVariables
{
	GENERATED_BODY()
public:
	UPROPERTY(VisibleAnywhere, Category="Data")
	FUAFAnimNodeDescEx NodeDesc;

	/**
	 * The input kind of this anim tree.
	 * Only the anim tree compile writes it, and it sets Modifier only for a modifier chain (see UE::UAF::IsModifierChain).
	 * Cooked builds trust it.
	 * It is searchable, so an asset picker can filter on it without a load.
	 * The asset registry tag is stale until the asset is saved, so the nodes that play a tree check the loaded value again.
	 */
	UPROPERTY(VisibleAnywhere, AssetRegistrySearchable, Category="Data")
	EUAFAnimTreeInputKind InputKind = EUAFAnimTreeInputKind::Standalone;

	/**
	 * Reads the input kind of an anim tree from its asset registry tag.
	 * An asset saved before the tag existed has no Modifier Input node, so a missing tag reads as Standalone.
	 * A tag value that names no input kind reads as Invalid.
	 */
	[[nodiscard]] static UE_API EUAFAnimTreeInputKind GetInputKind(const FAssetData& AssetData);

#if WITH_EDITORONLY_DATA
	UE_API void SetEditorData(UObject* EditorData);
#endif
	
#if WITH_EDITOR
public:
	void IncrementCompileCounter()
	{
		CompileCounter++;	
	}
	
	int32 GetCompileCounter() const
	{
		return CompileCounter;		
	}
private:
	int32 CompileCounter = 0;
#endif
};
	
}

#undef UE_API
