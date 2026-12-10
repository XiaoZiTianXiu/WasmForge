// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/Notify/UAFNotifyInjectionUtils.h"

#include "Animation/AnimationAsset.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodes/UAFNotifyInjectionSiteAnimNode.h"
#include "UAF/Notify/UAFNotifyAssetInfo.h"

namespace UE::UAF::Notify
{
	void TryWrapWithImplicitInjectionSite(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode, const UAnimationAsset* Asset)
	{
		if (InOutNode.IsValid() && Asset != nullptr && NeedsImplicitInjectionSite(*Asset))
		{
			WrapWithImplicitInjectionSite(Context, InOutNode);
		}
	}

	void WrapWithImplicitInjectionSite(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode)
	{
		if (InOutNode.IsValid())
		{
			// The site takes the node as its child, and the caller's pointer then names the site.
			// The site type has no PostMakeAnimNode, so MakeAnimNode does not come back here.
			const FUAFAnimNodePtr Wrapped = InOutNode;
			InOutNode = MakeAnimNode<FUAFNotifyInjectionSiteAnimNode>(Context, Wrapped);

			// Tells the other nodes of the bundle that the site is there.
			if (FUAFNodeBundleScope* NodeBundle = Context.FindScoped<FUAFNodeBundleScope>())
			{
				NodeBundle->Add(FUAFNotifyInjectionSiteAnimNode::InterfaceId, InOutNode);
			}
		}
	}

	void MoveInsideNodeBundleInjectionSite(FUAFAnimGraphUpdateContext& Context, FUAFAnimNodePtr& InOutNode)
	{
		// Only the nodes of a bundle are rearranged.
		const FUAFNodeBundleScope* NodeBundle = Context.FindScoped<FUAFNodeBundleScope>();
		const FUAFModifierAnimNode* Modifier = Cast<FUAFModifierAnimNode>(InOutNode.GetReference());
		FUAFNotifyInjectionSiteAnimNode* Site = NodeBundle != nullptr ? Cast<FUAFNotifyInjectionSiteAnimNode>(NodeBundle->Find(FUAFNotifyInjectionSiteAnimNode::InterfaceId)) : nullptr;
		if (Modifier == nullptr || Site == nullptr)
		{
			return;
		}

		const FUAFAnimNodePtr Below = Modifier->GetChild();

		// The site has to be below the modifier, under any other modifiers of the bundle that were added before this one.
		// So the order the bundle is built in does not matter. A site deeper down, such as around one player of a blend,
		// is not the modifier's to move into.
		const FUAFAnimNode* Node = Below.GetReference();
		while (Node != nullptr && Node != Site)
		{
			const FUAFModifierAnimNode* BundleModifier = Cast<FUAFModifierAnimNode>(Node);
			Node = BundleModifier != nullptr ? BundleModifier->GetChild().GetReference() : nullptr;
		}
		if (Node == nullptr)
		{
			return;
		}

		// From Modifier > ... > Site > Player to ... > Site > Modifier > Player. The caller then holds what was below the modifier.
		Site->MoveModifierInside(Context, InOutNode);
		InOutNode = Below;
	}
}
