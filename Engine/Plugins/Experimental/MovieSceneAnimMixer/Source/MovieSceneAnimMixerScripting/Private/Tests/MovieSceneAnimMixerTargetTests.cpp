// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneAnimMixerTargetExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "LevelSequence.h"
#include "Math/Vector.h"
#include "Misc/AutomationTest.h"
#include "MovieScene.h"
#include "MovieSceneAnimBusSection.h"
#include "MovieSceneAnimMixerTrackExtensions.h"
#include "MovieSceneAnimationMixerLayer.h"
#include "MovieSceneAnimationMixerTrack.h"
#include "Systems/MovieSceneAnimBlueprintTargetSystem.h"
#include "Systems/MovieSceneAnimInstanceTargetSystem.h"
#include "Systems/MovieSceneAnimMixerSystem.h"
#include "Systems/MovieSceneAnimNextTargetSystem.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::MovieSceneAnimMixerScripting::TargetTests
{
	/** Two mixer tracks on one possessable and one on another, in a sequence that is not open in Sequencer. */
	struct FTargetFixture
	{
		FTargetFixture()
		{
			const FString FolderPath = FString::Printf(TEXT("/Game/Automation/AnimMixerTargets/%s"), *FGuid::NewGuid().ToString());
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
			Sequence.Reset(NewObject<ULevelSequence>(Package.Get(), TEXT("Sequence"), RF_Public | RF_Standalone | RF_Transactional));
			Sequence->Initialize();
			UMovieScene* MovieScene = Sequence->GetMovieScene();
			const FGuid Character = MovieScene->AddPossessable(TEXT("Character"), UObject::StaticClass());
			const FGuid OtherCharacter = MovieScene->AddPossessable(TEXT("Other character"), UObject::StaticClass());
			Writer.Reset(MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Character));
			Reader.Reset(MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(Character));
			Other.Reset(MovieScene->AddTrack<UMovieSceneAnimationMixerTrack>(OtherCharacter));
			ChildBinding = Character;
			Package->SetDirtyFlag(false);
		}

		~FTargetFixture()
		{
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Writer;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Reader;
		TStrongObjectPtr<UMovieSceneAnimationMixerTrack> Other;
		FGuid ChildBinding;
	};

	FInstancedStruct MakeBusTarget(FName BusName)
	{
		FMovieSceneAnimBusTarget Target;
		Target.BusName = BusName;
		return FInstancedStruct::Make(Target);
	}

	/** Sets the target and returns the result's error, empty on success. */
	FString SetTarget(UMovieSceneAnimationMixerTrack* Track, const FInstancedStruct& Target)
	{
		return UMovieSceneAnimMixerTargetExtensions::SetMixedAnimationTargetAsync(Track, Target)->Error;
	}

	struct FScopedTestTransactionBuffer
	{
		FScopedTestTransactionBuffer()
			: Buffer(NewObject<UTransBuffer>(GetTransientPackage()))
			, BufferGuard(GEditor->Trans, InitializeBuffer(Buffer.Get()))
		{
		}

		static UTransactor* InitializeBuffer(UTransBuffer* InBuffer)
		{
			InBuffer->Initialize(1024 * 1024);
			return InBuffer;
		}

		TStrongObjectPtr<UTransBuffer> Buffer;
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard;
	};
}

