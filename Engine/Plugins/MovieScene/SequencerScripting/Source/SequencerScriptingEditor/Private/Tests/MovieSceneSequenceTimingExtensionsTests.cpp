// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneSequenceTimingExtensionsTests.h"
#include "ExtensionLibraries/MovieSceneSequenceExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include <limits>

#include "Blueprint/BlueprintExceptionInfo.h"
#include "Containers/Set.h"
#include "Delegates/IDelegateInstance.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "MovieScene.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/ScopeExit.h"
#include "MovieSceneClock.h"
#include "MovieSceneFwd.h"
#include "ScopedTransaction.h"
#include "SequencerScriptingRange.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/Class.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/Script.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	class FRejectClockSourceReferenceFilter final : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = FText::FromString(TEXT("Rejected for clock source test"));
			}
			return false;
		}
	};

	struct FSequenceTimingAssetFixture
	{
		FSequenceTimingAssetFixture()
			: Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/SequenceTimingPermissions/%s"), *Owner.ToString()))
		{
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), "Sequence", RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			Package->SetDirtyFlag(false);
		}

		~FSequenceTimingAssetFixture()
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
	};
}

BEGIN_DEFINE_SPEC(FMovieSceneSequenceTimingSpec, "AI.Sequencer.MovieSceneSequenceTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
END_DEFINE_SPEC(FMovieSceneSequenceTimingSpec)

void FMovieSceneSequenceTimingSpec::Define()
{
	BeforeEach([this]()
	{
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
	});

	AfterEach([this]()
	{
		Sequence.Reset();
	});

	It("exposes timing directly on the sequence library and preserves Python and Blueprint bindings", [this]()
	{
		UClass* TimingClass = UMovieSceneSequenceExtensions::StaticClass();
		TestTrue(TEXT("Timing provider interface"), TimingClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		const TSet<FName> ReadNames = { "GetDisplayRate", "GetTickResolution", "GetPlaybackStart", "GetPlaybackEnd",
			"GetEvaluationType", "GetClockSource", "GetViewRangeStart", "GetViewRangeEnd", "GetWorkRangeStart", "GetWorkRangeEnd", "GetCustomClockSource" };
		const TSet<FName> WriteNames = { "SetDisplayRate", "SetTickResolution", "SetPlaybackStart", "SetPlaybackEnd",
			"SetPlaybackRange", "SetEvaluationType", "SetClockSource", "SetViewRange", "SetWorkRange", "SetCustomClockSource" };
		const TSet<FName> PythonOnlyNames = { "SetPlaybackRange", "SetViewRange", "SetWorkRange", "SetCustomClockSource", "GetCustomClockSource" };
		int32 ToolCount = 0;
		TSet<FName> ExpectedNames = ReadNames;
		ExpectedNames.Append(WriteNames);
		for (const FName Name : ExpectedNames)
		{
			const UFunction* Function = TimingClass->FindFunctionByName(Name);
			if (!TestNotNull(TEXT("Method exists on its native owner"), Function))
			{
				continue;
			}
			++ToolCount;
			TestTrue(TEXT("MCP callable"), Function->HasMetaData("AICallable"));
			TestTrue(TEXT("Static dispatch"), Function->HasAnyFunctionFlags(FUNC_Static));
			const bool bExistingBlueprintMethod = !PythonOnlyNames.Contains(Name);
			TestEqual(TEXT("Existing Blueprint exposure preserved"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable), bExistingBlueprintMethod);
			TestTrue(TEXT("Direct Python exposure"), Function->HasMetaData(bExistingBlueprintMethod ? "ScriptMethod" : "PythonCallable"));
			TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"),
				ReadNames.Contains(Name) ? FString(TEXT("Read")) : FString(TEXT("Write")));
		}
		TestEqual(TEXT("Selected tool count"), ToolCount, 21);
		// Any other AI tool that reads or writes timing must be reviewed and added to the sets above.
		const TSet<FName> StructureNames = { "IsPlaybackRangeLocked", "SetPlaybackRangeLocked" };
		for (TFieldIterator<UFunction> Function(TimingClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			const FString FunctionName = Function->GetName();
			const bool bTimingTool = FunctionName.Contains(TEXT("Rate")) || FunctionName.Contains(TEXT("Resolution"))
				|| FunctionName.Contains(TEXT("Playback")) || FunctionName.Contains(TEXT("Evaluation"))
				|| FunctionName.Contains(TEXT("Clock")) || FunctionName.Contains(TEXT("ViewRange")) || FunctionName.Contains(TEXT("WorkRange"));
			if (Function->HasMetaData("AICallable") && bTimingTool && !StructureNames.Contains(Function->GetFName()))
			{
				TestTrue(*FString::Printf(TEXT("%s is a reviewed timing tool"), *FunctionName), ExpectedNames.Contains(Function->GetFName()));
			}
		}
		for (const FName Name : { FName("SetPlaybackRange"), FName("SetViewRange"), FName("SetWorkRange") })
		{
			const UFunction* Function = TimingClass->FindFunctionByName(Name);
			if (TestNotNull(TEXT("Atomic setter exists"), Function))
			{
				TestTrue(TEXT("Atomic setter is Python callable"), Function->HasMetaData("PythonCallable"));
				TestTrue(TEXT("Atomic setter is hoisted onto sequences"), Function->HasMetaData("ScriptMethod"));
				TestFalse(TEXT("Atomic setter adds no Blueprint node"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
			}
		}
	});

	It("converts display frames to ticks and migrates tick resolution without changing playback time", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(24, 1));
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(48000, 1));
		UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 10, 34);
		TestTrue(TEXT("Display rate"), UMovieSceneSequenceExtensions::GetDisplayRate(Sequence.Get()) == FFrameRate(24, 1));
		TestTrue(TEXT("Tick resolution"), UMovieSceneSequenceExtensions::GetTickResolution(Sequence.Get()) == FFrameRate(48000, 1));
		TestEqual(TEXT("Native inclusive start"), Scene->GetPlaybackRange().GetLowerBoundValue().Value, 20000);
		TestEqual(TEXT("Native exclusive end"), Scene->GetPlaybackRange().GetUpperBoundValue().Value, 68000);
		TestEqual(TEXT("Display start"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), 10);
		TestEqual(TEXT("Display end"), UMovieSceneSequenceExtensions::GetPlaybackEnd(Sequence.Get()), 34);
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(24000, 1));
		TestEqual(TEXT("Migrated inclusive start"), Scene->GetPlaybackRange().GetLowerBoundValue().Value, 10000);
		TestEqual(TEXT("Migrated exclusive end"), Scene->GetPlaybackRange().GetUpperBoundValue().Value, 34000);
		TestEqual(TEXT("Display start after migration"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), 10);
		TestEqual(TEXT("Display end after migration"), UMovieSceneSequenceExtensions::GetPlaybackEnd(Sequence.Get()), 34);
	});

	It("allows an empty native range but rejects reversed bounds before mutation", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieScene* Scene = Sequence->GetMovieScene();
		UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 10, 20);
		const TArray<FString> Errors = CaptureScriptErrors([this]() { UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 21, 20); });
		TestTrue(TEXT("Reversed range error"), IsSingleError(Errors, TEXT("Playback start must not exceed playback end")));
		TestEqual(TEXT("Range unchanged"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), 10);
		UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 20, 20);
		TestTrue(TEXT("Equal bounds form empty range"), Scene->GetPlaybackRange().IsEmpty());
	});

	It("rejects a playback range that overflows the tick resolution without changing the range", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(30, 1));
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(24000, 1));
		UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 10, 20);
		const TArray<FString> Errors = CaptureScriptErrors([this]()
		{
			UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 0, MAX_int32);
			UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), MIN_int32, 0);
		});
		TestEqual(TEXT("One error per overflowing call"), Errors.Num(), 2);
		TestTrue(TEXT("Overflow diagnostic"), AllErrorsContain(Errors, TEXT("too large for the sequence tick resolution")));
		TestEqual(TEXT("Start unchanged"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), 10);
		TestEqual(TEXT("End unchanged"), UMovieSceneSequenceExtensions::GetPlaybackEnd(Sequence.Get()), 20);
	});

	It("rejects single-bound playback edits that overflow or use unusable rates without changing the range", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieScene* Scene = Sequence->GetMovieScene();
		UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(30, 1));
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(24000, 1));
		UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 10, 20);
		const TRange<FFrameNumber> OriginalRange = Scene->GetPlaybackRange();
		const TArray<FString> OverflowErrors = CaptureScriptErrors([this]()
		{
			UMovieSceneSequenceExtensions::SetPlaybackStart(Sequence.Get(), MAX_int32);
			UMovieSceneSequenceExtensions::SetPlaybackEnd(Sequence.Get(), MIN_int32);
		});
		TestEqual(TEXT("One error per overflowing call"), OverflowErrors.Num(), 2);
		TestTrue(TEXT("Overflow diagnostic"), AllErrorsContain(OverflowErrors, TEXT("too large for the sequence tick resolution")));
		TestTrue(TEXT("Range unchanged by overflow"), Scene->GetPlaybackRange() == OriginalRange);

		UMovieSceneSequenceExtensions::SetTickResolutionDirectly(Sequence.Get(), FFrameRate(0, 1));
		const TArray<FString> RateErrors = CaptureScriptErrors([this]()
		{
			UMovieSceneSequenceExtensions::SetPlaybackStart(Sequence.Get(), 5);
			UMovieSceneSequenceExtensions::SetPlaybackEnd(Sequence.Get(), 25);
		});
		TestEqual(TEXT("One error per unusable-rate call"), RateErrors.Num(), 2);
		TestTrue(TEXT("Rate diagnostic"), AllErrorsContain(RateErrors, TEXT("Movie scene tick resolution must have a positive numerator and denominator")));
		TestTrue(TEXT("Range unchanged by unusable rate"), Scene->GetPlaybackRange() == OriginalRange);
	});

	It("applies successive playback start and end edits that move the range past its old end", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(24, 1));
		UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 0, 10);
		const TArray<FString> Errors = CaptureScriptErrors([this]()
		{
			UMovieSceneSequenceExtensions::SetPlaybackStart(Sequence.Get(), 100);
			UMovieSceneSequenceExtensions::SetPlaybackEnd(Sequence.Get(), 120);
		});
		TestEqual(TEXT("Successive setters raise nothing"), Errors.Num(), 0);
		TestEqual(TEXT("Moved start"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), 100);
		TestEqual(TEXT("Moved end"), UMovieSceneSequenceExtensions::GetPlaybackEnd(Sequence.Get()), 120);
	});

	It("rejects invalid frame rates without partial mutation and roundtrips typed enums", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameRate OriginalDisplayRate = Scene->GetDisplayRate();
		const FFrameRate OriginalTickResolution = Scene->GetTickResolution();
		const TRange<FFrameNumber> OriginalPlaybackRange = Scene->GetPlaybackRange();
		const TArray<FString> DisplayErrors = CaptureScriptErrors([this]() { UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(0, 1)); });
		TestTrue(TEXT("Display rate error"), IsSingleError(DisplayErrors, TEXT("Display rate must have a positive numerator and denominator")));
		const TArray<FString> TickErrors = CaptureScriptErrors([this]() { UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(24, 0)); });
		TestTrue(TEXT("Tick resolution error"), IsSingleError(TickErrors, TEXT("Requested tick resolution must have a positive numerator and denominator")));
		TestTrue(TEXT("Display rate retained"), Scene->GetDisplayRate() == OriginalDisplayRate);
		TestTrue(TEXT("Tick resolution retained"), Scene->GetTickResolution() == OriginalTickResolution);
		TestTrue(TEXT("Playback retained"), Scene->GetPlaybackRange() == OriginalPlaybackRange);
		UMovieSceneSequenceExtensions::SetEvaluationType(Sequence.Get(), EMovieSceneEvaluationType::FrameLocked);
		UMovieSceneSequenceExtensions::SetClockSource(Sequence.Get(), EUpdateClockSource::Timecode);
		TestEqual(TEXT("Typed evaluation mode"), UMovieSceneSequenceExtensions::GetEvaluationType(Sequence.Get()), EMovieSceneEvaluationType::FrameLocked);
		TestEqual(TEXT("Typed clock source"), UMovieSceneSequenceExtensions::GetClockSource(Sequence.Get()), EUpdateClockSource::Timecode);
	});

	It("enforces null and scene read-only access before mutation", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameRate OriginalDisplayRate = Scene->GetDisplayRate();
		const TArray<FString> NullErrors = CaptureScriptErrors([]()
		{
			UMovieSceneSequenceExtensions::GetDisplayRate(nullptr);
			UMovieSceneSequenceExtensions::SetPlaybackRange(nullptr, 1, 2);
		});
		TestEqual(TEXT("Null errors"), NullErrors.Num(), 2);
		TestTrue(TEXT("Null sequence diagnostic"), AllErrorsContain(NullErrors, TEXT("on a null sequence")));
		Scene->SetReadOnly(true);
		FFrameRate ReadRate;
		const TArray<FString> ReadErrors = CaptureScriptErrors([this, &ReadRate]() { ReadRate = UMovieSceneSequenceExtensions::GetDisplayRate(Sequence.Get()); });
		TestEqual(TEXT("Read-only scene read raises nothing"), ReadErrors.Num(), 0);
		TestTrue(TEXT("Read-only scene remains readable"), ReadRate == OriginalDisplayRate);
		const TArray<FString> WriteErrors = CaptureScriptErrors([this]()
		{
			UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(24, 1));
			UMovieSceneSequenceExtensions::SetEvaluationType(Sequence.Get(), EMovieSceneEvaluationType::FrameLocked);
		});
		TestEqual(TEXT("Scene write errors"), WriteErrors.Num(), 2);
		TestTrue(TEXT("Read-only scene diagnostic"), AllErrorsContain(WriteErrors, TEXT("read-only")));
		TestTrue(TEXT("Display rate unchanged"), Scene->GetDisplayRate() == OriginalDisplayRate);
		Scene->SetReadOnly(false);
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("rejects hidden-asset reads and writes") : TEXT("allows read-only-asset reads but rejects writes"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FSequenceTimingAssetFixture Restricted;
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? IAssetTools::Get().GetFolderPermissionList()
				: IAssetTools::Get().GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
			using namespace UE::SequencerScripting::Tests;
			const TCHAR* Diagnostic = bHidden ? TEXT("The owning asset is not visible in this editor") : TEXT("The owning asset is read-only in this editor");
			FFrameRate ReadRate;
			const TArray<FString> ReadErrors = CaptureScriptErrors([&Restricted, &ReadRate]()
			{
				ReadRate = UMovieSceneSequenceExtensions::GetDisplayRate(Restricted.Sequence.Get());
			});
			if (bHidden)
			{
				TestTrue(TEXT("Hidden read error"), IsSingleError(ReadErrors, Diagnostic));
			}
			else
			{
				TestEqual(TEXT("Read-only asset read raises nothing"), ReadErrors.Num(), 0);
				TestTrue(TEXT("Visible display rate"), ReadRate == Restricted.Sequence->GetMovieScene()->GetDisplayRate());
			}
			const TArray<FString> WriteErrors = CaptureScriptErrors([&Restricted]()
			{
				UMovieSceneSequenceExtensions::SetDisplayRate(Restricted.Sequence.Get(), FFrameRate(24, 1));
				UMovieSceneSequenceExtensions::SetPlaybackRange(Restricted.Sequence.Get(), 1, 2);
			});
			TestEqual(TEXT("Write error count"), WriteErrors.Num(), 2);
			TestTrue(TEXT("Asset policy diagnostic"), AllErrorsContain(WriteErrors, Diagnostic));
			TestFalse(TEXT("Denied writes leave package clean"), Restricted.Package->IsDirty());
		});
	}

	It("records timing changes in a caller-owned undo transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameRate InitialDisplayRate = Scene->GetDisplayRate();
		const TRange<FFrameNumber> InitialPlaybackRange = Scene->GetPlaybackRange();
		// Holds the replaced transactor alive while the test buffer is installed.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSequenceExtensionsTests", "EditTiming", "Edit sequence timing"));
			UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(24, 1));
			UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 10, 20);
		}
		TestTrue(TEXT("Rate changed"), Scene->GetDisplayRate() == FFrameRate(24, 1));
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Rate undone"), Scene->GetDisplayRate() == InitialDisplayRate);
		TestTrue(TEXT("Range undone"), Scene->GetPlaybackRange() == InitialPlaybackRange);
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestTrue(TEXT("Rate redone"), Scene->GetDisplayRate() == FFrameRate(24, 1));
		TestEqual(TEXT("Range start redone"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), 10);
	});
	It("sets and reads the view and work ranges independently", [this]()
	{
		UMovieSceneSequenceExtensions::SetViewRange(Sequence.Get(), 2.0, 8.0);
		UMovieSceneSequenceExtensions::SetWorkRange(Sequence.Get(), -1.0, 12.5);
		TestEqual(TEXT("View start"), UMovieSceneSequenceExtensions::GetViewRangeStart(Sequence.Get()), 2.0);
		TestEqual(TEXT("View end"), UMovieSceneSequenceExtensions::GetViewRangeEnd(Sequence.Get()), 8.0);
		TestEqual(TEXT("Work start"), UMovieSceneSequenceExtensions::GetWorkRangeStart(Sequence.Get()), -1.0);
		TestEqual(TEXT("Work end"), UMovieSceneSequenceExtensions::GetWorkRangeEnd(Sequence.Get()), 12.5);
		UMovieSceneSequenceExtensions::SetViewRange(Sequence.Get(), 3.0, 4.0);
		TestEqual(TEXT("View start updated"), UMovieSceneSequenceExtensions::GetViewRangeStart(Sequence.Get()), 3.0);
		TestEqual(TEXT("View end updated"), UMovieSceneSequenceExtensions::GetViewRangeEnd(Sequence.Get()), 4.0);
		TestEqual(TEXT("Work start untouched by view edit"), UMovieSceneSequenceExtensions::GetWorkRangeStart(Sequence.Get()), -1.0);
		TestEqual(TEXT("Work end untouched by view edit"), UMovieSceneSequenceExtensions::GetWorkRangeEnd(Sequence.Get()), 12.5);
	});

	It("rejects non-finite and non-increasing view and work ranges before mutation", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneSequenceExtensions::SetViewRange(Sequence.Get(), 2.0, 8.0);
		UMovieSceneSequenceExtensions::SetWorkRange(Sequence.Get(), 1.0, 9.0);
		const double NaN = std::numeric_limits<double>::quiet_NaN();
		const double Infinity = std::numeric_limits<double>::infinity();
		const TArray<TPair<double, double>> InvalidRanges = {
			{ 0.0, NaN }, { NaN, 1.0 }, { 0.0, Infinity }, { -Infinity, 1.0 }, { 5.0, 5.0 }, { 6.0, 5.0 } };
		for (const TPair<double, double>& Range : InvalidRanges)
		{
			const TArray<FString> ViewErrors = CaptureScriptErrors([this, &Range]()
			{
				UMovieSceneSequenceExtensions::SetViewRange(Sequence.Get(), Range.Key, Range.Value);
			});
			TestTrue(TEXT("View range diagnostic"), IsSingleError(ViewErrors, TEXT("The view range requires finite bounds with start before end")));
			const TArray<FString> WorkErrors = CaptureScriptErrors([this, &Range]()
			{
				UMovieSceneSequenceExtensions::SetWorkRange(Sequence.Get(), Range.Key, Range.Value);
			});
			TestTrue(TEXT("Work range diagnostic"), IsSingleError(WorkErrors, TEXT("The work range requires finite bounds with start before end")));
		}
		TestEqual(TEXT("View start retained"), UMovieSceneSequenceExtensions::GetViewRangeStart(Sequence.Get()), 2.0);
		TestEqual(TEXT("View end retained"), UMovieSceneSequenceExtensions::GetViewRangeEnd(Sequence.Get()), 8.0);
		TestEqual(TEXT("Work start retained"), UMovieSceneSequenceExtensions::GetWorkRangeStart(Sequence.Get()), 1.0);
		TestEqual(TEXT("Work end retained"), UMovieSceneSequenceExtensions::GetWorkRangeEnd(Sequence.Get()), 9.0);
	});

	It("records view and work range edits in a caller-owned undo transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UMovieSceneSequenceExtensions::SetViewRange(Sequence.Get(), 1.0, 2.0);
		UMovieSceneSequenceExtensions::SetWorkRange(Sequence.Get(), 0.0, 3.0);
		// Holds the replaced transactor alive while the test buffer is installed.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSequenceExtensionsTests", "EditRanges", "Edit sequence ranges"));
			UMovieSceneSequenceExtensions::SetViewRange(Sequence.Get(), 10.0, 20.0);
			UMovieSceneSequenceExtensions::SetWorkRange(Sequence.Get(), 5.0, 25.0);
		}
		TestEqual(TEXT("View start changed"), UMovieSceneSequenceExtensions::GetViewRangeStart(Sequence.Get()), 10.0);
		TestEqual(TEXT("Work end changed"), UMovieSceneSequenceExtensions::GetWorkRangeEnd(Sequence.Get()), 25.0);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("View start undone"), UMovieSceneSequenceExtensions::GetViewRangeStart(Sequence.Get()), 1.0);
		TestEqual(TEXT("View end undone"), UMovieSceneSequenceExtensions::GetViewRangeEnd(Sequence.Get()), 2.0);
		TestEqual(TEXT("Work start undone"), UMovieSceneSequenceExtensions::GetWorkRangeStart(Sequence.Get()), 0.0);
		TestEqual(TEXT("Work end undone"), UMovieSceneSequenceExtensions::GetWorkRangeEnd(Sequence.Get()), 3.0);
		TestTrue(TEXT("Redo"), GEditor->RedoTransaction());
		TestEqual(TEXT("View end redone"), UMovieSceneSequenceExtensions::GetViewRangeEnd(Sequence.Get()), 20.0);
		TestEqual(TEXT("Work start redone"), UMovieSceneSequenceExtensions::GetWorkRangeStart(Sequence.Get()), 5.0);
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("rejects hidden-asset playback, view, and work range access") : TEXT("allows read-only-asset range reads but rejects range writes"), [this, bHidden]()
		{
			using namespace UE::SequencerScripting::Tests;
			FSequenceTimingAssetFixture Restricted;
			UMovieSceneSequence* Target = Restricted.Sequence.Get();
			UMovieScene* Scene = Restricted.Sequence->GetMovieScene();
			UMovieSceneSequenceExtensions::SetViewRange(Target, 2.0, 8.0);
			UMovieSceneSequenceExtensions::SetWorkRange(Target, 1.0, 9.0);
			const TRange<FFrameNumber> OriginalPlaybackRange = Scene->GetPlaybackRange();
			const FFrameRate OriginalTickResolution = Scene->GetTickResolution();
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? IAssetTools::Get().GetFolderPermissionList()
				: IAssetTools::Get().GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
			Restricted.Package->SetDirtyFlag(false);
			const TCHAR* Diagnostic = bHidden ? TEXT("The owning asset is not visible in this editor") : TEXT("The owning asset is read-only in this editor");
			const TArray<TFunction<void()>> Reads = {
				[Target]() { UMovieSceneSequenceExtensions::GetPlaybackRange(Target); },
				[Target]() { UMovieSceneSequenceExtensions::GetPlaybackStartSeconds(Target); },
				[Target]() { UMovieSceneSequenceExtensions::GetPlaybackEndSeconds(Target); },
				[Target]() { UMovieSceneSequenceExtensions::GetViewRangeStart(Target); },
				[Target]() { UMovieSceneSequenceExtensions::GetViewRangeEnd(Target); },
				[Target]() { UMovieSceneSequenceExtensions::GetWorkRangeStart(Target); },
				[Target]() { UMovieSceneSequenceExtensions::GetWorkRangeEnd(Target); },
			};
			const TArray<TFunction<void()>> Writes = {
				[Target]() { UMovieSceneSequenceExtensions::SetPlaybackStartSeconds(Target, 1.f); },
				[Target]() { UMovieSceneSequenceExtensions::SetPlaybackEndSeconds(Target, 2.f); },
				[Target]() { UMovieSceneSequenceExtensions::SetViewRangeStart(Target, 3.0); },
				[Target]() { UMovieSceneSequenceExtensions::SetViewRangeEnd(Target, 4.0); },
				[Target]() { UMovieSceneSequenceExtensions::SetWorkRangeStart(Target, 3.0); },
				[Target]() { UMovieSceneSequenceExtensions::SetWorkRangeEnd(Target, 4.0); },
				[Target]() { UMovieSceneSequenceExtensions::SetViewRange(Target, 3.0, 4.0); },
				[Target]() { UMovieSceneSequenceExtensions::SetWorkRange(Target, 3.0, 4.0); },
				[Target]() { UMovieSceneSequenceExtensions::SetTickResolutionDirectly(Target, FFrameRate(24000, 1)); },
			};
			const TArray<FString> ReadErrors = CaptureScriptErrors([&Reads]()
			{
				for (const TFunction<void()>& Read : Reads)
				{
					Read();
				}
			});
			TestEqual(TEXT("Read errors"), ReadErrors.Num(), bHidden ? Reads.Num() : 0);
			TestTrue(TEXT("Read diagnostic"), AllErrorsContain(ReadErrors, Diagnostic));
			const TArray<FString> WriteErrors = CaptureScriptErrors([&Writes]()
			{
				for (const TFunction<void()>& Write : Writes)
				{
					Write();
				}
			});
			TestEqual(TEXT("Write errors"), WriteErrors.Num(), Writes.Num());
			TestTrue(TEXT("Write diagnostic"), AllErrorsContain(WriteErrors, Diagnostic));
			TestTrue(TEXT("Playback range unchanged"), Scene->GetPlaybackRange() == OriginalPlaybackRange);
			TestTrue(TEXT("Tick resolution unchanged"), Scene->GetTickResolution() == OriginalTickResolution);
			TestEqual(TEXT("View start unchanged"), Scene->GetEditorData().ViewStart, 2.0);
			TestEqual(TEXT("View end unchanged"), Scene->GetEditorData().ViewEnd, 8.0);
			TestEqual(TEXT("Work start unchanged"), Scene->GetEditorData().WorkStart, 1.0);
			TestEqual(TEXT("Work end unchanged"), Scene->GetEditorData().WorkEnd, 9.0);
			TestFalse(TEXT("Denied writes leave package clean"), Restricted.Package->IsDirty());
		});
	}

	It("stores seconds-based playback edits, single-bound view and work edits, and direct tick changes", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		UMovieSceneSequenceExtensions::SetDisplayRate(Sequence.Get(), FFrameRate(30, 1));
		UMovieSceneSequenceExtensions::SetTickResolution(Sequence.Get(), FFrameRate(24000, 1));
		UMovieSceneSequenceExtensions::SetPlaybackRange(Sequence.Get(), 0, 60);
		UMovieSceneSequenceExtensions::SetPlaybackStartSeconds(Sequence.Get(), 1.f);
		UMovieSceneSequenceExtensions::SetPlaybackEndSeconds(Sequence.Get(), 3.f);
		TestEqual(TEXT("Start display frame"), UMovieSceneSequenceExtensions::GetPlaybackStart(Sequence.Get()), 30);
		TestEqual(TEXT("End display frame"), UMovieSceneSequenceExtensions::GetPlaybackEnd(Sequence.Get()), 90);
		TestEqual(TEXT("Native start ticks"), Scene->GetPlaybackRange().GetLowerBoundValue().Value, 24000);
		TestEqual(TEXT("Native end ticks"), Scene->GetPlaybackRange().GetUpperBoundValue().Value, 72000);
		TestTrue(TEXT("Start seconds"), FMath::IsNearlyEqual(UMovieSceneSequenceExtensions::GetPlaybackStartSeconds(Sequence.Get()), 1.f));
		TestTrue(TEXT("End seconds"), FMath::IsNearlyEqual(UMovieSceneSequenceExtensions::GetPlaybackEndSeconds(Sequence.Get()), 3.f));

		UMovieSceneSequenceExtensions::SetViewRange(Sequence.Get(), 0.0, 10.0);
		UMovieSceneSequenceExtensions::SetWorkRange(Sequence.Get(), 0.0, 20.0);
		UMovieSceneSequenceExtensions::SetViewRangeStart(Sequence.Get(), 2.0);
		TestEqual(TEXT("View start edited"), UMovieSceneSequenceExtensions::GetViewRangeStart(Sequence.Get()), 2.0);
		TestEqual(TEXT("View end untouched"), UMovieSceneSequenceExtensions::GetViewRangeEnd(Sequence.Get()), 10.0);
		UMovieSceneSequenceExtensions::SetViewRangeEnd(Sequence.Get(), 9.0);
		TestEqual(TEXT("View end edited"), UMovieSceneSequenceExtensions::GetViewRangeEnd(Sequence.Get()), 9.0);
		UMovieSceneSequenceExtensions::SetWorkRangeStart(Sequence.Get(), 4.0);
		TestEqual(TEXT("Work start edited"), UMovieSceneSequenceExtensions::GetWorkRangeStart(Sequence.Get()), 4.0);
		TestEqual(TEXT("Work end untouched"), UMovieSceneSequenceExtensions::GetWorkRangeEnd(Sequence.Get()), 20.0);
		UMovieSceneSequenceExtensions::SetWorkRangeEnd(Sequence.Get(), 18.0);
		TestEqual(TEXT("Work end edited"), UMovieSceneSequenceExtensions::GetWorkRangeEnd(Sequence.Get()), 18.0);
		TestEqual(TEXT("View start still intact"), UMovieSceneSequenceExtensions::GetViewRangeStart(Sequence.Get()), 2.0);

		UMovieSceneSequenceExtensions::SetTickResolutionDirectly(Sequence.Get(), FFrameRate(48000, 1));
		TestTrue(TEXT("Tick resolution replaced"), UMovieSceneSequenceExtensions::GetTickResolution(Sequence.Get()) == FFrameRate(48000, 1));
		TestEqual(TEXT("Direct change does not migrate native start"), Scene->GetPlaybackRange().GetLowerBoundValue().Value, 24000);
		TestEqual(TEXT("Direct change does not migrate native end"), Scene->GetPlaybackRange().GetUpperBoundValue().Value, 72000);
	});

	It("points the custom clock at a clock source and assigns a new clock when the source changes", [this]()
	{
		UMovieSceneTestCustomClockSource* FirstSource = NewObject<UMovieSceneTestCustomClockSource>(GetTransientPackage());
		UMovieSceneTestCustomClockSource* SecondSource = NewObject<UMovieSceneTestCustomClockSource>(GetTransientPackage());
		TestNull(TEXT("No source initially"), UMovieSceneSequenceExtensions::GetCustomClockSource(Sequence.Get()));

		UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), FirstSource);
		TestEqual(TEXT("Clock source is custom"), UMovieSceneSequenceExtensions::GetClockSource(Sequence.Get()), EUpdateClockSource::Custom);
		const UMovieSceneExternalClock* Clock = Cast<UMovieSceneExternalClock>(UMovieSceneSequenceExtensions::GetCustomClock(Sequence.Get()));
		TestNotNull(TEXT("External clock"), Clock);
		TestEqual(TEXT("First source"), UMovieSceneSequenceExtensions::GetCustomClockSource(Sequence.Get()), static_cast<UObject*>(FirstSource));

		UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), SecondSource);
		TestEqual(TEXT("Second source"), UMovieSceneSequenceExtensions::GetCustomClockSource(Sequence.Get()), static_cast<UObject*>(SecondSource));
		// A new clock goes through UMovieScene::SetCustomClock, which broadcasts the change to playback.
		TestTrue(TEXT("New clock assigned"), Cast<UMovieSceneExternalClock>(UMovieSceneSequenceExtensions::GetCustomClock(Sequence.Get())) != Clock);

		UMovieSceneSequenceExtensions::SetClockSource(Sequence.Get(), EUpdateClockSource::Tick);
		TestNull(TEXT("No source once the clock is not custom"), UMovieSceneSequenceExtensions::GetCustomClockSource(Sequence.Get()));
	});

	It("accepts an actor whose clock source is one of its components, as the picker does", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		if (!TestNotNull(TEXT("Editor world"), World))
		{
			return;
		}
		AActor* Actor = World->SpawnActor<AActor>();
		NewObject<UMovieSceneTestCustomClockSourceComponent>(Actor);
		ON_SCOPE_EXIT
		{
			World->DestroyActor(Actor);
		};

		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, Actor]()
		{
			UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), Actor);
		});
		TestTrue(TEXT("No errors"), Errors.IsEmpty());
		TestEqual(TEXT("Actor is the source"), UMovieSceneSequenceExtensions::GetCustomClockSource(Sequence.Get()), static_cast<UObject*>(Actor));

		AActor* PlainActor = World->SpawnActor<AActor>();
		ON_SCOPE_EXIT
		{
			World->DestroyActor(PlainActor);
		};
		const TArray<FString> PlainErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, PlainActor]()
		{
			UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), PlainActor);
		});
		TestTrue(TEXT("Actor without a clock component rejected"), UE::SequencerScripting::Tests::IsSingleError(PlainErrors, TEXT("does not implement MovieSceneCustomClockSource")));
	});

	It("rejects clock sources that do not implement the interface, null arguments and read-only sequences", [this]()
	{
		UMovieSceneTestCustomClockSource* Source = NewObject<UMovieSceneTestCustomClockSource>(GetTransientPackage());
		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), Sequence.Get());
			UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), nullptr);
		});
		TestEqual(TEXT("Both rejected"), Errors.Num(), 2);
		TestTrue(TEXT("Interface errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("does not implement MovieSceneCustomClockSource")));
		TestNotEqual(TEXT("Clock source unchanged"), UMovieSceneSequenceExtensions::GetClockSource(Sequence.Get()), EUpdateClockSource::Custom);

		Sequence->GetMovieScene()->SetReadOnly(true);
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, Source]()
		{
			UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), Source);
		});
		Sequence->GetMovieScene()->SetReadOnly(false);
		TestEqual(TEXT("Read-only sequence rejected"), Errors.Num(), 1);
		TestNull(TEXT("No source after rejection"), UMovieSceneSequenceExtensions::GetCustomClockSource(Sequence.Get()));

		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([Source]()
		{
			UMovieSceneSequenceExtensions::SetCustomClockSource(nullptr, Source);
			UMovieSceneSequenceExtensions::GetCustomClockSource(nullptr);
		});
		TestEqual(TEXT("One error per null sequence"), Errors.Num(), 2);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null sequence")));
	});

	It("only lets a script use a clock source asset the editor's pickers would offer", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		const FName Owner(*FGuid::NewGuid().ToString());
		const FString FolderPath = FString::Printf(TEXT("/Game/Automation/ClockSourcePermissions/%s"), *Owner.ToString());
		const TStrongObjectPtr<UPackage> Package(CreatePackage(*(FolderPath + TEXT("/ClockSource"))));
		const TStrongObjectPtr<UMovieSceneTestCustomClockSourceAsset> Source(NewObject<UMovieSceneTestCustomClockSourceAsset>(Package.Get(), TEXT("ClockSource"), RF_Public | RF_Standalone));
		const UEditorEngine::FOnMakeAssetReferenceFilter OriginalFilter = GEditor->OnMakeAssetReferenceFilter();
		ON_SCOPE_EXIT
		{
			GEditor->OnMakeAssetReferenceFilter() = OriginalFilter;
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			Source->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		};

		TArray<FString> Errors = CaptureScriptErrors([this, &Source]()
		{
			UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), Source.Get());
		});
		TestTrue(TEXT("Visible source accepted"), Errors.IsEmpty());
		TestEqual(TEXT("Source set"), UMovieSceneSequenceExtensions::GetCustomClockSource(Sequence.Get()), static_cast<UObject*>(Source.Get()));

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, FolderPath);
		UObject* HiddenRead = nullptr;
		Errors = CaptureScriptErrors([this, &Source, &HiddenRead]()
		{
			HiddenRead = UMovieSceneSequenceExtensions::GetCustomClockSource(Sequence.Get());
			UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), Source.Get());
		});
		if (TestEqual(TEXT("One error per call"), Errors.Num(), 2))
		{
			TestTrue(TEXT("Hidden source not read"), Errors[0].Contains(TEXT("The custom clock source is not visible in this editor")));
			TestTrue(TEXT("Hidden source not set"), Errors[1].Contains(TEXT("is not visible in this editor")));
		}
		TestNull(TEXT("Hidden source not returned"), HiddenRead);
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);

		UMovieSceneSequenceExtensions::SetClockSource(Sequence.Get(), EUpdateClockSource::Tick);
		GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
		{
			return MakeShared<FRejectClockSourceReferenceFilter>();
		});
		Errors = CaptureScriptErrors([this, &Source]()
		{
			UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), Source.Get());
		});
		GEditor->OnMakeAssetReferenceFilter() = OriginalFilter;
		TestTrue(TEXT("Refused reference rejected"), IsSingleError(Errors, TEXT("Rejected for clock source test")));
		TestNotEqual(TEXT("Clock not made custom by the refused reference"), UMovieSceneSequenceExtensions::GetClockSource(Sequence.Get()), EUpdateClockSource::Custom);
	});

	It("records a custom clock source in the caller's transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UMovieSceneTestCustomClockSource* Source = NewObject<UMovieSceneTestCustomClockSource>(GetTransientPackage());
		const EUpdateClockSource OriginalClockSource = UMovieSceneSequenceExtensions::GetClockSource(Sequence.Get());
		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneSequenceTimingTests", "SetCustomClockSource", "Set custom clock source"));
			UMovieSceneSequenceExtensions::SetCustomClockSource(Sequence.Get(), Source);
		}
		TestEqual(TEXT("Custom after set"), UMovieSceneSequenceExtensions::GetClockSource(Sequence.Get()), EUpdateClockSource::Custom);
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Clock source restored"), UMovieSceneSequenceExtensions::GetClockSource(Sequence.Get()), OriginalClockSource);
	});
}

#endif
