// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovieSceneTrackExtensionsTests.h"
#include "ExtensionLibraries/MovieSceneEventTrackExtensions.h"
#include "ExtensionLibraries/MovieScenePropertyTrackExtensions.h"
#include "ExtensionLibraries/MovieSceneTrackExtensions.h"
#include "Channels/MovieSceneChannelProxy.h"

UMovieSceneSection* UMovieSceneFailingFactoryTrack::CreateNewSection()
{
	return nullptr;
}

EMovieSceneChannelProxyType UMovieSceneDuplicateChannelNameSection::CacheChannelProxy()
{
	FMovieSceneChannelProxyData Channels;
#if WITH_EDITOR
	const FMovieSceneChannelMetaData MetaData(TEXT("Duplicate"), FText::FromString(TEXT("Duplicate")));
	Channels.Add(First, MetaData, TMovieSceneExternalValue<float>());
	Channels.Add(Second, MetaData, TMovieSceneExternalValue<float>());
#else
	Channels.Add(First);
	Channels.Add(Second);
#endif
	ChannelProxy = MakeShared<FMovieSceneChannelProxy>(MoveTemp(Channels));
	return EMovieSceneChannelProxyType::Static;
}

bool UMovieSceneSectionTypeTestTrack::SupportsType(TSubclassOf<UMovieSceneSection> SectionClass) const
{
	return SupportedSections.Contains(SectionClass);
}

UMovieSceneSection* UMovieSceneSectionTypeTestTrack::CreateNewSection()
{
	return SupportedSections.Num() > 0 && SupportedSections[0]
		? NewObject<UMovieSceneSection>(this, SupportedSections[0].Get(), NAME_None, RF_Transactional)
		: nullptr;
}

const TArray<UMovieSceneSection*>& UMovieSceneSectionTypeTestTrack::GetAllSections() const
{
	return Sections;
}

void UMovieSceneSectionTypeTestTrack::AddSection(UMovieSceneSection& Section)
{
	Sections.AddUnique(&Section);
}

void UMovieSceneSectionTypeTestTrack::RemoveSection(UMovieSceneSection& Section)
{
	Sections.Remove(&Section);
}

void UMovieSceneSectionTypeTestTrack::RemoveSectionAt(int32 SectionIndex)
{
	Sections.RemoveAt(SectionIndex);
}

bool UMovieSceneSectionTypeTestTrack::HasSection(const UMovieSceneSection& Section) const
{
	return Sections.Contains(&Section);
}

bool UMovieSceneSectionTypeTestTrack::IsEmpty() const
{
	return Sections.IsEmpty();
}

#if WITH_EDITORONLY_DATA
FText UMovieSceneSectionTypeTestTrack::GetDisplayName() const
{
	return FText::FromString(TEXT("Section Type Test Track"));
}
#endif

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetToolsModule.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "Editor/TransBuffer.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "IAssetTools.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/CoreMisc.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "ScopedTransaction.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Templates/SharedPointer.h"
#include "Templates/UnrealTemplate.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Sections/MovieSceneEventRepeaterSection.h"
#include "Sections/MovieSceneEventTriggerSection.h"
#include "Sections/MovieSceneBoolSection.h"
#include "Sections/MovieSceneComponentMaterialParameterSection.h"
#include "Sections/MovieSceneParameterSection.h"
#include "Sections/MovieSceneVectorSection.h"
#include "Tracks/MovieSceneBoolTrack.h"
#include "Tracks/MovieSceneByteTrack.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Systems/MovieScenePiecewiseBoolBlenderSystem.h"
#include "Systems/MovieScenePiecewiseDoubleBlenderSystem.h"
#include "Systems/MovieSceneQuaternionBlenderSystem.h"
#include "Tracks/MovieSceneEventTrack.h"
#include "Tracks/MovieSceneMaterialTrack.h"
#include "Tracks/MovieSceneVectorTrack.h"
#include "UObject/Class.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::Tests
{
	struct FTrackAssetFixture
	{
		FTrackAssetFixture()
			: AssetTools(FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get())
			, Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/TrackPermissions/%s"), *Owner.ToString()))
		{
			UPackage* Package = CreatePackage(*(FolderPath + TEXT("/Sequence")));
			Sequence.Reset(NewObject<ULevelSequence>(Package, "Sequence", RF_Public | RF_Standalone));
			Sequence->Initialize();
			Track.Reset(Sequence->GetMovieScene()->AddTrack<UMovieSceneBoolTrack>());
		}

		~FTrackAssetFixture()
		{
			AssetTools.GetFolderPermissionList()->UnregisterOwner(Owner);
			AssetTools.GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Sequence->GetOutermost()->SetDirtyFlag(false);
		}

		IAssetTools& AssetTools;
		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UMovieSceneBoolTrack> Track;
	};

	struct FBlueprintSectionFixture
	{
		FBlueprintSectionFixture()
			: Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/SectionTypePermissions/%s"), *Owner.ToString()))
		{
			Package.Reset(CreatePackage(*(FolderPath + TEXT("/Section"))));
			Blueprint.Reset(FKismetEditorUtilities::CreateBlueprint(UMovieSceneBlueprintableTestSection::StaticClass(), Package.Get(), TEXT("Section"),
				BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()));
		}

		~FBlueprintSectionFixture()
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			Blueprint->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<UBlueprint> Blueprint;
	};
}

BEGIN_DEFINE_SPEC(FMovieSceneTrackExtensionsSpec, "AI.Sequencer.MovieSceneTrackExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<UMovieSceneBoolTrack> Track;
	TStrongObjectPtr<UMovieSceneBoolTrack> OtherTrack;
	UMovieScene::FIsTrackClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieSceneTrackExtensionsSpec)

