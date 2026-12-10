// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "StateTreeTest.h"
#include "StateTreeTestBase.h"
#include "AssetToolsModule.h"
#include "Blueprint/BlueprintExceptionInfo.h"
#include "HAL/UnrealMemory.h"
#include "IAssetTools.h"
#include "Misc/ScopeExit.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeFactory.h"
#include "StateTreeSchema.h"
#include "UObject/Package.h"
#include "UObject/PropertyAccessUtil.h"
#include "UObject/Script.h"

namespace UE::StateTree::Tests
{

namespace Private
{
	/**
	 * Calls IAssetTools::CreateAsset through ProcessEvent, so FactoryCreateNew runs inside a script frame the way
	 * Python's create_asset runs it, and returns the script errors raised during the call, one per line.
	 */
	FString CreateAssetAndCaptureErrors(UFactory* Factory, UObject*& OutAsset)
	{
		UObject* AssetTools = Cast<UObject>(&FAssetToolsModule::GetModule().Get());
		UFunction* Function = AssetTools->FindFunctionChecked(FName("CreateAsset"));
		uint8* Params = static_cast<uint8*>(FMemory::Malloc(FMath::Max<int32>(Function->ParmsSize, 1), Function->GetMinAlignment()));
		Function->InitializeStruct(Params);
		ON_SCOPE_EXIT
		{
			Function->DestroyStruct(Params);
			FMemory::Free(Params);
		};

		*CastFieldChecked<FStrProperty>(Function->FindPropertyByName(FName("AssetName")))->ContainerPtrToValuePtr<FString>(Params) = MakeUniqueObjectName(GetTransientPackage(), UStateTree::StaticClass()).ToString();
		*CastFieldChecked<FStrProperty>(Function->FindPropertyByName(FName("PackagePath")))->ContainerPtrToValuePtr<FString>(Params) = TEXT("/Engine/Transient");
		CastFieldChecked<FObjectPropertyBase>(Function->FindPropertyByName(FName("AssetClass")))->SetObjectPropertyValue_InContainer(Params, UStateTree::StaticClass());
		CastFieldChecked<FObjectPropertyBase>(Function->FindPropertyByName(FName("Factory")))->SetObjectPropertyValue_InContainer(Params, Factory);

		FString Errors;
		{
			FScopedClaimScriptException Claim;
			const FDelegateHandle Handle = FBlueprintCoreDelegates::OnScriptException.AddLambda(
				[&Errors](const UObject* ActiveObject, const FFrame& StackFrame, const FBlueprintExceptionInfo& Info)
				{
					if (!Errors.IsEmpty())
					{
						Errors += TEXT("\n");
					}
					Errors += Info.GetDescription().ToString();
				});
			AssetTools->ProcessEvent(Function, Params);
			FBlueprintCoreDelegates::OnScriptException.Remove(Handle);
		}

		OutAsset = CastFieldChecked<FObjectPropertyBase>(Function->GetReturnProperty())->GetObjectPropertyValue_InContainer(Params);
		return Errors;
	}
}

struct FStateTreeTest_FactorySchemaScriptAccess : FStateTreeTestBase
{
	virtual bool InstantTest() override
	{
		const FClassProperty* SchemaClassProperty = CastField<FClassProperty>(UStateTreeFactory::StaticClass()->FindPropertyByName(FName("StateTreeSchemaClass")));
		AITEST_NOT_NULL(TEXT("StateTreeSchemaClass should be a class property"), SchemaClassProperty);
		AITEST_TRUE(TEXT("StateTreeSchemaClass should only accept State Tree schemas"), SchemaClassProperty->MetaClass == UStateTreeSchema::StaticClass());
		// Same flags gate Python's set_editor_property applies by default.
		AITEST_TRUE(TEXT("StateTreeSchemaClass should be settable from script on a factory instance"),
			PropertyAccessUtil::CanSetPropertyValue(SchemaClassProperty, PropertyAccessUtil::EditorReadOnlyFlags, /*bOwnerIsTemplate*/false) == EPropertyAccessResultFlags::Success);
		// A schema on the class default object would be copied into every new factory and skip the editor's schema picker.
		AITEST_TRUE(TEXT("StateTreeSchemaClass should not be settable on the factory's class default object"),
			EnumHasAnyFlags(PropertyAccessUtil::CanSetPropertyValue(SchemaClassProperty, PropertyAccessUtil::EditorReadOnlyFlags, /*bOwnerIsTemplate*/true), EPropertyAccessResultFlags::CannotEditTemplate));

		UStateTreeFactory* Factory = NewObject<UStateTreeFactory>(GetTransientPackage());
		SchemaClassProperty->SetObjectPropertyValue_InContainer(Factory, UStateTreeTestSchema::StaticClass());
		UStateTree* Created = Cast<UStateTree>(Factory->FactoryCreateNew(UStateTree::StaticClass(), GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UStateTree::StaticClass()), RF_Transient, nullptr, GWarn));
		AITEST_NOT_NULL(TEXT("The factory should create a State Tree once the schema is set through the property"), Created);
		const UStateTreeEditorData* EditorData = Cast<UStateTreeEditorData>(Created->EditorData);
		AITEST_NOT_NULL(TEXT("The created State Tree should have editor data"), EditorData);
		AITEST_TRUE(TEXT("The created State Tree should use the chosen schema"), EditorData->Schema && EditorData->Schema->GetClass() == UStateTreeTestSchema::StaticClass());

