// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for UAF Chooser tables and the UAF Chooser Player (plan rows G3-07x..G3-10x).
// Table semantics are evaluated directly against a headless FUAFAssetInstance holding Shared Variables (the same
// context the UAF Chooser Player builds). Player behaviour runs a transient System (Chooser Player desc -> Run Anim
// Node -> Write System Output) and reads which sequence plays from a marker curve on the output pose.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "CQTest.h"
#include "UAFStateTreeChooserHarness.h"
#include "UAFChooserTestTypes.h"

#include "AnimNode/AnimNodeResult.h"
#include "AnimNode/UAFChooserPlayerNode.h"
#include "Animation/BlendSpace.h"
#include "BlendSpaceController.h"
#include "BlendSpaceScriptingLibrary.h"
#include "BoolColumn.h"
#include "Chooser.h"
#include "ChooserParameters.h"
#include "EnumColumn.h"
#include "FloatDistanceColumn.h"
#include "FloatRangeColumn.h"
#include "GameplayTagColumn.h"
#include "GameplayTagsManager.h"
#include "HAL/IConsoleManager.h"
#include "IObjectChooser.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Guid.h"
#include "ObjectChooser_Asset.h"
#include "ObjectTools.h"
#include "OutputFloatColumn.h"
#include "RandomizeColumn.h"
#include "Tests/EnsureScope.h"
#include "UAFAnimChooser.h"
#include "UAFAssetInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodes/UAFBlendSpacePlayerNode.h"
#include "UObject/Package.h"
#include "Animation/BlendSpace1D.h"
#include "AnimNode/UAFProxyPlayerNode.h"
#include "Animation/MirrorDataTable.h"
#include "NotifyHandlerTestTypes.h"
#include "UAF/Notify/UAFNotifyAssetInfo.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "LookupProxy.h"
#include "Engine/UserDefinedEnum.h"
#include "Kismet2/EnumEditorUtils.h"
#include "Misc/TransactionObjectEvent.h"
#include "OutputBoolColumn.h"
#include "ProxyAsset.h"
#include "ProxyTable.h"

#include <atomic>

namespace UE::UAF::Coverage::Chooser
{
	using namespace UE::UAF::Coverage::StateTreeChooserHarness;

	// Overrides Core.System HandleEnsurePercent while in scope. Ensures are only handled with that probability (FMath::FRand),
	// so 100 makes a provoked ensure reach the ensure handler on every run.
	struct FCoverageScopedHandleEnsurePercent
	{
		explicit FCoverageScopedHandleEnsurePercent(float InPercent)
		{
			bHadValue = GConfig->GetFloat(TEXT("Core.System"), TEXT("HandleEnsurePercent"), PreviousPercent, GEngineIni);
			GConfig->SetFloat(TEXT("Core.System"), TEXT("HandleEnsurePercent"), InPercent, GEngineIni);
			FPlatformMisc::UpdateHotfixableEnsureSettings();
		}
		~FCoverageScopedHandleEnsurePercent()
		{
			if (bHadValue)
			{
				GConfig->SetFloat(TEXT("Core.System"), TEXT("HandleEnsurePercent"), PreviousPercent, GEngineIni);
			}
			else
			{
				GConfig->RemoveKey(TEXT("Core.System"), TEXT("HandleEnsurePercent"), GEngineIni);
			}
			FPlatformMisc::UpdateHotfixableEnsureSettings();
		}
		float PreviousPercent = 100.0f;
		bool bHadValue = false;
	};

	// Makes a provoked ensure deterministic while in scope: ensure / ensureMsgf report once per session, so all ensures are
	// re-armed, and every failed ensure is handled instead of a sampled percentage. A re-armed ensure fires once more, however
	// often its condition fails.
	struct FCoverageScopedRearmedEnsures
	{
		FCoverageScopedRearmedEnsures()
		{
			// Goes through the console command because the ResetEnsureState function is not available in every stream
			// that this file is merged to.
			IConsoleObject* ConsoleObject = IConsoleManager::Get().FindConsoleObject(TEXT("core.ResetEnsureState"));
			if (IConsoleCommand* ResetCommand = ConsoleObject ? ConsoleObject->AsCommand() : nullptr)
			{
				ResetCommand->Execute(TArray<FString>(), nullptr, *GLog);
			}
		}
		FCoverageScopedHandleEnsurePercent AlwaysHandle{100.0f};
	};

	// Message of FUAFAnimNodeFactory::CreateUAFAnimNodeFromObject's ensure for an object type with no registered factory
	inline const TCHAR* const UnsupportedObjectEnsure = TEXT("Unsupported object type");

	// Expression of FUAFChooserPlayerNodeBase::ChooseNewAnimation's ensure when the factory returned no child instance
	inline const ANSICHAR* const NoTargetChildEnsure = "TargetChild";

	// Ensures handled while a refused object is chosen: the factory's Unsupported object type ensure, then the player node's
	// ensure(TargetChild) for the null child it got back
	struct FRefusalEnsures
	{
		int32 Unsupported = 0;
		int32 NoTargetChild = 0;

		FRefusalEnsures& operator+=(const FRefusalEnsures& InOther)
		{
			Unsupported += InOther.Unsupported;
			NoTargetChild += InOther.NoTargetChild;
			return *this;
		}
	};

	// Ticks InRunner InCount times and returns how many refusal ensures were handled. A handled ensure is swallowed before
	// FDebug::EnsureFailed logs or reports it; any other ensure is reported as usual and fails the test.
	// The ensure handler is thread_local and the System runs on a task thread, so an FEnsureScope is opened and closed by tasks
	// around the PrePhysics event (pre and post tasks run in the same tick function call, so on the same thread).
	inline FRefusalEnsures TickHandlingRefusal(FCoverageRunner& InRunner, float InDeltaTime, int32 InCount)
	{
		TSharedRef<std::atomic<int32>> Unsupported = MakeShared<std::atomic<int32>>(0);
		TSharedRef<std::atomic<int32>> NoTargetChild = MakeShared<std::atomic<int32>>(0);
		for (int32 Index = 0; Index < InCount; ++Index)
		{
			TSharedRef<TUniquePtr<FEnsureScope>> Scope = MakeShared<TUniquePtr<FEnsureScope>>();
			InRunner.UAFComponent->GetSystemReference().QueueTask(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName,
				[Scope, Unsupported, NoTargetChild](const UE::UAF::FModuleTaskContext&)
				{
					*Scope = MakeUnique<FEnsureScope>([Unsupported, NoTargetChild](const FEnsureHandlerArgs& InArgs)
					{
						if (InArgs.Message != nullptr && FCString::Strstr(InArgs.Message, UnsupportedObjectEnsure) != nullptr)
						{
							++*Unsupported;
							return true;
						}
						if (InArgs.Expression != nullptr && FCStringAnsi::Strcmp(InArgs.Expression, NoTargetChildEnsure) == 0)
						{
							++*NoTargetChild;
							return true;
						}
						return false;
					});
				}, UE::UAF::ETaskRunLocation::Before);
			InRunner.UAFComponent->GetSystemReference().QueueTask(FRigUnit_AnimNextPrePhysicsEvent::DefaultEventName,
				[Scope](const UE::UAF::FModuleTaskContext&)
				{
					Scope->Reset();
				}, UE::UAF::ETaskRunLocation::After);
			InRunner.Tick(InDeltaTime);
		}
		return FRefusalEnsures{ Unsupported->load(), NoTargetChild->load() };
	}

	// Serial number of the System's output pose: advances once per tick that wrote an output pose
	inline uint32 OutputPoseSerial(const FCoverageRunner& InRunner)
	{
		uint32 Serial = 0;
		InRunner.UAFComponent->GetSystemReference().ReadComponent<FUAFSystemOutputComponent>([&Serial](TConstStructView<FUAFSystemOutputComponent> InView)
		{
			Serial = InView.Get().GetCurrentPoseSerialNumber();
		});
		return Serial;
	}

	// Headless instance of a Shared Variables asset: the variable context a UAF chooser evaluates against.
	struct FCoverageVariables
	{
		UUAFSharedVariables* SV = nullptr;
		TUniquePtr<FUAFAssetInstance> Instance;

		void Init(UUAFSharedVariables* InSV)
		{
			SV = InSV;
			Instance = MakeUnique<FUAFAssetInstance>(InSV, nullptr);
		}

		bool SetFloat(const TCHAR* InName, float InValue) const
		{
			return Instance->SetVariable(FAnimNextVariableReference::FromName(InName, SV), InValue) == EPropertyBagResult::Success;
		}

		bool SetBool(const TCHAR* InName, bool bInValue) const
		{
			return Instance->SetVariable(FAnimNextVariableReference::FromName(InName, SV), bInValue) == EPropertyBagResult::Success;
		}

		bool SetGait(const TCHAR* InName, EUAFGait InValue) const
		{
			const uint8 Byte = static_cast<uint8>(InValue);
			return Instance->SetVariable(FAnimNextVariableReference::FromName(InName, SV), GaitType(), TConstArrayView<uint8>(&Byte, 1)) == EPropertyBagResult::Success;
		}
	};

	// Evaluates InTable the way the UAF Chooser Player does (variables owner first), returning the first result.
	inline UObject* Evaluate(const UChooserTable* InTable, FUAFAssetInstance& InInstance, FUAFChooserContext* InExtra = nullptr,
		FRandomStream* InStream = nullptr, FObjectChooserBase::EIteratorStatus* OutStatus = nullptr)
	{
		FChooserEvaluationContext Context;
		Context.AddStructParam(InInstance);
		if (InExtra)
		{
			Context.AddStructParam(*InExtra);
		}
		Context.RandomStream = InStream;

		UObject* Result = nullptr;
		const FObjectChooserBase::EIteratorStatus Status = UChooserTable::EvaluateChooser(Context, InTable,
			FObjectChooserBase::FObjectChooserIteratorCallback::CreateLambda([&Result](UObject* InResult)
			{
				Result = InResult;
				return FObjectChooserBase::EIteratorStatus::Stop;
			}));
		if (OutStatus)
		{
			*OutStatus = Status;
		}
		return Result;
	}

	inline FGameplayTag CovTag(const TCHAR* InName)
	{
		return UGameplayTagsManager::Get().AddNativeGameplayTag(FName(InName));
	}

	// 1D blend space with InClip at both ends of the axis (so any sample point plays InClip)
	inline UBlendSpace* MakeTestBlendSpace(USkeleton* InSkeleton, UAnimSequence* InClip)
	{
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/UAFChooserTests/BS_%s"), *FGuid::NewGuid().ToString(EGuidFormats::Short)));
		UBlendSpace1D* BlendSpace = NewObject<UBlendSpace1D>(Package, NAME_None, RF_Public | RF_Transactional);
		BlendSpace->SetSkeleton(InSkeleton);
		UBlendSpaceController* Controller = UBlendSpaceScriptingLibrary::GetController(BlendSpace);
		Controller->AddAnimationSample(InClip, FVector(0.0, 0.0, 0.0), false);
		Controller->AddAnimationSample(InClip, FVector(100.0, 0.0, 0.0), false);
		return BlendSpace;
	}

	// AnimNode result holding a Blend Space Player desc for InBlendSpace
	inline FInstancedStruct MakeBlendSpacePlayerResult(UBlendSpace* InBlendSpace)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<UE::UAF::FUAFBlendSpacePlayerNodeDesc>();
		UE::UAF::FUAFBlendSpacePlayerNodeDesc& Player = Desc.GetMutable<UE::UAF::FUAFBlendSpacePlayerNodeDesc>();
		Player.BlendSpace.SetConstantValue(InBlendSpace);
		Player.XAxisSamplePoint = 50.0f;

		FInstancedStruct Result;
		Result.InitializeAs(UE::UAF::Chooser::FAnimNodeResult::StaticStruct());
		Result.GetMutable<UE::UAF::Chooser::FAnimNodeResult>().NodeData.SetBase(Desc);
		return Result;
	}

	inline void AddBlendSpacePlayerRow(UChooserTable* InTable, UBlendSpace* InBlendSpace)
	{
		InTable->ResultsStructs.Add(MakeBlendSpacePlayerResult(InBlendSpace));
		InTable->DisabledRows.Add(false);
	}