void FMovieSceneTrackExtensionsSpec::Define()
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
		Track.Reset(Sequence->GetMovieScene()->AddTrack<UMovieSceneBoolTrack>());
		OtherTrack.Reset(Sequence->GetMovieScene()->AddTrack<UMovieSceneBoolTrack>());
		TestNotNull(TEXT("Track"), Track.Get());
		TestNotNull(TEXT("Other track"), OtherTrack.Get());
	});

	AfterEach([this]()
	{
		OtherTrack.Reset();
		Track.Reset();
		Sequence.Reset();
		UMovieScene::IsTrackClassAllowedEvent = PreviousClassFilter;
	});

	It("exposes the reviewed track methods as tools", [this]()
	{
		UClass* LibraryClass = UMovieSceneTrackExtensions::StaticClass();
		TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		const TSet<FName> ReadNames = { "GetSections", "GetDisplayName", "GetSectionToKey", "IsDeactivated", "IsRowDeactivated",
			"GetCameraCutCanBlend", "GetCameraCutAutoArrangeSections", "GetBlenderSystem", "GetSupportedBlenderSystems" };
		const TSet<FName> WriteNames = { "AddSection", "AddSectionOfClass", "RemoveSection", "SetDisplayName", "SetCameraCutCanBlend", "SetCameraCutAutoArrangeSections", "SetBlenderSystem" };
		const TSet<FName> PythonOnlyNames = { "AddSectionOfClass", "GetCameraCutCanBlend", "SetCameraCutCanBlend", "GetCameraCutAutoArrangeSections", "SetCameraCutAutoArrangeSections",
			"GetBlenderSystem", "SetBlenderSystem", "GetSupportedBlenderSystems" };
		int32 ToolCount = 0;
		for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (Function->HasMetaData("AICallable"))
			{
				++ToolCount;
				const FName Name = Function->GetFName();
				const bool bRead = ReadNames.Contains(Name);
				const bool bPythonOnly = PythonOnlyNames.Contains(Name);
				TestTrue(TEXT("Selected track method only"), bRead || WriteNames.Contains(Name));
				TestTrue(TEXT("Static"), Function->HasAnyFunctionFlags(FUNC_Static));
				TestEqual(TEXT("Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable), !bPythonOnly);
				TestTrue(TEXT("Python exposure"), Function->HasMetaData(bPythonOnly ? "PythonCallable" : "ScriptMethod"));
				TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"), bRead ? FString(TEXT("Read")) : FString(TEXT("Write")));
			}
		}
		TestEqual(TEXT("Tool count"), ToolCount, 16);
	});

	It("reports track and row deactivation from the saved eval flags", [this]()
	{
		UMovieSceneSection* const First = UMovieSceneTrackExtensions::AddSection(Track.Get());
		UMovieSceneSection* const Second = UMovieSceneTrackExtensions::AddSection(Track.Get());
		if (!TestNotNull(TEXT("First section"), First) || !TestNotNull(TEXT("Second section"), Second))
		{
			return;
		}
		Second->SetRowIndex(1);

		TestFalse(TEXT("Track active"), UMovieSceneTrackExtensions::IsDeactivated(Track.Get()));
		TestFalse(TEXT("Row 1 active"), UMovieSceneTrackExtensions::IsRowDeactivated(Track.Get(), 1));

		Track->SetRowEvalDisabled(true, 1);
		TestFalse(TEXT("Row 0 still active"), UMovieSceneTrackExtensions::IsRowDeactivated(Track.Get(), 0));
		TestTrue(TEXT("Row 1 deactivated"), UMovieSceneTrackExtensions::IsRowDeactivated(Track.Get(), 1));
		TestFalse(TEXT("Row state is not track state"), UMovieSceneTrackExtensions::IsDeactivated(Track.Get()));

		Track->SetEvalDisabled(true);
		TestTrue(TEXT("Track deactivated"), UMovieSceneTrackExtensions::IsDeactivated(Track.Get()));

		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneTrackExtensions::IsRowDeactivated(Track.Get(), 5);
		});
		TestTrue(TEXT("Missing row raises"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("IsRowDeactivated: the track has no row at the given index")));
	});

	It("creates track-owned sections and returns them in native order", [this]()
	{
		TestTrue(TEXT("Initially empty"), UMovieSceneTrackExtensions::GetSections(Track.Get()).IsEmpty());
		UMovieSceneSection* First = UMovieSceneTrackExtensions::AddSection(Track.Get());
		UMovieSceneSection* Second = UMovieSceneTrackExtensions::AddSection(Track.Get());
		if (!TestNotNull(TEXT("First section"), First) || !TestNotNull(TEXT("Second section"), Second))
		{
			return;
		}
		TestNotEqual(TEXT("Distinct sections"), First, Second);
		TestEqual(TEXT("First owner"), First->GetOuter(), static_cast<UObject*>(Track.Get()));
		TestEqual(TEXT("Second owner"), Second->GetOuter(), static_cast<UObject*>(Track.Get()));
		const TArray<UMovieSceneSection*> Sections = UMovieSceneTrackExtensions::GetSections(Track.Get());
		TestEqual(TEXT("Section count"), Sections.Num(), 2);
		if (Sections.Num() == 2)
		{
			TestEqual(TEXT("First position"), Sections[0], First);
			TestEqual(TEXT("Second position"), Sections[1], Second);
		}
	});

	It("adds a section of any supported type, using the track's own creation for its default type", [this]()
	{
		UMovieSceneComponentMaterialTrack* MaterialTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneComponentMaterialTrack>();
		UMovieSceneSection* DefaultSection = nullptr;
		UMovieSceneSection* LegacySection = nullptr;
		UMovieSceneSection* BoolSection = nullptr;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, MaterialTrack, &DefaultSection, &LegacySection, &BoolSection]()
		{
			DefaultSection = UMovieSceneTrackExtensions::AddSectionOfClass(MaterialTrack, UMovieSceneComponentMaterialParameterSection::StaticClass());
			LegacySection = UMovieSceneTrackExtensions::AddSectionOfClass(MaterialTrack, UMovieSceneParameterSection::StaticClass());
			BoolSection = UMovieSceneTrackExtensions::AddSectionOfClass(Track.Get(), UMovieSceneBoolSection::StaticClass());
		});
		TestTrue(TEXT("No errors"), Errors.IsEmpty());
		if (TestNotNull(TEXT("Default type section"), DefaultSection) && TestNotNull(TEXT("Legacy type section"), LegacySection) && TestNotNull(TEXT("Bool section"), BoolSection))
		{
			TestEqual(TEXT("Default type"), DefaultSection->GetClass(), UMovieSceneComponentMaterialParameterSection::StaticClass());
			TestEqual(TEXT("Legacy type"), LegacySection->GetClass(), UMovieSceneParameterSection::StaticClass());
			TestEqual(TEXT("Track owns the legacy section"), LegacySection->GetOuter(), static_cast<UObject*>(MaterialTrack));
			TestEqual(TEXT("Both added"), MaterialTrack->GetAllSections().Num(), 2);
			TestTrue(TEXT("Bool section added"), Track->HasSection(*BoolSection));
		}
	});

	It("rejects unsupported, abstract and null section types, vector tracks without a channel count and read-only scenes", [this]()
	{
		UMovieSceneDoubleVectorTrack* VectorTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneDoubleVectorTrack>();
		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, VectorTrack]()
		{
			UMovieSceneTrackExtensions::AddSectionOfClass(Track.Get(), UMovieSceneParameterSection::StaticClass());
			UMovieSceneTrackExtensions::AddSectionOfClass(Track.Get(), UMovieSceneSection::StaticClass());
			UMovieSceneTrackExtensions::AddSectionOfClass(Track.Get(), nullptr);
			UMovieSceneTrackExtensions::AddSectionOfClass(VectorTrack, UMovieSceneDoubleVectorSection::StaticClass());
			UMovieSceneTrackExtensions::AddSectionOfClass(nullptr, UMovieSceneBoolSection::StaticClass());
		});
		if (TestEqual(TEXT("One error per call"), Errors.Num(), 5))
		{
			TestTrue(TEXT("Unsupported type"), Errors[0].Contains(TEXT("MovieSceneParameterSection is not a section type this track supports")));
			TestTrue(TEXT("Abstract or unsupported base type"), Errors[1].Contains(TEXT("is not a section type this track supports")));
			TestTrue(TEXT("Null type"), Errors[2].Contains(TEXT("None is not a section type this track supports")));
			TestTrue(TEXT("Vector channel count"), Errors[3].Contains(TEXT("set_num_channels_used")));
			TestTrue(TEXT("Null track"), Errors[4].Contains(TEXT("null track")));
		}
		TestTrue(TEXT("Nothing added to the bool track"), Track->GetAllSections().IsEmpty());
		TestTrue(TEXT("Nothing added to the vector track"), VectorTrack->GetAllSections().IsEmpty());

		Sequence->GetMovieScene()->SetReadOnly(true);
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneTrackExtensions::AddSectionOfClass(Track.Get(), UMovieSceneBoolSection::StaticClass());
		});
		Sequence->GetMovieScene()->SetReadOnly(false);
		TestTrue(TEXT("Read-only scene"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("The owning movie scene is read-only")));
		TestTrue(TEXT("Nothing added on a read-only scene"), Track->GetAllSections().IsEmpty());
	});

	It("adds a Blueprint section type as one undoable step and rejects a hidden one", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UE::SequencerScripting::Tests::FBlueprintSectionFixture Blueprint;
		UClass* BlueprintClass = Blueprint.Blueprint->GeneratedClass;
		if (!TestNotNull(TEXT("Blueprint section class"), BlueprintClass))
		{
			return;
		}
		UMovieSceneSectionTypeTestTrack* SectionTypeTrack = Cast<UMovieSceneSectionTypeTestTrack>(Sequence->GetMovieScene()->AddTrack(UMovieSceneSectionTypeTestTrack::StaticClass()));
		if (!TestNotNull(TEXT("Section type track"), SectionTypeTrack))
		{
			return;
		}
		SectionTypeTrack->SupportedSections = { UMovieSceneBlueprintableTestSection::StaticClass(), BlueprintClass };

		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		TStrongObjectPtr<UMovieSceneSection> Section;
		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([SectionTypeTrack, BlueprintClass, &Section]()
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneTrackExtensionsTests", "AddSectionOfClass", "Add section of class"));
			Section.Reset(UMovieSceneTrackExtensions::AddSectionOfClass(SectionTypeTrack, BlueprintClass));
		});
		TestTrue(TEXT("No errors"), Errors.IsEmpty());
		if (!TestNotNull(TEXT("Blueprint section"), Section.Get()))
		{
			return;
		}
		TestEqual(TEXT("Blueprint type"), Section->GetClass(), BlueprintClass);
		TestEqual(TEXT("Track owns the section"), Section->GetOuter(), static_cast<UObject*>(SectionTypeTrack));
		TestTrue(TEXT("Section added"), SectionTypeTrack->HasSection(*Section.Get()));
		TestTrue(TEXT("Undo add"), GEditor->UndoTransaction());
		TestTrue(TEXT("Addition undone"), SectionTypeTrack->IsEmpty());
		TestTrue(TEXT("Redo add"), GEditor->RedoTransaction());
		TestTrue(TEXT("Addition redone"), SectionTypeTrack->HasSection(*Section.Get()));

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Blueprint.Owner, Blueprint.FolderPath);
		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([SectionTypeTrack, BlueprintClass]()
		{
			UMovieSceneTrackExtensions::AddSectionOfClass(SectionTypeTrack, BlueprintClass);
		});
		TestTrue(TEXT("Hidden Blueprint type rejected"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("is not visible in this editor")));
		TestEqual(TEXT("Nothing added for the hidden type"), SectionTypeTrack->GetAllSections().Num(), 1);
	});

	It("restores the default display name when given an empty name", [this]()
	{
		const FText DefaultName = UMovieSceneTrackExtensions::GetDisplayName(Track.Get());
		UMovieSceneTrackExtensions::SetDisplayName(Track.Get(), FText::FromString(TEXT("Custom Name")));
		TestEqual(TEXT("Custom name applied"), UMovieSceneTrackExtensions::GetDisplayName(Track.Get()).ToString(), FString(TEXT("Custom Name")));
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneTrackExtensions::SetDisplayName(Track.Get(), FText::GetEmpty());
		});
		TestEqual(TEXT("Empty name raises nothing"), Errors.Num(), 0);
		TestEqual(TEXT("Default name restored"), UMovieSceneTrackExtensions::GetDisplayName(Track.Get()).ToString(), DefaultName.ToString());
	});

	It("rejects null arguments with safe results", [this]()
	{
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			TestNull(TEXT("Null add"), UMovieSceneTrackExtensions::AddSection(nullptr));
			TestTrue(TEXT("Null get"), UMovieSceneTrackExtensions::GetSections(nullptr).IsEmpty());
			UMovieSceneTrackExtensions::RemoveSection(nullptr, nullptr);
			UMovieSceneTrackExtensions::RemoveSection(Track.Get(), nullptr);
		});
		TestEqual(TEXT("One error per call"), Errors.Num(), 4);
		TestTrue(TEXT("Null diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null")));
		TestTrue(TEXT("Track unchanged"), Track->GetAllSections().IsEmpty());
	});

	It("reports factory failure without modifying the track", [this]()
	{
		UMovieSceneFailingFactoryTrack* FailingTrack = NewObject<UMovieSceneFailingFactoryTrack>(Sequence->GetMovieScene(), NAME_None, RF_Transactional);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, FailingTrack]()
		{
			TestNull(TEXT("No section returned"), UMovieSceneTrackExtensions::AddSection(FailingTrack));
		});
		TestTrue(TEXT("Factory diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Failed to create a section for this track")));
		TestTrue(TEXT("No section added"), FailingTrack->GetAllSections().IsEmpty());
	});

	It("rejects sections from other tracks and removes owned sections idempotently", [this]()
	{
		UMovieSceneSection* Owned = UMovieSceneTrackExtensions::AddSection(Track.Get());
		UMovieSceneSection* Foreign = UMovieSceneTrackExtensions::AddSection(OtherTrack.Get());
		if (!TestNotNull(TEXT("Owned section"), Owned) || !TestNotNull(TEXT("Foreign section"), Foreign))
		{
			return;
		}
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, Foreign]()
		{
			UMovieSceneTrackExtensions::RemoveSection(Track.Get(), Foreign);
		});
		TestTrue(TEXT("Ownership diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("Section does not belong to the given track")));
		TestTrue(TEXT("Owned section retained"), Track->HasSection(*Owned));
		TestTrue(TEXT("Foreign section retained"), OtherTrack->HasSection(*Foreign));
		UMovieSceneTrackExtensions::RemoveSection(Track.Get(), Owned);
		UMovieSceneTrackExtensions::RemoveSection(Track.Get(), Owned);
		TestTrue(TEXT("Removed section absent"), Track->GetAllSections().IsEmpty());
		TestTrue(TEXT("Other track unchanged"), OtherTrack->HasSection(*Foreign));
	});

	It("does not dirty an asset when removing an already removed section", [this]()
	{
		UE::SequencerScripting::Tests::FTrackAssetFixture Asset;
		UMovieSceneSection* Section = UMovieSceneTrackExtensions::AddSection(Asset.Track.Get());
		if (!TestNotNull(TEXT("Initial section"), Section))
		{
			return;
		}
		UMovieSceneTrackExtensions::RemoveSection(Asset.Track.Get(), Section);
		Asset.Sequence->GetOutermost()->SetDirtyFlag(false);
		UMovieSceneTrackExtensions::RemoveSection(Asset.Track.Get(), Section);
		TestFalse(TEXT("No change to asset"), Asset.Sequence->GetOutermost()->IsDirty());
		TestTrue(TEXT("Still empty"), Asset.Track->GetAllSections().IsEmpty());
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("denies all operations on hidden assets") : TEXT("allows reads but denies writes on read-only assets"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FTrackAssetFixture Asset;
			UMovieSceneSection* Section = UMovieSceneTrackExtensions::AddSection(Asset.Track.Get());
			if (!TestNotNull(TEXT("Initial section"), Section))
			{
				return;
			}
			Asset.Sequence->GetOutermost()->SetDirtyFlag(false);
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? Asset.AssetTools.GetFolderPermissionList()
				: Asset.AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Asset.Owner, Asset.FolderPath);
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Asset, Section, bHidden]()
			{
				const TArray<UMovieSceneSection*> Sections = UMovieSceneTrackExtensions::GetSections(Asset.Track.Get());
				TestEqual(TEXT("Read result"), Sections.Num(), bHidden ? 0 : 1);
				TestNull(TEXT("Write denied"), UMovieSceneTrackExtensions::AddSection(Asset.Track.Get()));
				UMovieSceneTrackExtensions::RemoveSection(Asset.Track.Get(), Section);
			});
			TestEqual(TEXT("Error count"), Errors.Num(), bHidden ? 3 : 2);
			const FString ExpectedError = bHidden
				? TEXT("The owning asset is not visible in this editor")
				: TEXT("The owning asset is read-only in this editor");
			for (const FString& Error : Errors)
			{
				TestEqual(TEXT("Permission diagnostic"), Error, ExpectedError);
			}
			TestEqual(TEXT("Membership unchanged"), Asset.Track->GetAllSections().Num(), 1);
			TestFalse(TEXT("Package stays clean"), Asset.Sequence->GetOutermost()->IsDirty());
		});
	}

	It("sets the property name and path of a property track and rejects empty values", [this]()
	{
		UMovieScenePropertyTrackExtensions::SetPropertyNameAndPath(Track.Get(), TEXT("Intensity"), TEXT("Group.Intensity"));
		TestEqual(TEXT("Property name"), UMovieScenePropertyTrackExtensions::GetPropertyName(Track.Get()), FName(TEXT("Intensity")));
		TestEqual(TEXT("Property path"), UMovieScenePropertyTrackExtensions::GetPropertyPath(Track.Get()), FString(TEXT("Group.Intensity")));
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieScenePropertyTrackExtensions::SetPropertyNameAndPath(Track.Get(), NAME_None, TEXT("Other"));
			UMovieScenePropertyTrackExtensions::SetPropertyNameAndPath(Track.Get(), TEXT("Other"), FString());
			UMovieScenePropertyTrackExtensions::SetPropertyNameAndPath(nullptr, TEXT("Other"), TEXT("Other"));
		});
		TestEqual(TEXT("One error per rejected call"), Errors.Num(), 3);
		TestTrue(TEXT("Empty diagnostic"), UE::SequencerScripting::Tests::HasError(Errors, TEXT("Property name and path must be non-empty")));
		TestTrue(TEXT("Null diagnostic"), UE::SequencerScripting::Tests::HasError(Errors, TEXT("on a null track")));
		TestEqual(TEXT("Property name retained"), UMovieScenePropertyTrackExtensions::GetPropertyName(Track.Get()), FName(TEXT("Intensity")));
	});

	It("sets the enum of a byte track", [this]()
	{
		UMovieSceneByteTrack* ByteTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneByteTrack>();
		if (!TestNotNull(TEXT("Byte track"), ByteTrack))
		{
			return;
		}
		UEnum* BlendTypeEnum = StaticEnum<EMovieSceneBlendType>();
		UMovieScenePropertyTrackExtensions::SetByteTrackEnum(ByteTrack, BlendTypeEnum);
		TestEqual(TEXT("Byte track enum"), UMovieScenePropertyTrackExtensions::GetByteTrackEnum(ByteTrack), BlendTypeEnum);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieScenePropertyTrackExtensions::SetByteTrackEnum(nullptr, nullptr);
		});
		TestTrue(TEXT("Null diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("on a null track")));
	});

	It("creates event sections owned by the event track", [this]()
	{
		UMovieSceneEventTrack* EventTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneEventTrack>();
		if (!TestNotNull(TEXT("Event track"), EventTrack))
		{
			return;
		}
		UMovieSceneEventRepeaterSection* Repeater = UMovieSceneEventTrackExtensions::AddEventRepeaterSection(EventTrack);
		UMovieSceneEventTriggerSection* Trigger = UMovieSceneEventTrackExtensions::AddEventTriggerSection(EventTrack);
		if (!TestNotNull(TEXT("Repeater section"), Repeater) || !TestNotNull(TEXT("Trigger section"), Trigger))
		{
			return;
		}
		TestEqual(TEXT("Repeater owner"), Repeater->GetOuter(), static_cast<UObject*>(EventTrack));
		TestEqual(TEXT("Trigger owner"), Trigger->GetOuter(), static_cast<UObject*>(EventTrack));
		TestEqual(TEXT("Two sections"), EventTrack->GetAllSections().Num(), 2);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			TestNull(TEXT("Null repeater"), UMovieSceneEventTrackExtensions::AddEventRepeaterSection(nullptr));
			TestNull(TEXT("Null trigger"), UMovieSceneEventTrackExtensions::AddEventTriggerSection(nullptr));
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 2);
	});

	for (bool bHidden : { true, false })
	{
		It(bHidden ? TEXT("denies property and event track edits on hidden assets") : TEXT("denies property and event track edits on read-only assets"), [this, bHidden]()
		{
			UE::SequencerScripting::Tests::FTrackAssetFixture Asset;
			UMovieScene* MovieScene = Asset.Sequence->GetMovieScene();
			UMovieSceneByteTrack* ByteTrack = MovieScene->AddTrack<UMovieSceneByteTrack>();
			UMovieSceneEventTrack* EventTrack = MovieScene->AddTrack<UMovieSceneEventTrack>();
			if (!TestNotNull(TEXT("Byte track"), ByteTrack) || !TestNotNull(TEXT("Event track"), EventTrack))
			{
				return;
			}
			Asset.Sequence->GetOutermost()->SetDirtyFlag(false);
			TSharedRef<FPathPermissionList> Permissions = bHidden
				? Asset.AssetTools.GetFolderPermissionList()
				: Asset.AssetTools.GetWritableFolderPermissionList();
			Permissions->AddDenyListItem(Asset.Owner, Asset.FolderPath);
			const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Asset, ByteTrack, EventTrack]()
			{
				UMovieScenePropertyTrackExtensions::SetPropertyNameAndPath(Asset.Track.Get(), TEXT("Intensity"), TEXT("Intensity"));
				UMovieScenePropertyTrackExtensions::SetByteTrackEnum(ByteTrack, StaticEnum<EMovieSceneBlendType>());
				TestNull(TEXT("Repeater denied"), UMovieSceneEventTrackExtensions::AddEventRepeaterSection(EventTrack));
				TestNull(TEXT("Trigger denied"), UMovieSceneEventTrackExtensions::AddEventTriggerSection(EventTrack));
			});
			TestEqual(TEXT("Permission errors"), Errors.Num(), 4);
			TestTrue(TEXT("Permission diagnostic"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, bHidden
				? TEXT("The owning asset is not visible in this editor")
				: TEXT("The owning asset is read-only in this editor")));
			TestEqual(TEXT("Property name unchanged"), UMovieScenePropertyTrackExtensions::GetPropertyName(Asset.Track.Get()), FName());
			TestTrue(TEXT("Event track unchanged"), EventTrack->GetAllSections().IsEmpty());
			TestFalse(TEXT("Package stays clean"), Asset.Sequence->GetOutermost()->IsDirty());
		});
	}

	It("refuses to remove a locked section", [this]()
	{
		UMovieSceneSection* Section = UMovieSceneTrackExtensions::AddSection(Track.Get());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		Section->SetIsLocked(true);
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, Section]()
		{
			UMovieSceneTrackExtensions::RemoveSection(Track.Get(), Section);
		});
		TestTrue(TEXT("Locked diagnostic"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("The owning section is locked and read-only")));
		TestTrue(TEXT("Locked section retained"), Track->HasSection(*Section));
		Section->SetIsLocked(false);
		UMovieSceneTrackExtensions::RemoveSection(Track.Get(), Section);
		TestFalse(TEXT("Unlocked section removed"), Track->HasSection(*Section));
	});

	It("returns the section to key and denies it on hidden assets", [this]()
	{
		UE::SequencerScripting::Tests::FTrackAssetFixture Asset;
		UMovieSceneSection* Section = UMovieSceneTrackExtensions::AddSection(Asset.Track.Get());
		if (!TestNotNull(TEXT("Section"), Section))
		{
			return;
		}
		Asset.Track->SetSectionToKey(Section);
		TestEqual(TEXT("Visible track returns the section to key"), UMovieSceneTrackExtensions::GetSectionToKey(Asset.Track.Get()), Section);
		Asset.AssetTools.GetFolderPermissionList()->AddDenyListItem(Asset.Owner, Asset.FolderPath);
		UMovieSceneSection* Hidden = Section;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &Asset, &Hidden]()
		{
			Hidden = UMovieSceneTrackExtensions::GetSectionToKey(Asset.Track.Get());
			TestNull(TEXT("Null track"), UMovieSceneTrackExtensions::GetSectionToKey(nullptr));
		});
		TestNull(TEXT("Hidden track returns no section"), Hidden);
		TestEqual(TEXT("One error per call"), Errors.Num(), 2);
		TestTrue(TEXT("Hidden diagnostic"), UE::SequencerScripting::Tests::HasError(Errors, TEXT("The owning asset is not visible in this editor")));
	});

	It("records addition and removal in caller-owned transactions", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		TStrongObjectPtr<UMovieSceneSection> Section;
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneTrackExtensionsTests", "AddSection", "Add section"));
			Section.Reset(UMovieSceneTrackExtensions::AddSection(Track.Get()));
		}
		if (!TestNotNull(TEXT("Added section"), Section.Get()))
		{
			return;
		}
		TestTrue(TEXT("Added section present"), Track->HasSection(*Section.Get()));
		TestTrue(TEXT("Undo add"), GEditor->UndoTransaction());
		TestTrue(TEXT("Addition undone"), Track->GetAllSections().IsEmpty());
		TestTrue(TEXT("Redo add"), GEditor->RedoTransaction());
		TestTrue(TEXT("Addition redone"), Track->HasSection(*Section.Get()));
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneTrackExtensionsTests", "RemoveSection", "Remove section"));
			UMovieSceneTrackExtensions::RemoveSection(Track.Get(), Section.Get());
		}
		TestTrue(TEXT("Removal applied"), Track->GetAllSections().IsEmpty());
		TestTrue(TEXT("Undo remove"), GEditor->UndoTransaction());
		TestTrue(TEXT("Removal undone"), Track->HasSection(*Section.Get()));
		TestTrue(TEXT("Redo remove"), GEditor->RedoTransaction());
		TestTrue(TEXT("Removal redone"), Track->GetAllSections().IsEmpty());
	});

	It("reads and writes camera cut blending and removes overlaps when it is disabled", [this]()
	{
		UMovieSceneCameraCutTrack* CameraCutTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneCameraCutTrack>();
		TestFalse(TEXT("Blending starts disabled"), UMovieSceneTrackExtensions::GetCameraCutCanBlend(CameraCutTrack));
		UMovieSceneTrackExtensions::SetCameraCutCanBlend(CameraCutTrack, true);
		TestTrue(TEXT("Blending enabled"), UMovieSceneTrackExtensions::GetCameraCutCanBlend(CameraCutTrack));

		UMovieSceneSection* First = CameraCutTrack->CreateNewSection();
		UMovieSceneSection* Second = CameraCutTrack->CreateNewSection();
		First->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(2000)));
		Second->SetRange(TRange<FFrameNumber>(FFrameNumber(1000), FFrameNumber(3000)));
		CameraCutTrack->AddSection(*First);
		CameraCutTrack->AddSection(*Second);
		TestTrue(TEXT("Sections overlap while blending"), First->GetRange().Overlaps(Second->GetRange()));

		UMovieSceneTrackExtensions::SetCameraCutCanBlend(CameraCutTrack, false);
		TestFalse(TEXT("Blending disabled"), UMovieSceneTrackExtensions::GetCameraCutCanBlend(CameraCutTrack));
		TestFalse(TEXT("Overlap removed"), First->GetRange().Overlaps(Second->GetRange()));

		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieSceneTrackExtensions::GetCameraCutCanBlend(nullptr);
			UMovieSceneTrackExtensions::SetCameraCutCanBlend(nullptr, true);
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 2);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null track")));
	});

	It("undoes the easing and overlaps that disabling camera cut blending removes", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UMovieSceneCameraCutTrack* CameraCutTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneCameraCutTrack>();
		CameraCutTrack->bCanBlend = true;
		UMovieSceneSection* First = CameraCutTrack->CreateNewSection();
		UMovieSceneSection* Second = CameraCutTrack->CreateNewSection();
		First->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(2000)));
		Second->SetRange(TRange<FFrameNumber>(FFrameNumber(1000), FFrameNumber(3000)));
		CameraCutTrack->AddSection(*First);
		CameraCutTrack->AddSection(*Second);
		First->Easing.bManualEaseIn = true;
		First->Easing.ManualEaseInDuration = 500;
		Second->Easing.bManualEaseOut = true;
		Second->Easing.ManualEaseOutDuration = 400;

		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneTrackExtensionsTests", "DisableBlend", "Disable blending"));
			UMovieSceneTrackExtensions::SetCameraCutCanBlend(CameraCutTrack, false);
		}
		TestEqual(TEXT("Ease in cleared"), First->Easing.ManualEaseInDuration, 0);
		TestEqual(TEXT("Ease out cleared"), Second->Easing.ManualEaseOutDuration, 0);
		TestFalse(TEXT("Overlap removed"), First->GetRange().Overlaps(Second->GetRange()));

		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestTrue(TEXT("Blending restored"), CameraCutTrack->bCanBlend);
		TestEqual(TEXT("Ease in restored"), First->Easing.ManualEaseInDuration, 500);
		TestEqual(TEXT("Ease out restored"), Second->Easing.ManualEaseOutDuration, 400);
		TestTrue(TEXT("Overlap restored"), First->GetRange().Overlaps(Second->GetRange()));
	});

	It("reads and writes camera cut auto-arrange and closes gaps when it is enabled", [this]()
	{
		UMovieSceneCameraCutTrack* CameraCutTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneCameraCutTrack>();
		TestTrue(TEXT("Auto-arrange starts enabled"), UMovieSceneTrackExtensions::GetCameraCutAutoArrangeSections(CameraCutTrack));
		UMovieSceneTrackExtensions::SetCameraCutAutoArrangeSections(CameraCutTrack, false);
		TestFalse(TEXT("Auto-arrange disabled"), UMovieSceneTrackExtensions::GetCameraCutAutoArrangeSections(CameraCutTrack));

		UMovieSceneSection* First = CameraCutTrack->CreateNewSection();
		UMovieSceneSection* Second = CameraCutTrack->CreateNewSection();
		First->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(1000)));
		Second->SetRange(TRange<FFrameNumber>(FFrameNumber(2000), FFrameNumber(3000)));
		CameraCutTrack->AddSection(*First);
		CameraCutTrack->AddSection(*Second);
		TestTrue(TEXT("Gap kept while disabled"), First->GetRange().GetUpperBoundValue() < Second->GetRange().GetLowerBoundValue());

		UMovieSceneTrackExtensions::SetCameraCutAutoArrangeSections(CameraCutTrack, true);
		TestTrue(TEXT("Auto-arrange enabled"), UMovieSceneTrackExtensions::GetCameraCutAutoArrangeSections(CameraCutTrack));
		TestEqual(TEXT("Gap closed"), First->GetRange().GetUpperBoundValue(), Second->GetRange().GetLowerBoundValue());

		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieSceneTrackExtensions::GetCameraCutAutoArrangeSections(nullptr);
			UMovieSceneTrackExtensions::SetCameraCutAutoArrangeSections(nullptr, true);
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 2);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null track")));
	});

	It("reports camera cut auto-arrange as enabled on a multi-row track and leaves its sections alone", [this]()
	{
		UMovieSceneCameraCutTrack* CameraCutTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneCameraCutTrack>();
		UMovieSceneTrackExtensions::SetCameraCutAutoArrangeSections(CameraCutTrack, false);
		UMovieSceneSection* First = CameraCutTrack->CreateNewSection();
		UMovieSceneSection* Second = CameraCutTrack->CreateNewSection();
		First->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(1000)));
		Second->SetRange(TRange<FFrameNumber>(FFrameNumber(2000), FFrameNumber(3000)));
		Second->SetRowIndex(1);
		CameraCutTrack->AddSection(*First);
		CameraCutTrack->AddSection(*Second);

		UMovieSceneTrackExtensions::SetCameraCutAutoArrangeSections(CameraCutTrack, true);
		TestTrue(TEXT("Enabled although suspended"), UMovieSceneTrackExtensions::GetCameraCutAutoArrangeSections(CameraCutTrack));
		TestFalse(TEXT("Track is not auto-managing"), CameraCutTrack->IsAutoManagingSections());
		TestEqual(TEXT("First section unchanged"), First->GetRange().GetUpperBoundValue(), FFrameNumber(1000));
		TestEqual(TEXT("Second section unchanged"), Second->GetRange().GetLowerBoundValue(), FFrameNumber(2000));

		UMovieSceneTrackExtensions::SetCameraCutAutoArrangeSections(CameraCutTrack, false);
		TestFalse(TEXT("Can be disabled on a multi-row track"), UMovieSceneTrackExtensions::GetCameraCutAutoArrangeSections(CameraCutTrack));
	});

	It("records camera cut auto-arrange and the gaps it closes in the caller's transaction", [this]()
	{
		if (!TestTrue(TEXT("No active transaction"), GEditor->Trans && !GEditor->Trans->IsActive() && !GIsTransacting))
		{
			return;
		}
		UMovieSceneCameraCutTrack* CameraCutTrack = Sequence->GetMovieScene()->AddTrack<UMovieSceneCameraCutTrack>();
		CameraCutTrack->SetIsAutoManagingSections(false);
		UMovieSceneSection* First = CameraCutTrack->CreateNewSection();
		UMovieSceneSection* Second = CameraCutTrack->CreateNewSection();
		First->SetRange(TRange<FFrameNumber>(FFrameNumber(0), FFrameNumber(1000)));
		Second->SetRange(TRange<FFrameNumber>(FFrameNumber(2000), FFrameNumber(3000)));
		CameraCutTrack->AddSection(*First);
		CameraCutTrack->AddSection(*Second);

		// Keeps the original undo buffer referenced while the guard swaps it out.
		const TStrongObjectPtr<UTransactor> OriginalBuffer(GEditor->Trans.Get());
		const TStrongObjectPtr<UTransBuffer> TestBuffer(NewObject<UTransBuffer>(GetTransientPackage()));
		TestBuffer->Initialize(1024 * 1024);
		TGuardValue<TObjectPtr<UTransactor>> BufferGuard(GEditor->Trans, TestBuffer.Get());
		{
			FScopedTransaction Transaction(NSLOCTEXT("MovieSceneTrackExtensionsTests", "EnableAutoArrange", "Enable auto-arrange"));
			UMovieSceneTrackExtensions::SetCameraCutAutoArrangeSections(CameraCutTrack, true);
		}
		TestEqual(TEXT("Gap closed"), First->GetRange().GetUpperBoundValue(), Second->GetRange().GetLowerBoundValue());

		TestTrue(TEXT("Undo"), GEditor->UndoTransaction());
		TestFalse(TEXT("Auto-arrange restored"), CameraCutTrack->IsAutoArrangeSectionsEnabled());
		TestEqual(TEXT("First range restored"), First->GetRange().GetUpperBoundValue(), FFrameNumber(1000));
		TestEqual(TEXT("Second range restored"), Second->GetRange().GetLowerBoundValue(), FFrameNumber(2000));
	});

	It("lists, reads and writes a transform track's blender system", [this]()
	{
		UMovieScene3DTransformTrack* TransformTrack = Sequence->GetMovieScene()->AddTrack<UMovieScene3DTransformTrack>();
		const TArray<TSubclassOf<UMovieSceneBlenderSystem>> Supported = UMovieSceneTrackExtensions::GetSupportedBlenderSystems(TransformTrack);
		TestTrue(TEXT("Quaternion blender supported"), Supported.Contains(UMovieSceneQuaternionBlenderSystem::StaticClass()));
		TestTrue(TEXT("Per-channel blender supported"), Supported.Contains(UMovieScenePiecewiseDoubleBlenderSystem::StaticClass()));
		TestEqual(TEXT("Per-channel by default"), UMovieSceneTrackExtensions::GetBlenderSystem(TransformTrack).Get(),
			UMovieScenePiecewiseDoubleBlenderSystem::StaticClass());

		UMovieSceneTrackExtensions::SetBlenderSystem(TransformTrack, UMovieSceneQuaternionBlenderSystem::StaticClass());
		TestEqual(TEXT("Quaternion blender set"), UMovieSceneTrackExtensions::GetBlenderSystem(TransformTrack).Get(),
			UMovieSceneQuaternionBlenderSystem::StaticClass());

		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([TransformTrack]()
		{
			UMovieSceneTrackExtensions::SetBlenderSystem(TransformTrack, UMovieScenePiecewiseBoolBlenderSystem::StaticClass());
			UMovieSceneTrackExtensions::SetBlenderSystem(TransformTrack, nullptr);
		});
		TestEqual(TEXT("Unsupported blenders rejected"), Errors.Num(), 2);
		TestTrue(TEXT("Unsupported errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("is not a supported blender system")));
		TestEqual(TEXT("Blender unchanged"), UMovieSceneTrackExtensions::GetBlenderSystem(TransformTrack).Get(),
			UMovieSceneQuaternionBlenderSystem::StaticClass());

		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this]()
		{
			UMovieSceneTrackExtensions::GetBlenderSystem(Track.Get());
			UMovieSceneTrackExtensions::SetBlenderSystem(Track.Get(), UMovieSceneQuaternionBlenderSystem::StaticClass());
			UMovieSceneTrackExtensions::GetSupportedBlenderSystems(Track.Get());
		});
		TestEqual(TEXT("Track without a blender choice rejected"), Errors.Num(), 3);
		TestTrue(TEXT("No blender choice errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("has no choice of blender system")));

		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieSceneTrackExtensions::GetBlenderSystem(nullptr);
			UMovieSceneTrackExtensions::SetBlenderSystem(nullptr, UMovieSceneQuaternionBlenderSystem::StaticClass());
			UMovieSceneTrackExtensions::GetSupportedBlenderSystems(nullptr);
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 3);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null track")));
	});
}

#endif