		UObject* Asset = nullptr;
		UStateTreeFactory* UnsetFactory = NewObject<UStateTreeFactory>(GetTransientPackage());
		FString Errors = Private::CreateAssetAndCaptureErrors(UnsetFactory, Asset);
		AITEST_NULL(TEXT("A factory without a schema should create nothing"), Asset);
		AITEST_TRUE(FString::Printf(TEXT("A factory without a schema should raise a script error (got '%s')"), *Errors), Errors.Contains(TEXT("StateTreeSchemaClass")));

		UStateTreeFactory* AbstractFactory = NewObject<UStateTreeFactory>(GetTransientPackage());
		AbstractFactory->SetSchemaClass(UStateTreeSchema::StaticClass());
		Errors = Private::CreateAssetAndCaptureErrors(AbstractFactory, Asset);
		AITEST_NULL(TEXT("An abstract schema should create nothing"), Asset);
		AITEST_TRUE(FString::Printf(TEXT("An abstract schema should raise a script error (got '%s')"), *Errors), Errors.Contains(TEXT("abstract, deprecated or replaced")));

		// No schema in the engine is deprecated, so flag a test schema for the duration of the call.
		UClass* DeprecatedSchemaClass = UStateTreeTestSchema2::StaticClass();
		const bool bWasDeprecated = DeprecatedSchemaClass->HasAnyClassFlags(CLASS_Deprecated);
		DeprecatedSchemaClass->ClassFlags |= CLASS_Deprecated;
		ON_SCOPE_EXIT
		{
			if (!bWasDeprecated)
			{
				DeprecatedSchemaClass->ClassFlags &= ~CLASS_Deprecated;
			}
		};
		UStateTreeFactory* DeprecatedFactory = NewObject<UStateTreeFactory>(GetTransientPackage());
		DeprecatedFactory->SetSchemaClass(DeprecatedSchemaClass);
		Errors = Private::CreateAssetAndCaptureErrors(DeprecatedFactory, Asset);
		AITEST_NULL(TEXT("A deprecated schema should create nothing"), Asset);
		AITEST_TRUE(FString::Printf(TEXT("A deprecated schema should raise a script error (got '%s')"), *Errors), Errors.Contains(TEXT("abstract, deprecated or replaced")));

		return true;
	}
};
IMPLEMENT_STATE_TREE_INSTANT_TEST(FStateTreeTest_FactorySchemaScriptAccess, "System.StateTree.FactorySchemaScriptAccess");

} // namespace UE::StateTree::Tests

#endif // WITH_EDITOR
