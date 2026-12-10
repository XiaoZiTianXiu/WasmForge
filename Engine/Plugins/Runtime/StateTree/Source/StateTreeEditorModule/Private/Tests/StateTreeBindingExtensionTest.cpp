// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StateTreeBindingExtensionTestTypes.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Customizations/StateTreeBindingExtension.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Editor/Transactor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "Features/IModularFeatures.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "GameFramework/Actor.h"
#include "IPropertyAccessEditor.h"
#include "ISinglePropertyView.h"
#include "Layout/Children.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "StateTree.h"
#include "StateTreeBindingQuery.h"
#include "StateTreeEditorData.h"
#include "StateTreeEditorDataClipboardHelpers.h"
#include "StateTreeEditorNode.h"
#include "StateTreeState.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/SWindow.h"

namespace UE::StateTree::Tests
{

class FScopedTestTransactor
{
public:
	FScopedTestTransactor()
	{
		if (GEditor && GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting)
		{
			Original.Reset(GEditor->Trans.Get());
			Buffer.Reset(NewObject<UTransBuffer>(GetTransientPackage()));
			Buffer->Initialize(8 * 1024 * 1024);
			GEditor->Trans = Buffer.Get();
		}
	}

	~FScopedTestTransactor()
	{
		if (Buffer.IsValid())
		{
			GEditor->Trans = Original.Get();
		}
	}

	UTransBuffer* Get() const
	{
		return Buffer.Get();
	}

private:
	TStrongObjectPtr<UTransactor> Original;
	TStrongObjectPtr<UTransBuffer> Buffer;
};

class FScopedTestNotifications
{
public:
	FScopedTestNotifications()
		: bPreviouslyAllowed(FSlateNotificationManager::Get().AreNotificationsAllowed())
	{
		FSlateNotificationManager::Get().GetWindows(OriginalWindows);
		FSlateNotificationManager::Get().SetAllowNotifications(true);
	}

	~FScopedTestNotifications()
	{
		FSlateNotificationManager::Get().SetAllowNotifications(bPreviouslyAllowed);
		TArray<TSharedRef<SWindow>> Windows;
		FSlateNotificationManager::Get().GetWindows(Windows);
		for (const TSharedRef<SWindow>& Window : Windows)
		{
			if (!OriginalWindows.Contains(Window))
			{
				FSlateApplication::Get().RequestDestroyWindow(Window);
			}
		}
	}

private:
	bool bPreviouslyAllowed;
	TArray<TSharedRef<SWindow>> OriginalWindows;
};

struct FBindingExtensionFixture
{
	FBindingExtensionFixture()
		: Tree(NewObject<UStateTree>())
	{
		EditorData = NewObject<UStateTreeBindingExtensionTestEditorData>(Tree.Get(), NAME_None, RF_Transactional);
		Tree->EditorData = EditorData;
		Root = &EditorData->AddSubTree(FName("Root"));
		const FStateTreeEditorNode& Source = Root->AddTask<FStateTreeBindingExtensionTestTask>();
		SourceID = Source.ID;
		SourceNodeID = Source.GetNodeID();
		const FStateTreeEditorNode& Target = Root->AddTask<FStateTreeBindingExtensionTestTask>();
		TargetID = Target.ID;
		TargetObject = Target.InstanceObject;
		EditorData->GetBindableStructs(TargetID, Descriptors);
	}

	TSharedPtr<ISinglePropertyView> MakePropertyView(FName Name) const
	{
		FPropertyEditorModule& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		return PropertyEditor.CreateSingleProperty(TargetObject, Name, FSinglePropertyParams());
	}

	int32 FindDescriptor(FGuid ID) const
	{
		return Descriptors.IndexOfByPredicate([ID](const TInstancedStruct<FPropertyBindingBindableStructDescriptor>& Desc)
		{
			return Desc.Get().ID == ID;
		});
	}

	TStrongObjectPtr<UStateTree> Tree;
	UStateTreeEditorData* EditorData = nullptr;
	UStateTreeState* Root = nullptr;
	UObject* TargetObject = nullptr;
	FGuid SourceID;
	FGuid SourceNodeID;
	FGuid TargetID;
	TArray<TInstancedStruct<FPropertyBindingBindableStructDescriptor>> Descriptors;
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeBindingPickerActorPropertiesTest,
	"System.StateTree.BindingExtension.PickerActorProperties", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStateTreeBindingPickerActorPropertiesTest::RunTest(const FString& Parameters)
{
	FScopedTestTransactor Transactions;
	if (!TestNotNull(TEXT("An isolated transaction buffer is available"), Transactions.Get()))
	{
		return false;
	}

	FBindingExtensionFixture Fixture;
	const TSharedPtr<ISinglePropertyView> View = Fixture.MakePropertyView(FName("bBoolValue"));
	const int32 SourceIndex = Fixture.FindDescriptor(Fixture.SourceID);
	if (!TestTrue(TEXT("The bool view and source exist"), View.IsValid() && SourceIndex != INDEX_NONE))
	{
		return false;
	}

	UStateTreeBindingExtensionTestEditorData& EditorData = *CastChecked<UStateTreeBindingExtensionTestEditorData>(Fixture.EditorData);
	const FPropertyBindingPath Target(Fixture.TargetID, FName("bBoolValue"));
	TSharedRef<PropertyBinding::FStateTreeBindingAdapter> Cached = PropertyBinding::CreateCachedBindingData(
		&EditorData, Target, View->GetPropertyHandle(), Fixture.Descriptors);
	FProperty* ActorProperty = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("Actor"));
	const TArray<FBindingChainElement> ParentChain = {FBindingChainElement(nullptr, SourceIndex), FBindingChainElement(ActorProperty)};
	TArray<FProperty*> Properties;
	TArray<bool> Accepted;
	const int32 PreviousEnumerations = EditorData.PropertyFunctionEnumerations;
	const int32 PreviousLookups = EditorData.DescriptorLookups;
	for (TFieldIterator<FProperty> It(AActor::StaticClass()); It; ++It)
	{
		FProperty* Property = *It;
		const int32 PreviousDataViews = EditorData.DataViewLookups;
		const bool bCanTraverse = Cached->CanAcceptPropertyOrChildrenInternal(*Property, ParentChain);
		TestEqual(TEXT("Traversal filters reflected properties without resolving values"), EditorData.DataViewLookups, PreviousDataViews);
		TArray<FBindingChainElement> Chain = ParentChain;
		Chain.Emplace(Property);
		Properties.Add(Property);
		Accepted.Add(bCanTraverse && Cached->CanBindToProperty(Property, Chain));
	}

