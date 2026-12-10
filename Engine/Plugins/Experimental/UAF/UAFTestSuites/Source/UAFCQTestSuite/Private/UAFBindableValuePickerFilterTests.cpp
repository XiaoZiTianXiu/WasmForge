// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"

#include "AnimNode/UAFConditions/UAFEnumCompareCondition.h"
#include "AssetRegistry/AssetData.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFBindableValueCustomization.h"
#include "Param/ParamType.h"
#include "StructUtils/PropertyBag.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFModifierTreeNode.h"
#include "UAFAnimTreeTestHelpers.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "UAFBindableArrayTypeTests.h"
#include "UObject/Package.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

// Invariants exercised:
//  - ShouldApplyPickerTypeFilter returns false for Enum/Struct/Object bindables
//    with RequireBinding (so the variable picker isn't locked to the
//    currently-resolved type), and true otherwise.
//  - The RequiredAssetDataTags meta tag of a FBindableObject filters the object
//    picker, as it does for a plain object property.
//  - FUAFEnumCompareCondition::PostEditNodeChangeChainProperty syncs
//    CompareValue.EnumClass from Value.EnumClass on Value edits only.
TEST_CLASS(FBindableValuePickerFilterTests, "Animation.UAF.Editor.BindableValuePickerFilter")
{
	// -------------------------------------------------------------------------
	// ShouldApplyPickerTypeFilter predicate
	// -------------------------------------------------------------------------

	TEST_METHOD(ShouldApplyPickerTypeFilter_FixedTypes_AlwaysFilters)
	{
		// Fixed-type bindables always get filtered by their (compile-time) type.
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableBool::StaticStruct(), /*bRequireBinding=*/true)));
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableFloat::StaticStruct(), /*bRequireBinding=*/false)));
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableInt32::StaticStruct(), /*bRequireBinding=*/true)));
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableVector::StaticStruct(), /*bRequireBinding=*/true)));
	}

	TEST_METHOD(ShouldApplyPickerTypeFilter_Polymorphic_WithoutRequireBinding_Filters)
	{
		// Polymorphic bindables without RequireBinding keep the pre-existing
		// behavior: pre-filter by the currently-resolved type so only compatible
		// variables show.
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableEnum::StaticStruct(), /*bRequireBinding=*/false)));
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableStruct::StaticStruct(), /*bRequireBinding=*/false)));
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableObject::StaticStruct(), /*bRequireBinding=*/false)));
	}

	TEST_METHOD(ShouldApplyPickerTypeFilter_Polymorphic_WithRequireBinding_DoesNotFilter)
	{
		// The fix: RequireBinding polymorphic bindables must NOT be pre-filtered,
		// so the user can re-bind to a different enum/struct/object class without
		// first clearing (which is impossible when binding is required).
		ASSERT_THAT(IsFalse(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableEnum::StaticStruct(), /*bRequireBinding=*/true)));
		ASSERT_THAT(IsFalse(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableStruct::StaticStruct(), /*bRequireBinding=*/true)));
		ASSERT_THAT(IsFalse(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(
			FBindableObject::StaticStruct(), /*bRequireBinding=*/true)));
	}

	TEST_METHOD(ShouldApplyPickerTypeFilter_NullStruct_Filters)
	{
		// Null bindable struct is a degenerate case -- the caller should already
		// have rejected it, but the predicate must not deref.
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(nullptr, /*bRequireBinding=*/true)));
		ASSERT_THAT(IsTrue(UE::UAF::Editor::FBindableValueCustomization::ShouldApplyPickerTypeFilter(nullptr, /*bRequireBinding=*/false)));
	}

	// -------------------------------------------------------------------------
	// RequiredAssetDataTags on a FBindableObject
	// -------------------------------------------------------------------------

	TEST_METHOD(RequiredAssetDataTags_ParsesTagsAndValues)
	{
		using UE::UAF::Editor::FBindableValueCustomization;

		// The format of the engine asset picker: comma separated, and the value is optional
		const TArray<TPair<FName, FString>> Tags = FBindableValueCustomization::ParseRequiredAssetDataTags(TEXT("First=One,Second"));
		ASSERT_THAT(AreEqual(2, Tags.Num()));
		ASSERT_THAT(IsTrue(Tags[0].Key == FName(TEXT("First")) && Tags[0].Value == TEXT("One")));
		ASSERT_THAT(IsTrue(Tags[1].Key == FName(TEXT("Second")) && Tags[1].Value.IsEmpty()));

		ASSERT_THAT(AreEqual(0, FBindableValueCustomization::ParseRequiredAssetDataTags(FString()).Num()));

		// No requirement filters nothing
		ASSERT_THAT(IsTrue(FBindableValueCustomization::HasRequiredAssetDataTags(FAssetData(), {})));
	}

	TEST_METHOD(RequiredAssetDataTags_FilterFollowsThePropertyHandle)
	{
		using UE::UAF::Editor::FBindableValueCustomization;

		UUAFBindableRequiredTagsTestObject* Object = NewObject<UUAFBindableRequiredTagsTestObject>(GetTransientPackage(), NAME_None, RF_Transient);
		Object->TaggedObjects.AddDefaulted();

		// The same property node tree that the details panel builds
		FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		const TSharedRef<IPropertyRowGenerator> RowGenerator = PropertyEditorModule.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
		RowGenerator->SetObjects({ Object });

		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RowGenerator->GetRootTreeNodes();
		const TSharedPtr<IPropertyHandle> TaggedHandle = FindPropertyHandle(Roots, GET_MEMBER_NAME_CHECKED(UUAFBindableRequiredTagsTestObject, TaggedObject));
		const TSharedPtr<IPropertyHandle> ArrayHandle = FindPropertyHandle(Roots, GET_MEMBER_NAME_CHECKED(UUAFBindableRequiredTagsTestObject, TaggedObjects));
		const TSharedPtr<IPropertyHandle> UntaggedHandle = FindPropertyHandle(Roots, GET_MEMBER_NAME_CHECKED(UUAFBindableRequiredTagsTestObject, UntaggedObject));
		ASSERT_THAT(IsNotNull(TaggedHandle.Get()));
		ASSERT_THAT(IsNotNull(ArrayHandle.Get()));
		ASSERT_THAT(IsNotNull(UntaggedHandle.Get()));

		const TSharedPtr<IPropertyHandle> ElementHandle = ArrayHandle->GetChildHandle(0);
		ASSERT_THAT(IsNotNull(ElementHandle.Get()));

		const FAssetData WantedAsset = MakeAssetWithKind(TEXT("Wanted"));
		const FAssetData OtherAsset = MakeAssetWithKind(TEXT("Other"));

		// The filter returns true for an asset that the picker hides
		const TFunction<bool(const FAssetData&)> TaggedFilter = FBindableValueCustomization::MakeRequiredAssetDataTagsFilter(*TaggedHandle);
		ASSERT_THAT(IsTrue(static_cast<bool>(TaggedFilter)));
		ASSERT_THAT(IsFalse(TaggedFilter(WantedAsset)));
		ASSERT_THAT(IsTrue(TaggedFilter(OtherAsset)));

		const TFunction<bool(const FAssetData&)> ElementFilter = FBindableValueCustomization::MakeRequiredAssetDataTagsFilter(*ElementHandle);
		ASSERT_THAT(IsTrue(static_cast<bool>(ElementFilter)));
		ASSERT_THAT(IsFalse(ElementFilter(WantedAsset)));
		ASSERT_THAT(IsTrue(ElementFilter(OtherAsset)));

		// Without the tag the picker keeps its own behavior
		ASSERT_THAT(IsFalse(static_cast<bool>(FBindableValueCustomization::MakeRequiredAssetDataTagsFilter(*UntaggedHandle))));
	}

	TEST_METHOD(RequiredAssetDataTags_ModifierTreeNodeOffersOnlyModifierTrees)
	{
		using UE::UAF::Editor::FBindableValueCustomization;
		using UE::UAF::EUAFAnimTreeInputKind;
		using UE::UAF::FUAFModifierTreeNodeDesc;
		using UE::UAF::UUAFAnimTree;

		// The object picker reads the meta data of ConstantValue.
		// So the customization must apply the tag filter of the bindable property itself.
		const FProperty* AnimTreeProperty = FUAFModifierTreeNodeDesc::StaticStruct()->FindPropertyByName(GET_MEMBER_NAME_CHECKED(FUAFModifierTreeNodeDesc, AnimTree));
		ASSERT_THAT(IsNotNull(AnimTreeProperty));

		const TArray<TPair<FName, FString>> RequiredTags = FBindableValueCustomization::ParseRequiredAssetDataTags(
			AnimTreeProperty->GetMetaData(FBindableValueCustomization::RequiredAssetDataTagsMetaKey));
		ASSERT_THAT(AreEqual(1, RequiredTags.Num()));

		const EUAFAnimTreeInputKind Kinds[] = { EUAFAnimTreeInputKind::Standalone, EUAFAnimTreeInputKind::Modifier, EUAFAnimTreeInputKind::Invalid };
		for (const EUAFAnimTreeInputKind Kind : Kinds)
		{
			UUAFAnimTree* Tree = UE::UAF::Tests::MakeAnimTreeOfKind(Kind);

			const bool bIsOffered = FBindableValueCustomization::HasRequiredAssetDataTags(FAssetData(Tree), RequiredTags);
			ASSERT_THAT(AreEqual(Kind == EUAFAnimTreeInputKind::Modifier, bIsOffered));
		}
	}

	TEST_METHOD(RequiredAssetDataTags_ModifierTreeNodeHandleFiltersStandaloneTrees)
	{
		using UE::UAF::Editor::FBindableValueCustomization;
		using UE::UAF::EUAFAnimTreeInputKind;
		using UE::UAF::FUAFModifierTreeNodeDesc;

		FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		const TSharedRef<IPropertyRowGenerator> RowGenerator = PropertyEditorModule.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
		RowGenerator->SetStructure(MakeShared<FStructOnScope>(FUAFModifierTreeNodeDesc::StaticStruct()));

		const TSharedPtr<IPropertyHandle> AnimTreeHandle = FindPropertyHandle(RowGenerator->GetRootTreeNodes(), GET_MEMBER_NAME_CHECKED(FUAFModifierTreeNodeDesc, AnimTree));
		ASSERT_THAT(IsNotNull(AnimTreeHandle.Get()));

		const TFunction<bool(const FAssetData&)> Filter = FBindableValueCustomization::MakeRequiredAssetDataTagsFilter(*AnimTreeHandle);
		ASSERT_THAT(IsTrue(static_cast<bool>(Filter)));
		ASSERT_THAT(IsFalse(Filter(FAssetData(UE::UAF::Tests::MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Modifier)))));
		ASSERT_THAT(IsTrue(Filter(FAssetData(UE::UAF::Tests::MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Standalone)))));
		ASSERT_THAT(IsTrue(Filter(FAssetData(UE::UAF::Tests::MakeAnimTreeOfKind(EUAFAnimTreeInputKind::Invalid)))));
	}

	// -------------------------------------------------------------------------
	// Display name of a FBindableBool row
	// -------------------------------------------------------------------------

	TEST_METHOD(BoolDisplayName_DropsThePrefixAsABoolPropertyDoes)
	{
		UUAFBindableBoolNameTestObject* Object = NewObject<UUAFBindableBoolNameTestObject>(GetTransientPackage(), NAME_None, RF_Transient);
		Object->bFlags.AddDefaulted();

		FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
		const TSharedRef<IPropertyRowGenerator> RowGenerator = PropertyEditorModule.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
		RowGenerator->SetObjects({ Object });

		const TArray<TSharedRef<IDetailTreeNode>>& Roots = RowGenerator->GetRootTreeNodes();
		const TSharedPtr<IPropertyHandle> PrefixedHandle = FindPropertyHandle(Roots, GET_MEMBER_NAME_CHECKED(UUAFBindableBoolNameTestObject, bPrefixedFlag));
		const TSharedPtr<IPropertyHandle> NamedHandle = FindPropertyHandle(Roots, GET_MEMBER_NAME_CHECKED(UUAFBindableBoolNameTestObject, bNamedFlag));
		const TSharedPtr<IPropertyHandle> ArrayHandle = FindPropertyHandle(Roots, GET_MEMBER_NAME_CHECKED(UUAFBindableBoolNameTestObject, bFlags));
		const TSharedPtr<IPropertyHandle> FloatHandle = FindPropertyHandle(Roots, GET_MEMBER_NAME_CHECKED(UUAFBindableBoolNameTestObject, bScale));
		ASSERT_THAT(IsNotNull(PrefixedHandle.Get()));
		ASSERT_THAT(IsNotNull(NamedHandle.Get()));
		ASSERT_THAT(IsNotNull(ArrayHandle.Get()));
		ASSERT_THAT(IsNotNull(FloatHandle.Get()));

		const TSharedPtr<IPropertyHandle> ElementHandle = ArrayHandle->GetChildHandle(0);
		ASSERT_THAT(IsNotNull(ElementHandle.Get()));

		// The names below are the ones that the customization registered for the bindable types gave the rows when the
		// row generator built them, and the test names no row itself

		// The details panel can be set to display the raw name of a property, and every row then keeps it
		const bool bShowsRawNames = FloatHandle->GetPropertyDisplayName().ToString() == GET_MEMBER_NAME_STRING_CHECKED(UUAFBindableBoolNameTestObject, bScale);
		const FString ExpectedPrefixedName = bShowsRawNames ? GET_MEMBER_NAME_STRING_CHECKED(UUAFBindableBoolNameTestObject, bPrefixedFlag) : TEXT("Prefixed Flag");
		const FString ExpectedNamedName = bShowsRawNames ? GET_MEMBER_NAME_STRING_CHECKED(UUAFBindableBoolNameTestObject, bNamedFlag) : TEXT("bKept Name");
		const FString ExpectedFloatName = bShowsRawNames ? GET_MEMBER_NAME_STRING_CHECKED(UUAFBindableBoolNameTestObject, bScale) : TEXT("B Scale");

		ASSERT_THAT(AreEqual(ExpectedPrefixedName, PrefixedHandle->GetPropertyDisplayName().ToString()));
		ASSERT_THAT(AreEqual(ExpectedNamedName, NamedHandle->GetPropertyDisplayName().ToString()));
		ASSERT_THAT(AreEqual(FText::AsNumber(0).ToString(), ElementHandle->GetPropertyDisplayName().ToString()));
		ASSERT_THAT(AreEqual(ExpectedFloatName, FloatHandle->GetPropertyDisplayName().ToString()));
	}

	// -------------------------------------------------------------------------
	// FUAFEnumCompareCondition sync behavior (PostEditNodeChangeChainProperty)
	// -------------------------------------------------------------------------

	TEST_METHOD(EnumCompareCondition_ValueEdit_SyncsCompareValueEnumClass)
	{
		using UE::UAF::StateTree::FUAFEnumCompareCondition;
		using UE::UAF::StateTree::EUAFEqualityOperator;

		UEnum* const EqualityOperatorEnum = StaticEnum<EUAFEqualityOperator>();
		ASSERT_THAT(IsNotNull(EqualityOperatorEnum));

		FUAFEnumCompareCondition Condition;

		// Simulate the user picking a variable: Value.EnumClass is now the picked enum.
		// CompareValue.EnumClass is still null -- it's the sync logic's job to align it.
		Condition.Value.SetEnumClass(EqualityOperatorEnum);
		ASSERT_THAT(IsNull(Condition.CompareValue.GetEnumClass()));

		FirePropertyChangeChain(&Condition, TEXT("Value"));

		ASSERT_THAT(IsTrue(Condition.CompareValue.GetEnumClass() == EqualityOperatorEnum));
	}

	TEST_METHOD(EnumCompareCondition_SwappingValueEnumClass_SwapsCompareValue)
	{
		using UE::UAF::StateTree::FUAFEnumCompareCondition;
		using UE::UAF::StateTree::EUAFEqualityOperator;
		using UE::UAF::StateTree::EUAFAngleUnit;

		UEnum* const EnumA = StaticEnum<EUAFEqualityOperator>();
		UEnum* const EnumB = StaticEnum<EUAFAngleUnit>();
		ASSERT_THAT(IsNotNull(EnumA));
		ASSERT_THAT(IsNotNull(EnumB));
		ASSERT_THAT(IsFalse(EnumA == EnumB));

		FUAFEnumCompareCondition Condition;

		// First pick: EnumA.
		Condition.Value.SetEnumClass(EnumA);
		FirePropertyChangeChain(&Condition, TEXT("Value"));
		ASSERT_THAT(IsTrue(Condition.CompareValue.GetEnumClass() == EnumA));

		// Second pick: EnumB. The picker must not lock to the first-picked enum class.
		Condition.Value.SetEnumClass(EnumB);
		FirePropertyChangeChain(&Condition, TEXT("Value"));
		ASSERT_THAT(IsTrue(Condition.CompareValue.GetEnumClass() == EnumB));
	}

	TEST_METHOD(EnumCompareCondition_CompareValueEdit_DoesNotMutateValue)
	{
		using UE::UAF::StateTree::FUAFEnumCompareCondition;
		using UE::UAF::StateTree::EUAFEqualityOperator;
		using UE::UAF::StateTree::EUAFAngleUnit;

		UEnum* const EnumA = StaticEnum<EUAFEqualityOperator>();
		UEnum* const EnumB = StaticEnum<EUAFAngleUnit>();

		FUAFEnumCompareCondition Condition;
		Condition.Value.SetEnumClass(EnumA);
		Condition.CompareValue.SetEnumClass(EnumB); // simulate a stale / mismatched constant

		// Firing a change on CompareValue must not touch Value -- the sync is one-way
		// (Value -> CompareValue) and driven by Value edits only.
		FirePropertyChangeChain(&Condition, TEXT("CompareValue"));

		ASSERT_THAT(IsTrue(Condition.Value.GetEnumClass() == EnumA));
	}

