// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ToolsetJsonTest.h"

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Misc/AutomationTest.h"

#include "Dom/JsonValue.h"
#include "ToolsetRegistry/JsonConversion.h"
#include "ToolsetRegistry/JsonSchema.h"
#include "ToolsetRegistry/ToolCallExceptionHandler.h"
#include "ToolsetRegistry/ToolsetJson.h"
#include "AsyncFunctionResult/AsyncFunctionResultString.h"
#include "Tests/ToolCallAsyncResultTest.h"
#include "Tests/ToolCallTestHelpers.h"

#if WITH_EDITOR

namespace
{
void RecordChangeEvent(TArray<FRecordedChangeEvent>& RecordedNotifications, const FPropertyChangedChainEvent& Event)
{
	FRecordedChangeEvent& Rec = RecordedNotifications.Emplace_GetRef();
	Rec.ChangeType = Event.ChangeType;

	if (const TDoubleLinkedList<FProperty*>::TDoubleLinkedListNode* ActiveNode =
		Event.PropertyChain.GetActiveNode())
	{
		if (FProperty* Prop = ActiveNode->GetValue())
		{
			Rec.ActivePropertyName = Prop->GetName();
		}
	}
	if (const TDoubleLinkedList<FProperty*>::TDoubleLinkedListNode* MemberNode =
		Event.PropertyChain.GetActiveMemberNode())
	{
		if (FProperty* Prop = MemberNode->GetValue())
		{
			Rec.MemberPropertyName = Prop->GetName();
		}
	}

	// Collect element index for each property node in the chain.
	for (const TDoubleLinkedList<FProperty*>::TDoubleLinkedListNode* Node =
		Event.PropertyChain.GetHead(); Node != nullptr; Node = Node->GetNextNode())
	{
		if (FProperty* Prop = Node->GetValue())
		{
			const int32 Idx = Event.GetArrayIndex(Prop->GetName());
			if (Idx != INDEX_NONE)
			{
				Rec.ElementIndices.Add(Prop->GetName(), Idx);
			}
		}
	}
}
}

void UToolsetContainerTestObject::PostEditChangeChainProperty(FPropertyChangedChainEvent& Event)
{
	Super::PostEditChangeChainProperty(Event);
	RecordChangeEvent(RecordedNotifications, Event);
}

void UToolsetInstancedTestObject::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);
	RecordedPreChanges.Add(GetNameSafe(PropertyAboutToChange));
}

void UToolsetInstancedTestObject::PostEditChangeChainProperty(FPropertyChangedChainEvent& Event)
{
	Super::PostEditChangeChainProperty(Event);
	RecordChangeEvent(RecordedNotifications, Event);
}

void UToolsetInstancedOwnerTestObject::PreEditChange(FProperty* PropertyAboutToChange)
{
	Super::PreEditChange(PropertyAboutToChange);
	RecordedPreChanges.Add(GetNameSafe(PropertyAboutToChange));
}

void UToolsetInstancedOwnerTestObject::PostEditChangeChainProperty(FPropertyChangedChainEvent& Event)
{
	Super::PostEditChangeChainProperty(Event);
	RecordChangeEvent(RecordedNotifications, Event);
}

#if WITH_DEV_AUTOMATION_TESTS

BEGIN_DEFINE_SPEC(FToolsetJsonSpec, "AIAssistant.ToolsetRegistry.ToolsetJsonSpec",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FToolsetJsonSpec)

