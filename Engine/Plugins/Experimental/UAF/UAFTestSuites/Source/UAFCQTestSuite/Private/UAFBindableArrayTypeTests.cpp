// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFBindableArrayTypeTests.h"

#include "CQTest.h"

#include "Animation/TrajectoryTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFBindableValueCustomization.h"
#include "GameFramework/Actor.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "UObject/Package.h"

// End-to-end validation of meta-tag-driven element-type restriction for arrays of bindables.
//
// Array elements are default-constructed, so (unlike single properties set in a node constructor)
// their StructClass/ObjectClass start null. The meta tags BindableStructType / BindableObjectType on
// the TArray property carry the allowed type; FBindableValueCustomization::CustomizeHeader stamps it
// onto each element. These tests drive the real customization through IPropertyRowGenerator -- the
// same property node tree the details panel builds -- and assert the stamped result on each element.
TEST_CLASS(FBindableArrayTypeTests, "Animation.UAF.Editor.BindableArrayType")
{
	// Recursively finds the first property handle in the detail tree whose property name matches.
	TSharedPtr<IPropertyHandle> FindHandle(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, const FName Name)
	{
		for (const TSharedRef<IDetailTreeNode>& Node : Nodes)
		{
			const TSharedPtr<IPropertyHandle> Handle = Node->CreatePropertyHandle();
			if (Handle.IsValid() && Handle->GetProperty() != nullptr && Handle->GetProperty()->GetFName() == Name)
			{
				return Handle;
			}

			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children);
			if (Children.Num() > 0)
			{
				if (const TSharedPtr<IPropertyHandle> Found = FindHandle(Children, Name))
				{
					return Found;
				}
			}
		}
		return nullptr;
	}

	// Reads StructClass off the first raw-data element of an FBindableStruct (array element or single).
	UScriptStruct* GetElementStructClass(const TSharedPtr<IPropertyHandle>& Handle)
	{
		UScriptStruct* Result = nullptr;
		Handle->EnumerateConstRawData([&Result](const void* RawData, const int32, const int32) -> bool
		{
			if (RawData != nullptr)
			{
				Result = static_cast<const FBindableStruct*>(RawData)->GetStructClass();
				return false;
			}
			return true;
		});
		return Result;
	}

	// Reads ObjectClass off the first raw-data element of an FBindableObject (array element or single).
	UClass* GetElementObjectClass(const TSharedPtr<IPropertyHandle>& Handle)
	{
		UClass* Result = nullptr;
		Handle->EnumerateConstRawData([&Result](const void* RawData, const int32, const int32) -> bool
		{
			if (RawData != nullptr)
			{
				Result = static_cast<const FBindableObject*>(RawData)->GetObjectClass();
				return false;
			}
			return true;
		});
		return Result;
	}

	// Builds a row generator over Object and returns the (newly generated) root tree nodes. Re-callable
	// after mutating the object to force the customization to run again.
	const TArray<TSharedRef<IDetailTreeNode>>& RegenerateRows(UObject* Object)
	{
		TArray<UObject*> Objects;
		Objects.Add(Object);
		RowGenerator->SetObjects(Objects);
		return RowGenerator->GetRootTreeNodes();
	}

	// Adds Count elements to the named array property. Returns false if the property or its array
	// interface could not be found (ASSERT_THAT cannot be used here -- it early-returns void).
	bool AddArrayElements(UObject* Object, const FName ArrayPropertyName, const int32 Count)
	{
		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RegenerateRows(Object);
		const TSharedPtr<IPropertyHandle> ArrayHandle = FindHandle(Roots, ArrayPropertyName);
		if (!ArrayHandle.IsValid())
		{
			return false;
		}

		const TSharedPtr<IPropertyHandleArray> AsArray = ArrayHandle->AsArray();
		if (!AsArray.IsValid())
		{
			return false;
		}
		for (int32 Index = 0; Index < Count; ++Index)
		{
			AsArray->AddItem();
		}
		return true;
	}

	// Creates a transient fixture object rooted for the test duration (cleared in AFTER_EACH).
	template<typename ObjectType>
	ObjectType* MakeFixture()
	{
		ObjectType* Object = NewObject<ObjectType>(GetTransientPackage());
		Object->AddToRoot();
		RootedFixture = Object;
		return Object;
	}

	TObjectPtr<UObject> RootedFixture;
	TSharedPtr<IPropertyRowGenerator> RowGenerator;

	BEFORE_EACH()
	{
		FPropertyEditorModule& PropertyEditorModule =
			FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		FPropertyRowGeneratorArgs Args;
		RowGenerator = PropertyEditorModule.CreatePropertyRowGenerator(Args);
	}

	AFTER_EACH()
	{
		RowGenerator.Reset();
		if (RootedFixture != nullptr)
		{
			RootedFixture->RemoveFromRoot();
			RootedFixture = nullptr;
		}
	}

	// A tagged FBindableStruct array element is stamped with the meta-tag struct class on each element.
	TEST_METHOD(TaggedStructArray_StampsStructClassOnElement)
	{
		UUAFBindableArrayCleanTestObject* Object = MakeFixture<UUAFBindableArrayCleanTestObject>();
		const FName ArrayName = GET_MEMBER_NAME_CHECKED(UUAFBindableArrayCleanTestObject, TaggedStructs);
		ASSERT_THAT(IsTrue(AddArrayElements(Object, ArrayName, 2)));

		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RegenerateRows(Object);
		const TSharedPtr<IPropertyHandle> ArrayHandle = FindHandle(Roots, ArrayName);
		ASSERT_THAT(IsNotNull(ArrayHandle.Get()));

		uint32 NumChildren = 0;
		ArrayHandle->GetNumChildren(NumChildren);
		ASSERT_THAT(AreEqual(2u, NumChildren));

		UScriptStruct* const Expected = FTransformTrajectory::StaticStruct();
		ASSERT_THAT(IsNotNull(Expected));

		for (uint32 Index = 0; Index < NumChildren; ++Index)
		{
			const TSharedPtr<IPropertyHandle> Element = ArrayHandle->GetChildHandle(Index);
			ASSERT_THAT(IsNotNull(Element.Get()));
			ASSERT_THAT(IsTrue(GetElementStructClass(Element) == Expected));
		}
	}

	// A tagged FBindableObject array element is stamped with the meta-tag object class.
	TEST_METHOD(TaggedObjectArray_StampsObjectClassOnElement)
	{
		UUAFBindableArrayCleanTestObject* Object = MakeFixture<UUAFBindableArrayCleanTestObject>();
		const FName ArrayName = GET_MEMBER_NAME_CHECKED(UUAFBindableArrayCleanTestObject, TaggedObjects);
		ASSERT_THAT(IsTrue(AddArrayElements(Object, ArrayName, 2)));

		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RegenerateRows(Object);
		const TSharedPtr<IPropertyHandle> ArrayHandle = FindHandle(Roots, ArrayName);
		ASSERT_THAT(IsNotNull(ArrayHandle.Get()));

		uint32 NumChildren = 0;
		ArrayHandle->GetNumChildren(NumChildren);
		ASSERT_THAT(AreEqual(2u, NumChildren));

		for (uint32 Index = 0; Index < NumChildren; ++Index)
		{
			const TSharedPtr<IPropertyHandle> Element = ArrayHandle->GetChildHandle(Index);
			ASSERT_THAT(IsNotNull(Element.Get()));
			ASSERT_THAT(IsTrue(GetElementObjectClass(Element) == AActor::StaticClass()));
		}
	}

	// An untagged object array is valid: elements default to UObject (still pickable), so no error and
	// the element ObjectClass stays null (no restriction).
	TEST_METHOD(UntaggedObjectArray_LeavesObjectClassNull)
	{
		UUAFBindableArrayCleanTestObject* Object = MakeFixture<UUAFBindableArrayCleanTestObject>();
		const FName ArrayName = GET_MEMBER_NAME_CHECKED(UUAFBindableArrayCleanTestObject, UntaggedObjects);
		ASSERT_THAT(IsTrue(AddArrayElements(Object, ArrayName, 1)));

		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RegenerateRows(Object);
		const TSharedPtr<IPropertyHandle> ArrayHandle = FindHandle(Roots, ArrayName);
		ASSERT_THAT(IsNotNull(ArrayHandle.Get()));

		const TSharedPtr<IPropertyHandle> Element = ArrayHandle->GetChildHandle(0);
		ASSERT_THAT(IsNotNull(Element.Get()));
		ASSERT_THAT(IsNull(GetElementObjectClass(Element)));
	}

	// A single FBindableStruct with no constructor type and no tag is non-functional: StructClass stays
	// null and the customization flags the row with a warning lozenge instead of logging.
	TEST_METHOD(UntypedSingleStruct_LeavesStructClassNull)
	{
		UUAFBindableUntypedStructTestObject* Object = MakeFixture<UUAFBindableUntypedStructTestObject>();

		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RegenerateRows(Object);
		const FName PropName = GET_MEMBER_NAME_CHECKED(UUAFBindableUntypedStructTestObject, UntypedStruct);
		const TSharedPtr<IPropertyHandle> Handle = FindHandle(Roots, PropName);
		ASSERT_THAT(IsNotNull(Handle.Get()));
		ASSERT_THAT(IsNull(GetElementStructClass(Handle)));
	}

	// An untagged FBindableStruct array element has no type either (FBindableStruct is monomorphic):
	// it is non-functional and flagged with the warning lozenge, the same as a single untyped struct.
	TEST_METHOD(UntaggedStructArray_LeavesStructClassNull)
	{
		UUAFBindableUntypedStructTestObject* Object = MakeFixture<UUAFBindableUntypedStructTestObject>();
		const FName ArrayName = GET_MEMBER_NAME_CHECKED(UUAFBindableUntypedStructTestObject, UntaggedStructs);
		ASSERT_THAT(IsTrue(AddArrayElements(Object, ArrayName, 1)));

		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RegenerateRows(Object);
		const TSharedPtr<IPropertyHandle> ArrayHandle = FindHandle(Roots, ArrayName);
		ASSERT_THAT(IsNotNull(ArrayHandle.Get()));

		const TSharedPtr<IPropertyHandle> Element = ArrayHandle->GetChildHandle(0);
		ASSERT_THAT(IsNotNull(Element.Get()));
		ASSERT_THAT(IsNull(GetElementStructClass(Element)));
	}

	// An unresolvable tag must not crash; the element stays untyped and the lookup logs a warning.
	TEST_METHOD(UnresolvableTag_LeavesElementUnrestricted)
	{
		UUAFBindableBadTagTestObject* Object = MakeFixture<UUAFBindableBadTagTestObject>();
		const FName ArrayName = GET_MEMBER_NAME_CHECKED(UUAFBindableBadTagTestObject, BadTagStructs);

		// Register before AddArrayElements: the AddItem rebuild runs CustomizeHeader, which resolves
		// the tag. AddExpectedMessage only matches messages emitted after it is registered.
		TestRunner->AddExpectedMessage(TEXT("could not be resolved"), ELogVerbosity::Warning,
			EAutomationExpectedMessageFlags::Contains, 0, /*IsRegex*/ false);
		ASSERT_THAT(IsTrue(AddArrayElements(Object, ArrayName, 1)));

		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RegenerateRows(Object);
		const TSharedPtr<IPropertyHandle> ArrayHandle = FindHandle(Roots, ArrayName);
		ASSERT_THAT(IsNotNull(ArrayHandle.Get()));

		const TSharedPtr<IPropertyHandle> Element = ArrayHandle->GetChildHandle(0);
		ASSERT_THAT(IsNotNull(Element.Get()));
		ASSERT_THAT(IsNull(GetElementStructClass(Element)));
	}

	// The meta keys are the documented strings; guards against an accidental rename divorcing the
	// customization from the UPROPERTY tags authored across the codebase.
	TEST_METHOD(Container_DetailRows_ExposeValueArrayForEditing)
	{
		UUAFBindableContainerTestObject* Object = MakeFixture<UUAFBindableContainerTestObject>();
		Object->Elements.SetConstantValue(TArray<FUAFContainerElementStruct>{ { TEXT("A"), nullptr, 1.f }, { TEXT("B"), nullptr, 2.f } });

		// The customization exposes the constant bag's single value property as an array row
		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RegenerateRows(Object);
		const TSharedPtr<IPropertyHandle> ValueHandle = FindHandle(Roots, FName(TEXT("Value")));
		ASSERT_THAT(IsTrue(ValueHandle.IsValid()));
		const TSharedPtr<IPropertyHandleArray> ValueArray = ValueHandle->AsArray();
		ASSERT_THAT(IsTrue(ValueArray.IsValid()));
		uint32 NumElements = 0;
		ValueArray->GetNumElements(NumElements);
		ASSERT_THAT(AreEqual(2, static_cast<int32>(NumElements)));

		// Editing through the row writes the container's constant
		ValueArray->AddItem();
		const TArray<FUAFContainerElementStruct>* Constant = Object->Elements.GetConstantValuePtr<TArray<FUAFContainerElementStruct>>();
		ASSERT_THAT(IsNotNull(Constant));
		ASSERT_THAT(AreEqual(3, Constant->Num()));
	}

	TEST_METHOD(MetaKeys_MatchDocumentedNames)
	{
		ASSERT_THAT(IsTrue(
			UE::UAF::Editor::FBindableValueCustomization::BindableStructTypeMetaKey == FName(TEXT("BindableStructType"))));
		ASSERT_THAT(IsTrue(
			UE::UAF::Editor::FBindableValueCustomization::BindableObjectTypeMetaKey == FName(TEXT("BindableObjectType"))));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