protected:
	// Asset data of an asset that is never loaded, with a UAFTestKind tag of the specified value
	static FAssetData MakeAssetWithKind(const TCHAR* Kind)
	{
		FAssetDataTagMap Tags;
		Tags.Add(TEXT("UAFTestKind"), Kind);

		return FAssetData(FName(*FString::Printf(TEXT("/Temp/%s"), Kind)), FName(TEXT("/Temp")), FName(Kind), UObject::StaticClass()->GetClassPathName(), MoveTemp(Tags));
	}

	// Recursively finds the first property handle in the detail tree whose property name matches
	static TSharedPtr<IPropertyHandle> FindPropertyHandle(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, const FName Name)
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
			if (const TSharedPtr<IPropertyHandle> Found = FindPropertyHandle(Children, Name))
			{
				return Found;
			}
		}

		return nullptr;
	}

	// Simulates a StateTree node chain property change event for a named member
	// property and dispatches it through FUAFEnumCompareCondition::PostEditNodeChangeChainProperty.
	void FirePropertyChangeChain(UE::UAF::StateTree::FUAFEnumCompareCondition* Condition, const TCHAR* MemberPropertyName)
	{
		FProperty* MemberProp = UE::UAF::StateTree::FUAFEnumCompareCondition::StaticStruct()->FindPropertyByName(FName(MemberPropertyName));
		ASSERT_THAT(IsNotNull(MemberProp));

		FPropertyChangedEvent ChangeEvent(MemberProp, EPropertyChangeType::ValueSet);

		FEditPropertyChain PropertyChain;
		PropertyChain.AddHead(MemberProp);

		FPropertyChangedChainEvent ChainEvent(PropertyChain, ChangeEvent);

		// InstanceDataView is unused by FUAFEnumCompareCondition -- pass a default view.
		Condition->PostEditNodeChangeChainProperty(ChainEvent, FStateTreeDataView());
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS

