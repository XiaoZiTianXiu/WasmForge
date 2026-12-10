// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimMixerTestNodes.h"

#include "AnimMixerDescReconcile.h"
#include "AnimMixerNodes/MovieSceneAnimMixerScopeNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimMixerTestNodes)

UE::UAF::FUAFAnimNodePtr FAnimMixerTestContextObserverDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::Tests::FAnimMixerTestContextObserverNode>(Context, *this);
}

namespace UE::MovieScene::Tests
{

FAnimMixerTestContextObserverNode::FAnimMixerTestContextObserverNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FAnimMixerTestContextObserverDesc& InDesc)
	: UE::UAF::FUAFModifierAnimNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FAnimMixerTestContextObserverNode>(Context);
	InitializeModifier(Context, InDesc);
}

void FAnimMixerTestContextObserverNode::PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	UE::UAF::FUAFModifierAnimNode::PreUpdate(Context);

	if (Desc.Observation != nullptr)
	{
		Desc.Observation->VariablesOwner = Context.GetVariablesOwner();
		Desc.Observation->MixerVariables = FAnimMixerValueStore::FindVariables(Context);
		++Desc.Observation->NumUpdates;
	}
}

} // namespace UE::MovieScene::Tests

UE_MOVIESCENE_REGISTER_MIXER_DESC(FAnimMixerTestContextObserverDesc)
UE_MOVIESCENE_REGISTER_MIXER_DESC(FAnimMixerTestValuesDesc)