BEGIN_DEFINE_SPEC(FMovieSceneAnimMixerTargetSpec, "AI.Sequencer.MovieSceneAnimMixerTools.Targets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FMovieSceneAnimMixerTargetSpec)

void FMovieSceneAnimMixerTargetSpec::Define()
{
	using namespace UE::MovieSceneAnimMixerScripting::TargetTests;

	It("exposes five reviewed Python-only methods", [this]()
	{
		const TSet<FName> Reads = { "GetMixedAnimationTarget", "GetBusNames" };
		const TSet<FName> Writes = { "SetMixedAnimationTargetAsync", "AddBusSectionAsync", "SetBusSectionBusAsync" };
		UClass* Provider = UMovieSceneAnimMixerTargetExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), Provider->ImplementsInterface(UToolsetProvider::StaticClass()));
		int32 Count = 0;
		for (TFieldIterator<UFunction> Function(Provider, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			const FName Name = Function->GetFName();
			TestTrue(FString::Printf(TEXT("Reviewed: %s"), *Name.ToString()), Reads.Contains(Name) || Writes.Contains(Name));
			TestTrue(FString::Printf(TEXT("AI callable: %s"), *Name.ToString()), Function->HasMetaData("AICallable"));
			TestTrue(FString::Printf(TEXT("Python callable: %s"), *Name.ToString()), Function->HasMetaData("PythonCallable"));
			TestFalse(FString::Printf(TEXT("Not Blueprint callable: %s"), *Name.ToString()), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
			TestEqual(FString::Printf(TEXT("Access mode: %s"), *Name.ToString()), Function->GetMetaData("AIAccessMode"),
				Reads.Contains(Name) ? FString(TEXT("Read")) : FString(TEXT("Write")));
			++Count;
		}
		TestEqual(TEXT("Method count"), Count, 5);
	});

	It("switches the target between every type and reads each back with its settings", [this]()
	{
		FTargetFixture Fixture;
		UMovieSceneAnimationMixerTrack* Track = Fixture.Writer.Get();
		TestFalse(TEXT("A new track's target is Automatic"), UMovieSceneAnimMixerTargetExtensions::GetMixedAnimationTarget(Track).IsValid());

		TestEqual(TEXT("Anim Instance"), SetTarget(Track, FInstancedStruct::Make(FMovieSceneAnimInstanceTarget())), FString());
		TestTrue(TEXT("Anim Instance type"), UMovieSceneAnimMixerTargetExtensions::GetMixedAnimationTarget(Track).GetScriptStruct() == FMovieSceneAnimInstanceTarget::StaticStruct());

		FMovieSceneAnimBlueprintTarget Blueprint;
		Blueprint.BlueprintNodeName = TEXT("UpperBody");
		TestEqual(TEXT("Anim Blueprint"), SetTarget(Track, FInstancedStruct::Make(Blueprint)), FString());
		const FInstancedStruct BlueprintRead = UMovieSceneAnimMixerTargetExtensions::GetMixedAnimationTarget(Track);
		if (TestTrue(TEXT("Anim Blueprint type"), BlueprintRead.GetScriptStruct() == FMovieSceneAnimBlueprintTarget::StaticStruct()))
		{
			TestEqual(TEXT("Node name"), BlueprintRead.Get<FMovieSceneAnimBlueprintTarget>().BlueprintNodeName, FName(TEXT("UpperBody")));
		}

		FMovieSceneAnimNextInjectionTarget Injection;
		Injection.Route = EMovieSceneAnimMixerUAFRoute::Layer;
		Injection.LayerRequest = TEXT("Sequencer");
		TestEqual(TEXT("UAF"), SetTarget(Track, FInstancedStruct::Make(Injection)), FString());
		const FInstancedStruct InjectionRead = UMovieSceneAnimMixerTargetExtensions::GetMixedAnimationTarget(Track);
		if (TestTrue(TEXT("UAF type"), InjectionRead.GetScriptStruct() == FMovieSceneAnimNextInjectionTarget::StaticStruct()))
		{
			TestTrue(TEXT("UAF route and request"), InjectionRead.Get<FMovieSceneAnimNextInjectionTarget>() == Injection);
		}

		TestEqual(TEXT("Bus"), SetTarget(Track, MakeBusTarget(TEXT("Upper"))), FString());
		TestEqual(TEXT("Bus name"), Track->MixedAnimationTarget.Get<FMovieSceneAnimBusTarget>().BusName, FName(TEXT("Upper")));

		TestEqual(TEXT("Automatic"), SetTarget(Track, FInstancedStruct()), FString());
		TestTrue(TEXT("Automatic stored as the base target"), Track->MixedAnimationTarget.GetScriptStruct() == FMovieSceneMixedAnimationTarget::StaticStruct());
		TestFalse(TEXT("Automatic reads back empty"), UMovieSceneAnimMixerTargetExtensions::GetMixedAnimationTarget(Track).IsValid());
	});

	It("rejects structs that are not user-facing targets, leaving the target unchanged", [this]()
	{
		FTargetFixture Fixture;
		UMovieSceneAnimationMixerTrack* Track = Fixture.Writer.Get();
		SetTarget(Track, FInstancedStruct::Make(FMovieSceneAnimInstanceTarget()));
		TestTrue(TEXT("Unrelated struct"), SetTarget(Track, FInstancedStruct::Make(FVector::OneVector)).Contains(TEXT("is not an animation mixer target")));
		const UScriptStruct* BakeTarget = FindObject<UScriptStruct>(nullptr, TEXT("/Script/MovieSceneAnimMixer.MovieSceneMixerBakeTarget"));
		if (TestNotNull(TEXT("Bake target type"), BakeTarget))
		{
			FInstancedStruct Hidden;
			Hidden.InitializeAs(BakeTarget, nullptr);
			TestTrue(TEXT("Hidden bake target"), SetTarget(Track, Hidden).Contains(TEXT("is not an animation mixer target")));
		}
		TestTrue(TEXT("Null track"), SetTarget(nullptr, FInstancedStruct()).Contains(TEXT("null")));
		TestTrue(TEXT("Target unchanged"), Track->MixedAnimationTarget.GetScriptStruct() == FMovieSceneAnimInstanceTarget::StaticStruct());

		Fixture.Sequence->GetMovieScene()->SetReadOnly(true);
		TestTrue(TEXT("Read-only scene"), SetTarget(Track, FInstancedStruct()).Contains(TEXT("read-only")));
		Fixture.Sequence->GetMovieScene()->SetReadOnly(false);
		TestTrue(TEXT("Target unchanged by read-only set"), Track->MixedAnimationTarget.GetScriptStruct() == FMovieSceneAnimInstanceTarget::StaticStruct());
	});

	It("refuses a bus target the track itself reads, allows a second writer as Sequencer does, and undoes a target change", [this]()
	{
		FTargetFixture Fixture;
		TestEqual(TEXT("Writer targets Upper"), SetTarget(Fixture.Writer.Get(), MakeBusTarget(TEXT("Upper"))), FString());
		TestEqual(TEXT("A second writer of Upper on the same object is only a warning"), SetTarget(Fixture.Reader.Get(), MakeBusTarget(TEXT("Upper"))), FString());

		TestTrue(TEXT("Reader reads Lower"), UMovieSceneAnimMixerTargetExtensions::AddBusSectionAsync(Fixture.Reader.Get(), 0, TEXT("Lower"))->Error.IsEmpty());
		const FString SelfRead = SetTarget(Fixture.Reader.Get(), MakeBusTarget(TEXT("Lower")));
		TestTrue(FString::Printf(TEXT("Writing a bus the track reads is refused: '%s'"), *SelfRead), SelfRead.Contains(TEXT("which it also writes to")));
		TestEqual(TEXT("The refused track keeps its bus"), Fixture.Reader->MixedAnimationTarget.Get<FMovieSceneAnimBusTarget>().BusName, FName(TEXT("Upper")));
		TestFalse(TEXT("Reading its own bus"), UMovieSceneAnimMixerTargetExtensions::AddBusSectionAsync(Fixture.Writer.Get(), 0, TEXT("Upper"))->Error.IsEmpty());

		FScopedTestTransactionBuffer TransactionBuffer;
		SetTarget(Fixture.Writer.Get(), MakeBusTarget(TEXT("Side")));
		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestEqual(TEXT("Undo restores the bus"), Fixture.Writer->MixedAnimationTarget.Get<FMovieSceneAnimBusTarget>().BusName, FName(TEXT("Upper")));
	});

	It("adds a bus section that reads another mixer's bus and lists the object's buses", [this]()
	{
		FTargetFixture Fixture;
		SetTarget(Fixture.Writer.Get(), MakeBusTarget(TEXT("Upper")));
		SetTarget(Fixture.Other.Get(), MakeBusTarget(TEXT("Elsewhere")));

		UMovieSceneAnimBusSectionAsyncResult* Added = UMovieSceneAnimMixerTargetExtensions::AddBusSectionAsync(Fixture.Reader.Get(), 0, TEXT("Upper"));
		TestTrue(FString::Printf(TEXT("Added: '%s'"), *Added->Error), Added->Error.IsEmpty());
		TArray<UMovieSceneAnimBusSection*> BusSections;
		for (UMovieSceneSection* Section : Fixture.Reader->GetAllSections())
		{
			if (UMovieSceneAnimBusSection* BusSection = Cast<UMovieSceneAnimBusSection>(Section))
			{
				BusSections.Add(BusSection);
			}
		}
		if (TestEqual(TEXT("One bus section"), BusSections.Num(), 1))
		{
			TestEqual(TEXT("Reads Upper"), BusSections[0]->BusName, FName(TEXT("Upper")));
			TestEqual(TEXT("On the first layer"), BusSections[0]->GetRowIndex(), 0);
			TestTrue(TEXT("Listed by the layer"), Fixture.Reader->GetLayer(0) && Fixture.Reader->GetLayer(0)->ContainsSection(BusSections[0]));
			TestTrue(TEXT("Spans the whole sequence"), BusSections[0]->GetRange() == TRange<FFrameNumber>::All());
		}

		const TArray<FName> Buses = UMovieSceneAnimMixerTargetExtensions::GetBusNames(Fixture.Reader.Get());
		TestTrue(TEXT("Only this object's bus"), Buses == TArray<FName>{ TEXT("Upper") });
		TestTrue(TEXT("The other object lists its own"), UMovieSceneAnimMixerTargetExtensions::GetBusNames(Fixture.Other.Get()) == TArray<FName>{ TEXT("Elsewhere") });
	});

	It("changes which bus a section reads, refusing a cycle", [this]()
	{
		FTargetFixture Fixture;
		// Writer writes Upper and reads Lower; Reader writes Lower. Reader reading Upper would close the loop.
		SetTarget(Fixture.Writer.Get(), MakeBusTarget(TEXT("Upper")));
		SetTarget(Fixture.Reader.Get(), MakeBusTarget(TEXT("Lower")));
		TestTrue(TEXT("Writer reads Lower"), UMovieSceneAnimMixerTargetExtensions::AddBusSectionAsync(Fixture.Writer.Get(), 0, TEXT("Lower"))->Error.IsEmpty());
		UMovieSceneAnimBusSectionAsyncResult* ReaderAdd = UMovieSceneAnimMixerTargetExtensions::AddBusSectionAsync(Fixture.Reader.Get(), 0, TEXT("Side"));
		UMovieSceneAnimBusSection* Section = nullptr;
		for (UMovieSceneSection* Candidate : Fixture.Reader->GetAllSections())
		{
			Section = Section ? Section : Cast<UMovieSceneAnimBusSection>(Candidate);
		}
		if (!TestTrue(TEXT("Reader reads Side"), ReaderAdd->Error.IsEmpty()) || !TestNotNull(TEXT("Reader's bus section"), Section) || !Section)
		{
			return;
		}

		const FString Cycle = UMovieSceneAnimMixerTargetExtensions::SetBusSectionBusAsync(Section, TEXT("Upper"))->Error;
		TestTrue(FString::Printf(TEXT("Cycle refused: '%s'"), *Cycle), Cycle.Contains(TEXT("dependency cycle")));
		TestEqual(TEXT("Bus unchanged"), Section->BusName, FName(TEXT("Side")));

		TestEqual(TEXT("A bus without a cycle"), UMovieSceneAnimMixerTargetExtensions::SetBusSectionBusAsync(Section, TEXT("Other"))->Error, FString());
		TestEqual(TEXT("Bus changed"), Section->BusName, FName(TEXT("Other")));
		TestTrue(TEXT("Empty bus name"), UMovieSceneAnimMixerTargetExtensions::SetBusSectionBusAsync(Section, NAME_None)->Error.Contains(TEXT("must not be empty")));
		TestTrue(TEXT("Null section"), UMovieSceneAnimMixerTargetExtensions::SetBusSectionBusAsync(nullptr, TEXT("Other"))->Error.Contains(TEXT("null")));
	});

	It("rejects bus sections for missing names and unusable layers", [this]()
	{
		FTargetFixture Fixture;
		Fixture.Reader->AddChildTrack(Fixture.ChildBinding, UMovieSceneFloatTrack::StaticClass(), 0);
		const int32 SectionsBefore = Fixture.Reader->GetAllSections().Num();
		TestTrue(TEXT("Empty name"), UMovieSceneAnimMixerTargetExtensions::AddBusSectionAsync(Fixture.Reader.Get(), 1, NAME_None)->Error.Contains(TEXT("must not be empty")));
		TestTrue(TEXT("Past the layer count"), UMovieSceneAnimMixerTargetExtensions::AddBusSectionAsync(Fixture.Reader.Get(), 2, TEXT("Upper"))->Error.Contains(TEXT("between zero and the layer count")));
		TestTrue(TEXT("Child-track layer"), UMovieSceneAnimMixerTargetExtensions::AddBusSectionAsync(Fixture.Reader.Get(), 0, TEXT("Upper"))->Error.Contains(TEXT("holds a child track")));
		TestEqual(TEXT("Nothing added"), Fixture.Reader->GetAllSections().Num(), SectionsBefore);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
