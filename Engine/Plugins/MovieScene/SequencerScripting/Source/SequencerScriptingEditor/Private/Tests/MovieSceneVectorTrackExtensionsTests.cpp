// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieSceneTrackExtensions.h"
#include "ExtensionLibraries/MovieSceneVectorTrackExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "MovieScene.h"
#include "Sections/MovieSceneVectorSection.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Tracks/MovieSceneVectorTrack.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

BEGIN_DEFINE_SPEC(FMovieSceneVectorTrackExtensionsSpec, "AI.Sequencer.MovieSceneVectorTrackExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	UMovieScene::FIsTrackClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieSceneVectorTrackExtensionsSpec)

void FMovieSceneVectorTrackExtensionsSpec::Define()
{
	BeforeEach([this]()
	{
		// A project's track class filter must not make track creation fail underneath the specs.
		PreviousClassFilter = UMovieScene::IsTrackClassAllowedEvent;
		UMovieScene::IsTrackClassAllowedEvent.BindLambda([](UClass*)
		{
			return true;
		});
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
	});

	AfterEach([this]()
	{
		Sequence.Reset();
		UMovieScene::IsTrackClassAllowedEvent = PreviousClassFilter;
	});

	It("raises instead of asserting when a section is added before the channel count is set", [this]()
	{
		UMovieSceneFloatVectorTrack* FloatTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneFloatVectorTrack>();
		UMovieSceneDoubleVectorTrack* DoubleTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneDoubleVectorTrack>();
		UMovieSceneSection* FloatSection = nullptr;
		UMovieSceneSection* DoubleSection = nullptr;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([FloatTrack, DoubleTrack, &FloatSection, &DoubleSection]()
		{
			FloatSection = UMovieSceneTrackExtensions::AddSection(FloatTrack);
			DoubleSection = UMovieSceneTrackExtensions::AddSection(DoubleTrack);
		});
		TestEqual(TEXT("One error per track"), Errors.Num(), 2);
		TestTrue(TEXT("Error names the fix"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("set_num_channels_used")));
		TestNull(TEXT("No float section"), FloatSection);
		TestNull(TEXT("No double section"), DoubleSection);
		TestTrue(TEXT("Float track still empty"), FloatTrack->GetAllSections().IsEmpty());
		TestTrue(TEXT("Double track still empty"), DoubleTrack->GetAllSections().IsEmpty());
	});

	It("adds a section with the track's channel count once it is set", [this]()
	{
		UMovieSceneFloatVectorTrack* FloatTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneFloatVectorTrack>();
		UMovieSceneDoubleVectorTrack* DoubleTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneDoubleVectorTrack>();
		UMovieSceneFloatVectorTrackExtensions::SetNumChannelsUsed(FloatTrack, 2);
		UMovieSceneDoubleVectorTrackExtensions::SetNumChannelsUsed(DoubleTrack, 3);

		const UMovieSceneFloatVectorSection* FloatSection = Cast<UMovieSceneFloatVectorSection>(UMovieSceneTrackExtensions::AddSection(FloatTrack));
		const UMovieSceneDoubleVectorSection* DoubleSection = Cast<UMovieSceneDoubleVectorSection>(UMovieSceneTrackExtensions::AddSection(DoubleTrack));
		if (TestNotNull(TEXT("Float section"), FloatSection))
		{
			TestEqual(TEXT("Float section channels"), FloatSection->GetChannelsUsed(), 2);
		}
		if (TestNotNull(TEXT("Double section"), DoubleSection))
		{
			TestEqual(TEXT("Double section channels"), DoubleSection->GetChannelsUsed(), 3);
		}
	});

	It("rejects channel counts outside 2 to 4 without changing the track", [this]()
	{
		UMovieSceneFloatVectorTrack* FloatTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneFloatVectorTrack>();
		UMovieSceneDoubleVectorTrack* DoubleTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneDoubleVectorTrack>();
		UMovieSceneFloatVectorTrackExtensions::SetNumChannelsUsed(FloatTrack, 4);
		UMovieSceneDoubleVectorTrackExtensions::SetNumChannelsUsed(DoubleTrack, 4);

		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([FloatTrack, DoubleTrack]()
		{
			for (const int32 Invalid : { 0, 1, 5 })
			{
				UMovieSceneFloatVectorTrackExtensions::SetNumChannelsUsed(FloatTrack, Invalid);
				UMovieSceneDoubleVectorTrackExtensions::SetNumChannelsUsed(DoubleTrack, Invalid);
			}
		});
		TestEqual(TEXT("One error per invalid count"), Errors.Num(), 6);
		TestTrue(TEXT("Range errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("2, 3 or 4 channels")));
		TestEqual(TEXT("Float count unchanged"), UMovieSceneFloatVectorTrackExtensions::GetNumChannelsUsed(FloatTrack), 4);
		TestEqual(TEXT("Double count unchanged"), UMovieSceneDoubleVectorTrackExtensions::GetNumChannelsUsed(DoubleTrack), 4);
	});

	It("exposes the channel count functions as tools with their existing Blueprint and Python bindings", [this]()
	{
		for (UClass* LibraryClass : { UMovieSceneFloatVectorTrackExtensions::StaticClass(), UMovieSceneDoubleVectorTrackExtensions::StaticClass() })
		{
			TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
			int32 ToolCount = 0;
			for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
			{
				TestTrue(TEXT("Every function is a tool"), Function->HasMetaData("AICallable"));
				++ToolCount;
				const bool bRead = Function->GetFName() == "GetNumChannelsUsed";
				TestTrue(TEXT("Reviewed tool"), bRead || Function->GetFName() == "SetNumChannelsUsed");
				TestTrue(TEXT("Static"), Function->HasAnyFunctionFlags(FUNC_Static));
				TestTrue(TEXT("Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable));
				TestTrue(TEXT("Script method"), Function->HasMetaData("ScriptMethod"));
				TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"), bRead ? FString(TEXT("Read")) : FString(TEXT("Write")));
			}
			TestEqual(TEXT("Tool count"), ToolCount, 2);
		}
	});

	It("raises for null tracks and rejects writes to a read-only movie scene", [this]()
	{
		UMovieSceneFloatVectorTrack* FloatTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneFloatVectorTrack>();
		UMovieSceneDoubleVectorTrack* DoubleTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneDoubleVectorTrack>();
		UMovieSceneFloatVectorTrackExtensions::SetNumChannelsUsed(FloatTrack, 3);
		UMovieSceneDoubleVectorTrackExtensions::SetNumChannelsUsed(DoubleTrack, 3);

		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieSceneFloatVectorTrackExtensions::SetNumChannelsUsed(nullptr, 2);
			UMovieSceneFloatVectorTrackExtensions::GetNumChannelsUsed(nullptr);
			UMovieSceneDoubleVectorTrackExtensions::SetNumChannelsUsed(nullptr, 2);
			UMovieSceneDoubleVectorTrackExtensions::GetNumChannelsUsed(nullptr);
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 4);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("on a null track")));

		Sequence->GetMovieScene()->SetReadOnly(true);
		int32 FloatCount = 0;
		int32 DoubleCount = 0;
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([FloatTrack, DoubleTrack, &FloatCount, &DoubleCount]()
		{
			UMovieSceneFloatVectorTrackExtensions::SetNumChannelsUsed(FloatTrack, 2);
			UMovieSceneDoubleVectorTrackExtensions::SetNumChannelsUsed(DoubleTrack, 2);
			FloatCount = UMovieSceneFloatVectorTrackExtensions::GetNumChannelsUsed(FloatTrack);
			DoubleCount = UMovieSceneDoubleVectorTrackExtensions::GetNumChannelsUsed(DoubleTrack);
		});
		Sequence->GetMovieScene()->SetReadOnly(false);
		TestEqual(TEXT("One error per write"), Errors.Num(), 2);
		TestTrue(TEXT("Read-only scene diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("The owning movie scene is read-only")));
		TestEqual(TEXT("Float count readable and unchanged"), FloatCount, 3);
		TestEqual(TEXT("Double count readable and unchanged"), DoubleCount, 3);
	});

	It("rejects reads and writes on a track in a hidden asset", [this]()
	{
		const FName Owner(*FGuid::NewGuid().ToString());
		const FString FolderPath = FString::Printf(TEXT("/Game/Automation/VectorTrackPermissions/%s"), *Owner.ToString());
		const TStrongObjectPtr<UPackage> Package(CreatePackage(*(FolderPath + TEXT("/Sequence"))));
		const TStrongObjectPtr<ULevelSequence> HiddenSequence(NewObject<ULevelSequence>(Package.Get(), "Sequence", RF_Public | RF_Standalone));
		HiddenSequence->Initialize();
		UMovieSceneDoubleVectorTrack* Track = HiddenSequence->GetMovieScene()->AddTrack<UMovieSceneDoubleVectorTrack>();
		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, FolderPath);

		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([Track]()
		{
			UMovieSceneDoubleVectorTrackExtensions::GetNumChannelsUsed(Track);
			UMovieSceneDoubleVectorTrackExtensions::SetNumChannelsUsed(Track, 3);
			UMovieSceneTrackExtensions::AddSection(Track);
		});
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
		HiddenSequence->ClearFlags(RF_Public | RF_Standalone);
		Package->SetDirtyFlag(false);

		TestEqual(TEXT("One error per call"), Errors.Num(), 3);
		TestTrue(TEXT("Hidden asset diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("The owning asset is not visible in this editor")));
		TestEqual(TEXT("Count unchanged"), Track->GetNumChannelsUsed(), 0);
		TestTrue(TEXT("No section added"), Track->GetAllSections().IsEmpty());
	});
}

#endif
