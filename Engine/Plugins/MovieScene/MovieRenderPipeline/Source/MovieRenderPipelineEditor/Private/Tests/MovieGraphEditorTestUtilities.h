// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Graph/MovieGraphNode.h"

#include "MovieGraphEditorTestUtilities.generated.h"

class FAutomationTestBase;
class UMovieGraphConfig;
class UMovieGraphNode;

/**
 * A dummy render layer only node. Currently MRG does not ship with any nodes which are restricted to just render layer branches, so this node
 * exists solely to test functionality of restricting nodes to just render layer branches (EMovieGraphBranchRestriction::RenderLayer). Can be removed
 * once a shipped node with this restriction exists.
 */
UCLASS(Hidden, HideDropdown, Deprecated)
class UDEPRECATED_DummyRenderLayerOnlyNode : public UMovieGraphSettingNode
{
	GENERATED_BODY()

public:
	UDEPRECATED_DummyRenderLayerOnlyNode() = default;

	//~ Begin UMovieGraphNode interface
#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override
	{
		static const FText DummyTitle = FText::FromString(TEXT("Dummy Render Layer Only Node"));
		return DummyTitle;
	}

	virtual FText GetMenuCategory() const override
	{
		static const FText DummyCategory = FText::FromString(TEXT("Dummy Nodes"));
		return DummyCategory;
	}
#endif

	virtual EMovieGraphBranchRestriction GetBranchRestriction() const override
	{
		return EMovieGraphBranchRestriction::RenderLayer;
	}
	//~ UMovieGraphNode interface
};

/** Test-only node whose dynamic property schema can be changed at runtime. */
UCLASS(Hidden, HideDropdown, Deprecated)
class UDEPRECATED_DummyDynamicPropertiesNode : public UMovieGraphSettingNode
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override
	{
		return FText::FromString(TEXT("Dummy Dynamic Properties Node"));
	}

	virtual FText GetMenuCategory() const override
	{
		return FText::FromString(TEXT("Dummy Nodes"));
	}
#endif

	void SetDynamicPropertyDescriptions(TArray<FPropertyBagPropertyDesc> InDescriptions)
	{
		DynamicPropertyDescriptions = MoveTemp(InDescriptions);
	}

	virtual TArray<FPropertyBagPropertyDesc> GetDynamicPropertyDescriptions() const override
	{
		return DynamicPropertyDescriptions;
	}

private:
	TArray<FPropertyBagPropertyDesc> DynamicPropertyDescriptions;
};

namespace UE::MovieGraph::Private::Tests
{
	UMovieGraphConfig* CreateNewMovieGraphConfig(const FName InName = "GraphTestConfig");
	UMovieGraphConfig* CreateDefaultMovieGraphConfig();
	void OpenGraphConfigInEditor(UMovieGraphConfig* InGraphConfig);
	TArray<UClass*> GetAllDerivedClasses(UClass* BaseClass, bool bRecursive);
	TArray<UClass*> GetNativeClasses(UClass* BaseClass, bool bRecursive);
	TArray<UClass*> GetBlueprintClasses(UClass* BaseClass, bool bRecursive);
	void SuppressLogWarnings(FAutomationTestBase* InTestBase);
	void SuppressLogErrors(FAutomationTestBase* InTestBase);
	void SetupTest(
		FAutomationTestBase* InTestBase, const bool bSuppressLogWarnings = true, const bool bSuppressLogErrors = true);
}