	TestEqual(TEXT("Actor candidates reuse the source descriptor without enumerating functions"), EditorData.PropertyFunctionEnumerations, PreviousEnumerations);
	TestEqual(TEXT("Actor candidates do not rediscover the source descriptor"), EditorData.DescriptorLookups, PreviousLookups);
	int32 AcceptedCount = 0;
	int32 RejectedCount = 0;
	for (int32 Index = 0; Index < Properties.Num(); ++Index)
	{
		FPropertyBindingPath Source(Fixture.SourceID, FName("Actor"));
		Source.AddPathSegment(Properties[Index]->GetFName());
		const bool bCanBind = Editor::Bindings::CanBind(EditorData, FStateTreePropertyPathBinding(Source, Target, false)).bSuccess;
		TestEqual(FString::Printf(TEXT("Picker and write validation agree for Actor.%s"), *Properties[Index]->GetName()), Accepted[Index], bCanBind);
		AcceptedCount += bCanBind ? 1 : 0;
		RejectedCount += bCanBind ? 0 : 1;
	}

	TestTrue(TEXT("Actor offers compatible bool properties"), AcceptedCount > 0);
	TestTrue(TEXT("Actor has incompatible properties to filter"), RejectedCount > 0);
	FPropertyBindingWidgetArgs Args;
	Args.Property = View->GetPropertyHandle()->GetProperty();
	Args.bAllowNewBindings = false;
	Args.bAllowArrayElementBindings = true;
	Args.bAllowUObjectFunctions = false;
	Args.OnCanBindPropertyWithBindingChain = FOnCanBindPropertyWithBindingChain::CreateLambda([Cached](FProperty* Property, TConstArrayView<FBindingChainElement> Chain)
	{
		return Cached->CanBindToProperty(Property, Chain);
	});
	Args.OnCanAcceptPropertyOrChildrenWithBindingChain = FOnCanAcceptPropertyOrChildrenWithBindingChain::CreateLambda([Cached](FProperty* Property, TConstArrayView<FBindingChainElement> Chain)
	{
		return Cached->CanAcceptPropertyOrChildren(Property, Chain);
	});
	Args.OnResolveIndirection = FOnResolveIndirection::CreateLambda([Cached](TConstArrayView<FBindingChainElement> Chain)
	{
		return Cached->ResolveIndirection(Chain);
	});
	Args.OnCanBindToClass = FOnCanBindToClass::CreateLambda([](UClass*)
	{
		return true;
	});
	IPropertyAccessEditor& PropertyAccessEditor = IModularFeatures::Get().GetModularFeature<IPropertyAccessEditor>("PropertyAccessEditor");
	TArray<TSharedPtr<FBindingChainElement>> MenuChain;
	MenuChain.Add(MakeShared<FBindingChainElement>(nullptr, SourceIndex));
	MenuChain.Add(MakeShared<FBindingChainElement>(ActorProperty));
	for (int32 Repeat = 0; Repeat < 3; ++Repeat)
	{
		const int32 PreviousTargetLookups = EditorData.DataViewLookupsByID.FindRef(Fixture.TargetID);
		const int32 PreviousFunctionEnumerations = EditorData.PropertyFunctionEnumerations;
		const int32 PreviousDescriptorLookups = EditorData.DescriptorLookups;
		FMenuBuilder MenuBuilder(true, nullptr);
		PropertyAccessEditor.FillPropertyMenu(MenuBuilder, Args, FName("bBoolValue"), AActor::StaticClass(), MenuChain);
		TSharedRef<SWidget> Menu = MenuBuilder.MakeWidget();
		TestEqual(TEXT("Submenu construction uses the existing target information"), EditorData.DataViewLookupsByID.FindRef(Fixture.TargetID), PreviousTargetLookups);
		TestEqual(TEXT("Submenu construction does not enumerate function templates"), EditorData.PropertyFunctionEnumerations, PreviousFunctionEnumerations);
		TestEqual(TEXT("Submenu construction uses the existing source descriptors"), EditorData.DescriptorLookups, PreviousDescriptorLookups);
	}

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeBindingPickerDispatchTest,
	"System.StateTree.BindingExtension.PickerDispatch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStateTreeBindingPickerDispatchTest::RunTest(const FString& Parameters)
{
	FScopedTestTransactor Transactions;
	if (!TestNotNull(TEXT("An isolated transaction buffer is available"), Transactions.Get()))
	{
		return false;
	}

	FBindingExtensionFixture Fixture;
	const FScopedTestNotifications TestNotifications;
	const int32 SourceIndex = Fixture.FindDescriptor(Fixture.SourceID);
	const int32 TaskIndex = Fixture.FindDescriptor(Fixture.SourceNodeID);
	const TSharedPtr<ISinglePropertyView> ValueView = Fixture.MakePropertyView(FName("TargetValue"));
	const TSharedPtr<ISinglePropertyView> ListenerView = Fixture.MakePropertyView(FName("Listener"));
	if (!TestTrue(TEXT("Both instance and task sources are offered"), SourceIndex != INDEX_NONE && TaskIndex != INDEX_NONE)
		|| !TestTrue(TEXT("Property views exist"), ValueView.IsValid() && ListenerView.IsValid()))
	{
		return false;
	}

	const FPropertyBindingPath Target(Fixture.TargetID, FName("TargetValue"));
	TSharedRef<UE::PropertyBinding::FCachedBindingData> Cached = PropertyBinding::CreateCachedBindingData(
		Fixture.EditorData, Target, ValueView->GetPropertyHandle(), Fixture.Descriptors);
	FProperty* Value = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("Value"));
	FProperty* Vector = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("Vector"));
	FProperty* TargetValue = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("TargetValue"));
	FProperty* UnbindableValue = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("UnbindableValue"));
	const TArray<FBindingChainElement> ValueChain = {FBindingChainElement(nullptr, SourceIndex), FBindingChainElement(Value)};
	const TArray<FBindingChainElement> VectorChain = {FBindingChainElement(nullptr, SourceIndex), FBindingChainElement(Vector)};
	TestTrue(TEXT("Picker accepts a compatible source"), Cached->CanBindToProperty(Value, ValueChain));
	TestTrue(TEXT("The picker accepts its own target before a source chain exists"), Cached->CanBindToProperty(TargetValue, {}));
	TestTrue(TEXT("The picker probes its target while constructing a context menu"),
		Cached->CanBindToProperty(TargetValue, {FBindingChainElement(nullptr, SourceIndex)}));
	TestFalse(TEXT("Picker rejects an incompatible source"), Cached->CanBindToProperty(Vector, VectorChain));
	TestTrue(TEXT("Child traversal receives the parent chain without the candidate"),
		Cached->CanAcceptPropertyOrChildrenInternal(*Value, {FBindingChainElement(nullptr, SourceIndex)}));
	TestFalse(TEXT("Child traversal rejects a non-editable source"),
		Cached->CanAcceptPropertyOrChildrenInternal(*UnbindableValue, {FBindingChainElement(nullptr, SourceIndex)}));
	TestFalse(TEXT("A whole task instance cannot bind to an integer"),
		Cached->CanBindToContextStructInternal(UStateTreeBindingExtensionTestInstance::StaticClass(), SourceIndex));

	int32 Notifications = 0;
	const FDelegateHandle Handle = PropertyBinding::OnStateTreePropertyBindingChanged.AddLambda(
		[&Notifications, &Target](const FPropertyBindingPath& SourcePath, const FPropertyBindingPath& TargetPath)
		{
			if (TargetPath == Target)
			{
				++Notifications;
			}
		});
	ON_SCOPE_EXIT
	{
		PropertyBinding::OnStateTreePropertyBindingChanged.Remove(Handle);
	};
	Cached->AddBinding(ValueChain);
	TestNotNull(TEXT("The real adapter writes the binding"), Editor::Bindings::FindBinding(*Fixture.EditorData, Target));
	TestEqual(TEXT("Addition notifies once"), Notifications, 1);
	Cached->RemoveBinding(FPropertyBindingBindingCollection::ESearchMode::Exact);
	TestNull(TEXT("The real adapter removes the binding"), Editor::Bindings::FindBinding(*Fixture.EditorData, Target));
	TestEqual(TEXT("Removal notifies once"), Notifications, 2);
	Fixture.Root->Tasks.Swap(0, 1);
	Cached->AddBinding(ValueChain);
	TestNull(TEXT("Writing rechecks scope after the picker snapshot becomes stale"), Editor::Bindings::FindBinding(*Fixture.EditorData, Target));
	TestEqual(TEXT("An out-of-scope write does not notify"), Notifications, 2);
	Fixture.Root->Tasks.Swap(0, 1);

	const FPropertyBindingPath ListenerTarget(Fixture.TargetID, FName("Listener"));
	TSharedRef<PropertyBinding::FStateTreeBindingAdapter> Listener = PropertyBinding::CreateCachedBindingData(
		Fixture.EditorData, ListenerTarget, ListenerView->GetPropertyHandle(), Fixture.Descriptors);
	TestFalse(TEXT("Ordinary context selection requires an explicit completion condition"),
		Listener->CanBindToContextStructInternal(FStateTreeBindingExtensionTestTask::StaticStruct(), TaskIndex));
	Listener->WithTaskCompletionCondition(ETaskCompletionCondition::Succeeds, [&Listener, TaskIndex]()
	{
		Listener->AddBinding({FBindingChainElement(nullptr, TaskIndex)});
	});
	const FStateTreePropertyPathBinding* Completion = Editor::Bindings::FindBinding(*Fixture.EditorData, ListenerTarget);
	if (!TestNotNull(TEXT("The completion selection creates a binding"), Completion))
	{
		return false;
	}

	TestTrue(TEXT("The selected completion condition is retained"), Completion->GetCompletionBinding() == ETaskCompletionCondition::Succeeds);
	Listener->WithTaskCompletionCondition(ETaskCompletionCondition::Fails, [&Listener]()
	{
		Listener->AddBinding({});
	});
	Listener->AddBinding({FBindingChainElement(nullptr, TaskIndex)});
	Completion = Editor::Bindings::FindBinding(*Fixture.EditorData, ListenerTarget);
	if (!TestNotNull(TEXT("A selection without a condition preserves the previous binding"), Completion))
	{
		return false;
	}

	TestTrue(TEXT("Refusal preserves the previous condition"), Completion->GetCompletionBinding() == ETaskCompletionCondition::Succeeds);
	FProperty* Dispatcher = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("Dispatcher"));
	Listener->AddBinding({FBindingChainElement(nullptr, SourceIndex), FBindingChainElement(Dispatcher)});
	const FStateTreePropertyPathBinding* Event = Editor::Bindings::FindBinding(*Fixture.EditorData, ListenerTarget);
	if (!TestNotNull(TEXT("An ordinary event can replace the completion binding"), Event))
	{
		return false;
	}

	TestTrue(TEXT("The following selection uses its own source"), Event->GetSourcePath() == FPropertyBindingPath(Fixture.SourceID, FName("Dispatcher")));
	TestFalse(TEXT("The completion condition is consumed by one selection"), Event->IsTaskCompletionBinding());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeBindingPromotionUndoTest,
	"System.StateTree.BindingExtension.PromotionUndo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStateTreeBindingPromotionUndoTest::RunTest(const FString& Parameters)
{
	FScopedTestTransactor Transactions;
	if (!TestNotNull(TEXT("An isolated transaction buffer is available"), Transactions.Get()))
	{
		return false;
	}

	FBindingExtensionFixture Fixture;
	const FScopedTestNotifications TestNotifications;
	TInstancedStruct<FPropertyBindingBindableStructDescriptor> ParameterDesc;
	const TSharedPtr<ISinglePropertyView> RefView = Fixture.MakePropertyView(FName("StructRef"));
	const TSharedPtr<ISinglePropertyView> ValueView = Fixture.MakePropertyView(FName("TargetValue"));
	if (!TestTrue(TEXT("The parameter scope exists"), Fixture.EditorData->GetBindableStructByID(Fixture.Root->Parameters.ID, ParameterDesc))
		|| !TestTrue(TEXT("Property views exist"), RefView.IsValid() && ValueView.IsValid())
		|| !TestNotNull(TEXT("Undo is available"), GEditor)
		|| !TestNotNull(TEXT("The transaction buffer is available"), GEditor->Trans.Get()))
	{
		return false;
	}

	const int32 OriginalCount = Fixture.Root->Parameters.Parameters.GetNumPropertiesInBag();
	const FPropertyBindingPath RefTarget(Fixture.TargetID, FName("StructRef"));
	int32 RefusalNotifications = 0;
	const FDelegateHandle RefusalHandle = PropertyBinding::OnStateTreePropertyBindingChanged.AddLambda(
		[&RefusalNotifications, &RefTarget](const FPropertyBindingPath&, const FPropertyBindingPath& TargetPath)
		{
			if (TargetPath == RefTarget)
			{
				++RefusalNotifications;
			}
		});
	ON_SCOPE_EXIT
	{
		PropertyBinding::OnStateTreePropertyBindingChanged.Remove(RefusalHandle);
	};
	TSharedRef<UE::PropertyBinding::FCachedBindingData> Ref = PropertyBinding::CreateCachedBindingData(
		Fixture.EditorData, RefTarget, RefView->GetPropertyHandle(), Fixture.Descriptors);
	Ref->PromoteToParameter(FName("InvalidPromotion"), ParameterDesc, nullptr);
	TestEqual(TEXT("Refused struct-ref promotion leaves no stray parameter"), Fixture.Root->Parameters.Parameters.GetNumPropertiesInBag(), OriginalCount);
	TestNull(TEXT("Refused promotion leaves no binding"), Editor::Bindings::FindBinding(*Fixture.EditorData, RefTarget));
	TestEqual(TEXT("Refused promotion does not notify a binding change"), RefusalNotifications, 0);

	const FPropertyBindingPath ValueTarget(Fixture.TargetID, FName("TargetValue"));
	TSharedRef<UE::PropertyBinding::FCachedBindingData> Value = PropertyBinding::CreateCachedBindingData(
		Fixture.EditorData, ValueTarget, ValueView->GetPropertyHandle(), Fixture.Descriptors);
	const int32 TransactionCount = GEditor->Trans->GetQueueLength();
	Value->PromoteToParameter(FName("PromotedValue"), ParameterDesc, nullptr);
	TestEqual(TEXT("Successful promotion creates one parameter"), Fixture.Root->Parameters.Parameters.GetNumPropertiesInBag(), OriginalCount + 1);
	TestNotNull(TEXT("Successful promotion creates its binding"), Editor::Bindings::FindBinding(*Fixture.EditorData, ValueTarget));
	if (!TestEqual(TEXT("Promotion records exactly one transaction"), GEditor->Trans->GetQueueLength(), TransactionCount + 1))
	{
		return false;
	}

	if (!TestTrue(TEXT("Promotion can be undone"), GEditor->UndoTransaction()))
	{
		return false;
	}

	TestEqual(TEXT("Undo removes the parameter"), Fixture.Root->Parameters.Parameters.GetNumPropertiesInBag(), OriginalCount);
	TestNull(TEXT("Undo removes the binding"), Editor::Bindings::FindBinding(*Fixture.EditorData, ValueTarget));
	if (!TestTrue(TEXT("Promotion can be redone"), GEditor->RedoTransaction()))
	{
		return false;
	}

	TestEqual(TEXT("Redo restores the parameter"), Fixture.Root->Parameters.Parameters.GetNumPropertiesInBag(), OriginalCount + 1);
	TestNotNull(TEXT("Redo restores the binding"), Editor::Bindings::FindBinding(*Fixture.EditorData, ValueTarget));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeBindingPromotionValueTest,
	"System.StateTree.BindingExtension.PromotionValue", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStateTreeBindingPromotionValueTest::RunTest(const FString& Parameters)
{
	FScopedTestTransactor Transactions;
	if (!TestNotNull(TEXT("An isolated transaction buffer is available"), Transactions.Get()))
	{
		return false;
	}

	FBindingExtensionFixture Fixture;
	TInstancedStruct<FPropertyBindingBindableStructDescriptor> ParameterDesc;
	const TSharedPtr<ISinglePropertyView> ArrayView = Fixture.MakePropertyView(FName("FixedValues"));
	const TSharedPtr<ISinglePropertyView> RefView = Fixture.MakePropertyView(FName("VectorRef"));
	if (!TestTrue(TEXT("The parameter scope exists"), Fixture.EditorData->GetBindableStructByID(Fixture.Root->Parameters.ID, ParameterDesc))
		|| !TestTrue(TEXT("Property views exist"), ArrayView.IsValid() && RefView.IsValid()))
	{
		return false;
	}

	const TSharedPtr<IPropertyHandle> ElementHandle = ArrayView->GetPropertyHandle()->GetChildHandle(1);
	if (!TestTrue(TEXT("The fixed-array element has a handle"), ElementHandle.IsValid()))
	{
		return false;
	}

	FPropertyBindingPath ElementTarget(Fixture.TargetID);
	ElementTarget.AddPathSegment(FName("FixedValues"), 1);
	TSharedRef<UE::PropertyBinding::FCachedBindingData> Element = PropertyBinding::CreateCachedBindingData(
		Fixture.EditorData, ElementTarget, ElementHandle, Fixture.Descriptors);
	Element->PromoteToParameter(FName("PromotedElement"), ParameterDesc, nullptr);
	const TValueOrError<int32, EPropertyBagResult> ElementValue = Fixture.Root->Parameters.Parameters.GetValueInt32(FName("PromotedElement"));
	TestTrue(TEXT("A fixed-array element is promoted with its own value"), ElementValue.HasValue() && ElementValue.GetValue() == 42);

	const FPropertyBindingPath RefTarget(Fixture.TargetID, FName("VectorRef"));
	TSharedRef<UE::PropertyBinding::FCachedBindingData> Ref = PropertyBinding::CreateCachedBindingData(
		Fixture.EditorData, RefTarget, RefView->GetPropertyHandle(), Fixture.Descriptors);
	TArray<TSharedPtr<const UE::PropertyBinding::FPropertyInfoOverride>> RefTypes;
	if (!TestTrue(TEXT("The reference can be promoted"), Ref->CanCreateParameter(ParameterDesc.Get(), RefTypes))
		|| !TestEqual(TEXT("The reference offers its one type"), RefTypes.Num(), 1))
	{
		return false;
	}

	Ref->PromoteToParameter(FName("PromotedRef"), ParameterDesc, RefTypes[0]);
	const TValueOrError<FVector*, EPropertyBagResult> RefValue = Fixture.Root->Parameters.Parameters.GetValueStruct<FVector>(FName("PromotedRef"));
	TestTrue(TEXT("A reference promoted to a struct type starts at the type's default rather than the reference's bytes"),
		RefValue.HasValue() && *RefValue.GetValue() == FVector::ZeroVector);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeBindingRemovalUndoTest,
	"System.StateTree.BindingExtension.RemovalUndo", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStateTreeBindingRemovalUndoTest::RunTest(const FString& Parameters)
{
	FScopedTestTransactor Transactions;
	if (!TestNotNull(TEXT("An isolated transaction buffer is available"), Transactions.Get()))
	{
		return false;
	}

	FBindingExtensionFixture Fixture;
	const TSharedPtr<ISinglePropertyView> ValueView = Fixture.MakePropertyView(FName("TargetValue"));
	const int32 SourceIndex = Fixture.FindDescriptor(Fixture.SourceID);
	if (!TestTrue(TEXT("The source is offered"), SourceIndex != INDEX_NONE)
		|| !TestTrue(TEXT("The property view exists"), ValueView.IsValid())
		|| !TestNotNull(TEXT("The editor exists"), GEditor)
		|| !TestNotNull(TEXT("The transaction buffer exists"), GEditor->Trans.Get()))
	{
		return false;
	}

	const FPropertyBindingPath Target(Fixture.TargetID, FName("TargetValue"));
	const FPropertyBindingPath Source(Fixture.SourceID, FName("Value"));
	TSharedRef<UE::PropertyBinding::FCachedBindingData> Cached = PropertyBinding::CreateCachedBindingData(
		Fixture.EditorData, Target, ValueView->GetPropertyHandle(), Fixture.Descriptors);
	FProperty* Value = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("Value"));
	Cached->AddBinding({FBindingChainElement(nullptr, SourceIndex), FBindingChainElement(Value)});
	if (!TestNotNull(TEXT("The binding exists before removal"), Editor::Bindings::FindBinding(*Fixture.EditorData, Target)))
	{
		return false;
	}

	int32 RemovalNotifications = 0;
	const FDelegateHandle Handle = PropertyBinding::OnStateTreePropertyBindingChanged.AddLambda(
		[&RemovalNotifications, &Target](const FPropertyBindingPath& SourcePath, const FPropertyBindingPath& TargetPath)
		{
			if (TargetPath == Target && !SourcePath.GetStructID().IsValid())
			{
				++RemovalNotifications;
			}
		});
	ON_SCOPE_EXIT
	{
		PropertyBinding::OnStateTreePropertyBindingChanged.Remove(Handle);
	};
	const int32 TransactionCount = GEditor->Trans->GetQueueLength();
	Cached->RemoveBinding(FPropertyBindingBindingCollection::ESearchMode::Exact);
	TestNull(TEXT("Removal clears the binding"), Editor::Bindings::FindBinding(*Fixture.EditorData, Target));
	TestEqual(TEXT("Removal notifies once"), RemovalNotifications, 1);
	if (!TestEqual(TEXT("Removal records one transaction"), GEditor->Trans->GetQueueLength(), TransactionCount + 1)
		|| !TestTrue(TEXT("Removal can be undone"), GEditor->UndoTransaction()))
	{
		return false;
	}

	const FStateTreePropertyPathBinding* Restored = Editor::Bindings::FindBinding(*Fixture.EditorData, Target);
	if (!TestNotNull(TEXT("Undo restores the binding"), Restored))
	{
		return false;
	}

	TestTrue(TEXT("Undo restores the original source"), Restored->GetSourcePath() == Source);
	if (!TestTrue(TEXT("Removal can be redone"), GEditor->RedoTransaction()))
	{
		return false;
	}

	TestNull(TEXT("Redo removes the binding again"), Editor::Bindings::FindBinding(*Fixture.EditorData, Target));
	return true;
}

static bool ContainsNotificationText(const TSharedRef<SWidget>& InWidget, const FText& InText)
{
	if (InWidget->GetType() == FName("STextBlock")
		&& StaticCastSharedRef<STextBlock>(InWidget)->GetText().EqualTo(InText))
	{
		return true;
	}

	FChildren* Children = InWidget->GetChildren();
	for (int32 Index = 0; Index < Children->Num(); ++Index)
	{
		if (ContainsNotificationText(Children->GetChildAt(Index), InText))
		{
			return true;
		}
	}

	return false;
}

[[nodiscard]] static TArray<TSharedRef<SWindow>> GetNewNotificationWindows(TConstArrayView<TSharedRef<SWindow>> InPreviousWindows)
{
	TArray<TSharedRef<SWindow>> Windows;
	FSlateNotificationManager::Get().GetWindows(Windows);
	Windows.RemoveAll([InPreviousWindows](const TSharedRef<SWindow>& Window)
	{
		return InPreviousWindows.Contains(Window);
	});
	return Windows;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeBindingRefusalNotificationsTest,
	"System.StateTree.BindingExtension.RefusalNotifications", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStateTreeBindingRefusalNotificationsTest::RunTest(const FString& Parameters)
{
	FScopedTestTransactor Transactions;
	if (!TestNotNull(TEXT("An isolated transaction buffer is available"), Transactions.Get()))
	{
		return false;
	}

	FBindingExtensionFixture Fixture;
	const TSharedPtr<ISinglePropertyView> ValueView = Fixture.MakePropertyView(FName("TargetValue"));
	const TSharedPtr<ISinglePropertyView> RefView = Fixture.MakePropertyView(FName("StructRef"));
	const int32 SourceIndex = Fixture.FindDescriptor(Fixture.SourceID);
	if (!TestTrue(TEXT("Slate is initialized"), FSlateApplication::IsInitialized())
		|| !TestTrue(TEXT("The source is offered"), SourceIndex != INDEX_NONE)
		|| !TestTrue(TEXT("Property views exist"), ValueView.IsValid() && RefView.IsValid()))
	{
		return false;
	}

	FSlateNotificationManager& Notifications = FSlateNotificationManager::Get();
	const FScopedTestNotifications TestNotifications;
	TArray<TSharedRef<SWindow>> OriginalWindows;
	Notifications.GetWindows(OriginalWindows);

	const FPropertyBindingPath Target(Fixture.TargetID, FName("TargetValue"));
	TSharedRef<UE::PropertyBinding::FCachedBindingData> Cached = PropertyBinding::CreateCachedBindingData(
		Fixture.EditorData, Target, ValueView->GetPropertyHandle(), Fixture.Descriptors);
	FProperty* Value = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("Value"));
	FProperty* Vector = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("Vector"));
	Cached->AddBinding({FBindingChainElement(nullptr, SourceIndex), FBindingChainElement(Value)});
	if (!TestNotNull(TEXT("The valid binding exists"), Editor::Bindings::FindBinding(*Fixture.EditorData, Target)))
	{
		return false;
	}

	TestEqual(TEXT("A successful write creates no notification"), GetNewNotificationWindows(OriginalWindows).Num(), 0);
	const FStateTreeEditorResult Refusal = Editor::Bindings::CanBind(*Fixture.EditorData,
		FStateTreePropertyPathBinding(FPropertyBindingPath(Fixture.SourceID, FName("Vector")), Target, false));
	if (!TestTrue(TEXT("The incompatible source produces a diagnostic"), !Refusal.bSuccess && !Refusal.Messages.IsEmpty()))
	{
		return false;
	}

	Cached->AddBinding({FBindingChainElement(nullptr, SourceIndex), FBindingChainElement(Vector)});
	const TArray<TSharedRef<SWindow>> BindingWindows = GetNewNotificationWindows(OriginalWindows);
	if (!TestEqual(TEXT("Refused replacement creates one toast"), BindingWindows.Num(), 1))
	{
		return false;
	}

	TestTrue(TEXT("The toast contains the binding diagnostic"), ContainsNotificationText(BindingWindows[0], Refusal.Messages[0].Message));
	const FStateTreePropertyPathBinding* Preserved = Editor::Bindings::FindBinding(*Fixture.EditorData, Target);
	if (!TestNotNull(TEXT("Refusal preserves the binding"), Preserved))
	{
		return false;
	}

	TestTrue(TEXT("Refusal preserves the original source"), Preserved->GetSourcePath() == FPropertyBindingPath(Fixture.SourceID, FName("Value")));
	const FPropertyBindingPath RefTarget(Fixture.TargetID, FName("StructRef"));
	FProperty* RefProperty = UStateTreeBindingExtensionTestInstance::StaticClass()->FindPropertyByName(FName("StructRef"));
	UE::PropertyBinding::FPropertyCreationDescriptor ProposedParameter;
	ProposedParameter.PropertyDesc = FPropertyBagPropertyDesc(FName("RefusedParameter"), RefProperty);
	Fixture.EditorData->OnPromotingToParameter(ProposedParameter.PropertyDesc);
	const FStateTreeEditorResult PromotionRefusal = Editor::Bindings::CanBindToNewParameter(
		*Fixture.EditorData, Fixture.Root->Parameters.ID, ProposedParameter, RefTarget);
	TInstancedStruct<FPropertyBindingBindableStructDescriptor> ParameterDesc;
	if (!TestTrue(TEXT("The promotion produces a diagnostic"), !PromotionRefusal.bSuccess && !PromotionRefusal.Messages.IsEmpty())
		|| !TestTrue(TEXT("The parameter scope exists"), Fixture.EditorData->GetBindableStructByID(Fixture.Root->Parameters.ID, ParameterDesc)))
	{
		return false;
	}

	TArray<TSharedRef<SWindow>> BeforePromotion;
	Notifications.GetWindows(BeforePromotion);
	const int32 ParameterCount = Fixture.Root->Parameters.Parameters.GetNumPropertiesInBag();
	TSharedRef<UE::PropertyBinding::FCachedBindingData> RefCached = PropertyBinding::CreateCachedBindingData(
		Fixture.EditorData, RefTarget, RefView->GetPropertyHandle(), Fixture.Descriptors);
	RefCached->PromoteToParameter(FName("RefusedParameter"), ParameterDesc, nullptr);
	const TArray<TSharedRef<SWindow>> PromotionWindows = GetNewNotificationWindows(BeforePromotion);
	if (!TestEqual(TEXT("Refused promotion creates one toast"), PromotionWindows.Num(), 1))
	{
		return false;
	}

	TestTrue(TEXT("The toast contains the promotion diagnostic"), ContainsNotificationText(PromotionWindows[0], PromotionRefusal.Messages[0].Message));
	TestEqual(TEXT("Refused promotion creates no parameter"), Fixture.Root->Parameters.Parameters.GetNumPropertiesInBag(), ParameterCount);
	TestNull(TEXT("Refused promotion creates no binding"), Editor::Bindings::FindBinding(*Fixture.EditorData, RefTarget));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeBindingFunctionReapplicationTest,
	"System.StateTree.BindingExtension.FunctionReapplication", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStateTreeBindingFunctionReapplicationTest::RunTest(const FString& Parameters)
{
	FScopedTestTransactor Transactions;
	if (!TestNotNull(TEXT("An isolated transaction buffer is available"), Transactions.Get()))
	{
		return false;
	}

	FBindingExtensionFixture Fixture;
	const FPropertyBindingPath Target(Fixture.TargetID, FName("TargetValue"));
	FStateTreeEditorPropertyBindings& Bindings = *Fixture.EditorData->GetPropertyEditorBindings();
	const FPropertyBindingPath FunctionSource = Bindings.AddFunctionBinding(FStateTreeBindingExtensionTestFunction::StaticStruct(),
		{FPropertyBindingPathSegment(FName("Result"))}, Target);
	const FPropertyBindingPath InputTarget(FunctionSource.GetStructID(), FName("Input"));
	const FPropertyBindingPath InputSource(Fixture.SourceID, FName("Value"));
	Bindings.AddBinding(InputSource, InputTarget);
	FStateTreePropertyPathBinding* RootBinding = Bindings.GetMutableBindings().FindByPredicate([&Target](const FStateTreePropertyPathBinding& Binding)
	{
		return Binding.GetTargetPath() == Target;
	});
	if (!TestNotNull(TEXT("The function binding exists"), RootBinding))
	{
		return false;
	}

	FStateTreeEditorNode* Function = RootBinding->GetMutablePropertyFunctionNode().GetPtr<FStateTreeEditorNode>();
	if (!TestNotNull(TEXT("The stored function node exists"), Function))
	{
		return false;
	}

	FStateTreeBindingExtensionTestFunctionInstance* Instance = Function->Instance.GetMutablePtr<FStateTreeBindingExtensionTestFunctionInstance>();
	if (!TestNotNull(TEXT("The function instance has the expected type"), Instance))
	{
		return false;
	}

	Instance->Result = 29;
	const FStateTreePropertyPathBinding Reapplication = *RootBinding;
	int32 Notifications = 0;
	const FDelegateHandle Handle = PropertyBinding::OnStateTreePropertyBindingChanged.AddLambda(
		[&Notifications](const FPropertyBindingPath&, const FPropertyBindingPath&)
		{
			++Notifications;
		});
	ON_SCOPE_EXIT
	{
		PropertyBinding::OnStateTreePropertyBindingChanged.Remove(Handle);
	};
	TestTrue(TEXT("A compatible stored function validates"), Editor::Bindings::CanBind(*Fixture.EditorData, Reapplication).bSuccess);
	TestTrue(TEXT("A compatible stored function can be reapplied"), Editor::Bindings::SetBinding(*Fixture.EditorData, Reapplication).bSuccess);
	const FStateTreePropertyPathBinding* Stored = Editor::Bindings::FindBinding(*Fixture.EditorData, Target);
	if (!TestTrue(TEXT("Reapplication preserves the stored graph object"), Stored == RootBinding))
	{
		return false;
	}

	TestTrue(TEXT("Reapplication preserves the function identity"), Stored->GetSourcePath() == FunctionSource);
	Function = RootBinding->GetMutablePropertyFunctionNode().GetPtr<FStateTreeEditorNode>();
	if (!TestNotNull(TEXT("Reapplication retains the function node"), Function))
	{
		return false;
	}

	Instance = Function->Instance.GetMutablePtr<FStateTreeBindingExtensionTestFunctionInstance>();
	if (!TestNotNull(TEXT("Reapplication retains the instance type"), Instance))
	{
		return false;
	}

	TestEqual(TEXT("Reapplication preserves instance values"), Instance->Result, 29);
	TestEqual(TEXT("Reapplication does not notify"), Notifications, 0);

	for (const bool bStaleOutputFlag : {true, false})
	{
		if (bStaleOutputFlag)
		{
			RootBinding->SetIsOutputBinding(true);
		}
		else
		{
			RootBinding->SetCompletionBinding(ETaskCompletionCondition::Succeeds);
		}

		TestTrue(TEXT("Reapplication validates despite stale stored metadata"), Editor::Bindings::CanBind(*Fixture.EditorData, Reapplication).bSuccess);
		if (!TestTrue(TEXT("Reapplication corrects stale stored metadata"), Editor::Bindings::SetBinding(*Fixture.EditorData, Reapplication).bSuccess))
		{
			return false;
		}

		RootBinding = Bindings.GetMutableBindings().FindByPredicate([&Target](const FStateTreePropertyPathBinding& Binding)
		{
			return Binding.GetTargetPath() == Target;
		});
		if (!TestNotNull(TEXT("Metadata correction retains the binding"), RootBinding))
		{
			return false;
		}

		TestFalse(TEXT("The corrected function remains an input binding"), RootBinding->IsOutputBinding());
		TestFalse(TEXT("The corrected function has no task-completion condition"), RootBinding->IsTaskCompletionBinding());
		TestTrue(TEXT("Metadata correction preserves the function identity"), RootBinding->GetSourcePath() == FunctionSource);
		Function = RootBinding->GetMutablePropertyFunctionNode().GetPtr<FStateTreeEditorNode>();
		if (!TestNotNull(TEXT("Metadata correction preserves the function node"), Function))
		{
			return false;
		}

		Instance = Function->Instance.GetMutablePtr<FStateTreeBindingExtensionTestFunctionInstance>();
		if (!TestNotNull(TEXT("Metadata correction preserves the instance type"), Instance))
		{
			return false;
		}

		TestEqual(TEXT("Metadata correction preserves function values"), Instance->Result, 29);
		TestEqual(TEXT("Metadata correction preserves the graph size"), Bindings.GetBindings().Num(), 2);
		const FStateTreePropertyPathBinding* PreservedInput = Editor::Bindings::FindBinding(*Fixture.EditorData, InputTarget);
		if (!TestNotNull(TEXT("Metadata correction preserves the function input"), PreservedInput))
		{
			return false;
		}

		TestTrue(TEXT("Metadata correction preserves the input source"), PreservedInput->GetSourcePath() == InputSource);
		TestEqual(TEXT("Metadata correction notifies once"), Notifications, 1);
		Notifications = 0;
	}

	Function->Node.InitializeAs<FStateTreeBindingExtensionTestChangedFunction>();
	Function->ReallocInstanceData(Fixture.EditorData);
	FStateTreeBindingExtensionTestChangedFunctionInstance* ChangedInstance = Function->Instance.GetMutablePtr<FStateTreeBindingExtensionTestChangedFunctionInstance>();
	if (!TestNotNull(TEXT("The stored function now has a vector output"), ChangedInstance))
	{
		return false;
	}

	const FVector ChangedValue(3.0, 4.0, 5.0);
	ChangedInstance->Result = ChangedValue;
	const FStateTreeEditorResult Validation = Editor::Bindings::CanBind(*Fixture.EditorData, Reapplication);
	TestFalse(TEXT("The changed output is incompatible"), Validation.bSuccess);
	TestFalse(TEXT("Incompatible reapplication explains the refusal"), Validation.Messages.IsEmpty());
	const FStateTreeEditorResult Write = Editor::Bindings::SetBinding(*Fixture.EditorData, Reapplication);
	TestFalse(TEXT("Reapplication refuses the changed output type"), Write.bSuccess);
	TestFalse(TEXT("The refused write returns a diagnostic"), Write.Messages.IsEmpty());
	if (!TestTrue(TEXT("Refusal preserves the stored graph object"), Editor::Bindings::FindBinding(*Fixture.EditorData, Target) == RootBinding))
	{
		return false;
	}

	TestTrue(TEXT("Refusal preserves the function identity"), RootBinding->GetSourcePath() == FunctionSource);
	Function = RootBinding->GetMutablePropertyFunctionNode().GetPtr<FStateTreeEditorNode>();
	if (!TestNotNull(TEXT("Refusal retains the function node"), Function))
	{
		return false;
	}

	ChangedInstance = Function->Instance.GetMutablePtr<FStateTreeBindingExtensionTestChangedFunctionInstance>();
	if (!TestNotNull(TEXT("Refusal retains the changed instance type"), ChangedInstance))
	{
		return false;
	}

	TestTrue(TEXT("Refusal preserves the changed instance value"), ChangedInstance->Result.Equals(ChangedValue));
	TestEqual(TEXT("Refusal does not notify"), Notifications, 0);
	TestEqual(TEXT("The root and its input binding remain"), Bindings.GetBindings().Num(), 2);
	const FStateTreePropertyPathBinding* Input = Editor::Bindings::FindBinding(*Fixture.EditorData, InputTarget);
	if (!TestNotNull(TEXT("The function input binding survives"), Input))
	{
		return false;
	}

	TestTrue(TEXT("The input still reads the original source"), Input->GetSourcePath() == InputSource);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeBindingClipboardGraphTest,
	"System.StateTree.BindingExtension.ClipboardFunctionGraph", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FStateTreeBindingClipboardGraphTest::RunTest(const FString& Parameters)
{
	FScopedTestTransactor Transactions;
	if (!TestNotNull(TEXT("An isolated transaction buffer is available"), Transactions.Get()))
	{
		return false;
	}

	FBindingExtensionFixture Fixture;
	const FPropertyBindingPath OriginalTarget(Fixture.TargetID, FName("TargetValue"));
	FStateTreeEditorPropertyBindings& Bindings = *Fixture.EditorData->GetPropertyEditorBindings();
	const FPropertyBindingPath FunctionSource = Bindings.AddFunctionBinding(FStateTreeBindingExtensionTestFunction::StaticStruct(),
		{FPropertyBindingPathSegment(FName("Result"))}, OriginalTarget);
	FStateTreeEditorNode* FunctionNode = Bindings.GetMutableBindings()[0].GetMutablePropertyFunctionNode().GetPtr<FStateTreeEditorNode>();
	if (!TestNotNull(TEXT("The original function instance exists"), FunctionNode))
	{
		return false;
	}

	FStateTreeBindingExtensionTestFunctionInstance* FunctionInstance = FunctionNode->Instance.GetMutablePtr<FStateTreeBindingExtensionTestFunctionInstance>();
	if (!TestNotNull(TEXT("The original function instance has the expected type"), FunctionInstance))
	{
		return false;
	}

	FunctionInstance->Result = 29;
	Bindings.AddBinding(FPropertyBindingPath(Fixture.SourceID, FName("Value")), FPropertyBindingPath(FunctionSource.GetStructID(), FName("Input")));
	const FStateTreePropertyPathBinding* Original = Editor::Bindings::FindBinding(*Fixture.EditorData, OriginalTarget);
	if (!TestNotNull(TEXT("The original graph exists"), Original))
	{
		return false;
	}

	UE::StateTreeEditor::FClipboardEditorData Clipboard;
	const FPropertyBindingBinding* OriginalPointer = Original;
	Clipboard.Append(Fixture.EditorData, MakeArrayView(&OriginalPointer, 1));
	Clipboard.ProcessBuffer(nullptr, Fixture.EditorData, Fixture.Root);
	if (!TestTrue(TEXT("The clipboard graph validates"), Clipboard.IsValid())
		|| !TestEqual(TEXT("The clipboard contains root and input bindings"), Clipboard.GetBindingsInBuffer().Num(), 2))
	{
		return false;
	}

	const FGuid PastedTargetID = Fixture.Root->AddTask<FStateTreeBindingExtensionTestTask>().ID;
	const FPropertyBindingPath PastedTarget(PastedTargetID, FName("TargetValue"));
	int32 RootNotifications = 0;
	int32 BindingNotifications = 0;
	bool bNotifiedWithCompleteGraph = false;
	const FDelegateHandle NotificationHandle = PropertyBinding::OnStateTreePropertyBindingChanged.AddLambda(
		[&Fixture, &PastedTarget, &RootNotifications, &BindingNotifications, &bNotifiedWithCompleteGraph](const FPropertyBindingPath& SourcePath, const FPropertyBindingPath& TargetPath)
		{
			++BindingNotifications;
			if (TargetPath == PastedTarget)
			{
				++RootNotifications;
				bNotifiedWithCompleteGraph = Editor::Bindings::FindBinding(*Fixture.EditorData,
					FPropertyBindingPath(SourcePath.GetStructID(), FName("Input"))) != nullptr;
			}
		});
	ON_SCOPE_EXIT
	{
		PropertyBinding::OnStateTreePropertyBindingChanged.Remove(NotificationHandle);
	};
	TestTrue(TEXT("The processed clipboard graph is imported"),
		Editor::Bindings::ImportBindings(*Fixture.EditorData, Clipboard.GetBindingsInBuffer(), PastedTarget).bSuccess);
	TestEqual(TEXT("The imported root notifies once"), RootNotifications, 1);
	TestTrue(TEXT("The complete input graph exists before notification"), bNotifiedWithCompleteGraph);
	const FStateTreePropertyPathBinding* Pasted = Editor::Bindings::FindBinding(*Fixture.EditorData, PastedTarget);
	if (!TestNotNull(TEXT("The pasted root binding exists"), Pasted))
	{
		return false;
	}

	const FStateTreeEditorNode* PastedNode = Pasted->GetPropertyFunctionNode().GetPtr<FStateTreeEditorNode>();
	if (!TestNotNull(TEXT("The pasted root retains its function instance"), PastedNode))
	{
		return false;
	}

	const FStateTreeBindingExtensionTestFunctionInstance* PastedInstance = PastedNode->Instance.GetPtr<FStateTreeBindingExtensionTestFunctionInstance>();
	if (!TestNotNull(TEXT("The pasted function instance retains its type"), PastedInstance))
	{
		return false;
	}

	TestEqual(TEXT("Clipboard import preserves function instance data"), PastedInstance->Result, 29);
	TestNotEqual(TEXT("Clipboard processing allocates a new function identity"), Pasted->GetSourcePath().GetStructID(), FunctionSource.GetStructID());
	const FStateTreePropertyPathBinding* Input = Editor::Bindings::FindBinding(*Fixture.EditorData,
		FPropertyBindingPath(Pasted->GetSourcePath().GetStructID(), FName("Input")));
	if (!TestNotNull(TEXT("The pasted function retains its input graph"), Input))
	{
		return false;
	}

	TestTrue(TEXT("The function input still reads the original task"), Input->GetSourcePath() == FPropertyBindingPath(Fixture.SourceID, FName("Value")));
	const FPropertyBindingPath PastedInput = Input->GetTargetPath();
	const int32 BindingCountBeforeReplacement = Bindings.GetBindings().Num();
	TestTrue(TEXT("Import accepts a target borrowed from the collection being replaced"),
		Editor::Bindings::ImportBindings(*Fixture.EditorData, Clipboard.GetBindingsInBuffer(), Pasted->GetTargetPath()).bSuccess);
	TestEqual(TEXT("Replacement does not duplicate root or input bindings"), Bindings.GetBindings().Num(), BindingCountBeforeReplacement);
	TestNotNull(TEXT("Replacement retains the pasted root"), Editor::Bindings::FindBinding(*Fixture.EditorData, PastedTarget));
	TestNotNull(TEXT("Replacement retains the pasted input"), Editor::Bindings::FindBinding(*Fixture.EditorData, PastedInput));
	TestNotNull(TEXT("Replacement preserves the unrelated original root"), Editor::Bindings::FindBinding(*Fixture.EditorData, OriginalTarget));
	TestNotNull(TEXT("Replacement preserves the unrelated original input"), Editor::Bindings::FindBinding(*Fixture.EditorData,
		FPropertyBindingPath(FunctionSource.GetStructID(), FName("Input"))));
	TestEqual(TEXT("Replacement notifies the root once more"), RootNotifications, 2);
	TestTrue(TEXT("Replacement notification observes the complete graph"), bNotifiedWithCompleteGraph);

	const FGuid OtherTargetID = Fixture.Root->AddTask<FStateTreeBindingExtensionTestTask>().ID;
	const FPropertyBindingPath OtherTarget(OtherTargetID, FName("TargetValue"));
	const int32 PreviousNotificationCount = BindingNotifications;
	const int32 PreviousBindingCount = Bindings.GetBindings().Num();
	const FStateTreeEditorResult ReusedImport = Editor::Bindings::ImportBindings(*Fixture.EditorData, Clipboard.GetBindingsInBuffer(), OtherTarget);
	TestFalse(TEXT("Another target cannot reuse a processed graph's function identities"), ReusedImport.bSuccess);
	TestFalse(TEXT("The collision returns a diagnostic"), ReusedImport.Messages.IsEmpty());
	TestNull(TEXT("Refused import leaves the other target unbound"), Editor::Bindings::FindBinding(*Fixture.EditorData, OtherTarget));
	TestEqual(TEXT("Refused import preserves the binding count"), Bindings.GetBindings().Num(), PreviousBindingCount);
	TestEqual(TEXT("Refused import does not notify"), BindingNotifications, PreviousNotificationCount);
	Pasted = Editor::Bindings::FindBinding(*Fixture.EditorData, PastedTarget);
	Input = Editor::Bindings::FindBinding(*Fixture.EditorData, PastedInput);
	if (!TestNotNull(TEXT("Refused import preserves the pasted root"), Pasted)
		|| !TestNotNull(TEXT("Refused import preserves the pasted input"), Input))
	{
		return false;
	}

	TestTrue(TEXT("Refused import preserves the function identity"), Pasted->GetSourcePath().GetStructID() == PastedInput.GetStructID());
	TestTrue(TEXT("Refused import preserves the input source"), Input->GetSourcePath() == FPropertyBindingPath(Fixture.SourceID, FName("Value")));
	PastedNode = Pasted->GetPropertyFunctionNode().GetPtr<FStateTreeEditorNode>();
	if (!TestNotNull(TEXT("Refused import preserves the function node"), PastedNode))
	{
		return false;
	}

	PastedInstance = PastedNode->Instance.GetPtr<FStateTreeBindingExtensionTestFunctionInstance>();
	if (!TestNotNull(TEXT("Refused import preserves the function instance"), PastedInstance))
	{
		return false;
	}

	TestEqual(TEXT("Refused import preserves the function value"), PastedInstance->Result, 29);
	return true;
}

} // namespace UE::StateTree::Tests

#endif // WITH_DEV_AUTOMATION_TESTS
