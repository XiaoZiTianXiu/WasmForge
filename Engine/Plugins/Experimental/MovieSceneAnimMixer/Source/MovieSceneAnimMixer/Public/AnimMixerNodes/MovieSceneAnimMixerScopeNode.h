// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BindableValue/UAFPropertyBinding.h"
#include "CoreTypes.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/SharedPointer.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFScopedTypeId.h"
#include "UAFAssetInstance.h"

#include "MovieSceneAnimMixerScopeNode.generated.h"

namespace UE::MovieScene
{

/**
 * One contribution's per-frame values, held as the variables of a standalone UAF instance so bindable fields
 * resolve them like any other variable. Written during Sequencer's evaluation, before animation reads them.
 */
struct FAnimMixerValueStore
{
	static constexpr UE::UAF::FUAFScopedTypeId TypeId = UE::UAF::FUAFScopedTypeId::MakeFromString(TEXT("FAnimMixerValueStore"));

	/** The instance a mixer node's bound values resolve against: the innermost store in scope, else the variables owner. */
	static MOVIESCENEANIMMIXER_API FUAFAssetInstance* FindVariables(UE::UAF::FUAFAnimGraphUpdateContext& Context);

	/** Makes a store holding one variable per description. Null if the layout could not be built. */
	static MOVIESCENEANIMMIXER_API TSharedPtr<FAnimMixerValueStore> Make(TConstArrayView<FPropertyBagPropertyDesc> InValues);

	/** Whether this holds exactly these values, and so can be kept rather than replaced. */
	MOVIESCENEANIMMIXER_API bool HasValues(TConstArrayView<FPropertyBagPropertyDesc> InValues) const;

	/** Writes a named value from a property of the same type as the one it was declared from. False if nothing was written. */
	MOVIESCENEANIMMIXER_API bool SetValue(FName InName, const FProperty& InSourceProperty, const void* InSourceValue) const;

	/** The binding a bindable field carries to read a named value. */
	MOVIESCENEANIMMIXER_API FUAFPropertyBinding MakeBinding(FName InName) const;

	/** What a bound field resolves against. Must not move once initialized, so a store is only held by pointer. */
	FUAFAssetInstance Instance;

	/** The struct declaring the values, one property each. */
	const UPropertyBag* Layout = nullptr;
};

} // namespace UE::MovieScene

/** Offers one contribution's value store to the mixer nodes beneath while the subtree updates. */
USTRUCT(meta=(Hidden))
struct FMovieSceneAnimMixerScopeDesc : public UE::UAF::FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	/** The store the tree beneath binds against. Shared so it outlives its contribution while an older tree still uses it. */
	TSharedPtr<UE::MovieScene::FAnimMixerValueStore> Values;

	//~ Begin FUAFAnimNodeDesc interface
	MOVIESCENEANIMMIXER_API virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
	//~ End FUAFAnimNodeDesc interface
};

namespace UE::MovieScene
{

/** Keeps one contribution's store in scope while the tree beneath updates. */
class FMovieSceneAnimMixerScopeNode : public UE::UAF::FUAFModifierAnimNode
{
public:

	typedef FMovieSceneAnimMixerScopeDesc DescType;

	MOVIESCENEANIMMIXER_API explicit FMovieSceneAnimMixerScopeNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FMovieSceneAnimMixerScopeDesc& InDesc);

#if UAF_TRACE_ENABLED
	MOVIESCENEANIMMIXER_API virtual FString GetDebugName() const override;
	MOVIESCENEANIMMIXER_API virtual UStruct* GetDebugStruct() const override;
#endif

protected:

	//~ Begin FUAFAnimNode interface
	MOVIESCENEANIMMIXER_API virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	MOVIESCENEANIMMIXER_API virtual void PostUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	//~ End FUAFAnimNode interface

private:

	/** Owned by the description this node was built from, which outlives it. */
	const FMovieSceneAnimMixerScopeDesc& Desc;

	/** The store pushed this update, which the context is owed a pop for. */
	FAnimMixerValueStore* PushedStore = nullptr;
};

} // namespace UE::MovieScene
