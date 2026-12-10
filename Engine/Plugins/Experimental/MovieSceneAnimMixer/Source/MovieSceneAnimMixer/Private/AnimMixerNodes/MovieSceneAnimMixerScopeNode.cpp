// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimMixerNodes/MovieSceneAnimMixerScopeNode.h"
#include "AnimMixerDescReconcile.h"

#include "Param/ParamType.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieSceneAnimMixerScopeNode)

namespace UE::MovieScene
{

FUAFAssetInstance* FAnimMixerValueStore::FindVariables(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	FAnimMixerValueStore* Store = Context.FindScoped<FAnimMixerValueStore>();
	return Store != nullptr ? &Store->Instance : Context.GetVariablesOwner();
}

TSharedPtr<FAnimMixerValueStore> FAnimMixerValueStore::Make(TConstArrayView<FPropertyBagPropertyDesc> InValues)
{
	const UPropertyBag* NewLayout = InValues.IsEmpty() ? nullptr : UPropertyBag::GetOrCreateFromDescs(InValues);
	if (NewLayout == nullptr)
	{
		return nullptr;
	}

	TSharedPtr<FAnimMixerValueStore> Store = MakeShared<FAnimMixerValueStore>();
	Store->Layout = NewLayout;
	Store->Instance.InitializeFromStruct(NewLayout);
	return Store;
}

bool FAnimMixerValueStore::HasValues(TConstArrayView<FPropertyBagPropertyDesc> InValues) const
{
	if (Layout == nullptr || Layout->GetPropertyDescs().Num() != InValues.Num())
	{
		return false;
	}

	for (const FPropertyBagPropertyDesc& Value : InValues)
	{
		const FPropertyBagPropertyDesc* Existing = Layout->FindPropertyDescByName(Value.Name);
		if (Existing == nullptr || !Existing->CompatibleType(Value))
		{
			return false;
		}
	}

	return true;
}

bool FAnimMixerValueStore::SetValue(FName InName, const FProperty& InSourceProperty, const void* InSourceValue) const
{
	const FPropertyBagPropertyDesc* Desc = Layout ? Layout->FindPropertyDescByName(InName) : nullptr;
	if (Desc == nullptr || Desc->CachedProperty == nullptr || !Desc->CachedProperty->SameType(&InSourceProperty))
	{
		return false;
	}

	const EPropertyBagResult Result = Instance.SetVariable(
		FAnimNextVariableReference::FromProperty(Desc->CachedProperty, Layout),
		FAnimNextParamType::FromProperty(Desc->CachedProperty),
		TConstArrayView<uint8>(static_cast<const uint8*>(InSourceValue), InSourceProperty.GetElementSize()));
	return Result == EPropertyBagResult::Success;
}

FUAFPropertyBinding FAnimMixerValueStore::MakeBinding(FName InName) const
{
	FUAFPropertyBinding Binding;
	const FPropertyBagPropertyDesc* Desc = Layout ? Layout->FindPropertyDescByName(InName) : nullptr;
	if (Desc != nullptr && Desc->CachedProperty != nullptr)
	{
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromProperty(Desc->CachedProperty, Layout);
	}
	return Binding;
}

} // namespace UE::MovieScene

UE::UAF::FUAFAnimNodePtr FMovieSceneAnimMixerScopeDesc::CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const
{
	return UE::UAF::MakeAnimNode<UE::MovieScene::FMovieSceneAnimMixerScopeNode>(Context, *this);
}

namespace UE::MovieScene
{

FMovieSceneAnimMixerScopeNode::FMovieSceneAnimMixerScopeNode(
	UE::UAF::FUAFAnimGraphUpdateContext& Context,
	const FMovieSceneAnimMixerScopeDesc& InDesc)
	: UE::UAF::FUAFModifierAnimNode(Context)
	, Desc(InDesc)
{
	InitializeAs<FMovieSceneAnimMixerScopeNode>(Context);
	InitializeModifier(Context, InDesc);
}

void FMovieSceneAnimMixerScopeNode::PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	FUAFModifierAnimNode::PreUpdate(Context);

	if (!Desc.Values.IsValid())
	{
		return;
	}

	// Scoped data, so content beneath keeps the graph instance it belongs to as its variables owner
	PushedStore = Desc.Values.Get();
	Context.PushScoped(PushedStore);
}

void FMovieSceneAnimMixerScopeNode::PostUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context)
{
	if (PushedStore)
	{
		Context.PopScoped(PushedStore);
		PushedStore = nullptr;
	}

	FUAFModifierAnimNode::PostUpdate(Context);
}

#if UAF_TRACE_ENABLED
FString FMovieSceneAnimMixerScopeNode::GetDebugName() const
{
	return TEXT("Anim Mixer Value Scope");
}

UStruct* FMovieSceneAnimMixerScopeNode::GetDebugStruct() const
{
	return FMovieSceneAnimMixerScopeDesc::StaticStruct();
}
#endif

} // namespace UE::MovieScene

UE_MOVIESCENE_REGISTER_MIXER_DESC(FMovieSceneAnimMixerScopeDesc)
