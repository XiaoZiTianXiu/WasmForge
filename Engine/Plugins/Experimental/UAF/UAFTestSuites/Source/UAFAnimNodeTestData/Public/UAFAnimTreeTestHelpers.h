// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "StructUtils/InstancedStruct.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFModifierInputNode.h"
#include "UObject/Package.h"

namespace UE::UAF::Tests
{
	/**
	 * Makes a transient anim tree with the specified input kind and no graph.
	 * A compile sets the kind, so a test of the rules that read the kind sets it directly.
	 * In the editor, the Modifier Tree node also checks the nodes of the tree, see IsModifierChain.
	 * So a Modifier tree gets the shortest modifier chain, which is one Modifier Input node.
	 * The tree is not rooted, so a test that runs across a garbage collection must keep a reference to it.
	 */
	inline UUAFAnimTree* MakeAnimTreeOfKind(EUAFAnimTreeInputKind InputKind)
	{
		UUAFAnimTree* Tree = NewObject<UUAFAnimTree>(GetTransientPackage(), NAME_None, RF_Transient);
		Tree->InputKind = InputKind;
		if (InputKind == EUAFAnimTreeInputKind::Modifier)
		{
			Tree->NodeDesc = FUAFAnimNodeDescEx::Make(TInstancedStruct<FUAFAnimNodeDesc>::Make<FUAFModifierInputNodeDesc>(), {});
		}

		return Tree;
	}
}
