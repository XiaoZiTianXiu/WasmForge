// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StateTree.h"
#include "Graph/AnimNextAnimationGraph.h"

#include "AnimNextStateTree.generated.h"

namespace UE::UAF::UncookedOnly
{
struct FUtils;
}

struct UAFSTATETREE_API FAnimNextStateTreeCustomVersion
{
	enum Type
	{
		// Before any version changes were made in the plugin
		BeforeCustomVersionWasAdded = 0,
		// Added unique name to inner state tree
		InnerStateTreeUniqueName,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	/** The GUID for this custom version number */
	const static FGuid GUID;

private:
	FAnimNextStateTreeCustomVersion() = default;
};

UCLASS(BlueprintType)
class UAFSTATETREE_API UAnimNextStateTree : public UUAFAnimGraph
{
	GENERATED_BODY()

public:
	friend class UAnimNextStateTree_EditorData;
	friend class UAnimNextStateTreeTreeEditorData;
	friend class UAnimNextStateTreeFactory;

	UPROPERTY()
	TObjectPtr<UStateTree> StateTree;

public:

	//~ Begin UObject Interface
	virtual void PostLoad() override;
	//~ End UObject Interface
};