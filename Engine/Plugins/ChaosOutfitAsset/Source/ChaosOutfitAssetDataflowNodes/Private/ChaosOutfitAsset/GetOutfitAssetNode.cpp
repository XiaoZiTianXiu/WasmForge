// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ChaosOutfitAsset/GetOutfitAssetNode.h"
#include "ChaosOutfitAsset/OutfitAsset.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GetOutfitAssetNode)

#define LOCTEXT_NAMESPACE "ChaosGetOutfitAssetNode"

FChaosGetOutfitAssetNode::FChaosGetOutfitAssetNode(const UE::Dataflow::FNodeParameters& InParam, FGuid InGuid)
	: FDataflowNode(InParam, InGuid)
{
	RegisterOutputConnection(&OutfitAsset);
}

void FChaosGetOutfitAssetNode::Evaluate(UE::Dataflow::FContext& Context, const FDataflowOutput* Out) const
{
	if (Out->IsA<TObjectPtr<const UChaosOutfitAsset>>(&OutfitAsset))
	{
		SetValue(Context, OutfitAsset, &OutfitAsset);
	}
}

#undef LOCTEXT_NAMESPACE
