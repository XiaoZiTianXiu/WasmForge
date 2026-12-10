// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Algo/Count.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFScopedTypeId.h"

#include "UAFModifierTreeNodeTestTypes.generated.h"

// Descs for the Modifier Tree node and Modifier Input node tests.
//
// A tree asset, a modifier and a Modifier Tree node hold the descs that they wrap in a TInstancedStruct.
// So each test desc needs a real UScriptStruct.
// UHT reads only header files, so these types cannot be in the .cpp file.
// UAFModifierTreeNodeTests.cpp holds the node types that these descs build.

namespace UE::UAF::ModifierTreeTests
{
	// What a test node saw in one PreUpdate.
	struct FNodeObservation
	{
		int32 Tag = 0;
		const FUAFAnimNode* Node = nullptr;
		float TotalWeight = 0.0f;
		float PlayRate = 1.0f;
		FUAFAssetInstance* VariablesOwner = nullptr;

		// The target phase that a sync leader above the node set.
		// See FUAFAnimGraphUpdateContext::SetTargetPhase.
		TOptional<float> TargetPhase;

		// The tag of the nearest FTestScopedData, or INDEX_NONE without one.
		int32 ScopedTag = INDEX_NONE;

		// The number of inputs that the nearest FUAFHostInputScope publishes, or INDEX_NONE without a scope.
		// A barrier publishes 0 inputs.
		int32 NumHostInputs = INDEX_NONE;
	};

	// The shared log that every test node writes to.
	struct FObservationLog
	{
		TArray<FNodeObservation> Updates;
		TArray<int32> ConstructedTags;
		TArray<int32> DestroyedTags;

		// The variables owner that a leaf or a modifier saw in its constructor, by tag.
		// A node that is built again overwrites its entry.
		TMap<int32, FUAFAssetInstance*> ConstructionVariablesOwners;

		// The variables owner that a modifier saw in its last PostUpdate, by tag.
		// It shows the variables owner that the input of the modifier restored.
		TMap<int32, FUAFAssetInstance*> PostUpdateVariablesOwners;

		void ResetUpdates()
		{
			Updates.Reset();
		}

		[[nodiscard]] int32 CountConstructed(int32 Tag) const
		{
			return Algo::Count(ConstructedTags, Tag);
		}

		[[nodiscard]] int32 CountDestroyed(int32 Tag) const
		{
			return Algo::Count(DestroyedTags, Tag);
		}

		[[nodiscard]] int32 CountUpdates(int32 Tag) const
		{
			int32 Count = 0;
			for (const FNodeObservation& Update : Updates)
			{
				Count += Update.Tag == Tag ? 1 : 0;
			}
			return Count;
		}

		// Returns the last update with the tag.
		// When Node is set, the update must also come from that node.
		[[nodiscard]] const FNodeObservation* FindUpdate(int32 Tag, const FUAFAnimNode* Node = nullptr) const
		{
			for (int32 UpdateIndex = Updates.Num() - 1; UpdateIndex >= 0; --UpdateIndex)
			{
				const FNodeObservation& Update = Updates[UpdateIndex];
				if (Update.Tag == Tag && (Node == nullptr || Update.Node == Node))
				{
					return &Update;
				}
			}
			return nullptr;
		}
	};

	// Scoped data that a test modifier can push for its subtree.
	struct FTestScopedData
	{
		static constexpr FUAFScopedTypeId TypeId = FUAFScopedTypeId::MakeFromString(TEXT("UE::UAF::ModifierTreeTests::FTestScopedData"));

		int32 Tag = 0;
	};
}

// A leaf that outputs a pose with known float values and records its updates.
USTRUCT(meta = (Hidden))
struct FUAFModifierTreeTestLeafDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Tag = 0;

	// The value the pose carries in the Value attribute.
	UPROPERTY()
	float Value = 0.0f;

	// The value the pose carries in the Alpha attribute.
	// A negative value writes nothing.
	UPROPERTY()
	float Alpha = -1.0f;

	// Not owned.
	// The log must outlive every node built from this desc.
	UE::UAF::ModifierTreeTests::FObservationLog* Log = nullptr;

	// FUAFAnimNodeDesc impl
	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

// A modifier that writes a float value into its input pose.
// It can push a play rate, scoped data and a target phase for its input.
USTRUCT(meta = (Hidden))
struct FUAFModifierTreeTestModifierDesc : public UE::UAF::FUAFModifierAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Tag = 0;

	// The value the modifier writes in the Value attribute.
	UPROPERTY()
	float Value = 1.0f;

	// The value the modifier writes in the Alpha attribute.
	// A negative value writes nothing.
	UPROPERTY()
	float Alpha = -1.0f;

	// Pushed as the play rate for the input when it differs from 1.
	UPROPERTY()
	float PlayRateToPush = 1.0f;

	// Pushed as FTestScopedData for the input unless INDEX_NONE.
	UPROPERTY()
	int32 ScopedTagToPush = INDEX_NONE;

	// Set as the target phase for the input, as a sync leader does.
	// A negative value sets nothing.
	UPROPERTY()
	float TargetPhaseToSet = -1.0f;

	// Not owned.
	// The log must outlive every node built from this desc.
	UE::UAF::ModifierTreeTests::FObservationLog* Log = nullptr;

	// FUAFAnimNodeDesc impl
	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};

// A blend of several inputs with fixed weights.
// Its evaluation keeps only the pose of the input at KeepInputIndex.
// A modifier tree holds only modifiers, so the tests use the blend only outside a modifier tree.
USTRUCT(meta = (Hidden))
struct FUAFModifierTreeTestBlendDesc : public UE::UAF::FUAFAnimNodeDesc
{
	GENERATED_BODY()

	UPROPERTY()
	int32 Tag = 0;

	UPROPERTY()
	TArray<TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>> Inputs;

	// The weight of each input.
	// A missing entry is 1.
	UPROPERTY()
	TArray<float> Weights;

	UPROPERTY()
	int32 KeepInputIndex = 0;

	// Not owned.
	// The log must outlive every node built from this desc.
	UE::UAF::ModifierTreeTests::FObservationLog* Log = nullptr;

	// FUAFAnimNodeDesc impl
	virtual UE::UAF::FUAFAnimNodePtr CreateInstance(UE::UAF::FUAFAnimGraphUpdateContext& Context) const override;
};
