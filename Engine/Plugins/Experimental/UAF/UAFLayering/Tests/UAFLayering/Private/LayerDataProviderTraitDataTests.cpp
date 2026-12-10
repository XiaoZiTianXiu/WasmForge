// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"
#include "UAFAssetInstance.h"
#include "UAFTestVars.h"

#include "Traits/LayerDataProviderTraitData.h"

namespace UE::UAF::Tests
{
	struct FUAFBindingTestFixture
	{
		static void InitFromStruct(FUAFAssetInstance& InInstance, const UScriptStruct* InStruct)
		{
			InInstance.Variables.AddVariablesContainer(InStruct, InInstance, nullptr);
		}
	};
}

namespace UE::UAF::Tests::LayeringHelpers
{
	void CreateAssetInstanceAndVariableReference(FUAFAssetInstance& OutAssetInstance, FAnimNextVariableReference& OutVariableReference, FName InPropertyName)
	{
		UE::UAF::Tests::FUAFBindingTestFixture::InitFromStruct(OutAssetInstance, FUAFTestVars::StaticStruct());
		const FProperty* Property = FUAFTestVars::StaticStruct()->FindPropertyByName(InPropertyName);
		check(Property);
		OutVariableReference = FAnimNextVariableReference::FromProperty(Property, FUAFTestVars::StaticStruct());
	}
	
	FUAFPropertyBinding MakeVariableBinding(const FAnimNextVariableReference& InVariableReference)
	{
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = InVariableReference;
		return MoveTemp(Binding);
	}
}

namespace UE::UAF::Tests
{
	TEST_CASE("FUAFLayerProperties::LayerEnabled.SetConstantValue", "[UAF][UAFLayering][unit][MustPass]")
	{
		FUAFLayerProperties LayerProperties;
		LayerProperties.LayerEnabled.SetConstantValue(true);

		REQUIRE(LayerProperties.LayerEnabled.GetValue(nullptr) == true);
		
		LayerProperties.LayerEnabled.SetConstantValue(false);
		
		REQUIRE(LayerProperties.LayerEnabled.GetValue(nullptr) == false);
	}

	TEST_CASE("FUAFLayerProperties::DesiredLayerWeight.SetConstantValue", "[UAF][UAFLayering][unit][MustPass]")
	{
		FUAFLayerProperties LayerProperties;
		LayerProperties.DesiredLayerWeight.SetConstantValue(0.75f);

		REQUIRE(LayerProperties.DesiredLayerWeight.GetValue(nullptr) == 0.75f);
	}

	TEST_CASE("FUAFLayerProperties::BlendInTime.SetConstantValue", "[UAF][UAFLayering][unit][MustPass]")
	{
		FUAFLayerProperties LayerProperties;
		LayerProperties.BlendInTime.SetConstantValue(0.3f);
		
		REQUIRE(LayerProperties.BlendInTime.GetValue(nullptr) == 0.3f);
	}
	
	TEST_CASE("FUAFLayerProperties::BlendOutTime.SetConstantValue", "[UAF][UAFLayering][unit][MustPass]")
	{
		FUAFLayerProperties LayerProperties;
		LayerProperties.BlendOutTime.SetConstantValue(0.3f);
		
		REQUIRE(LayerProperties.BlendOutTime.GetValue(nullptr) == 0.3f);
	}
	
	TEST_CASE("FUAFLayerProperties::LayerEnabled.VariableBinding", "[UAF][UAFLayering][unit][MustPass]")
	{
		FUAFAssetInstance AssetInstance;
		FAnimNextVariableReference Reference;
		LayeringHelpers::CreateAssetInstanceAndVariableReference(AssetInstance, Reference, "bBool");
		
		REQUIRE(AssetInstance.SetVariable(Reference, true) == EPropertyBagResult::Success);

		FUAFLayerProperties LayerProperties;
		LayerProperties.LayerEnabled.SetBinding(LayeringHelpers::MakeVariableBinding(Reference));

		REQUIRE(LayerProperties.LayerEnabled.GetValue(&AssetInstance) == true);
	}
	
	TEST_CASE("FUAFLayerProperties::LayerEnabled.VariableBindingUpdate", "[UAF][UAFLayering][unit][MustPass]")
	{
		FUAFAssetInstance AssetInstance;
		FAnimNextVariableReference Reference;
		LayeringHelpers::CreateAssetInstanceAndVariableReference(AssetInstance, Reference, "bBool");
		
		REQUIRE(AssetInstance.SetVariable(Reference, true) == EPropertyBagResult::Success);

		FUAFLayerProperties LayerProperties;
		LayerProperties.LayerEnabled.SetBinding(LayeringHelpers::MakeVariableBinding(Reference));

		REQUIRE(LayerProperties.LayerEnabled.GetValue(&AssetInstance) == true);

		REQUIRE(AssetInstance.SetVariable(Reference, false) == EPropertyBagResult::Success);
		REQUIRE(LayerProperties.LayerEnabled.GetValue(&AssetInstance) == false);
	}
	
	TEST_CASE("FUAFLayerProperties::DesiredLayerWeight.VariableBinding", "[UAF][UAFLayering][unit][MustPass]")
	{
		FUAFAssetInstance AssetInstance;
		FAnimNextVariableReference Reference;
		LayeringHelpers::CreateAssetInstanceAndVariableReference(AssetInstance, Reference, "FloatVal");
		
		REQUIRE(AssetInstance.SetVariable(Reference, 0.5f) == EPropertyBagResult::Success);

		FUAFLayerProperties LayerProperties;
		LayerProperties.DesiredLayerWeight.SetBinding(LayeringHelpers::MakeVariableBinding(Reference));

		REQUIRE(LayerProperties.DesiredLayerWeight.GetValue(&AssetInstance) == 0.5f);
	}

	TEST_CASE("FUAFLayerProperties::BlendTimes.VariableBinding", "[UAF][UAFLayering][unit][MustPass]")
	{
		FUAFAssetInstance AssetInstance;
		FAnimNextVariableReference Reference;
		LayeringHelpers::CreateAssetInstanceAndVariableReference(AssetInstance, Reference, "FloatVal");
		
		REQUIRE(AssetInstance.SetVariable(Reference, 0.25f) == EPropertyBagResult::Success);

		FUAFLayerProperties LayerProperties;
		LayerProperties.BlendInTime.SetBinding(LayeringHelpers::MakeVariableBinding(Reference));
		REQUIRE(LayerProperties.BlendInTime.GetValue(&AssetInstance) == 0.25f);

		LayerProperties.BlendOutTime.SetBinding(LayeringHelpers::MakeVariableBinding(Reference));
		REQUIRE(LayerProperties.BlendOutTime.GetValue(&AssetInstance) == 0.25f);
	}
}
