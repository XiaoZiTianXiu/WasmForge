// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ComponentTypeRegistry.h"
#include "SComponentClassCombo.h"
#include "Tests/PCGTestsCommon.h"
#include "PCGComponent.h"

#if WITH_AUTOMATION_TESTS

IMPLEMENT_CUSTOM_SIMPLE_AUTOMATION_TEST(PCGComponentFoundInRegistry, FPCGTestBaseClass, "Plugins.PCG.Display.PCGComponentFoundInRegistry", PCGTestsCommon::TestFlags)

bool PCGComponentFoundInRegistry::RunTest(const FString& Parameters)
{
	//Add component button gets list from ComponentList
	FComponentTypeRegistry& Registry = FComponentTypeRegistry::Get();

	TArray<FComponentClassComboEntryPtr>* ComponentClassList = nullptr;

	Registry.SubscribeToComponentList(ComponentClassList);

	if (ComponentClassList != nullptr) {

		const bool bFoundPCGComponent = ComponentClassList->ContainsByPredicate([](const FComponentClassComboEntryPtr& Entry) -> bool {
			
			return Entry->GetComponentClass() == UPCGComponent::StaticClass();
			
			});

		TestTrue(TEXT("UPCGComponent not found in component list"), bFoundPCGComponent);
	}

	return true;
}
#endif