TEST_CLASS(FUAFChooserTests, "Animation.UAF.Coverage.Chooser")
{
	TArray<TWeakObjectPtr<UObject>> CreatedAssets;

	AFTER_EACH()
	{
		UE::UAF::Tests::FUtils::CleanupAfterTests();
		// Reverse creation order, so importers go before the Shared Variables they import
		for (int32 Index = CreatedAssets.Num() - 1; Index >= 0; --Index)
		{
			if (UObject* Object = CreatedAssets[Index].Get())
			{
				ObjectTools::DeleteSingleObject(Object, /*bPerformReferenceCheck*/ false);
			}
		}
		CreatedAssets.Reset();
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	template<typename T>
	T* Track(T* InObject)
	{
		if (InObject)
		{
			CreatedAssets.Add(InObject);
		}
		return InObject;
	}

	// Shared Variables with Gait (enum), Speed (float) and Flag (bool), compiled.
	UUAFSharedVariables* MakeChooserVariables(const TCHAR* InName, float InSpeedDefault = 0.0f)
	{
		UUAFSharedVariables* SV = Track(CreateSharedVariables(InName));
		if (SV == nullptr)
		{
			return nullptr;
		}
		const FString SpeedDefault = FString::SanitizeFloat(InSpeedDefault);
		if (!AddVar(SV, TEXT("Gait"), GaitType(), TEXT("Walk"))
			|| !AddVar(SV, TEXT("Speed"), FAnimNextParamType::GetType<float>(), *SpeedDefault)
			|| !AddVar(SV, TEXT("Flag"), FAnimNextParamType::GetType<bool>(), TEXT("false")))
		{
			return nullptr;
		}
		UUAFRigVMAssetLibrary::RecompileVM(SV);
		return SV;
	}

	// CovID: G3-077 - Selection order: disabled rows skipped, filters left to right, scoring lowest cost, else first row
	TEST_METHOD(Selection_DisabledFiltersScoringFirstRow)
	{
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_Selection"));
		ASSERT_THAT(IsNotNull(SV));
		FCoverageVariables Vars;
		Vars.Init(SV);

		UUAFAnimChooserTable* Table = NewChooserTable();
		UObject* Disabled = NewResultMarker();
		UObject* RunA = NewResultMarker();
		UObject* RunB = NewResultMarker();
		UObject* Walk = NewResultMarker();
		AddAssetRow(Table, Disabled, /*bDisabled=*/true);
		AddAssetRow(Table, RunA);
		AddAssetRow(Table, RunB);
		AddAssetRow(Table, Walk);

		FEnumColumn& GaitColumn = AddColumn<FEnumColumn>(Table);
		GaitColumn.InputValue = MakeAnimParam<FEnumAnimProperty>(SV, TEXT("Gait"));
		GaitColumn.RowValues = { EnumCell(EUAFGait::Walk, EEnumColumnCellValueComparison::MatchAny), EnumCell(EUAFGait::Run), EnumCell(EUAFGait::Run), EnumCell(EUAFGait::Walk) };

		FFloatRangeColumn& SpeedColumn = AddColumn<FFloatRangeColumn>(Table);
		SpeedColumn.InputValue = MakeAnimParam<FFloatAnimProperty>(SV, TEXT("Speed"));
		SpeedColumn.RowValues = { Range(0, 0, true, true), Range(0, 500), Range(0, 500), Range(0, 500) };

		// No scoring: the first surviving enabled row wins (the disabled row passes every filter but is never returned)
		ASSERT_THAT(IsTrue(Vars.SetGait(TEXT("Gait"), EUAFGait::Run)));
		ASSERT_THAT(IsTrue(Vars.SetFloat(TEXT("Speed"), 100.0f)));
		ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == RunA, TEXT("First surviving row")));
		ASSERT_THAT(IsTrue(Vars.SetGait(TEXT("Gait"), EUAFGait::Walk)));
		ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == Walk, TEXT("Enum filter selects the Walk row")));

		// Filters run left to right: a value outside every enabled Speed range leaves no row
		ASSERT_THAT(IsTrue(Vars.SetFloat(TEXT("Speed"), 900.0f)));
		ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == nullptr, TEXT("No fallback: nothing returned, disabled row still skipped")));

		// Scoring: lowest cost wins regardless of row order
		FFloatDistanceColumn& Score = AddColumn<FFloatDistanceColumn>(Table);
		Score.InputValue = MakeAnimParam<FFloatAnimProperty>(SV, TEXT("Speed"));
		Score.MaxDistance = 1000.0;
		Score.RowValues.SetNum(4);
		Score.RowValues[0].Value = 100.0f;
		Score.RowValues[1].Value = 400.0f;
		Score.RowValues[2].Value = 120.0f;
		Score.RowValues[3].Value = 0.0f;
		ASSERT_THAT(IsTrue(Vars.SetGait(TEXT("Gait"), EUAFGait::Run)));
		ASSERT_THAT(IsTrue(Vars.SetFloat(TEXT("Speed"), 100.0f)));
		ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == RunB, TEXT("Lowest cost (|100-120|) beats the earlier row (|100-400|)")));
		ASSERT_THAT(IsTrue(Vars.SetFloat(TEXT("Speed"), 380.0f)));
		ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == RunA, TEXT("Lowest cost flips with the input")));
	}

	// CovID: G3-078 - Float Range by Speed 0-250 / 250-450 / 450+: both bounds inclusive, first row wins on shared bounds
	TEST_METHOD(FloatRange_BoundsInclusive_FirstRowWinsOnSharedBound)
	{
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_FloatRange"));
		ASSERT_THAT(IsNotNull(SV));
		FCoverageVariables Vars;
		Vars.Init(SV);

		UUAFAnimChooserTable* Table = NewChooserTable();
		UObject* Walk = NewResultMarker();
		UObject* Run = NewResultMarker();
		UObject* Sprint = NewResultMarker();
		AddAssetRow(Table, Walk);
		AddAssetRow(Table, Run);
		AddAssetRow(Table, Sprint);
		FFloatRangeColumn& SpeedColumn = AddColumn<FFloatRangeColumn>(Table);
		SpeedColumn.InputValue = MakeAnimParam<FFloatAnimProperty>(SV, TEXT("Speed"));
		SpeedColumn.RowValues = { Range(0, 250), Range(250, 450), Range(450, 0, false, /*bNoMax=*/true) };

		struct FCase { float Speed; UObject* Expected; const TCHAR* What; };
		const FCase Cases[] =
		{
			{ 0.0f, Walk, TEXT("0 is inside the inclusive lower bound") },
			{ 249.9f, Walk, TEXT("249.9") },
			{ 250.0f, Walk, TEXT("250 matches both 0-250 and 250-450: first row wins") },
			{ 250.1f, Run, TEXT("250.1") },
			{ 450.0f, Run, TEXT("450 matches both 250-450 and 450+: first row wins") },
			{ 600.0f, Sprint, TEXT("600 only matches the no-max row") },
			{ 100000.0f, Sprint, TEXT("no-max is unbounded") },
			{ -0.1f, nullptr, TEXT("below every range: nothing") },
		};
		for (const FCase& Case : Cases)
		{
			ASSERT_THAT(IsTrue(Vars.SetFloat(TEXT("Speed"), Case.Speed)));
			ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == Case.Expected, Case.What));
		}
	}

	// CovID: G3-079 - Enum column Equal / Not Equal / Any against an Enum Anim Param
	TEST_METHOD(Enum_EqualNotEqualAny)
	{
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_Enum"));
		ASSERT_THAT(IsNotNull(SV));
		FCoverageVariables Vars;
		Vars.Init(SV);

		// One table per comparison mode so the survivor set of each mode is observed on its own
		auto MakeSingleRow = [&SV](EEnumColumnCellValueComparison InComparison, UObject* InResult)
		{
			UUAFAnimChooserTable* Table = NewChooserTable();
			AddAssetRow(Table, InResult);
			FEnumColumn& Column = AddColumn<FEnumColumn>(Table);
			Column.InputValue = MakeAnimParam<FEnumAnimProperty>(SV, TEXT("Gait"));
			Column.RowValues = { EnumCell(EUAFGait::Walk, InComparison) };
			return Table;
		};
		UObject* Result = NewResultMarker();
		UUAFAnimChooserTable* EqualWalk = MakeSingleRow(EEnumColumnCellValueComparison::MatchEqual, Result);
		UUAFAnimChooserTable* NotEqualWalk = MakeSingleRow(EEnumColumnCellValueComparison::MatchNotEqual, Result);
		UUAFAnimChooserTable* AnyGait = MakeSingleRow(EEnumColumnCellValueComparison::MatchAny, Result);

		for (const EUAFGait Gait : { EUAFGait::Walk, EUAFGait::Run, EUAFGait::Sprint })
		{
			ASSERT_THAT(IsTrue(Vars.SetGait(TEXT("Gait"), Gait)));
			const bool bIsWalk = Gait == EUAFGait::Walk;
			const FString GaitName = StaticEnum<EUAFGait>()->GetNameStringByValue(static_cast<int64>(Gait));
			ASSERT_THAT(AreEqual(bIsWalk, Evaluate(EqualWalk, *Vars.Instance) == Result, *(TEXT("Equal Walk vs ") + GaitName)));
			ASSERT_THAT(AreEqual(!bIsWalk, Evaluate(NotEqualWalk, *Vars.Instance) == Result, *(TEXT("Not Equal Walk vs ") + GaitName)));
			ASSERT_THAT(IsTrue(Evaluate(AnyGait, *Vars.Instance) == Result, *(TEXT("Any vs ") + GaitName)));
		}
	}

	// CovID: G3-082 - Bool (True/False/Any) and Gameplay Tag (parent/child, exact) filters
	TEST_METHOD(BoolAndGameplayTagColumns)
	{
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_BoolTag"));
		ASSERT_THAT(IsNotNull(SV));
		FCoverageVariables Vars;
		Vars.Init(SV);

		// Bool: rows MatchTrue, MatchFalse, MatchAny
		UUAFAnimChooserTable* BoolTable = NewChooserTable();
		UObject* WhenTrue = NewResultMarker();
		UObject* WhenFalse = NewResultMarker();
		UObject* Always = NewResultMarker();
		AddAssetRow(BoolTable, WhenTrue);
		AddAssetRow(BoolTable, WhenFalse);
		AddAssetRow(BoolTable, Always);
		FBoolColumn& BoolColumn = AddColumn<FBoolColumn>(BoolTable);
		BoolColumn.InputValue = MakeAnimParam<FBoolAnimProperty>(SV, TEXT("Flag"));
		BoolColumn.RowValuesWithAny = { EBoolColumnCellValue::MatchTrue, EBoolColumnCellValue::MatchFalse, EBoolColumnCellValue::MatchAny };

		ASSERT_THAT(IsTrue(Vars.SetBool(TEXT("Flag"), true)));
		ASSERT_THAT(IsTrue(Evaluate(BoolTable, *Vars.Instance) == WhenTrue));
		ASSERT_THAT(IsTrue(Vars.SetBool(TEXT("Flag"), false)));
		ASSERT_THAT(IsTrue(Evaluate(BoolTable, *Vars.Instance) == WhenFalse));
		BoolTable->DisabledRows[0] = true;
		BoolTable->DisabledRows[1] = true;
		ASSERT_THAT(IsTrue(Evaluate(BoolTable, *Vars.Instance) == Always, TEXT("Any passes for false")));
		ASSERT_THAT(IsTrue(Vars.SetBool(TEXT("Flag"), true)));
		ASSERT_THAT(IsTrue(Evaluate(BoolTable, *Vars.Instance) == Always, TEXT("Any passes for true")));

		// Gameplay Tag (Row value in input, Any): a row tag matches an input child tag, never the reverse
		const FGameplayTag ExitStop = CovTag(TEXT("Cov.Exit.Stop"));
		const FGameplayTag ExitStopLeft = CovTag(TEXT("Cov.Exit.Stop.Left"));
		ASSERT_THAT(IsTrue(ExitStop.IsValid() && ExitStopLeft.IsValid()));

		auto MakeTagTable = [](const FGameplayTag& InRowTag, bool bInExact, UObject* InResult)
		{
			UUAFAnimChooserTable* Table = NewChooserTable();
			AddAssetRow(Table, InResult);
			FGameplayTagColumn& Column = AddColumn<FGameplayTagColumn>(Table);
			Column.InputValue = MakeContextParam<FGameplayTagContextProperty>(/*ContextIndex=*/1, GET_MEMBER_NAME_CHECKED(FUAFChooserContext, Tags));
			Column.TagMatchType = EGameplayContainerMatchType::Any;
			Column.TagMatchDirection = EGameplayTagMatchDirection::RowValueInInput;
			Column.bMatchExact = bInExact;
			Column.RowValues = { FGameplayTagContainer(InRowTag) };
			return Table;
		};
		UObject* TagResult = NewResultMarker();
		UUAFAnimChooserTable* ParentRow = MakeTagTable(ExitStop, /*bExact=*/false, TagResult);
		UUAFAnimChooserTable* ParentRowExact = MakeTagTable(ExitStop, /*bExact=*/true, TagResult);
		UUAFAnimChooserTable* ChildRow = MakeTagTable(ExitStopLeft, /*bExact=*/false, TagResult);

		FUAFChooserContext InputLeft;
		InputLeft.Tags.AddTag(ExitStopLeft);
		FUAFChooserContext InputParent;
		InputParent.Tags.AddTag(ExitStop);

		ASSERT_THAT(IsTrue(Evaluate(ParentRow, *Vars.Instance, &InputLeft) == TagResult, TEXT("Input Exit.Stop.Left satisfies row Exit.Stop")));
		ASSERT_THAT(IsTrue(Evaluate(ParentRowExact, *Vars.Instance, &InputLeft) == nullptr, TEXT("Exact match rejects the parent")));
		ASSERT_THAT(IsTrue(Evaluate(ChildRow, *Vars.Instance, &InputParent) == nullptr, TEXT("Input Exit.Stop does not satisfy row Exit.Stop.Left")));
		ASSERT_THAT(IsTrue(Evaluate(ChildRow, *Vars.Instance, &InputLeft) == TagResult, TEXT("Same tag matches")));
	}

	// CovID: G3-084 - Randomize repeats without a Randomization Context; bound context + repeat multiplier 0 never repeats
	TEST_METHOD(Randomize_RepeatsWithoutContext_NoRepeatWithContext)
	{
		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovChooser_Randomize")));
		ASSERT_THAT(IsNotNull(SV));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("RandomContext"), FAnimNextParamType::GetType<FChooserRandomizationContext>(), TEXT(""))));
		UUAFRigVMAssetLibrary::RecompileVM(SV);
		FCoverageVariables Vars;
		Vars.Init(SV);

		auto MakeRandomTable = [](TArray<UObject*>& OutResults)
		{
			UUAFAnimChooserTable* Table = NewChooserTable();
			for (int32 Index = 0; Index < 3; ++Index)
			{
				OutResults.Add(NewResultMarker());
				AddAssetRow(Table, OutResults.Last());
			}
			FRandomizeColumn& Column = AddColumn<FRandomizeColumn>(Table);
			Column.RowValues = { 1.0f, 1.0f, 1.0f };
			return TPair<UUAFAnimChooserTable*, FRandomizeColumn*>(Table, &Column);
		};

		// Without a context: same seed, 50 evaluations, at least one consecutive repeat
		TArray<UObject*> Unbound;
		UUAFAnimChooserTable* UnboundTable = MakeRandomTable(Unbound).Key;
		FRandomStream Stream(1234);
		int32 Repeats = 0;
		TSet<UObject*> Seen;
		UObject* Previous = nullptr;
		for (int32 Iteration = 0; Iteration < 50; ++Iteration)
		{
			UObject* Picked = Evaluate(UnboundTable, *Vars.Instance, nullptr, &Stream);
			ASSERT_THAT(IsTrue(Unbound.Contains(Picked)));
			Repeats += (Picked == Previous) ? 1 : 0;
			Seen.Add(Picked);
			Previous = Picked;
		}
		ASSERT_THAT(IsTrue(Repeats > 0, *FString::Printf(TEXT("Unbound randomize repeated %d times in 50 picks"), Repeats)));
		ASSERT_THAT(AreEqual(3, Seen.Num(), TEXT("Every row is reachable")));

		// With a bound context and RepeatProbabilityMultipliers = {0}: never the same row twice in a row
		TArray<UObject*> Bound;
		TPair<UUAFAnimChooserTable*, FRandomizeColumn*> BoundTable = MakeRandomTable(Bound);
		BoundTable.Value->InputValue = MakeAnimParam<FRandomizeAnimProperty>(SV, TEXT("RandomContext"));
		BoundTable.Value->RepeatProbabilityMultipliers = { 0.0f };
		FRandomStream BoundStream(1234);
		Previous = nullptr;
		Seen.Reset();
		for (int32 Iteration = 0; Iteration < 50; ++Iteration)
		{
			UObject* Picked = Evaluate(BoundTable.Key, *Vars.Instance, nullptr, &BoundStream);
			ASSERT_THAT(IsTrue(Bound.Contains(Picked)));
			ASSERT_THAT(IsTrue(Picked != Previous, *FString::Printf(TEXT("Consecutive repeat at pick %d"), Iteration)));
			Seen.Add(Picked);
			Previous = Picked;
		}
		ASSERT_THAT(AreEqual(3, Seen.Num()));
	}

	// CovID: G3-092 - Fallback returned when every row fails; output columns write their fallback value, not row cells
	TEST_METHOD(Fallback_ReturnedWhenAllRowsFail)
	{
		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovChooser_Fallback")));
		ASSERT_THAT(IsNotNull(SV));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("Speed"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("OutValue"), FAnimNextParamType::GetType<float>(), TEXT("-1.0"))));
		UUAFRigVMAssetLibrary::RecompileVM(SV);
		FCoverageVariables Vars;
		Vars.Init(SV);

		UUAFAnimChooserTable* Table = NewChooserTable();
		UObject* Row0 = NewResultMarker();
		UObject* Row1 = NewResultMarker();
		UObject* Idle = NewResultMarker();
		AddAssetRow(Table, Row0);
		AddAssetRow(Table, Row1);
		SetFallbackAsset(Table, Idle);
		FFloatRangeColumn& SpeedColumn = AddColumn<FFloatRangeColumn>(Table);
		SpeedColumn.InputValue = MakeAnimParam<FFloatAnimProperty>(SV, TEXT("Speed"));
		SpeedColumn.RowValues = { Range(100, 200), Range(200, 300) };
		FOutputFloatColumn& Output = AddColumn<FOutputFloatColumn>(Table);
		Output.InputValue = MakeAnimParam<FFloatAnimProperty>(SV, TEXT("OutValue"));
		Output.RowValues = { 10.0, 20.0 };
		Output.FallbackValue = 99.0;

		auto ReadOut = [&Vars, SV]()
		{
			float Value = -1.0f;
			Vars.Instance->GetVariable(FAnimNextVariableReference::FromName(TEXT("OutValue"), SV), Value);
			return Value;
		};

		ASSERT_THAT(IsTrue(Vars.SetFloat(TEXT("Speed"), 150.0f)));
		ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == Row0));
		ASSERT_THAT(IsNear(10.0f, ReadOut(), 1.e-4f));

		ASSERT_THAT(IsTrue(Vars.SetFloat(TEXT("Speed"), 5.0f)));
		ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == Idle, TEXT("Every row fails: fallback")));
		ASSERT_THAT(IsNear(99.0f, ReadOut(), 1.e-4f, TEXT("Fallback writes the column fallback value")));
	}

	// CovID: G3-093 - Nested chooser that finds nothing falls through to the next row; fallback only when no row succeeds
	TEST_METHOD(NestedChooser_NoMatchFallsThroughToNextRow)
	{
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_Nested"));
		ASSERT_THAT(IsNotNull(SV));
		FCoverageVariables Vars;
		Vars.Init(SV);

		// Inner table: one row gated on Gait == Sprint, no fallback
		UUAFAnimChooserTable* Inner = NewChooserTable();
		UObject* InnerSprint = NewResultMarker();
		AddAssetRow(Inner, InnerSprint);
		FEnumColumn& InnerGait = AddColumn<FEnumColumn>(Inner);
		InnerGait.InputValue = MakeAnimParam<FEnumAnimProperty>(SV, TEXT("Gait"));
		InnerGait.RowValues = { EnumCell(EUAFGait::Sprint) };

		// Outer: Row0 = Evaluate Chooser(Inner), Row1 = clip gated on Flag, fallback = idle
		UUAFAnimChooserTable* Outer = NewChooserTable();
		FInstancedStruct& NestedRow = Outer->ResultsStructs.AddDefaulted_GetRef();
		NestedRow.InitializeAs(FEvaluateChooser::StaticStruct());
		NestedRow.GetMutable<FEvaluateChooser>().Chooser = Inner;
		Outer->DisabledRows.Add(false);
		UObject* Clip = NewResultMarker();
		AddAssetRow(Outer, Clip);
		UObject* Idle = NewResultMarker();
		SetFallbackAsset(Outer, Idle);
		FBoolColumn& FlagColumn = AddColumn<FBoolColumn>(Outer);
		FlagColumn.InputValue = MakeAnimParam<FBoolAnimProperty>(SV, TEXT("Flag"));
		FlagColumn.RowValuesWithAny = { EBoolColumnCellValue::MatchAny, EBoolColumnCellValue::MatchTrue };

		FObjectChooserBase::EIteratorStatus InnerStatus = FObjectChooserBase::EIteratorStatus::Continue;
		ASSERT_THAT(IsTrue(Vars.SetGait(TEXT("Gait"), EUAFGait::Walk)));
		ASSERT_THAT(IsTrue(Evaluate(Inner, *Vars.Instance, nullptr, nullptr, &InnerStatus) == nullptr));
		ASSERT_THAT(IsTrue(InnerStatus == FObjectChooserBase::EIteratorStatus::Failed, TEXT("An empty nested evaluation reports Failed")));

		ASSERT_THAT(IsTrue(Vars.SetBool(TEXT("Flag"), true)));
		ASSERT_THAT(IsTrue(Evaluate(Outer, *Vars.Instance) == Clip, TEXT("Nested row found nothing: falls through to Row1")));
		ASSERT_THAT(IsTrue(Vars.SetBool(TEXT("Flag"), false)));
		ASSERT_THAT(IsTrue(Evaluate(Outer, *Vars.Instance) == Idle, TEXT("Nothing left: outer fallback")));
		ASSERT_THAT(IsTrue(Vars.SetGait(TEXT("Gait"), EUAFGait::Sprint)));
		ASSERT_THAT(IsTrue(Evaluate(Outer, *Vars.Instance) == InnerSprint, TEXT("Nested match is returned from Row0")));
	}

	// ---- Chooser Player (runtime) ----

	static constexpr float Dt = 0.1f;

	// Builds a System running InDesc with InSV imported and starts it. Returns an error description, empty on success.
	FString Launch(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InDesc, UUAFSharedVariables* InSV, USkeletalMesh* InMesh, TUniquePtr<FCoverageRunner>& OutRunner)
	{
		UUAFSystem* System = nullptr;
		const FString Error = BuildSystem(InDesc, InSV, System);
		if (!Error.IsEmpty())
		{
			return Error;
		}
		Track(System);
		OutRunner = MakeUnique<FCoverageRunner>(System, InMesh);
		return OutRunner->Error;
	}

	// Two-row speed table: [0,100] -> InLow, [100,inf) -> InHigh, no fallback.
	static UUAFAnimChooserTable* MakeSpeedTable(UUAFSharedVariables* InSV, UObject* InLow, UObject* InHigh)
	{
		UUAFAnimChooserTable* Table = NewChooserTable();
		AddAssetRow(Table, InLow);
		AddAssetRow(Table, InHigh);
		FFloatRangeColumn& Column = AddColumn<FFloatRangeColumn>(Table);
		Column.InputValue = MakeAnimParam<FFloatAnimProperty>(InSV, TEXT("Speed"));
		Column.RowValues = { Range(0, 100), Range(100, 0, false, true) };
		return Table;
	}

	// CovID: G3-094 - On Become Relevant evaluates once and hands off to the chosen player; with no row it retries
	TEST_METHOD(Player_OnBecomeRelevant_NoRepick_RetriesWhenEmpty)
	{
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Low = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 1.0f, true);
		UAnimSequence* High = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 2.0f, true);

		// Picked once at creation; later variable changes do not re-pick
		{
			UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_OBR"));
			ASSERT_THAT(IsNotNull(SV));
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(MakeSpeedTable(SV, Low, High), EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), SV, Mesh, Runner)));
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(1.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f));
			Runner->Set<float>(SV, TEXT("Speed"), 200.0f);
			Runner->Tick(Dt, 5);
			ASSERT_THAT(IsNear(1.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("No re-pick after the hand-off")));
		}
		// Control: On Update with the same table does re-pick
		{
			UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_OBRControl"));
			ASSERT_THAT(IsNotNull(SV));
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(MakeSpeedTable(SV, Low, High), EChooserEvaluationFrequency::OnUpdate, 0.0f), SV, Mesh, Runner)));
			Runner->Tick(Dt, 2);
			Runner->Set<float>(SV, TEXT("Speed"), 200.0f);
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(2.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("On Update re-picks")));
		}
		// Nothing matches at creation: the player stays in the tree and retries every update
		{
			UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_OBREmpty"), /*SpeedDefault=*/-50.0f);
			ASSERT_THAT(IsNotNull(SV));
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(MakeSpeedTable(SV, Low, High), EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), SV, Mesh, Runner)));
			Runner->Tick(Dt, 3);
			bool bFound = true;
			Runner->ReadMarker(bFound);
			ASSERT_THAT(IsFalse(bFound, TEXT("No row: nothing plays yet")));
			Runner->Set<float>(SV, TEXT("Speed"), 50.0f);
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(1.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("Retried and picked once a row matched")));
		}
	}

	// CovID: G3-096 - On Loop re-picks only when the playing clip wraps; a mid-cycle change waits
	TEST_METHOD(Player_OnLoop_RepicksOnWrapOnly)
	{
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Low = MakeMarkerSequence(Mesh->GetSkeleton(), 0.5f, 1.0f, true);
		UAnimSequence* High = MakeMarkerSequence(Mesh->GetSkeleton(), 0.5f, 2.0f, true);
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_OnLoop"));
		ASSERT_THAT(IsNotNull(SV));

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(MakeSpeedTable(SV, Low, High), EChooserEvaluationFrequency::OnLoop, 0.0f), SV, Mesh, Runner)));
		Runner->Tick(Dt);
		ASSERT_THAT(IsNear(1.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f));
		Runner->Tick(Dt);
		Runner->Set<float>(SV, TEXT("Speed"), 200.0f);
		int32 SwitchFrame = INDEX_NONE;
		FString Trace;
		for (int32 Frame = 3; Frame <= 10 && SwitchFrame == INDEX_NONE; ++Frame)
		{
			Runner->Tick(Dt);
			const float Marker = Runner->ReadMarkerOr(-1.0f);
			Trace += FString::Printf(TEXT("%d:%.0f(%.2f) "), Frame, Marker, Runner->ReadTimeOr(-1.0f));
			if (FMath::IsNearlyEqual(Marker, 2.0f, 1.e-3f))
			{
				SwitchFrame = Frame;
			}
		}
		ASSERT_THAT(IsTrue(SwitchFrame >= 5 && SwitchFrame <= 7, *(TEXT("Re-pick happens at the 0.5 s wrap, not on the change at 0.2 s: ") + Trace)));
	}

	// CovID: G3-098 - On Update + Randomize re-rolls every frame (the clip flickers)
	TEST_METHOD(Player_OnUpdate_RandomizeRerollsEveryFrame)
	{
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* A = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 1.0f, true);
		UAnimSequence* B = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 2.0f, true);
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_OnUpdateRandom"));
		ASSERT_THAT(IsNotNull(SV));

		UUAFAnimChooserTable* Table = NewChooserTable();
		AddAssetRow(Table, A);
		AddAssetRow(Table, B);
		FRandomizeColumn& Column = AddColumn<FRandomizeColumn>(Table);
		Column.RowValues = { 1.0f, 1.0f };

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(Table, EChooserEvaluationFrequency::OnUpdate, 0.0f), SV, Mesh, Runner)));
		int32 Switches = 0;
		float Previous = -1.0f;
		for (int32 Frame = 0; Frame < 40; ++Frame)
		{
			Runner->Tick(UE::UAF::Coverage::DefaultTickDelta);
			const float Marker = Runner->ReadMarkerOr(-1.0f);
			ASSERT_THAT(IsTrue(FMath::IsNearlyEqual(Marker, 1.0f, 1.e-3f) || FMath::IsNearlyEqual(Marker, 2.0f, 1.e-3f)));
			Switches += (Previous > 0.0f && !FMath::IsNearlyEqual(Marker, Previous, 1.e-3f)) ? 1 : 0;
			Previous = Marker;
		}
		ASSERT_THAT(IsTrue(Switches >= 5, *FString::Printf(TEXT("Clip re-rolled %d times in 40 frames"), Switches)));
	}

	// CovID: G3-086 - Start time and play rate output columns are applied by the Chooser Player (mirror needs a Mirror Data Table)
	TEST_METHOD(Player_StartTimeAndPlayRateOutputs)
	{
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Clip = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 1.0f, true);

		auto MakeOutputTable = [&](FName InSettingsProperty, double InValue)
		{
			UUAFAnimChooserTable* Table = NewChooserTable();
			AddAssetRow(Table, Clip);
			FOutputFloatColumn& Output = AddColumn<FOutputFloatColumn>(Table);
			Output.InputValue = MakeContextParam<FFloatContextProperty>(/*Settings=*/1, InSettingsProperty);
			Output.RowValues = { InValue };
			return Table;
		};

		// Start time 0.5 s
		{
			UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_StartTime"));
			ASSERT_THAT(IsNotNull(SV));
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(MakeOutputTable(GET_MEMBER_NAME_CHECKED(FChooserPlayerSettings, StartTime), 0.5), EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), SV, Mesh, Runner)));
			Runner->Tick(Dt);
			const float First = Runner->ReadTimeOr(-1.0f);
			ASSERT_THAT(IsTrue(First >= 0.5f - 1.e-3f && First <= 0.6f + 1.e-3f, *FString::Printf(TEXT("Playback starts at 0.5 s (time %.3f)"), First)));
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(First + 0.2f, Runner->ReadTimeOr(-1.0f), 0.01f, TEXT("Normal rate after the offset start")));
		}
		// Play rate 1.5
		{
			UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_PlayRate"));
			ASSERT_THAT(IsNotNull(SV));
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(MakeOutputTable(GET_MEMBER_NAME_CHECKED(FChooserPlayerSettings, PlaybackRate), 1.5), EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), SV, Mesh, Runner)));
			Runner->Tick(Dt);
			const float First = Runner->ReadTimeOr(-1.0f);
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(First + 0.3f, Runner->ReadTimeOr(-1.0f), 0.01f, TEXT("Clip advances at 1.5x")));
		}
	}

	// A mirrored pick of a sequence with a spawn modifier notify that names no SiteTag: the modifier spawns at the implicit
	// notify injection site of the player, and the mirror the Chooser Player adds is inside that site, so the modifier runs after it.
	TEST_METHOD(Player_MirrorGoesInsideTheImplicitInjectionSite)
	{
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Clip = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 1.0f, true);

		FAnimNotifyEvent NotifyEvent;
		NotifyEvent.NotifyName = TEXT("TestUAFSpawnState");
		NotifyEvent.NotifyStateClass = NewObject<UUAFTestSpawnModifierNotifyState>(Clip);
		NotifyEvent.SetTime(0.2f);
		NotifyEvent.SetDuration(1.0f);
		NotifyEvent.TrackIndex = 0;
		Clip->Notifies.Add(NotifyEvent);
		// What placing the state in the editor does
		ASSERT_THAT(IsTrue(UE::UAF::Notify::UpdateNotifyAssetInfo(*Clip)));

		UMirrorDataTable* MirrorDataTable = NewObject<UMirrorDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		MirrorDataTable->RowStruct = FMirrorTableRow::StaticStruct();
		MirrorDataTable->Skeleton = Mesh->GetSkeleton();
		MirrorDataTable->MirrorAxis = EAxis::X;

		UUAFAnimChooserTable* Table = NewChooserTable();
		AddAssetRow(Table, Clip);
		FOutputBoolColumn& Mirror = AddColumn<FOutputBoolColumn>(Table);
		Mirror.InputValue = MakeContextParam<FBoolContextProperty>(1, GET_MEMBER_NAME_CHECKED(FChooserPlayerSettings, bMirror));
		Mirror.RowValues = { true };

		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> PlayerDesc = MakeChooserPlayerDesc(Table, EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f);
		PlayerDesc.GetMutable<UE::UAF::Chooser::FUAFChooserPlayerNodeDesc>().MirrorDataTable = MirrorDataTable;

		UE::UAF::FUAFTestNotifySpawnedModifierNode::ResetCounters();
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_MirrorSite"));
		ASSERT_THAT(IsNotNull(SV));
		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(PlayerDesc, SV, Mesh, Runner)));

		// Inside the notify window
		Runner->Tick(Dt, 6);
		ASSERT_THAT(AreEqual(UE::UAF::FUAFTestNotifySpawnedModifierNode::AliveCount, 1));

		// The spawned modifier, then the mirror, then the player
		const UE::UAF::FUAFAnimNode* SpawnedModifier = nullptr;
		for (const TPair<const UE::UAF::FUAFAnimNode*, int32>& LiveNode : UE::UAF::FUAFTestNotifySpawnedModifierNode::GetLiveNodes())
		{
			SpawnedModifier = LiveNode.Key;
		}
		ASSERT_THAT(IsNotNull(SpawnedModifier));
		if (SpawnedModifier == nullptr)
		{
			return;
		}
		ASSERT_THAT(AreEqual(SpawnedModifier->GetNumChildren(), 1));

		const UE::UAF::FUAFAnimNode* MirrorNode = SpawnedModifier->GetChildAt(0).GetReference();
		ASSERT_THAT(IsNotNull(MirrorNode));
		ASSERT_THAT(IsTrue(MirrorNode->IsModifier(), TEXT("The mirror is directly below the spawned modifier")));
		ASSERT_THAT(AreEqual(MirrorNode->GetNumChildren(), 1));

		const UE::UAF::FUAFAnimNode* PlayerNode = MirrorNode->GetChildAt(0).GetReference();
		ASSERT_THAT(IsNotNull(PlayerNode));
		ASSERT_THAT(IsFalse(PlayerNode->IsModifier()));
		ASSERT_THAT(AreEqual(PlayerNode->GetNumChildren(), 0));
	}

	// CovID: G3-087 - Blend output columns (Blend Time, Force Looping) are inert with the UAF Chooser Player: the blend
	// comes from the player's Transition. DOC-147 is right; UE-TC-23351 ("Chooser can be used to select Blend Time")
	// does not hold for UAF (FUAFChooserPlayerNodeBase::ChooseNewAnimation always passes Desc.Transition).
	TEST_METHOD(Player_BlendOutputColumnsIgnored)
	{
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Low = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 0.0f, true);
		UAnimSequence* High = MakeMarkerSequence(Mesh->GetSkeleton(), 2.0f, 1.0f, true);
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_BlendOutputs"));
		ASSERT_THAT(IsNotNull(SV));
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("BlendSeen"), FAnimNextParamType::GetType<float>(), TEXT("0.0"))));
		UUAFRigVMAssetLibrary::RecompileVM(SV);

		UUAFAnimChooserTable* Table = MakeSpeedTable(SV, Low, High);
		{
			FOutputFloatColumn& BlendTime = AddColumn<FOutputFloatColumn>(Table);
			BlendTime.InputValue = MakeContextParam<FFloatContextProperty>(1, GET_MEMBER_NAME_CHECKED(FChooserPlayerSettings, BlendTime));
			BlendTime.RowValues = { 2.0, 2.0 };
		}
		{
			// Same values into a variable, proving the output columns did run
			FOutputFloatColumn& Witness = AddColumn<FOutputFloatColumn>(Table);
			Witness.InputValue = MakeAnimParam<FFloatAnimProperty>(SV, TEXT("BlendSeen"));
			Witness.RowValues = { 2.0, 2.0 };
		}

		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(Table, EChooserEvaluationFrequency::OnUpdate, /*Transition=*/0.2f), SV, Mesh, Runner)));
		Runner->Watch<float>(SV, TEXT("BlendSeen"));
		constexpr float StepDt = 0.05f;
		Runner->Tick(StepDt, 2);
		ASSERT_THAT(IsNear(0.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f));
		ASSERT_THAT(IsNear(2.0f, Runner->GetFloat(TEXT("BlendSeen")), 1.e-4f, TEXT("Output columns ran")));
		Runner->Set<float>(SV, TEXT("Speed"), 200.0f);
		TArray<float> Weights;
		for (int32 Frame = 0; Frame < 8; ++Frame)
		{
			Runner->Tick(StepDt);
			Weights.Add(Runner->ReadMarkerOr(-1.0f));
		}
		// A 2 s blend would be at ~0.1 after 0.2 s; the player's 0.2 s transition is complete
		ASSERT_THAT(IsTrue(Weights[1] > 0.3f && Weights[1] < 0.8f, *FString::Printf(TEXT("Half-way 0.1 s into the 0.2 s player transition (%.3f)"), Weights[1])));
		ASSERT_THAT(IsTrue(Weights[5] > 0.99f, *FString::Printf(TEXT("Blend done after 0.3 s, Blend Time 2.0 ignored (%.3f)"), Weights[5])));

		// Force Looping output on a non-looping clip: the clip still stops at its end
		UAnimSequence* OneShot = MakeMarkerSequence(Mesh->GetSkeleton(), 0.3f, 1.0f, /*bLoop=*/false);
		UUAFAnimChooserTable* LoopTable = NewChooserTable();
		AddAssetRow(LoopTable, OneShot);
		FOutputBoolColumn& ForceLoop = AddColumn<FOutputBoolColumn>(LoopTable);
		ForceLoop.InputValue = MakeContextParam<FBoolContextProperty>(1, GET_MEMBER_NAME_CHECKED(FChooserPlayerSettings, bForceLooping));
		ForceLoop.RowValues = { true };
		UUAFSharedVariables* SV2 = MakeChooserVariables(TEXT("SV_CovChooser_ForceLoop"));
		ASSERT_THAT(IsNotNull(SV2));
		TUniquePtr<FCoverageRunner> LoopRunner;
		ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(LoopTable, EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), SV2, Mesh, LoopRunner)));
		LoopRunner->Tick(Dt, 10);
		ASSERT_THAT(IsNear(0.3f, LoopRunner->ReadTimeOr(-1.0f), 0.02f, TEXT("Force Looping output ignored: the one-shot holds its last frame")));
	}

	// CovID: G3-100 - Plain Asset rows: which asset types have a UAF anim node factory, and that supported rows play
	TEST_METHOD(RowFactoryMatrix_PlainAssetRows)
	{
		using UE::UAF::FUAFAnimNodeFactory;
		auto Registered = [](const TCHAR* InClassPath)
		{
			const UClass* Class = FindObject<UClass>(nullptr, InClassPath);
			return Class != nullptr && FUAFAnimNodeFactory::IsAssetRegistered(Class);
		};
		ASSERT_THAT(IsTrue(FUAFAnimNodeFactory::IsAssetRegistered(UAnimSequence::StaticClass()), TEXT("Clip")));
		ASSERT_THAT(IsTrue(FUAFAnimNodeFactory::IsAssetRegistered(UUAFAnimChooserTable::StaticClass()), TEXT("Chooser")));
		ASSERT_THAT(IsTrue(Registered(TEXT("/Script/UAFStateTree.AnimNextStateTree")), TEXT("State Tree")));
		ASSERT_THAT(IsTrue(Registered(TEXT("/Script/UAFAnimNode.UAFAnimTree")), TEXT("Anim Tree")));
		ASSERT_THAT(IsTrue(Registered(TEXT("/Script/PoseSearch.PoseSearchDatabase")), TEXT("Pose Search Database")));
		// Docs mismatch: DOC-414 lists Layer Stack as unsupported, but UAFLayeringModule registers a factory for it
		ASSERT_THAT(IsTrue(Registered(TEXT("/Script/UAFLayering.UAFLayerStack")), TEXT("Layer Stack is registered")));
		ASSERT_THAT(IsFalse(FUAFAnimNodeFactory::IsAssetRegistered(UBlendSpace::StaticClass()), TEXT("Bare blend space unsupported")));
		ASSERT_THAT(IsFalse(FUAFAnimNodeFactory::IsAssetRegistered(UProxyAsset::StaticClass()), TEXT("Proxy Asset unsupported")));
		ASSERT_THAT(IsFalse(FUAFAnimNodeFactory::IsAssetRegistered(UProxyTable::StaticClass()), TEXT("Proxy Table unsupported")));

		// Supported rows play: a clip row and a nested chooser-asset row
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Clip = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 4.0f, true);
		UAnimSequence* InnerClip = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 5.0f, true);
		UUAFAnimChooserTable* InnerTable = NewChooserTable();
		AddAssetRow(InnerTable, InnerClip);

		for (const TPair<UObject*, float>& Row : { TPair<UObject*, float>(Clip, 4.0f), TPair<UObject*, float>(InnerTable, 5.0f) })
		{
			UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_RowFactory"));
			ASSERT_THAT(IsNotNull(SV));
			UUAFAnimChooserTable* Table = NewChooserTable();
			AddAssetRow(Table, Row.Key);
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(Table, EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), SV, Mesh, Runner)));
			Runner->Tick(Dt, 2);
			ASSERT_THAT(IsNear(Row.Value, Runner->ReadMarkerOr(-1.0f), 1.e-3f, *(TEXT("Row plays: ") + Row.Key->GetClass()->GetName())));
		}
	}

	// CovID: G3-101 - A bare blend space row cannot play (refused with an ensure); an AnimNode Blend Space Player row plays
	TEST_METHOD(BlendSpaceRow_AssetRefused_BlendSpacePlayerNodePlays)
	{
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Clip = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 3.0f, true);
		UBlendSpace* BlendSpace = MakeTestBlendSpace(Mesh->GetSkeleton(), Clip);
		ASSERT_THAT(IsNotNull(BlendSpace));

		// Bare asset row: no factory -> ensure, nothing plays, the player keeps retrying
		{
			UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_BareBS"));
			ASSERT_THAT(IsNotNull(SV));
			UUAFAnimChooserTable* Table = NewChooserTable();
			AddAssetRow(Table, BlendSpace);
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(Table, EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), SV, Mesh, Runner)));
			FCoverageScopedRearmedEnsures RearmedEnsures;
			FRefusalEnsures Refusals = TickHandlingRefusal(*Runner, Dt, 2);
			const uint32 SerialBefore = OutputPoseSerial(*Runner);
			Refusals += TickHandlingRefusal(*Runner, Dt, 1);
			ASSERT_THAT(AreEqual(1, Refusals.Unsupported, TEXT("The factory refuses the bare blend space with its Unsupported object type ensure")));
			ASSERT_THAT(AreEqual(1, Refusals.NoTargetChild, TEXT("The player node ensures on the null child the refusal returned")));
			ASSERT_THAT(IsTrue(OutputPoseSerial(*Runner) != SerialBefore, TEXT("The System evaluated and wrote an output pose on the last tick")));
			bool bFound = true;
			Runner->ReadMarker(bFound);
			ASSERT_THAT(IsFalse(bFound, TEXT("Bare blend space row plays nothing")));
		}
		// AnimNode row with a Blend Space Player desc plays the blend space
		{
			UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_BSPlayer"));
			ASSERT_THAT(IsNotNull(SV));
			UUAFAnimChooserTable* Table = NewChooserTable();
			AddBlendSpacePlayerRow(Table, BlendSpace);
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeChooserPlayerDesc(Table, EChooserEvaluationFrequency::OnBecomeRelevant, 0.0f), SV, Mesh, Runner)));
			Runner->Tick(Dt, 3);
			ASSERT_THAT(IsNear(3.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("Blend Space Player row plays")));
		}
	}

	// ---- Proxy Asset / Proxy Table ----

	static UProxyAsset* NewProxyAsset(const TCHAR* InName)
	{
		UProxyAsset* Proxy = NewObject<UProxyAsset>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UProxyAsset::StaticClass(), InName), RF_Transient);
		Proxy->Guid = FGuid::NewGuid();
		Proxy->Type = UAnimSequence::StaticClass();
		return Proxy;
	}

	static UProxyTable* NewProxyTable(const TCHAR* InName)
	{
		return NewObject<UProxyTable>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UProxyTable::StaticClass(), InName), RF_Transient);
	}

	static FProxyEntry& AddProxyEntry(UProxyTable* InTable, UProxyAsset* InProxy, UObject* InValue)
	{
		FProxyEntry& Entry = InTable->Entries.AddDefaulted_GetRef();
		Entry.Proxy = InProxy;
		Entry.ValueStruct.InitializeAs(FAssetChooser::StaticStruct());
		Entry.ValueStruct.GetMutable<FAssetChooser>().Asset = InValue;
		return Entry;
	}

	// Rebuilds a table's runtime lookup data the way an editor transaction does
	static void RebuildProxyTable(UProxyTable* InTable)
	{
		InTable->PostTransacted(FTransactionObjectEvent());
	}

	static UObject* Lookup(const UProxyTable* InTable, const UProxyAsset* InProxy)
	{
		FChooserEvaluationContext Context;
		return InTable->FindProxyObject(InProxy->Guid, Context);
	}

	inline static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeProxyPlayerDesc(UProxyAsset* InProxy, const UObject* InSVOwner, FName InTableVariable)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc;
		Desc.InitializeAs<UE::UAF::Chooser::FUAFProxyPlayerNodeDesc>();
		UE::UAF::Chooser::FUAFProxyPlayerNodeDesc& Player = Desc.GetMutable<UE::UAF::Chooser::FUAFProxyPlayerNodeDesc>();
		Player.ProxyAsset = InProxy;
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(InTableVariable, InSVOwner);
		Player.ProxyTable.SetBinding(MoveTemp(Binding));
		Player.EvaluationFrequency = EChooserEvaluationFrequency::OnBecomeRelevant;
		Player.Transition = MakeLinearTransition(0.0f);
		return Desc;
	}

	UUAFSharedVariables* MakeProxyVariables(const TCHAR* InName)
	{
		UUAFSharedVariables* SV = Track(CreateSharedVariables(InName));
		if (SV == nullptr || !AddVar(SV, TEXT("Table"), FAnimNextParamType::GetType<TObjectPtr<UProxyTable>>(), TEXT("")))
		{
			return nullptr;
		}
		UUAFRigVMAssetLibrary::RecompileVM(SV);
		return SV;
	}

	// CovID: G3-125 - Proxy Player resolves its Proxy Asset through the bound Proxy Table and plays the mapped entry
	// CovID: G3-126 - With no table bound the Proxy Player plays nothing and keeps retrying; it plays once a table is set
	TEST_METHOD(ProxyPlayer_ResolvesViaBoundTable_RetriesUntilTableSet)
	{
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Clip = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 7.0f, true);
		UProxyAsset* Proxy = NewProxyAsset(TEXT("PA_CovIdle"));
		UProxyTable* Table = NewProxyTable(TEXT("PT_CovWeapon"));
		AddProxyEntry(Table, Proxy, Clip);
		RebuildProxyTable(Table);
		ASSERT_THAT(IsTrue(Lookup(Table, Proxy) == Clip, TEXT("Table maps the proxy to the clip")));

		UUAFSharedVariables* SV = MakeProxyVariables(TEXT("SV_CovProxy_Player"));
		ASSERT_THAT(IsNotNull(SV));
		TUniquePtr<FCoverageRunner> Runner;
		ASSERT_THAT(AreEqual(FString(), Launch(MakeProxyPlayerDesc(Proxy, SV, TEXT("Table")), SV, Mesh, Runner)));
		Runner->Tick(Dt, 9);
		const uint32 SerialBefore = OutputPoseSerial(*Runner);
		Runner->Tick(Dt);
		ASSERT_THAT(IsTrue(OutputPoseSerial(*Runner) != SerialBefore, TEXT("The System evaluated and wrote an output pose on the last tick")));
		bool bFound = true;
		Runner->ReadMarker(bFound);
		ASSERT_THAT(IsFalse(bFound, TEXT("No table bound: nothing plays")));

		Runner->Set<TObjectPtr<UProxyTable>>(SV, TEXT("Table"), TObjectPtr<UProxyTable>(Table));
		Runner->Tick(Dt, 2);
		ASSERT_THAT(IsNear(7.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("Plays the mapped entry once the table is set")));
	}

	// CovID: G3-128 - Proxy Table inheritance: the child's own entries win over inherited ones
	TEST_METHOD(ProxyTable_InheritanceChildWins)
	{
		UObject* ParentIdle = NewResultMarker();
		UObject* ParentWalk = NewResultMarker();
		UObject* ChildIdle = NewResultMarker();
		UProxyAsset* Idle = NewProxyAsset(TEXT("PA_CovInhIdle"));
		UProxyAsset* Walk = NewProxyAsset(TEXT("PA_CovInhWalk"));

		UProxyTable* Parent = NewProxyTable(TEXT("PT_CovParent"));
		AddProxyEntry(Parent, Idle, ParentIdle);
		AddProxyEntry(Parent, Walk, ParentWalk);
		RebuildProxyTable(Parent);

		UProxyTable* Child = NewProxyTable(TEXT("PT_CovChild"));
		Child->InheritEntriesFrom.Add(Parent);
		AddProxyEntry(Child, Idle, ChildIdle);
		RebuildProxyTable(Child);

		ASSERT_THAT(IsTrue(Lookup(Child, Idle) == ChildIdle, TEXT("Overridden entry: the child's value")));
		ASSERT_THAT(IsTrue(Lookup(Child, Walk) == ParentWalk, TEXT("Inherited entry: the parent's value")));
		ASSERT_THAT(IsTrue(Lookup(Parent, Idle) == ParentIdle, TEXT("The parent is unaffected")));
	}

	// CovID: G3-129 - A bare blend space value in a Proxy Table is refused at runtime; a Blend Space Player AnimNode value plays
	TEST_METHOD(ProxyTable_BareBlendSpaceRefused_PlayerNodePlays)
	{
		USkeletalMesh* Mesh = LoadCube();
		ASSERT_THAT(IsNotNull(Mesh));
		UAnimSequence* Clip = MakeMarkerSequence(Mesh->GetSkeleton(), 1.0f, 3.0f, true);
		UBlendSpace* BlendSpace = MakeTestBlendSpace(Mesh->GetSkeleton(), Clip);
		ASSERT_THAT(IsNotNull(BlendSpace));

		// Bare blend space value
		{
			UProxyAsset* Proxy = NewProxyAsset(TEXT("PA_CovBareBS"));
			UProxyTable* Table = NewProxyTable(TEXT("PT_CovBareBS"));
			AddProxyEntry(Table, Proxy, BlendSpace);
			RebuildProxyTable(Table);
			UUAFSharedVariables* SV = MakeProxyVariables(TEXT("SV_CovProxy_BareBS"));
			ASSERT_THAT(IsNotNull(SV));
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeProxyPlayerDesc(Proxy, SV, TEXT("Table")), SV, Mesh, Runner)));
			Runner->Set<TObjectPtr<UProxyTable>>(SV, TEXT("Table"), TObjectPtr<UProxyTable>(Table));
			FCoverageScopedRearmedEnsures RearmedEnsures;
			FRefusalEnsures Refusals = TickHandlingRefusal(*Runner, Dt, 2);
			const uint32 SerialBefore = OutputPoseSerial(*Runner);
			Refusals += TickHandlingRefusal(*Runner, Dt, 1);
			ASSERT_THAT(AreEqual(1, Refusals.Unsupported, TEXT("The factory refuses the bare blend space with its Unsupported object type ensure")));
			ASSERT_THAT(AreEqual(1, Refusals.NoTargetChild, TEXT("The player node ensures on the null child the refusal returned")));
			ASSERT_THAT(IsTrue(OutputPoseSerial(*Runner) != SerialBefore, TEXT("The System evaluated and wrote an output pose on the last tick")));
			bool bFound = true;
			Runner->ReadMarker(bFound);
			ASSERT_THAT(IsFalse(bFound, TEXT("Bare blend space value plays nothing")));
		}
		// Blend Space Player AnimNode value
		{
			UProxyAsset* Proxy = NewProxyAsset(TEXT("PA_CovBSPlayer"));
			UProxyTable* Table = NewProxyTable(TEXT("PT_CovBSPlayer"));
			FProxyEntry& Entry = Table->Entries.AddDefaulted_GetRef();
			Entry.Proxy = Proxy;
			Entry.ValueStruct = MakeBlendSpacePlayerResult(BlendSpace);
			RebuildProxyTable(Table);
			UUAFSharedVariables* SV = MakeProxyVariables(TEXT("SV_CovProxy_BSPlayer"));
			ASSERT_THAT(IsNotNull(SV));
			TUniquePtr<FCoverageRunner> Runner;
			ASSERT_THAT(AreEqual(FString(), Launch(MakeProxyPlayerDesc(Proxy, SV, TEXT("Table")), SV, Mesh, Runner)));
			Runner->Set<TObjectPtr<UProxyTable>>(SV, TEXT("Table"), TObjectPtr<UProxyTable>(Table));
			Runner->Tick(Dt, 3);
			ASSERT_THAT(IsNear(3.0f, Runner->ReadMarkerOr(-1.0f), 1.e-3f, TEXT("Blend Space Player value plays")));
		}
	}

	// CovID: G3-130 - Proxy lookups use the hidden Guid: renaming is safe; a disk-copied duplicate shares the Guid,
	// is reported, and shadows the original's entry
	TEST_METHOD(ProxyAsset_GuidLookup_RenameSafe_DuplicateShadowsAndWarns)
	{
		UObject* IdleValue = NewResultMarker();
		UObject* CopyValue = NewResultMarker();
		UProxyAsset* Idle = NewProxyAsset(TEXT("PA_CovGuidIdle"));
		UProxyTable* Table = NewProxyTable(TEXT("PT_CovGuid"));
		AddProxyEntry(Table, Idle, IdleValue);
		RebuildProxyTable(Table);
		ASSERT_THAT(IsTrue(Lookup(Table, Idle) == IdleValue));

		// Rename keeps the lookup
		ASSERT_THAT(IsTrue(Idle->Rename(*MakeUniqueObjectName(GetTransientPackage(), UProxyAsset::StaticClass(), TEXT("PA_CovGuidIdle_Renamed")).ToString(), nullptr, REN_DontCreateRedirectors | REN_NonTransactional)));
		RebuildProxyTable(Table);
		ASSERT_THAT(IsTrue(Lookup(Table, Idle) == IdleValue, TEXT("Lookup survives a rename")));

		// A file-system copy keeps the Guid (an editor duplicate gets a new one in PostDuplicate)
		UProxyAsset* DiskCopy = NewProxyAsset(TEXT("PA_CovGuidIdle_Copy"));
		DiskCopy->Guid = Idle->Guid;
		AddProxyEntry(Table, DiskCopy, CopyValue);
		TestRunner->AddExpectedError(TEXT("have the same Guid. They may have been duplicated outside the editor."), EAutomationExpectedErrorFlags::Contains, 1);
		RebuildProxyTable(Table);
		ASSERT_THAT(IsTrue(Lookup(Table, DiskCopy) == IdleValue, TEXT("The copy shadows: its lookup returns the original's entry")));

		// Editor-style duplicate gets a fresh Guid
		UProxyAsset* EditorCopy = DuplicateObject<UProxyAsset>(Idle, GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UProxyAsset::StaticClass(), TEXT("PA_CovGuidIdle_Dup")));
		ASSERT_THAT(IsNotNull(EditorCopy));
		ASSERT_THAT(IsTrue(EditorCopy->Guid != Idle->Guid, TEXT("Editor duplicate gets a new Guid")));
	}

	// CovID: G3-132 - A Lookup Proxy chooser row reads its Proxy Table from a variable
	TEST_METHOD(LookupProxyRow_ReadsTableFromVariable)
	{
		UObject* ValueA = NewResultMarker();
		UObject* ValueB = NewResultMarker();
		UProxyAsset* Proxy = NewProxyAsset(TEXT("PA_CovLookup"));
		UProxyTable* TableA = NewProxyTable(TEXT("PT_CovLookupA"));
		UProxyTable* TableB = NewProxyTable(TEXT("PT_CovLookupB"));
		AddProxyEntry(TableA, Proxy, ValueA);
		AddProxyEntry(TableB, Proxy, ValueB);
		RebuildProxyTable(TableA);
		RebuildProxyTable(TableB);

		UUAFSharedVariables* SV = MakeProxyVariables(TEXT("SV_CovProxy_Lookup"));
		ASSERT_THAT(IsNotNull(SV));
		FCoverageVariables Vars;
		Vars.Init(SV);

		UUAFAnimChooserTable* Chooser = NewChooserTable();
		FInstancedStruct& Row = Chooser->ResultsStructs.AddDefaulted_GetRef();
		Row.InitializeAs(FLookupProxy::StaticStruct());
		Row.GetMutable<FLookupProxy>().Proxy = Proxy;
		Row.GetMutable<FLookupProxy>().ProxyTable = MakeAnimParam<FProxyTableAnimProperty>(SV, TEXT("Table"));
		Chooser->DisabledRows.Add(false);

		const FAnimNextVariableReference TableRef = FAnimNextVariableReference::FromName(TEXT("Table"), SV);
		ASSERT_THAT(IsTrue(Vars.Instance->SetVariable(TableRef, TObjectPtr<UProxyTable>(TableA)) == EPropertyBagResult::Success));
		ASSERT_THAT(IsTrue(Evaluate(Chooser, *Vars.Instance) == ValueA, TEXT("Resolves through the table in the variable")));
		ASSERT_THAT(IsTrue(Vars.Instance->SetVariable(TableRef, TObjectPtr<UProxyTable>(TableB)) == EPropertyBagResult::Success));
		ASSERT_THAT(IsTrue(Evaluate(Chooser, *Vars.Instance) == ValueB, TEXT("Switching the variable switches the table")));
	}

	// CovID: G3-089 - A Pose Search column with no Pose History logs 'FPoseSearchColumn::Filter, missing IPoseHistory'
	// and selection falls back without crashing. Built through reflection (no PoseSearch link dependency).
	TEST_METHOD(PoseSearchColumn_MissingPoseHistory_LogsAndFallsBack)
	{
		const UScriptStruct* ColumnStruct = FindObject<UScriptStruct>(nullptr, TEXT("/Script/PoseSearch.PoseSearchColumn"));
		ASSERT_THAT(IsNotNull(ColumnStruct, TEXT("PoseSearch plugin loaded")));
		UUAFSharedVariables* SV = MakeChooserVariables(TEXT("SV_CovChooser_PoseSearch"));
		ASSERT_THAT(IsNotNull(SV));
		FCoverageVariables Vars;
		Vars.Init(SV);

		UUAFAnimChooserTable* Table = NewChooserTable();
		AddAssetRow(Table, NewResultMarker());
		UObject* Fallback = NewResultMarker();
		SetFallbackAsset(Table, Fallback);
		FInstancedStruct& Column = Table->ColumnsStructs.AddDefaulted_GetRef();
		Column.InitializeAs(ColumnStruct);
		const FObjectProperty* ChooserProperty = CastField<FObjectProperty>(ColumnStruct->FindPropertyByName(TEXT("Chooser")));
		const FArrayProperty* RowsProperty = CastField<FArrayProperty>(ColumnStruct->FindPropertyByName(TEXT("RowValues")));
		ASSERT_THAT(IsTrue(ChooserProperty != nullptr && RowsProperty != nullptr));
		CA_ASSUME(ChooserProperty != nullptr && RowsProperty != nullptr);
		ChooserProperty->SetObjectPropertyValue_InContainer(Column.GetMutableMemory(), Table);
		FScriptArrayHelper Rows(RowsProperty, RowsProperty->ContainerPtrToValuePtr<void>(Column.GetMutableMemory()));
		Rows.Resize(1);
		// As on load: builds the column's row mapping, which evaluation validates
		Column.GetMutable<FChooserColumnBase>().PostLoad();

		TestRunner->AddExpectedError(TEXT("FPoseSearchColumn::Filter, missing IPoseHistory when filtering chooser table"), EAutomationExpectedErrorFlags::Contains, 1);
		UObject* Selected = Evaluate(Table, *Vars.Instance);
		ASSERT_THAT(IsTrue(Selected == Fallback, TEXT("No pose history: the row is filtered out and the fallback is used")));
	}

	// CovID: G3-081 - Reordering enum entries keeps chooser Enum cells matched by entry name (re-resolved on load)
	TEST_METHOD(EnumColumn_ReorderedEnumRematchesByName)
	{
		UUserDefinedEnum* Enum = Cast<UUserDefinedEnum>(FEnumEditorUtils::CreateUserDefinedEnum(GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UUserDefinedEnum::StaticClass(), TEXT("E_CovReorder")), RF_Transient | RF_Public));
		ASSERT_THAT(IsNotNull(Enum));
		while (Enum->NumEnums() - 1 < 3)
		{
			FEnumEditorUtils::AddNewEnumeratorForUserDefinedEnum(Enum);
		}
		const FName Third = Enum->GetNameByIndex(2);
		const int64 ThirdValueBefore = Enum->GetValueByName(Third);

		UUAFSharedVariables* SV = Track(CreateSharedVariables(TEXT("SV_CovChooser_EnumReorder")));
		ASSERT_THAT(IsNotNull(SV));
		const FAnimNextParamType EnumType(EPropertyBagPropertyType::Enum, EPropertyBagContainerType::None, Enum);
		ASSERT_THAT(IsTrue(AddVar(SV, TEXT("Mode"), EnumType, TEXT(""))));
		UUAFRigVMAssetLibrary::RecompileVM(SV);
		FCoverageVariables Vars;
		Vars.Init(SV);
		auto SetMode = [&](int64 InValue)
		{
			const uint8 Byte = static_cast<uint8>(InValue);
			return Vars.Instance->SetVariable(FAnimNextVariableReference::FromName(TEXT("Mode"), SV), EnumType, TConstArrayView<uint8>(&Byte, 1)) == EPropertyBagResult::Success;
		};

		UUAFAnimChooserTable* Table = NewChooserTable();
		UObject* ThirdRow = NewResultMarker();
		UObject* AnyRow = NewResultMarker();
		AddAssetRow(Table, ThirdRow);
		AddAssetRow(Table, AnyRow);
		FEnumColumn& Column = AddColumn<FEnumColumn>(Table);
		Column.InputValue = MakeAnimParam<FEnumAnimProperty>(SV, TEXT("Mode"));
		FChooserEnumRowData ThirdCell;
		ThirdCell.Value = static_cast<uint8>(ThirdValueBefore);
		ThirdCell.ValueName = Third;
		FChooserEnumRowData AnyCell;
		AnyCell.Comparison = EEnumColumnCellValueComparison::MatchAny;
		Column.RowValues = { ThirdCell, AnyCell };
		ASSERT_THAT(IsTrue(Column.InputValue.Get<FChooserParameterEnumBase>().GetEnum() == Enum, TEXT("Column resolves the variable's enum")));

		ASSERT_THAT(IsTrue(SetMode(ThirdValueBefore)));
		ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == ThirdRow, TEXT("Cell matches its entry before the reorder")));

		// Move the third entry to the front, then reload the column (PostLoad re-resolves cells by name)
		FEnumEditorUtils::MoveEnumeratorInUserDefinedEnum(Enum, 2, 0);
		const int64 ThirdValueAfter = Enum->GetValueByName(Third);
		static_cast<FChooserColumnBase&>(Column).PostLoad();
		ASSERT_THAT(AreEqual(static_cast<int64>(Column.RowValues[0].Value), ThirdValueAfter, TEXT("Cell value follows the entry name")));
		ASSERT_THAT(IsTrue(Column.RowValues[0].ValueName == Third));
		ASSERT_THAT(IsTrue(SetMode(ThirdValueAfter)));
		ASSERT_THAT(IsTrue(Evaluate(Table, *Vars.Instance) == ThirdRow, *FString::Printf(TEXT("Still matches the same named entry (value %lld -> %lld)"), ThirdValueBefore, ThirdValueAfter)));
	}
};

} // namespace UE::UAF::Coverage::Chooser

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
