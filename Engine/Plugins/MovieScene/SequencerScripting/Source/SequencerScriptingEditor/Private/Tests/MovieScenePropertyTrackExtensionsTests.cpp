// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ExtensionLibraries/MovieScenePropertyTrackExtensions.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/CameraTypes.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Editor/EditorEngine.h"
#include "Engine/UserDefinedEnum.h"
#include "IAssetTools.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "Sections/MovieSceneEnumSection.h"
#include "SequencerScriptingTestErrorCapture.h"
#include "Tracks/MovieSceneEnumTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace UE::SequencerScripting::Tests
{
	class FRejectEnumReferenceFilter final : public IAssetReferenceFilter
	{
	public:
		virtual bool PassesFilter(const FAssetData& AssetData, FText* OutOptionalFailureReason = nullptr) const override
		{
			if (OutOptionalFailureReason)
			{
				*OutOptionalFailureReason = FText::FromString(TEXT("Rejected for enum test"));
			}
			return false;
		}
	};
}

BEGIN_DEFINE_SPEC(FMovieScenePropertyTrackExtensionsSpec, "AI.Sequencer.MovieScenePropertyTrackExtensions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	UMovieScene::FIsTrackClassAllowedEvent PreviousClassFilter;
END_DEFINE_SPEC(FMovieScenePropertyTrackExtensionsSpec)

void FMovieScenePropertyTrackExtensionsSpec::Define()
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

	It("sets an enum track's enum on the track and its existing sections", [this]()
	{
		UMovieSceneEnumTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneEnumTrack>();
		UMovieSceneEnumSection* Section = CastChecked<UMovieSceneEnumSection>(Track->CreateNewSection());
		Track->AddSection(*Section);
		TestNull(TEXT("No enum initially"), UMovieScenePropertyTrackExtensions::GetEnumTrackEnum(Track));

		UEnum* Enum = StaticEnum<ECameraShakePlaySpace>();
		UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(Track, Enum);
		TestEqual(TEXT("Track enum"), UMovieScenePropertyTrackExtensions::GetEnumTrackEnum(Track), Enum);
		TestEqual(TEXT("Existing section enum"), Section->EnumCurve.GetEnum(), Enum);
		const UMovieSceneEnumSection* NewSection = CastChecked<UMovieSceneEnumSection>(Track->CreateNewSection());
		TestEqual(TEXT("New section enum"), NewSection->EnumCurve.GetEnum(), Enum);
	});

	It("rejects a null enum and a null track", [this]()
	{
		UMovieSceneEnumTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneEnumTrack>();
		TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([Track]()
		{
			UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(Track, nullptr);
		});
		TestTrue(TEXT("Null enum rejected"), UE::SequencerScripting::Tests::IsSingleError(Errors, TEXT("An enum is required")));

		Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([]()
		{
			UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(nullptr, StaticEnum<ECameraShakePlaySpace>());
			UMovieScenePropertyTrackExtensions::GetEnumTrackEnum(nullptr);
		});
		TestEqual(TEXT("One error per null call"), Errors.Num(), 2);
		TestTrue(TEXT("Null errors"), UE::SequencerScripting::Tests::AllErrorsContain(Errors, TEXT("null track")));
	});

	It("only lets a script use an enum asset the editor's pickers would offer", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneEnumTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneEnumTrack>();
		const FName Owner(*FGuid::NewGuid().ToString());
		const FString FolderPath = FString::Printf(TEXT("/Game/Automation/EnumTrackPermissions/%s"), *Owner.ToString());
		const TStrongObjectPtr<UPackage> Package(CreatePackage(*(FolderPath + TEXT("/Enum"))));
		const TStrongObjectPtr<UUserDefinedEnum> Enum(NewObject<UUserDefinedEnum>(Package.Get(), TEXT("Enum"), RF_Public | RF_Standalone));
		ON_SCOPE_EXIT
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			Enum->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		};

		TArray<FString> Errors = CaptureScriptErrors([Track, &Enum]()
		{
			UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(Track, Enum.Get());
		});
		TestTrue(TEXT("Visible enum accepted"), Errors.IsEmpty());
		TestEqual(TEXT("Enum set"), UMovieScenePropertyTrackExtensions::GetEnumTrackEnum(Track), static_cast<UEnum*>(Enum.Get()));

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, FolderPath);
		UEnum* HiddenRead = nullptr;
		Errors = CaptureScriptErrors([Track, &Enum, &HiddenRead]()
		{
			HiddenRead = UMovieScenePropertyTrackExtensions::GetEnumTrackEnum(Track);
			UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(Track, Enum.Get());
		});
		if (TestEqual(TEXT("One error per call"), Errors.Num(), 2))
		{
			TestTrue(TEXT("Hidden enum not read"), Errors[0].Contains(TEXT("The track's enum is not visible in this editor")));
			TestTrue(TEXT("Hidden enum not set"), Errors[1].Contains(TEXT("is not visible in this editor")));
		}
		TestNull(TEXT("Hidden enum not returned"), HiddenRead);
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);

		UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(Track, StaticEnum<ECameraShakePlaySpace>());
		const UEditorEngine::FOnMakeAssetReferenceFilter OriginalFilter = GEditor->OnMakeAssetReferenceFilter();
		GEditor->OnMakeAssetReferenceFilter().BindLambda([](const FAssetReferenceFilterContext&) -> TSharedPtr<IAssetReferenceFilter>
		{
			return MakeShared<FRejectEnumReferenceFilter>();
		});
		Errors = CaptureScriptErrors([Track, &Enum]()
		{
			UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(Track, Enum.Get());
			UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(Track, StaticEnum<ECameraShakePlaySpace>());
		});
		GEditor->OnMakeAssetReferenceFilter() = OriginalFilter;
		TestTrue(TEXT("Refused reference rejected, native enum still accepted"), IsSingleError(Errors, TEXT("Rejected for enum test")));
		TestEqual(TEXT("Enum unchanged by the refused reference"), UMovieScenePropertyTrackExtensions::GetEnumTrackEnum(Track), StaticEnum<ECameraShakePlaySpace>());
	});

	It("sets and reads a native enum while the asset folder permissions hide native types", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneEnumTrack* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneEnumTrack>();
		const FName Owner(*FGuid::NewGuid().ToString());
		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Owner, TEXT("/Script"));
		ON_SCOPE_EXIT
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
		};

		UEnum* const Enum = StaticEnum<ECameraShakePlaySpace>();
		UEnum* ReadBack = nullptr;
		const TArray<FString> Errors = CaptureScriptErrors([Track, Enum, &ReadBack]()
		{
			UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(Track, Enum);
			ReadBack = UMovieScenePropertyTrackExtensions::GetEnumTrackEnum(Track);
		});
		TestTrue(TEXT("A native enum raises nothing"), Errors.IsEmpty());
		TestEqual(TEXT("Native enum read back"), ReadBack, Enum);
	});

	It("refuses a write to a native class default while the writable folder permissions exclude /Script", [this]()
	{
		using namespace UE::SequencerScripting::Tests;
		UMovieSceneEnumTrack* const Default = GetMutableDefault<UMovieSceneEnumTrack>();
		UEnum* const OriginalEnum = Default->GetEnum();
		const FName Owner(*FGuid::NewGuid().ToString());
		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(Owner, TEXT("/Script"));
		ON_SCOPE_EXIT
		{
			IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			if (Default->GetEnum() != OriginalEnum)
			{
				Default->SetEnum(OriginalEnum);
			}
		};

		const TArray<FString> Errors = CaptureScriptErrors([Default]()
		{
			UMovieScenePropertyTrackExtensions::SetEnumTrackEnum(Default, StaticEnum<ECameraShakePlaySpace>());
		});
		TestTrue(TEXT("Writing the class default raises"), IsSingleError(Errors, TEXT("read-only")));
		TestEqual(TEXT("The class default's enum is unchanged"), Default->GetEnum(), OriginalEnum);
	});
}

#endif