void FToolsetJsonSpec::Define()
{
	using namespace UE::ToolsetRegistry::Internal;
	using namespace UE::ToolsetRegistry::Internal::ToolsetJson;
	using UE::ToolsetRegistry::TestHelpers::TestHasObjectField;

	It("Filters user visible properties schema", [this]()
	{
		TSharedPtr<FJsonObject> ClassSchema = StructToJsonSchema(
			UToolsetJsonTestObject::StaticClass(), true);
		if (!TestTrue("TestData", ClassSchema.IsValid())) return;
		const TSharedPtr<FJsonObject>* Properties = nullptr;
		if (!(TestTrue("Properties", ClassSchema->TryGetObjectField(TEXT("properties"), Properties)) &&
			Properties))
		{
			return;
		}
		TestTrue("Visible", Properties->Get()->HasField(TEXT("visibleProperty")));
		TestFalse("Hidden", Properties->Get()->HasField(TEXT("hiddenProperty")));
	});

	It("Filters user visible properties data", [this]()
	{
		TSharedPtr<FJsonObject> TestData = StructToJsonData(
			UToolsetJsonTestObject::StaticClass(), NewObject<UToolsetJsonTestObject>(), true);
		if (!TestTrue("TestData", TestData.IsValid())) return;
		TestTrue("Visible", TestData->HasField(TEXT("visibleProperty")));
		TestFalse("Hidden", TestData->HasField(TEXT("hiddenProperty")));
	});

	It(TEXT("Converts ToolCallAsyncResult return value to JSON schema"), [this]()
	{
		UFunction* Function = UToolCallAsyncResultReturnPropertyTest::FindTestFunction();
		if (!TestTrue(TEXT("Has test function"), Function != nullptr)) return;

		const TSharedPtr<FJsonObject> Schema = StructToJsonSchema(Function);
		const TSharedPtr<FJsonObject> ReturnValueSchema =
			TestHasObjectField(
				*this, Schema, TEXT("Function schema"),
				TArray<FString>{ TEXT("outputSchema"), TEXT("properties"), TEXT("returnValue") });
		if (!ReturnValueSchema) return;

		TestEqual(
			TEXT("Matches expected schema"),
			JsonToString(ReturnValueSchema.ToSharedRef()),
			JsonToString(PropertyToJsonSchema(Function->GetReturnProperty()).ToSharedRef()));
	});

	It(TEXT("Converts ToolCallAsyncResult to JSON"), [this]()
	{
		TObjectPtr<UAsyncFunctionResultString> ToolCallAsyncResult =
			NewObject<UAsyncFunctionResultString>();
		ToolCallAsyncResult->SetValue(TEXT("hello world"));

		FToolsetJsonTest TestIn;
		TestIn.TestToolCallAsyncResult = ToolCallAsyncResult;
		UStruct* Struct = FToolsetJsonTest::StaticStruct();
		FProperty* Property = Struct->FindPropertyByName(TEXT("TestToolCallAsyncResult"));
		if (!TestTrue(TEXT("Has property"), Property != nullptr)) return;

		TSharedPtr<FJsonValue> JsonValue = PropertyToJsonData(
			Property, &TestIn.TestToolCallAsyncResult);
		if (!TestTrue(TEXT("Converted return value to JSON"), JsonValue.IsValid())) return;

		TestEqual(
			TEXT("Matches value JSON"),
			JsonToString(JsonValue.ToSharedRef()),
			ToolCallAsyncResult->GetValueAsJsonString());
	});

	It(TEXT("Converts transient struct members to JSON at any depth, as the schema declares them"), [this]()
	{
		const TSharedPtr<FJsonObject> Schema = StructToJsonSchema(FToolsetTransientStruct::StaticStruct());
		const TSharedPtr<FJsonObject>* SchemaProperties = nullptr;
		if (!(TestTrue(TEXT("Schema has properties"),
			Schema.IsValid() && Schema->TryGetObjectField(TEXT("properties"), SchemaProperties)) && SchemaProperties))
		{
			return;
		}
		TestTrue(TEXT("Schema declares transientValue"), (*SchemaProperties)->HasField(TEXT("transientValue")));

		FToolsetTransientStruct TestIn;
		TestIn.Value = 1;
		TestIn.TransientValue = 2;
		TestIn.Inner.TransientValue = 3;
		// Heap-allocated because an FField gets its class from its operator new.
		const TUniquePtr<FStructProperty> Property = MakeUnique<FStructProperty>(FFieldVariant(), NAME_None);
		Property->Struct = FToolsetTransientStruct::StaticStruct();
		Property->SetElementSize(FToolsetTransientStruct::StaticStruct()->GetStructureSize());

		const TSharedPtr<FJsonValue> JsonValue = PropertyToJsonData(Property.Get(), &TestIn);
		const TSharedPtr<FJsonObject>* Json = nullptr;
		if (!(TestTrue(TEXT("Converted to a JSON object"), JsonValue.IsValid() && JsonValue->TryGetObject(Json)) && Json))
		{
			return;
		}
		int32 Number = 0;
		TestTrue(TEXT("Has value"), (*Json)->TryGetNumberField(TEXT("value"), Number));
		TestEqual(TEXT("value"), Number, 1);
		Number = 0;
		TestTrue(TEXT("Has transientValue"), (*Json)->TryGetNumberField(TEXT("transientValue"), Number));
		TestEqual(TEXT("transientValue"), Number, 2);
		const TSharedPtr<FJsonObject>* Inner = nullptr;
		if (TestTrue(TEXT("Has inner"), (*Json)->TryGetObjectField(TEXT("inner"), Inner)) && Inner)
		{
			Number = 0;
			TestTrue(TEXT("Has inner.transientValue"), (*Inner)->TryGetNumberField(TEXT("transientValue"), Number));
			TestEqual(TEXT("inner.transientValue"), Number, 3);
		}
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS

bool UToolsetEditCondTestObject::CanEditChange(const FProperty* InProperty) const
{
	if (InProperty && InProperty->GetFName() == GET_MEMBER_NAME_CHECKED(UToolsetEditCondTestObject, GatedByCanEditChange))
	{
		return bGateEnabled;
	}
	return Super::CanEditChange(InProperty);
}

#endif // WITH_EDITOR
