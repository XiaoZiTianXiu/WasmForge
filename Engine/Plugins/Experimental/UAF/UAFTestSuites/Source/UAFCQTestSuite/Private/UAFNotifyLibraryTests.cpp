// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"
#include "UAFNotifyLibraryTestTypes.h"

#include "Animation/AnimNotifies/AnimNotifyState.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimTypes.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Notify/UAFNotifyLibrary.h"
#include "Templates/SubclassOf.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/UAFInputVariableReference.h"

TEST_CLASS(FUAFNotifyLibraryTests, "Animation.UAF.Notify.Library")
{
	const FName TargetVariableName = FName("BackFloorTransform");
	const FName OtherVariableName = FName("FrontFloorTransform");

	TStrongObjectPtr<UAnimSequence> Sequence;

	BEFORE_EACH()
	{
		Sequence.Reset(NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient));
	}

	AFTER_EACH()
	{
		Sequence.Reset();
	}

	// Unqualified references skip the guid lookup, so no asset needs to declare the variable.
	static FUAFPropertyBinding MakeVariableBinding(FName InVariableName, EUAFBindingSourceType InSourceType = EUAFBindingSourceType::Variable)
	{
		FUAFPropertyBinding Binding;
		Binding.SourceType = InSourceType;
		Binding.SourceVariable = FAnimNextVariableReference::FromNameUnqualified(InVariableName, GetTransientPackage());
		return Binding;
	}

	static FUAFPropertyBinding MakeFunctionBinding()
	{
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Function;
		return Binding;
	}

	static FUAFInputVariableReference MakeTargetVariable(FName InVariableName)
	{
		return FUAFInputVariableReference(FAnimNextVariableReference::FromNameUnqualified(InVariableName, GetTransientPackage()));
	}

	// Per-track notify-state instances live on FAnimNotifyEvent::NotifyStateClass, an Instanced field despite the name.
	template<typename NotifyType>
	NotifyType* AddNotifyState(float InStart, float InDuration)
	{
		NotifyType* NotifyState = NewObject<NotifyType>(Sequence.Get(), NAME_None, RF_Transient);
		FAnimNotifyEvent& Event = Sequence->Notifies.AddDefaulted_GetRef();
		Event.NotifyName = NotifyType::StaticClass()->GetFName();
		Event.NotifyStateClass = NotifyState;
		Event.SetTime(InStart);
		Event.SetDuration(InDuration);
		return NotifyState;
	}

	void AddPointNotify(float InTime)
	{
		FAnimNotifyEvent& Event = Sequence->Notifies.AddDefaulted_GetRef();
		Event.NotifyName = FName("Point");
		Event.SetTime(InTime);
	}

	TArray<FUAFNotifyWindow> Query(FName InVariableName, TSubclassOf<UAnimNotifyState> InNotifyClass = nullptr) const
	{
		TArray<FUAFNotifyWindow> Windows;
		UUAFNotifyLibrary::GetNotifyWindowsBoundToVariable(Sequence.Get(), MakeTargetVariable(InVariableName), InNotifyClass, Windows);
		return Windows;
	}

	TEST_METHOD(NullAnimation_ClearsOutput)
	{
		TArray<FUAFNotifyWindow> Windows;
		Windows.AddDefaulted();

		UUAFNotifyLibrary::GetNotifyWindowsBoundToVariable(nullptr, MakeTargetVariable(TargetVariableName), nullptr, Windows);
		ASSERT_THAT(IsTrue(Windows.IsEmpty()));
	}

	TEST_METHOD(EmptyVariable_ClearsOutput)
	{
		AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.1f, 0.5f)->AlignTransform.SetBinding(MakeVariableBinding(TargetVariableName));

		TArray<FUAFNotifyWindow> Windows;
		Windows.AddDefaulted();

		UUAFNotifyLibrary::GetNotifyWindowsBoundToVariable(Sequence.Get(), FUAFInputVariableReference(), nullptr, Windows);
		ASSERT_THAT(IsTrue(Windows.IsEmpty()));
	}

	TEST_METHOD(TopLevelVariableBinding_MatchesWithAuthoredTimes)
	{
		UUAFNotifyLibraryTestNotifyState* NotifyState = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.25f, 0.5f);
		NotifyState->AlignTransform.SetBinding(MakeVariableBinding(TargetVariableName));

		const TArray<FUAFNotifyWindow> Windows = Query(TargetVariableName);
		ASSERT_THAT(AreEqual(1, Windows.Num()));
		ASSERT_THAT(IsTrue(Windows[0].NotifyState == NotifyState));
		ASSERT_THAT(IsNear(0.25f, Windows[0].StartTime, UE_KINDA_SMALL_NUMBER));
		ASSERT_THAT(IsNear(0.75f, Windows[0].EndTime, UE_KINDA_SMALL_NUMBER));
	}

	TEST_METHOD(NestedStructBinding_Matches)
	{
		AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f)->Settings.TargetTransform.SetBinding(MakeVariableBinding(TargetVariableName));

		ASSERT_THAT(AreEqual(1, Query(TargetVariableName).Num()));
	}

	TEST_METHOD(ArrayElementBinding_Matches)
	{
		UUAFNotifyLibraryTestNotifyState* NotifyState = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f);
		NotifyState->Weights.AddDefaulted();
		NotifyState->Weights.AddDefaulted_GetRef().SetBinding(MakeVariableBinding(TargetVariableName));

		ASSERT_THAT(AreEqual(1, Query(TargetVariableName).Num()));
	}

	TEST_METHOD(SubPropertyBinding_Matches)
	{
		AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f)->AlignTransform.SetBinding(MakeVariableBinding(TargetVariableName, EUAFBindingSourceType::SubProperty));

		ASSERT_THAT(AreEqual(1, Query(TargetVariableName).Num()));
	}

	TEST_METHOD(ConstantAndFunctionBindings_DoNotMatch)
	{
		UUAFNotifyLibraryTestNotifyState* Constant = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f);
		Constant->AlignTransform.SetConstantValue(FTransform::Identity);

		UUAFNotifyLibraryTestNotifyState* Function = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f);
		Function->AlignTransform.SetBinding(MakeFunctionBinding());

		ASSERT_THAT(IsTrue(Query(TargetVariableName).IsEmpty()));
	}

	TEST_METHOD(VariableNameComparison_IsCaseInsensitiveAndWholeName)
	{
		AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f)->AlignTransform.SetBinding(MakeVariableBinding(TargetVariableName));

		ASSERT_THAT(AreEqual(1, Query(FName("backfloortransform")).Num()));
		ASSERT_THAT(IsTrue(Query(FName("BackFloor")).IsEmpty()));
		ASSERT_THAT(IsTrue(Query(OtherVariableName).IsEmpty()));
	}

	TEST_METHOD(ClassFilter_IncludesSubclassesAndExcludesOthers)
	{
		UUAFNotifyLibraryTestNotifyState* Base = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f);
		Base->AlignTransform.SetBinding(MakeVariableBinding(TargetVariableName));

		UUAFNotifyLibraryTestDerivedNotifyState* Derived = AddNotifyState<UUAFNotifyLibraryTestDerivedNotifyState>(1.f, 1.f);
		Derived->AlignTransform.SetBinding(MakeVariableBinding(TargetVariableName));

		UUAFNotifyLibraryTestOtherNotifyState* Other = AddNotifyState<UUAFNotifyLibraryTestOtherNotifyState>(2.f, 1.f);
		Other->OtherTransform.SetBinding(MakeVariableBinding(TargetVariableName));

		ASSERT_THAT(AreEqual(3, Query(TargetVariableName).Num()));
		ASSERT_THAT(AreEqual(3, Query(TargetVariableName, UUAFAnimNotifyState::StaticClass()).Num()));

		const TArray<FUAFNotifyWindow> BaseAndDerived = Query(TargetVariableName, UUAFNotifyLibraryTestNotifyState::StaticClass());
		ASSERT_THAT(AreEqual(2, BaseAndDerived.Num()));
		ASSERT_THAT(IsTrue(BaseAndDerived[0].NotifyState == Base));
		ASSERT_THAT(IsTrue(BaseAndDerived[1].NotifyState == Derived));

		const TArray<FUAFNotifyWindow> DerivedOnly = Query(TargetVariableName, UUAFNotifyLibraryTestDerivedNotifyState::StaticClass());
		ASSERT_THAT(AreEqual(1, DerivedOnly.Num()));
		ASSERT_THAT(IsTrue(DerivedOnly[0].NotifyState == Derived));

		const TArray<FUAFNotifyWindow> OtherOnly = Query(TargetVariableName, UUAFNotifyLibraryTestOtherNotifyState::StaticClass());
		ASSERT_THAT(AreEqual(1, OtherOnly.Num()));
		ASSERT_THAT(IsTrue(OtherOnly[0].NotifyState == Other));
	}

	TEST_METHOD(PointNotifiesAndUnboundStates_AreSkipped)
	{
		AddPointNotify(0.f);
		AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f);
		AddNotifyState<UUAFNotifyLibraryTestNotifyState>(1.f, 1.f)->AlignTransform.SetBinding(MakeVariableBinding(OtherVariableName));
		UUAFNotifyLibraryTestNotifyState* Bound = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(2.f, 1.f);
		Bound->AlignTransform.SetBinding(MakeVariableBinding(TargetVariableName));

		const TArray<FUAFNotifyWindow> Windows = Query(TargetVariableName);
		ASSERT_THAT(AreEqual(1, Windows.Num()));
		ASSERT_THAT(IsTrue(Windows[0].NotifyState == Bound));
	}

	TEST_METHOD(Results_KeepNotifyOrder)
	{
		// Authored out of time order on purpose: results follow the Notifies array, not the timeline.
		UUAFNotifyLibraryTestNotifyState* Second = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(2.f, 0.5f);
		Second->Settings.TargetTransform.SetBinding(MakeVariableBinding(TargetVariableName));
		UUAFNotifyLibraryTestNotifyState* First = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 0.5f);
		First->AlignTransform.SetBinding(MakeVariableBinding(TargetVariableName));

		const TArray<FUAFNotifyWindow> Windows = Query(TargetVariableName);
		ASSERT_THAT(AreEqual(2, Windows.Num()));
		ASSERT_THAT(IsTrue(Windows[0].NotifyState == Second));
		ASSERT_THAT(IsNear(2.5f, Windows[0].EndTime, UE_KINDA_SMALL_NUMBER));
		ASSERT_THAT(IsTrue(Windows[1].NotifyState == First));
		ASSERT_THAT(IsNear(0.5f, Windows[1].EndTime, UE_KINDA_SMALL_NUMBER));
	}

	TEST_METHOD(IsNotifyBoundToVariable_HandlesNullNotifyAndEmptyName)
	{
		UUAFNotifyLibraryTestNotifyState* NotifyState = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f);
		NotifyState->Settings.Disable.SetBinding(MakeVariableBinding(TargetVariableName));

		ASSERT_THAT(IsTrue(UUAFNotifyLibrary::IsNotifyBoundToVariable(NotifyState, TargetVariableName)));
		ASSERT_THAT(IsFalse(UUAFNotifyLibrary::IsNotifyBoundToVariable(NotifyState, NAME_None)));
		ASSERT_THAT(IsFalse(UUAFNotifyLibrary::IsNotifyBoundToVariable(nullptr, TargetVariableName)));
	}

	TEST_METHOD(ForEachBindable_VisitsEveryBindableOnceAndStopsOnRequest)
	{
		UUAFNotifyLibraryTestNotifyState* NotifyState = AddNotifyState<UUAFNotifyLibraryTestNotifyState>(0.f, 1.f);
		NotifyState->Weights.AddDefaulted();
		NotifyState->Weights.AddDefaulted();

		TArray<const FBindableValueBase*> Visited;
		UE::UAF::Notify::ForEachBindable(*NotifyState, [&Visited](const FBindableValueBase& InBindable, const FProperty& /*InProperty*/)
		{
			Visited.Add(&InBindable);
			return true;
		});

		const FBindableValueBase* Expected[] =
		{
			&NotifyState->AlignTransform,
			&NotifyState->Settings.TargetTransform,
			&NotifyState->Settings.Disable,
			&NotifyState->Weights[0],
			&NotifyState->Weights[1],
		};
		ASSERT_THAT(AreEqual(static_cast<int32>(UE_ARRAY_COUNT(Expected)), Visited.Num()));
		for (const FBindableValueBase* Bindable : Expected)
		{
			ASSERT_THAT(IsTrue(Visited.Contains(Bindable)));
		}

		int32 NumVisitedBeforeStop = 0;
		UE::UAF::Notify::ForEachBindable(*NotifyState, [&NumVisitedBeforeStop](const FBindableValueBase& /*InBindable*/, const FProperty& /*InProperty*/)
		{
			++NumVisitedBeforeStop;
			return false;
		});
		ASSERT_THAT(AreEqual(1, NumVisitedBeforeStop));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
