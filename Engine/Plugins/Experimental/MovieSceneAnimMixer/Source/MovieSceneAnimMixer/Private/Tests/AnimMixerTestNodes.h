// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "BindableValue/UAFBindableTypes.h"
#include "CoreTypes.h"
#include "UAF/AnimNodeCore/UAFAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"

#include "AnimMixerTestNodes.generated.h"

struct FUAFAssetInstance;

namespace UE::MovieScene::Tests
{

/** What an observer node saw on the update context while it was updating. */
struct FAnimMixerContextObservation
{
	FUAFAssetInstance* VariablesOwner = nullptr;
	FUAFAssetInstance* MixerVariables = nullptr;
	int32 NumUpdates = 0;
};

} // namespace UE::MovieScene::Tests

/**
 * Records what the update context reports beneath a mixer, from the point of view of a node running there.
 * Where a variables owner that is not a graph instance would show up.
 */
USTRUCT(meta=(Hidden))
struct FAnimMixerTestContextObserverDesc : public UE::UAF::FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	/** Written on every update. Not owned, and must outlive the node. */
	UE::MovieScene::Tests::FAnimMixerContextObservation* Observation = nullptr;

	//~ Begin FUAFAnimNodeDesc interface
	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
	//~ End FUAFAnimNodeDesc interface
};

USTRUCT()
struct FAnimMixerTestNestedValues
{
	GENERATED_BODY()

	UPROPERTY()
	FBindableFloat Inner = 0.0f;
};

/**
 * Carries a bindable field of each kind the mixer stores, one nested in a struct, and one it cannot store,
 * for tests of how per-frame values are found. Registered for reconciling and nothing else, as a type from
 * another plugin would be.
 */
USTRUCT(meta=(Hidden))
struct FAnimMixerTestValuesDesc : public FAnimMixerTestContextObserverDesc
{
	GENERATED_BODY()

	UPROPERTY()
	FBindableFloat Float = 0.0f;

	UPROPERTY()
	FBindableBool Bool = false;

	UPROPERTY()
	FBindableInt32 Int = 0;

	UPROPERTY()
	FBindableTransform Transform;

	UPROPERTY()
	FAnimMixerTestNestedValues Nested;

	/** Has no enum class, so its constant is not of the type it resolves to and it cannot be stored. */
	UPROPERTY()
	FBindableEnum Unstorable;
};

namespace UE::MovieScene::Tests
{

class FAnimMixerTestContextObserverNode : public UE::UAF::FUAFModifierAnimNode
{
public:

	typedef FAnimMixerTestContextObserverDesc DescType;

	explicit FAnimMixerTestContextObserverNode(
		UE::UAF::FUAFAnimGraphUpdateContext& Context,
		const FAnimMixerTestContextObserverDesc& InDesc);

protected:

	//~ Begin FUAFAnimNode interface
	virtual void PreUpdate(UE::UAF::FUAFAnimGraphUpdateContext& Context) override;
	//~ End FUAFAnimNode interface

private:

	const FAnimMixerTestContextObserverDesc& Desc;
};

} // namespace UE::MovieScene::Tests
