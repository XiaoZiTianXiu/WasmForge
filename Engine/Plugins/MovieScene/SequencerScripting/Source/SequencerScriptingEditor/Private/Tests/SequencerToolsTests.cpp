// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SequencerTools.h"
#include "SequencerToolsTestPermissionProvider.h"
#include "SequencerScriptingTestErrorCapture.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimData/IAnimationDataModel.h"
#include "Animation/Skeleton.h"
#include "Sections/MovieSceneSkeletalAnimationSection.h"
#include "Tracks/MovieSceneSkeletalAnimationTrack.h"
#include "Animation/AnimSequence.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Animation/SkeletalMeshActor.h"
#include "AnimSequenceLevelSequenceLink.h"
#include "CineCameraActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Engine/StaticMeshActor.h"
#include "Exporters/FbxExportOption.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Exporters/AnimSeqExportOption.h"
#include "HAL/FileManager.h"
#include "IAssetTools.h"
#include "Interfaces/Interface_AssetUserData.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequenceAnimSequenceLink.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/NamePermissionList.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneFrameMigration.h"
#include "MovieSceneTimeHelpers.h"
#include "MovieSceneToolsUserSettings.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneCinematicShotSection.h"
#include "Sections/MovieSceneColorSection.h"
#include "Sections/MovieSceneVectorSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneCinematicShotTrack.h"
#include "Tracks/MovieSceneColorTrack.h"
#include "Tracks/MovieSceneVectorTrack.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"

namespace UE::SequencerScripting::SequencerToolsTests
{
	// Restores the dirty state of the editor world's package, which spawning and destroying actors changes.
	struct FEditorWorldDirtyGuard
	{
		explicit FEditorWorldDirtyGuard(const UWorld* World)
			: Package(World ? World->GetOutermost() : nullptr)
			, bWasDirty(Package && Package->IsDirty())
		{
		}

		~FEditorWorldDirtyGuard()
		{
			if (Package)
			{
				Package->SetDirtyFlag(bWasDirty);
			}
		}

		UPackage* Package;
		bool bWasDirty;
	};

	constexpr int32 SourceAnimationFrames = 30;

	// The smallest FCPXML document the importer accepts. FXmlFile discards every line that starts with <?xml, so the root element must sit on its own line or it is discarded with the declaration.
	constexpr const TCHAR* EmptyFcpxmlDocument = TEXT("<?xml version=\"1.0\"?>\n<xmeml version=\"4\"></xmeml>");

	// Builds a 30 fps animation whose root bone starts away from the reference pose (5 units along X, 3 along Y, 5 degrees about Z), then slides along X by 10 units per frame and rotates one degree per frame, so every frame, including the first, has a distinct pose.
	UAnimSequence* MakeMotionAnimation(UObject* Outer, const FName Name, const EObjectFlags Flags, USkeleton* Skeleton, const FName RootBone)
	{
		UAnimSequence* Source = NewObject<UAnimSequence>(Outer, Name, Flags);
		Source->SetSkeleton(Skeleton);
		IAnimationDataController& Controller = Source->GetController();
		// The sequencer-backed data model has no movie scene until it is initialized.
		Controller.InitializeModel();
		Controller.OpenBracket(INVTEXT("Author motion"), false);
		Controller.SetFrameRate(FFrameRate(30, 1), false);
		Controller.SetNumberOfFrames(FFrameNumber(SourceAnimationFrames), false);
		Controller.AddBoneCurve(RootBone, false);
		TArray<FVector3f> Positions;
		TArray<FQuat4f> Rotations;
		TArray<FVector3f> Scales;
		for (int32 Frame = 0; Frame <= SourceAnimationFrames; ++Frame)
		{
			Positions.Add(FVector3f(10.f * Frame + 5.f, 3.f, 0.f));
			Rotations.Add(FQuat4f(FVector3f::UpVector, FMath::DegreesToRadians(5.f + Frame)));
			Scales.Add(FVector3f::OneVector);
		}
		Controller.SetBoneTrackKeys(RootBone, Positions, Rotations, Scales, false);
		Controller.NotifyPopulated();
		Controller.CloseBracket(false);

		// Sequencer samples the compressed side of the animation, which stays empty until it is built.
		Source->CacheDerivedDataForCurrentPlatform();
		Source->WaitOnExistingCompression();
		return Source;
	}

	// Engine content that every editor mounts, so the export fixture never depends on project content.
	const TCHAR* const SkeletalFixtureMeshPath = TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube");

	USkeletalMesh* LoadFixtureMesh()
	{
		return LoadObject<USkeletalMesh>(nullptr, SkeletalFixtureMeshPath);
	}

	// Keys Location.X of a new binding's transform track linearly from 0 at the first frame to 100 one second later.
	UMovieScene3DTransformSection* AddLinearLocationXTrack(UMovieScene* Scene, const FGuid& BindingID, const FFrameNumber OneSecond)
	{
		UMovieScene3DTransformTrack* Track = Cast<UMovieScene3DTransformTrack>(Scene->AddTrack(UMovieScene3DTransformTrack::StaticClass(), BindingID));
		UMovieScene3DTransformSection* Section = Track ? Cast<UMovieScene3DTransformSection>(Track->CreateNewSection()) : nullptr;
		if (!Section)
		{
			return nullptr;
		}
		Track->AddSection(*Section);
		Section->SetRange(TRange<FFrameNumber>::All());
		FMovieSceneDoubleChannel* LocationX = Section->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(0);
		if (!LocationX)
		{
			return nullptr;
		}
		FMovieSceneDoubleValue Start(0.0);
		Start.InterpMode = RCIM_Linear;
		FMovieSceneDoubleValue End(100.0);
		End.InterpMode = RCIM_Linear;
		LocationX->GetData().AddKey(FFrameNumber(0), Start);
		LocationX->GetData().AddKey(OneSecond, End);
		return Section;
	}

	// A real animation on the fixture skeleton with authored root-bone keys.
	UAnimSequence* MakeFixtureAnimation(UObject* Outer, const FName Name, const EObjectFlags Flags)
	{
		USkeletalMesh* Mesh = LoadFixtureMesh();
		if (!Mesh)
		{
			// Specs report the missing mesh themselves; an empty animation keeps their other assertions from dereferencing null.
			return NewObject<UAnimSequence>(Outer, Name, Flags);
		}
		return MakeMotionAnimation(Outer, Name, Flags, Mesh->GetSkeleton(), Mesh->GetRefSkeleton().GetBoneName(0));
	}

	struct FSequencerToolsAssetFixture
	{
		FSequencerToolsAssetFixture()
			: Owner(*FGuid::NewGuid().ToString())
			, FolderPath(FString::Printf(TEXT("/Game/Automation/SequencerToolsPermissions/%s"), *Owner.ToString()))
		{
			SequencePackage.Reset(CreatePackage(*(FolderPath + TEXT("/Sequence/Sequence"))));
			AnimPackage.Reset(CreatePackage(*(FolderPath + TEXT("/Animation/Animation"))));
			OtherAnimPackage.Reset(CreatePackage(*(FolderPath + TEXT("/OtherAnimation/OtherAnimation"))));
			Sequence.Reset(NewObject<ULevelSequence>(SequencePackage.Get(), TEXT("Sequence"), RF_Public | RF_Standalone));
			Sequence->Initialize();
			Anim.Reset(MakeFixtureAnimation(AnimPackage.Get(), TEXT("Animation"), RF_Public | RF_Standalone));
			OtherAnim.Reset(MakeFixtureAnimation(OtherAnimPackage.Get(), TEXT("OtherAnimation"), RF_Public | RF_Standalone));
			SequencePackage->SetDirtyFlag(false);
			AnimPackage->SetDirtyFlag(false);
			OtherAnimPackage->SetDirtyFlag(false);
		}

		~FSequencerToolsAssetFixture()
		{
			IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Owner);
			IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Owner);
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Anim->ClearFlags(RF_Public | RF_Standalone);
			OtherAnim->ClearFlags(RF_Public | RF_Standalone);
			SequencePackage->SetDirtyFlag(false);
			AnimPackage->SetDirtyFlag(false);
			OtherAnimPackage->SetDirtyFlag(false);
		}

		FName Owner;
		FString FolderPath;
		TStrongObjectPtr<UPackage> SequencePackage;
		TStrongObjectPtr<UPackage> AnimPackage;
		TStrongObjectPtr<UPackage> OtherAnimPackage;
		TStrongObjectPtr<ULevelSequence> Sequence;
		TStrongObjectPtr<UAnimSequence> Anim;
		TStrongObjectPtr<UAnimSequence> OtherAnim;
	};

	// UMovieScene::SetPlaybackRange asserts on open bounds, so the unbounded state is written through reflection.
	void SetOpenPlaybackRange(UMovieScene* MovieScene)
	{
		const FStructProperty* Property = CastField<FStructProperty>(UMovieScene::StaticClass()->FindPropertyByName(TEXT("PlaybackRange")));
		if (Property)
		{
			Property->ContainerPtrToValuePtr<FMovieSceneFrameRange>(MovieScene)->Value = TRange<FFrameNumber>::All();
		}
	}

	// A named, registered Level Sequence asset for an EDL or FCPXML import to find and reference by clip name.
	struct FRegisteredShotSequence
	{
		explicit FRegisteredShotSequence(const FName Name)
			: Package(CreatePackage(*FString::Printf(TEXT("/Game/Automation/SequencerToolsImportShots/%s/%s"), *FGuid::NewGuid().ToString(), *Name.ToString())))
			, Sequence(NewObject<ULevelSequence>(Package.Get(), Name, RF_Public | RF_Standalone))
		{
			Sequence->Initialize();
			Package->SetDirtyFlag(false);
			FAssetRegistryModule::AssetCreated(Sequence.Get());
		}

		~FRegisteredShotSequence()
		{
			FAssetRegistryModule::AssetDeleted(Sequence.Get());
			Sequence->ClearFlags(RF_Public | RF_Standalone);
			Package->SetDirtyFlag(false);
		}

		TStrongObjectPtr<UPackage> Package;
		TStrongObjectPtr<ULevelSequence> Sequence;
	};

	// Adds an active, fully-ranged cinematic shot section referencing ShotSequence, for export tests.
	static UMovieSceneCinematicShotSection* AddShotSection(UMovieScene* MovieScene, ULevelSequence* ShotSequence, FFrameNumber StartFrame, int32 DurationFrames)
	{
		UMovieSceneCinematicShotTrack* ShotTrack = MovieScene->FindTrack<UMovieSceneCinematicShotTrack>();
		if (!ShotTrack)
		{
			ShotTrack = MovieScene->AddTrack<UMovieSceneCinematicShotTrack>();
		}

		return Cast<UMovieSceneCinematicShotSection>(ShotTrack->AddSequence(ShotSequence, StartFrame, DurationFrames));
	}
}

BEGIN_DEFINE_SPEC(FSequencerToolsSpec, "AI.Sequencer.SequencerTools",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)
	TStrongObjectPtr<ULevelSequence> Sequence;
	TStrongObjectPtr<UAnimSequence> Anim;
	TStrongObjectPtr<UAnimSeqExportOption> Options;
	USkeleton* ExpectedSkeleton = nullptr;

	// Asserts that Call returns false and raises a script error containing ExpectedError.
	void ExpectRejected(const FString& What, TFunction<bool()>&& Call, const TCHAR* ExpectedError)
	{
		bool bResult = true;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&bResult, &Call]() { bResult = Call(); });
		TestFalse(What + TEXT(" returns false"), bResult);
		TestTrue(FString::Printf(TEXT("%s raises only '%s' (raised '%s')"), *What, ExpectedError, *FString::Join(Errors, TEXT(" | "))),
			UE::SequencerScripting::Tests::IsSingleError(Errors, ExpectedError));
	}

	// Asserts that Call returns null and raises a script error containing ExpectedError.
	void ExpectNullRejected(const FString& What, TFunction<const UObject*()>&& Call, const TCHAR* ExpectedError)
	{
		const UObject* Result = nullptr;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Result, &Call]() { Result = Call(); });
		TestNull(What + TEXT(" returns null"), Result);
		TestTrue(FString::Printf(TEXT("%s raises only '%s' (raised '%s')"), *What, ExpectedError, *FString::Join(Errors, TEXT(" | "))),
			UE::SequencerScripting::Tests::IsSingleError(Errors, ExpectedError));
	}

	// Asserts that Call returns true without raising a script error.
	void ExpectSucceeds(const FString& What, TFunction<bool()>&& Call)
	{
		bool bResult = false;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([&bResult, &Call]() { bResult = Call(); });
		TestTrue(What + TEXT(" returns true"), bResult);
		TestEqual(What + TEXT(" raises no error"), FString::Join(Errors, TEXT(" | ")), FString());
	}
END_DEFINE_SPEC(FSequencerToolsSpec)

void FSequencerToolsSpec::Define()
{
	using UE::SequencerScripting::SequencerToolsTests::FEditorWorldDirtyGuard;
	using UE::SequencerScripting::SequencerToolsTests::FRegisteredShotSequence;
	using UE::SequencerScripting::SequencerToolsTests::FSequencerToolsAssetFixture;

	BeforeEach([this]()
	{
		Sequence.Reset(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		Sequence->Initialize();
		Anim.Reset(UE::SequencerScripting::SequencerToolsTests::MakeFixtureAnimation(GetTransientPackage(), NAME_None, RF_Transactional));
		ExpectedSkeleton = Anim->GetSkeleton();
		TestNotNull(TEXT("The engine skeletal mesh fixture provides a skeleton"), ExpectedSkeleton);
		Options.Reset(NewObject<UAnimSeqExportOption>(GetTransientPackage()));
	});

	AfterEach([this]()
	{
		Sequence.Reset();
		Anim.Reset();
		Options.Reset();
	});

	It("exposes exactly the eleven reviewed native tools", [this]()
	{
		UClass* LibraryClass = USequencerToolsFunctionLibrary::StaticClass();
		TestTrue(TEXT("Provider interface"), LibraryClass->ImplementsInterface(UToolsetProvider::StaticClass()));
		const TMap<FName, FString> Expected = {
			{ "ExportAnimSequence", TEXT("Write") },
			{ "LinkAnimSequence", TEXT("Write") },
			{ "GetLevelSequenceLinkFromAnimSequence", TEXT("Read") },
			{ "GetAnimSequenceLinkFromLevelSequence", TEXT("Read") },
			{ "ExportLevelSequenceFBX", TEXT("Write") },
			{ "ImportLevelSequenceFBX", TEXT("Write") },
			{ "ImportLevelSequenceEDL", TEXT("Write") },
			{ "ImportLevelSequenceFCPXML", TEXT("Write") },
			{ "ExportLevelSequenceEDL", TEXT("Write") },
			{ "ExportLevelSequenceFCPXML", TEXT("Write") },
			{ "ImportAnimSequenceTransforms", TEXT("Write") },
		};
		// Added alongside the others above as Python-only, so they carry no Blueprint surface to keep stable
		const TSet<FName> PythonOnlyNames = {
			"ImportLevelSequenceEDL", "ImportLevelSequenceFCPXML",
			"ExportLevelSequenceEDL", "ExportLevelSequenceFCPXML", "ImportAnimSequenceTransforms"
		};
		int32 ToolCount = 0;
		for (TFieldIterator<UFunction> Function(LibraryClass, EFieldIteratorFlags::ExcludeSuper); Function; ++Function)
		{
			if (!Function->HasMetaData("AICallable"))
			{
				continue;
			}
			++ToolCount;
			const FString* AccessMode = Expected.Find(Function->GetFName());
			TestNotNull(TEXT("Only reviewed methods are exposed"), AccessMode);
			const bool bPythonOnly = PythonOnlyNames.Contains(Function->GetFName());
			TestTrue(TEXT("Static dispatch"), Function->HasAnyFunctionFlags(FUNC_Static));
			TestEqual(TEXT("Blueprint callable"), Function->HasAnyFunctionFlags(FUNC_BlueprintCallable), !bPythonOnly);
			TestEqual(TEXT("Python-only exposure"), Function->HasMetaData(TEXT("PythonCallable")), bPythonOnly);
			if (AccessMode)
			{
				TestEqual(TEXT("Access mode"), Function->GetMetaData("AIAccessMode"), *AccessMode);
			}
		}
		TestEqual(TEXT("Selected tool count"), ToolCount, Expected.Num());
	});

	It("imports an anim sequence's root transforms onto a new additive Transform section", [this]()
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		const FGuid BindingID = MovieScene->AddPossessable(TEXT("Imported"), UObject::StaticClass());
		UMovieScene3DTransformTrack* Track = MovieScene->AddTrack<UMovieScene3DTransformTrack>(BindingID);
		if (!TestNotNull(TEXT("The binding has a Transform track"), Track))
		{
			return;
		}
		UMovieScene3DTransformSection* Section = nullptr;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, Track, &Section]()
		{
			Section = USequencerToolsFunctionLibrary::ImportAnimSequenceTransforms(Track, Anim.Get(), FFrameNumber(10));
		});
		TestEqual(TEXT("Importing the root transforms raises nothing"), FString::Join(Errors, TEXT(" | ")), FString());
		TestNotNull(TEXT("Importing the root transforms returns the new section"), Section);
		if (!Section)
		{
			return;
		}
		TestEqual(TEXT("The import adds one section"), Track->GetAllSections().Num(), 1);
		TestTrue(TEXT("The imported section is additive"), Section->GetBlendType().Get() == EMovieSceneBlendType::Additive);
		const FFrameNumber StartTick = FFrameRate::TransformTime(FFrameTime(10), MovieScene->GetDisplayRate(), MovieScene->GetTickResolution()).RoundToFrame();
		TestEqual(TEXT("The imported section starts at the start frame"), Section->GetInclusiveStartFrame(), StartTick);
		TArrayView<FMovieSceneDoubleChannel*> Channels = Section->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		if (TestTrue(TEXT("The imported section has location channels"), Channels.Num() > 0 && Channels[0]->GetNumKeys() > 0))
		{
			TestEqual(TEXT("The import keys every frame of the anim sequence"), Channels[0]->GetNumKeys(), Anim->GetDataModel()->GetNumberOfKeys());
			TestEqual(TEXT("The first key is at the start frame"), Channels[0]->GetTimes()[0], StartTick);
			TestEqual(TEXT("The first key has the root's first X location"), Channels[0]->GetValues()[0].Value, 5.0, 0.01);
		}
	});

	It("rejects a null, bone-less or read-only Transform track import, adding nothing", [this]()
	{
		UMovieScene* MovieScene = Sequence->GetMovieScene();
		const FGuid BindingID = MovieScene->AddPossessable(TEXT("Imported"), UObject::StaticClass());
		UMovieScene3DTransformTrack* Track = MovieScene->AddTrack<UMovieScene3DTransformTrack>(BindingID);
		if (!TestNotNull(TEXT("The binding has a Transform track"), Track))
		{
			return;
		}
		ExpectNullRejected(TEXT("A null track"), [this]() { return USequencerToolsFunctionLibrary::ImportAnimSequenceTransforms(nullptr, Anim.Get(), FFrameNumber(0)); },
			TEXT("A valid Transform track and Anim Sequence are required"));
		ExpectNullRejected(TEXT("A null anim sequence"), [Track]() { return USequencerToolsFunctionLibrary::ImportAnimSequenceTransforms(Track, nullptr, FFrameNumber(0)); },
			TEXT("A valid Transform track and Anim Sequence are required"));

		TStrongObjectPtr<UAnimSequence> NoBones(NewObject<UAnimSequence>(GetTransientPackage()));
		NoBones->SetSkeleton(ExpectedSkeleton);
		NoBones->GetController().InitializeModel();
		NoBones->GetController().RemoveAllBoneTracks(false);
		UAnimSequence* NoBonesAnim = NoBones.Get();
		ExpectNullRejected(TEXT("An anim sequence with no bone tracks"), [Track, NoBonesAnim]()
		{
			return USequencerToolsFunctionLibrary::ImportAnimSequenceTransforms(Track, NoBonesAnim, FFrameNumber(0));
		}, TEXT("has no bone tracks to import"));

		MovieScene->SetReadOnly(true);
		ExpectNullRejected(TEXT("A read-only movie scene"), [this, Track]() { return USequencerToolsFunctionLibrary::ImportAnimSequenceTransforms(Track, Anim.Get(), FFrameNumber(0)); },
			TEXT("read-only"));
		MovieScene->SetReadOnly(false);
		TestEqual(TEXT("The refused imports add no section"), Track->GetAllSections().Num(), 0);
	});

	It("hides only the arbitrary-path exports from a restricted provider", [this]()
	{
		const USequencerToolsFunctionLibrary* Definition = GetDefault<USequencerToolsFunctionLibrary>();
		const TStrongObjectPtr<USequencerToolsTestPermissionProvider> Provider(
			NewObject<USequencerToolsTestPermissionProvider>());
		TestTrue(TEXT("Unrestricted provider hides no Sequencer tools"),
			IToolsetProvider::Execute_GetToolsToHide(Definition, Provider.Get()).IsEmpty());
		TestTrue(TEXT("A missing provider hides no Sequencer tools"),
			Definition->GetToolsToHide_Implementation(TScriptInterface<IToolsetPermissionProvider>()).IsEmpty());
		TestFalse(TEXT("Unrestricted provider does not hide the toolset"),
			IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
		Provider->bRestricted = true;
		const TArray<FName> Hidden = IToolsetProvider::Execute_GetToolsToHide(Definition, Provider.Get());
		TestEqual(TEXT("Only the three arbitrary-path exports are hidden"), Hidden.Num(), 3);
		TestTrue(TEXT("FBX export is hidden"), Hidden.Contains(
			GET_FUNCTION_NAME_CHECKED(USequencerToolsFunctionLibrary, ExportLevelSequenceFBX)));
		TestTrue(TEXT("EDL export is hidden"), Hidden.Contains(
			GET_FUNCTION_NAME_CHECKED(USequencerToolsFunctionLibrary, ExportLevelSequenceEDL)));
		TestTrue(TEXT("FCPXML export is hidden"), Hidden.Contains(
			GET_FUNCTION_NAME_CHECKED(USequencerToolsFunctionLibrary, ExportLevelSequenceFCPXML)));
		TestFalse(TEXT("FBX import remains visible"), Hidden.Contains(
			GET_FUNCTION_NAME_CHECKED(USequencerToolsFunctionLibrary, ImportLevelSequenceFBX)));
		TestFalse(TEXT("EDL import remains visible"), Hidden.Contains(
			GET_FUNCTION_NAME_CHECKED(USequencerToolsFunctionLibrary, ImportLevelSequenceEDL)));
		TestFalse(TEXT("FCPXML import remains visible"), Hidden.Contains(
			GET_FUNCTION_NAME_CHECKED(USequencerToolsFunctionLibrary, ImportLevelSequenceFCPXML)));
		TestFalse(TEXT("Restricted provider does not hide the whole toolset"),
			IToolsetProvider::Execute_IsToolsetHidden(Definition, Provider.Get()));
	});

	It("rejects invalid FBX export struct members before writing a file", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		UMovieScene* Scene = Sequence->GetMovieScene();
		Scene->SetPlaybackRange(FFrameNumber(0), 30);
		const FGuid BindingID = Scene->AddPossessable(TEXT("Actor"), UObject::StaticClass());
		FSequencerExportFBXParams Params;
		Params.World = World;
		Params.Sequence = Sequence.Get();
		Params.Bindings.Add(FMovieSceneBindingProxy(BindingID, Sequence.Get()));
		const FString RejectedPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsRejected-"), TEXT(".fbx"));
		Params.FBXFileName = RejectedPath;
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*RejectedPath); };

		Params.World = nullptr;
		ExpectRejected(TEXT("Null world"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); },
			TEXT("A valid world and level sequence are required"));
		Params.World = World;
		Params.FBXFileName.Reset();
		ExpectRejected(TEXT("Empty output path"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); },
			TEXT("FBX file path is empty"));
		Params.FBXFileName = RejectedPath;
		TStrongObjectPtr<ULevelSequence> OtherSequence(NewObject<ULevelSequence>(GetTransientPackage()));
		OtherSequence->Initialize();
		Params.RootSequence = OtherSequence.Get();
		ExpectRejected(TEXT("Unrelated root sequence"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); },
			TEXT("The root sequence does not contain the level sequence"));
		Params.RootSequence = nullptr;
		Params.Bindings[0] = FMovieSceneBindingProxy(BindingID, OtherSequence.Get());
		ExpectRejected(TEXT("Foreign binding"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); },
			TEXT("The binding does not belong to the level sequence"));
		Params.Bindings[0] = FMovieSceneBindingProxy(BindingID, Sequence.Get());
		Params.Tracks.Add(NewObject<UMovieScene3DTransformTrack>(OtherSequence->GetMovieScene()));
		ExpectRejected(TEXT("Foreign track"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); },
			TEXT("A track does not belong to the level sequence"));
		TestFalse(TEXT("Rejected exports do not create a file"), IFileManager::Get().FileExists(*Params.FBXFileName));
	});

	It("rejects hidden FBX source assets before writing output", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		Restricted.Sequence->GetMovieScene()->SetPlaybackRange(FFrameNumber(0), 30);
		FSequencerExportFBXParams Params;
		Params.World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(Params.World);
		Params.Sequence = Restricted.Sequence.Get();
		Params.FBXFileName = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsHidden-"), TEXT(".fbx"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*Params.FBXFileName); };
		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Hidden source"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); },
			TEXT("The owning asset is not visible in this editor"));
		TestFalse(TEXT("Hidden source writes no file"), IFileManager::Get().FileExists(*Params.FBXFileName));
	});

	It("rejects invalid FBX imports before changing the sequence", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		UMovieScene* Scene = Sequence->GetMovieScene();
		Scene->SetPlaybackRange(FFrameNumber(0), 30);
		const FGuid BindingID = Scene->AddPossessable(TEXT("Actor"), UObject::StaticClass());
		const TArray<FMovieSceneBindingProxy> Bindings = { FMovieSceneBindingProxy(BindingID, Sequence.Get()) };
		TStrongObjectPtr<UMovieSceneUserImportFBXSettings> Settings(NewObject<UMovieSceneUserImportFBXSettings>());
		const FString MalformedPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsMalformed-"), TEXT(".fbx"));
		TestTrue(TEXT("Malformed fixture created"), FFileHelper::SaveStringToFile(TEXT("not an FBX"), *MalformedPath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*MalformedPath); };
		ULevelSequence* const LevelSequence = Sequence.Get();
		UMovieSceneUserImportFBXSettings* const ImportSettings = Settings.Get();

		ExpectRejected(TEXT("Null world"), [&]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFBX(
			nullptr, LevelSequence, Bindings, ImportSettings, MalformedPath); },
			TEXT("A valid world, level sequence, and FBX import settings are required"));
		ExpectRejected(TEXT("Null settings"), [&]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFBX(
			World, LevelSequence, Bindings, nullptr, MalformedPath); },
			TEXT("A valid world, level sequence, and FBX import settings are required"));
		ExpectRejected(TEXT("Missing file"), [&]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFBX(
			World, LevelSequence, Bindings, ImportSettings, MalformedPath + TEXT(".missing")); },
			TEXT("FBX input file does not exist"));
		TStrongObjectPtr<ULevelSequence> OtherSequence(NewObject<ULevelSequence>(GetTransientPackage()));
		OtherSequence->Initialize();
		const TArray<FMovieSceneBindingProxy> ForeignBindings = { FMovieSceneBindingProxy(BindingID, OtherSequence.Get()) };
		ExpectRejected(TEXT("Foreign binding"), [&]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFBX(
			World, LevelSequence, ForeignBindings, ImportSettings, MalformedPath); },
			TEXT("The binding does not belong to the level sequence"));
		ALevelSequenceActor* OtherActor = World->SpawnActor<ALevelSequenceActor>();
		if (TestNotNull(TEXT("Other actor spawned"), OtherActor))
		{
			ExpectRejected(TEXT("Foreign actor context"), [&]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFBX(
				World, LevelSequence, Bindings, ImportSettings, MalformedPath, OtherActor); },
				TEXT("The actor context does not belong to the world and level sequence"));
			World->DestroyActor(OtherActor);
		}
		TestTrue(TEXT("Sequence still has the original binding"), Scene->FindBinding(BindingID) != nullptr);
	});

	It("raises a specific error when the FBX import file is corrupt", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		UMovieScene* Scene = Sequence->GetMovieScene();
		Scene->SetPlaybackRange(FFrameNumber(0), 30);
		const FGuid BindingID = Scene->AddPossessable(TEXT("Actor"), UObject::StaticClass());
		const TArray<FMovieSceneBindingProxy> Bindings = { FMovieSceneBindingProxy(BindingID, Sequence.Get()) };
		TStrongObjectPtr<UMovieSceneUserImportFBXSettings> Settings(NewObject<UMovieSceneUserImportFBXSettings>());
		const FString CorruptPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsCorrupt-"), TEXT(".fbx"));
		TestTrue(TEXT("Corrupt fixture created"), FFileHelper::SaveStringToFile(TEXT("not an FBX"), *CorruptPath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*CorruptPath); };
		ULevelSequence* const LevelSequence = Sequence.Get();
		UMovieSceneUserImportFBXSettings* const ImportSettings = Settings.Get();

		// The FBX importer logs its own diagnostics for an unreadable file; the raised tool error is what this test asserts.
		AddExpectedErrorPlain(TEXT("FbxImporter"), EAutomationExpectedErrorFlags::Contains, -1);
		ExpectRejected(TEXT("Corrupt file"), [&]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFBX(
			World, LevelSequence, Bindings, ImportSettings, CorruptPath); },
			TEXT("Failed to read FBX file"));
		TestTrue(TEXT("Sequence still has the original binding"), Scene->FindBinding(BindingID) != nullptr);
		TestEqual(TEXT("Corrupt import adds no bindings"), static_cast<const UMovieScene*>(Scene)->GetBindings().Num(), 1);
	});

	It("rejects hidden and read-only FBX import destinations", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		UMovieScene* Scene = Restricted.Sequence->GetMovieScene();
		Scene->SetPlaybackRange(FFrameNumber(0), 30);
		Restricted.SequencePackage->SetDirtyFlag(false);
		TStrongObjectPtr<UMovieSceneUserImportFBXSettings> Settings(NewObject<UMovieSceneUserImportFBXSettings>());
		const FString InputPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsImportDenied-"), TEXT(".fbx"));
		TestTrue(TEXT("Input fixture created"), FFileHelper::SaveStringToFile(TEXT("not an FBX"), *InputPath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*InputPath); };
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		ULevelSequence* const LevelSequence = Restricted.Sequence.Get();
		UMovieSceneUserImportFBXSettings* const ImportSettings = Settings.Get();
		auto Import = [&]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFBX(World, LevelSequence, {}, ImportSettings, InputPath); };

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Hidden sequence"), Import, TEXT("The owning asset is not visible in this editor"));
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Read-only sequence asset"), Import, TEXT("The owning asset is read-only in this editor"));
		IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		Scene->SetReadOnly(true);
		ExpectRejected(TEXT("Read-only movie scene"), Import, TEXT("The owning movie scene is read-only"));
		Scene->SetReadOnly(false);
		TestFalse(TEXT("Rejected imports leave sequence package clean"), Restricted.SequencePackage->IsDirty());
	});

	It("rejects invalid EDL imports before touching the sequence", [this]()
	{
		const FString MissingPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsEdlMissing-"), TEXT(".edl"));
		ExpectRejected(TEXT("Null sequence"), [MissingPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceEDL(nullptr, MissingPath); },
			TEXT("A valid level sequence is required"));
		ExpectRejected(TEXT("Missing file"), [this, &MissingPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceEDL(Sequence.Get(), MissingPath); },
			TEXT("EDL input file does not exist"));
	});

	It("rejects hidden and read-only EDL import destinations", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		UMovieScene* Scene = Restricted.Sequence->GetMovieScene();
		const FString InputPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsEdlDenied-"), TEXT(".edl"));
		TestTrue(TEXT("Input fixture created"), FFileHelper::SaveStringToFile(TEXT("TITLE: Test\n"), *InputPath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*InputPath); };
		ULevelSequence* const LevelSequence = Restricted.Sequence.Get();
		auto Import = [LevelSequence, InputPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceEDL(LevelSequence, InputPath); };

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Hidden sequence"), Import, TEXT("The owning asset is not visible in this editor"));
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Read-only sequence asset"), Import, TEXT("The owning asset is read-only in this editor"));
		IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		Scene->SetReadOnly(true);
		ExpectRejected(TEXT("Read-only movie scene"), Import, TEXT("The owning movie scene is read-only"));
		Scene->SetReadOnly(false);
		TestFalse(TEXT("Rejected imports leave sequence package clean"), Restricted.SequencePackage->IsDirty());
	});

	It("imports an EDL shot event onto the cinematic shot track", [this]()
	{
		const FRegisteredShotSequence Shot(TEXT("Shot0010"));
		const FString EdlPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsEdlValid-"), TEXT(".edl"));
		const FString EdlContents = TEXT("TITLE: Test\nFCM: NON-DROP FRAME\n\n001  AX       V     C        00:00:00:00 00:00:01:00 00:00:00:00 00:00:01:00 \n* FROM CLIP NAME: Shot0010\n");
		TestTrue(TEXT("EDL fixture created"), FFileHelper::SaveStringToFile(EdlContents, *EdlPath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*EdlPath); };

		ExpectSucceeds(TEXT("Import EDL"), [this, &EdlPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceEDL(Sequence.Get(), EdlPath); });

		const UMovieSceneCinematicShotTrack* ShotTrack = Sequence->GetMovieScene()->FindTrack<UMovieSceneCinematicShotTrack>();
		if (TestNotNull(TEXT("Shot track created"), ShotTrack) && TestEqual(TEXT("One shot section"), ShotTrack->GetAllSections().Num(), 1))
		{
			const UMovieSceneCinematicShotSection* ShotSection = Cast<UMovieSceneCinematicShotSection>(ShotTrack->GetAllSections()[0]);
			if (TestNotNull(TEXT("Section is a cinematic shot"), ShotSection))
			{
				TestEqual(TEXT("Shot references the registered sequence"), ShotSection->GetSequence(), Cast<UMovieSceneSequence>(Shot.Sequence.Get()));
			}
		}
	});

	It("rejects an EDL import that would silently clear an existing shot track", [this]()
	{
		const FRegisteredShotSequence Shot(TEXT("Shot0030"));
		UMovieSceneCinematicShotSection* const ShotSection = UE::SequencerScripting::SequencerToolsTests::AddShotSection(Sequence->GetMovieScene(), Shot.Sequence.Get(), FFrameNumber(0), 24);
		TestNotNull(TEXT("Shot section created"), ShotSection);

		const FString EdlPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsEdlEmptyShots-"), TEXT(".edl"));
		TestTrue(TEXT("EDL fixture created"), FFileHelper::SaveStringToFile(TEXT("TITLE: Test\n"), *EdlPath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*EdlPath); };

		ExpectRejected(TEXT("No recognized shot events"), [this, &EdlPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceEDL(Sequence.Get(), EdlPath); },
			TEXT("has no recognized shot events"));

		const UMovieSceneCinematicShotTrack* const ShotTrack = Sequence->GetMovieScene()->FindTrack<UMovieSceneCinematicShotTrack>();
		if (TestNotNull(TEXT("Shot track still exists"), ShotTrack) && TestEqual(TEXT("Existing shot section was not removed"), ShotTrack->GetAllSections().Num(), 1))
		{
			const UMovieSceneCinematicShotSection* const SurvivingSection = Cast<UMovieSceneCinematicShotSection>(ShotTrack->GetAllSections()[0]);
			if (TestNotNull(TEXT("Surviving section is a cinematic shot"), SurvivingSection))
			{
				TestEqual(TEXT("Surviving section still references the original sequence"), SurvivingSection->GetSequence(), Cast<UMovieSceneSequence>(Shot.Sequence.Get()));
			}
		}
	});

	It("rejects invalid FCPXML imports before touching the sequence", [this]()
	{
		const FString MissingPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsFcpxmlMissing-"), TEXT(".xml"));
		ExpectRejected(TEXT("Null sequence"), [MissingPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFCPXML(nullptr, MissingPath); },
			TEXT("A valid level sequence is required"));
		ExpectRejected(TEXT("Missing file"), [this, &MissingPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFCPXML(Sequence.Get(), MissingPath); },
			TEXT("FCPXML input file does not exist"));
	});

	It("rejects hidden and read-only FCPXML import destinations", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		UMovieScene* Scene = Restricted.Sequence->GetMovieScene();
		const FString InputPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsFcpxmlDenied-"), TEXT(".xml"));
		TestTrue(TEXT("Input fixture created"), FFileHelper::SaveStringToFile(UE::SequencerScripting::SequencerToolsTests::EmptyFcpxmlDocument, *InputPath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*InputPath); };
		ULevelSequence* const LevelSequence = Restricted.Sequence.Get();
		auto Import = [LevelSequence, InputPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFCPXML(LevelSequence, InputPath); };

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Hidden sequence"), Import, TEXT("The owning asset is not visible in this editor"));
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Read-only sequence asset"), Import, TEXT("The owning asset is read-only in this editor"));
		IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		Scene->SetReadOnly(true);
		ExpectRejected(TEXT("Read-only movie scene"), Import, TEXT("The owning movie scene is read-only"));
		Scene->SetReadOnly(false);
		TestFalse(TEXT("Rejected imports leave sequence package clean"), Restricted.SequencePackage->IsDirty());
	});

	It("raises a specific error when the FCPXML import file is corrupt", [this]()
	{
		const FString CorruptPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsFcpxmlCorrupt-"), TEXT(".xml"));
		TestTrue(TEXT("Corrupt fixture created"), FFileHelper::SaveStringToFile(TEXT("not valid xml <"), *CorruptPath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*CorruptPath); };

		// The importer logs its own parse diagnostic to LogMovieScene. The raised tool error is what this test asserts.
		AddExpectedErrorPlain(TEXT("Failed to parse the loaded document"), EAutomationExpectedErrorFlags::Contains, -1);
		ExpectRejected(TEXT("Corrupt file"), [this, &CorruptPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFCPXML(Sequence.Get(), CorruptPath); },
			TEXT("Failed to import FCPXML file"));
	});

	It("imports an empty FCPXML document without error", [this]()
	{
		const FString FcpxmlPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsFcpxmlValid-"), TEXT(".xml"));
		TestTrue(TEXT("FCPXML fixture created"), FFileHelper::SaveStringToFile(UE::SequencerScripting::SequencerToolsTests::EmptyFcpxmlDocument, *FcpxmlPath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*FcpxmlPath); };

		ExpectSucceeds(TEXT("Import FCPXML"), [this, &FcpxmlPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFCPXML(Sequence.Get(), FcpxmlPath); });
	});

	It("rejects a partial FCPXML import that already added a shot section", [this]()
	{
		const FRegisteredShotSequence Shot(TEXT("FcpxmlPartialShot0010"));

		const TStrongObjectPtr<ULevelSequence> ExportSource(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		ExportSource->Initialize();
		UMovieSceneCinematicShotSection* const ShotSection = UE::SequencerScripting::SequencerToolsTests::AddShotSection(ExportSource->GetMovieScene(), Shot.Sequence.Get(), FFrameNumber(0), 24);
		TestNotNull(TEXT("Shot section created"), ShotSection);

		const FString ValidClipPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsFcpxmlPartialSource-"), TEXT(".xml"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*ValidClipPath); };
		TestTrue(TEXT("Export source fixture created"), USequencerToolsFunctionLibrary::ExportLevelSequenceFCPXML(ExportSource.Get(), ValidClipPath));

		FString ExportedXml;
		TestTrue(TEXT("Exported FCPXML read back"), FFileHelper::LoadFileToString(ExportedXml, *ValidClipPath));

		const int32 TrackCloseIndex = ExportedXml.Find(TEXT("</track>"));
		TestTrue(TEXT("Exported FCPXML has a track to splice into"), TrackCloseIndex != INDEX_NONE);

		// A second clipitem with no <name> child fails FFCPXMLImportVisitor::GetClipItemNodeData, so the
		// importer stops partway through the same track the first, valid clipitem already succeeded in
		const FString BrokenClipItem = TEXT("<clipitem id=\"broken\"><rate><timebase>24</timebase></rate><start>24</start><end>48</end></clipitem>");
		const FString DoctoredXml = ExportedXml.Left(TrackCloseIndex) + BrokenClipItem + ExportedXml.RightChop(TrackCloseIndex);

		const FString DoctoredPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsFcpxmlPartial-"), TEXT(".xml"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*DoctoredPath); };
		TestTrue(TEXT("Doctored FCPXML fixture created"), FFileHelper::SaveStringToFile(DoctoredXml, *DoctoredPath));

		// The importer logs the generic error it raises for a failed clipitem to LogMovieScene. The raised tool error is what this test asserts.
		AddExpectedErrorPlain(TEXT("Generic error occurred importing Final Cut Pro 7 XML file"), EAutomationExpectedErrorFlags::Contains, -1);
		ExpectRejected(TEXT("Partial FCPXML import"), [this, &DoctoredPath]() { return USequencerToolsFunctionLibrary::ImportLevelSequenceFCPXML(Sequence.Get(), DoctoredPath); },
			TEXT("Failed to import FCPXML file"));

		const UMovieSceneCinematicShotTrack* const ShotTrack = Sequence->GetMovieScene()->FindTrack<UMovieSceneCinematicShotTrack>();
		TestNull(TEXT("The shot section the first clipitem added was undone along with the track that held it"), ShotTrack);
	});

	It("rejects invalid EDL exports before touching disk", [this]()
	{
		const FString SavePath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsEdlExport-"), TEXT(".edl"));
		ExpectRejected(TEXT("Null sequence"), [SavePath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceEDL(nullptr, SavePath); },
			TEXT("A valid level sequence is required"));
		ExpectRejected(TEXT("Empty output path"), [this]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceEDL(Sequence.Get(), FString()); },
			TEXT("EDL output file path is empty"));
		ExpectRejected(TEXT("Negative handle frames"), [this, &SavePath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceEDL(Sequence.Get(), SavePath, -1); },
			TEXT("Handle frames must not be negative"));
		TestFalse(TEXT("No file written on rejection"), IFileManager::Get().FileExists(*SavePath));
	});

	It("rejects a hidden EDL export source", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		const FString SavePath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsEdlExportDenied-"), TEXT(".edl"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*SavePath); };
		ULevelSequence* const LevelSequence = Restricted.Sequence.Get();

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Hidden sequence"), [LevelSequence, SavePath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceEDL(LevelSequence, SavePath); },
			TEXT("The owning asset is not visible in this editor"));
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		TestFalse(TEXT("No file written on rejection"), IFileManager::Get().FileExists(*SavePath));
	});

	It("exports a shot track to an EDL file alongside its sibling RV and BAT files", [this]()
	{
		const FRegisteredShotSequence Shot(TEXT("ExportShot0010"));
		UMovieSceneCinematicShotSection* const ShotSection = UE::SequencerScripting::SequencerToolsTests::AddShotSection(Sequence->GetMovieScene(), Shot.Sequence.Get(), FFrameNumber(0), 24);
		TestNotNull(TEXT("Shot section created"), ShotSection);

		const FString EdlPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsEdlExportValid-"), TEXT(".edl"));
		const FString SaveBasename = FPaths::GetPath(EdlPath) / FPaths::GetBaseFilename(EdlPath);
		const FString RvPath = SaveBasename + TEXT(".rv");
		const FString BatPath = SaveBasename + TEXT(".bat");
		ON_SCOPE_EXIT
		{
			IFileManager::Get().Delete(*EdlPath);
			IFileManager::Get().Delete(*RvPath);
			IFileManager::Get().Delete(*BatPath);
		};

		ExpectSucceeds(TEXT("Export EDL"), [this, &EdlPath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceEDL(Sequence.Get(), EdlPath); });

		TestTrue(TEXT("EDL file written"), IFileManager::Get().FileExists(*EdlPath));
		TestTrue(TEXT("Sibling RV file written"), IFileManager::Get().FileExists(*RvPath));
		TestTrue(TEXT("Sibling BAT file written"), IFileManager::Get().FileExists(*BatPath));
	});

	It("rejects an EDL export whose output directory cannot be written", [this]()
	{
		const FRegisteredShotSequence Shot(TEXT("EdlExportFailWriteShot0010"));
		UMovieSceneCinematicShotSection* const ShotSection = UE::SequencerScripting::SequencerToolsTests::AddShotSection(Sequence->GetMovieScene(), Shot.Sequence.Get(), FFrameNumber(0), 24);
		TestNotNull(TEXT("Shot section created"), ShotSection);

		// FFileManagerGeneric::CreateFileWriterInternal retries a failed open by creating the destination's
		// missing parent directory tree, so a merely nonexistent directory does not reproduce a write
		// failure. Routing the output through an existing file forces that retry to fail too, since a
		// directory can never replace a file of the same name, on Windows, Mac or Linux alike.
		const FString BlockingFilePath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsEdlBlockingFile-"));
		TestTrue(TEXT("Blocking file created"), FFileHelper::SaveStringToFile(TEXT("not a directory"), *BlockingFilePath));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*BlockingFilePath); };

		const FString EdlPath = BlockingFilePath / TEXT("Shot.edl");

		ExpectRejected(TEXT("Unwritable EDL export"), [this, &EdlPath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceEDL(Sequence.Get(), EdlPath); },
			TEXT("Failed to write EDL output file"));

		TestFalse(TEXT("Blocking path was not converted into a directory"), IFileManager::Get().DirectoryExists(*BlockingFilePath));
	});

	It("rejects invalid FCPXML exports before touching disk", [this]()
	{
		const FString SavePath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsFcpxmlExport-"), TEXT(".xml"));
		ExpectRejected(TEXT("Null sequence"), [SavePath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFCPXML(nullptr, SavePath); },
			TEXT("A valid level sequence is required"));
		ExpectRejected(TEXT("Empty output path"), [this]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFCPXML(Sequence.Get(), FString()); },
			TEXT("FCPXML output file path is empty"));
		ExpectRejected(TEXT("Zero resolution"), [this, &SavePath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFCPXML(Sequence.Get(), SavePath, TEXT("{shot_name}"), 0, 720); },
			TEXT("Resolution width and height must be positive"));
		ExpectRejected(TEXT("Negative handle frames"), [this, &SavePath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFCPXML(Sequence.Get(), SavePath, TEXT("{shot_name}"), 1280, 720, -1); },
			TEXT("Handle frames must not be negative"));
		TestFalse(TEXT("No file written on rejection"), IFileManager::Get().FileExists(*SavePath));
	});

	It("rejects a hidden FCPXML export source", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		const FString SavePath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsFcpxmlExportDenied-"), TEXT(".xml"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*SavePath); };
		ULevelSequence* const LevelSequence = Restricted.Sequence.Get();

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Hidden sequence"), [LevelSequence, SavePath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFCPXML(LevelSequence, SavePath); },
			TEXT("The owning asset is not visible in this editor"));
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		TestFalse(TEXT("No file written on rejection"), IFileManager::Get().FileExists(*SavePath));
	});

	It("exports a shot track to an FCPXML file", [this]()
	{
		const FRegisteredShotSequence Shot(TEXT("ExportShot0020"));
		UMovieSceneCinematicShotSection* const ShotSection = UE::SequencerScripting::SequencerToolsTests::AddShotSection(Sequence->GetMovieScene(), Shot.Sequence.Get(), FFrameNumber(0), 24);
		TestNotNull(TEXT("Shot section created"), ShotSection);

		const FString FcpxmlPath = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsFcpxmlExportValid-"), TEXT(".xml"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*FcpxmlPath); };

		ExpectSucceeds(TEXT("Export FCPXML"), [this, &FcpxmlPath]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFCPXML(Sequence.Get(), FcpxmlPath); });

		TestTrue(TEXT("FCPXML file written"), IFileManager::Get().FileExists(*FcpxmlPath));
	});

	It("rejects an FBX export whose playback range is unbounded", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		UE::SequencerScripting::SequencerToolsTests::SetOpenPlaybackRange(Sequence->GetMovieScene());
		FSequencerExportFBXParams Params;
		Params.World = World;
		Params.Sequence = Sequence.Get();
		Params.FBXFileName = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsUnbounded-"), TEXT(".fbx"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*Params.FBXFileName); };
		ExpectRejected(TEXT("Unbounded playback range"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); },
			TEXT("The level sequence needs a non-empty, bounded playback range"));
		TestFalse(TEXT("Unbounded export writes no file"), IFileManager::Get().FileExists(*Params.FBXFileName));

		Sequence->GetMovieScene()->SetPlaybackRange(FFrameNumber(10), 0);
		const TRange<FFrameNumber> EmptyRange = Sequence->GetMovieScene()->GetPlaybackRange();
		TestTrue(TEXT("Fixture range is empty"), EmptyRange.IsEmpty());
		ExpectRejected(TEXT("Empty playback range"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); },
			TEXT("The level sequence needs a non-empty, bounded playback range"));
		TestEqual(TEXT("Playback range start unchanged"), Sequence->GetMovieScene()->GetPlaybackRange().GetLowerBoundValue().Value, EmptyRange.GetLowerBoundValue().Value);
		TestEqual(TEXT("Playback range end unchanged"), Sequence->GetMovieScene()->GetPlaybackRange().GetUpperBoundValue().Value, EmptyRange.GetUpperBoundValue().Value);
		TestFalse(TEXT("Empty-range export writes no file"), IFileManager::Get().FileExists(*Params.FBXFileName));
	});

	It("validates the custom export range instead of the playback range", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FMovieSceneBindingProxy Binding(Scene->AddPossessable(TEXT("Actor"), UObject::StaticClass()), Sequence.Get());
		auto Export = [this, World, &Binding]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Sequence.Get(), Anim.Get(), Options.Get(), Binding, false);
		};
		UE::SequencerScripting::SequencerToolsTests::SetOpenPlaybackRange(Scene);
		ExpectRejected(TEXT("Unbounded playback range without a custom range"), Export, TEXT("The level sequence needs a non-empty, bounded playback range"));

		Options->bUseCustomTimeRange = true;
		Options->CustomDisplayRate = FFrameRate(24, 1);
		Options->CustomStartFrame = FFrameNumber(10);
		Options->CustomEndFrame = FFrameNumber(5);
		ExpectRejected(TEXT("Inverted custom range"), Export, TEXT("The custom export range needs a positive display rate"));
		Options->CustomStartFrame = FFrameNumber(0);
		Options->CustomEndFrame = FFrameNumber(24);
		Options->CustomDisplayRate = FFrameRate(0, 1);
		ExpectRejected(TEXT("Zero custom display rate"), Export, TEXT("The custom export range needs a positive display rate"));
		TestEqual(TEXT("Skeleton unchanged"), Anim->GetSkeleton(), ExpectedSkeleton);
	});

	It("exports a valid custom range when the playback range is empty", [this]()
	{
		USkeletalMesh* Mesh = UE::SequencerScripting::SequencerToolsTests::LoadFixtureMesh();
		if (!TestNotNull(TEXT("Engine skeletal mesh fixture loads"), Mesh) || !TestNotNull(TEXT("Fixture mesh has a skeleton"), Mesh->GetSkeleton()))
		{
			return;
		}
		// The export destination starts empty; the export fills it from the bound mesh.
		Anim.Reset(NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		ASkeletalMeshActor* Actor = World->SpawnActor<ASkeletalMeshActor>();
		if (!TestNotNull(TEXT("Skeletal actor spawned"), Actor))
		{
			return;
		}
		ON_SCOPE_EXIT { World->DestroyActor(Actor); };
		Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);
		UMovieScene* Scene = Sequence->GetMovieScene();
		Scene->SetPlaybackRange(FFrameNumber(0), 0);
		const FGuid BindingID = Scene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
		Sequence->BindPossessableObject(BindingID, *Actor, World);
		const FMovieSceneBindingProxy Binding(BindingID, Sequence.Get());

		ExpectRejected(TEXT("Empty playback range without a custom range"), [this, World, &Binding]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Sequence.Get(), Anim.Get(), Options.Get(), Binding, false);
		}, TEXT("The level sequence needs a non-empty, bounded playback range"));

		Options->bUseCustomTimeRange = true;
		Options->CustomDisplayRate = FFrameRate(24, 1);
		Options->CustomStartFrame = FFrameNumber(0);
		Options->CustomEndFrame = FFrameNumber(24);
		ExpectSucceeds(TEXT("Custom range export"), [this, World, &Binding]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Sequence.Get(), Anim.Get(), Options.Get(), Binding, false);
		});
		TestEqual(TEXT("Export assigns binding skeleton"), Anim->GetSkeleton(), Mesh->GetSkeleton());
		// The baker converts the custom range to ticks (start floored, end ceiled), samples one key per display frame of that
		// span, and records one more key at the start.
		const FFrameRate TickResolution = Scene->GetTickResolution();
		const FFrameNumber StartTick = FFrameRate::TransformTime(FFrameTime(Options->CustomStartFrame), Options->CustomDisplayRate, TickResolution).FloorToFrame();
		const FFrameNumber EndTick = FFrameRate::TransformTime(FFrameTime(Options->CustomEndFrame), Options->CustomDisplayRate, TickResolution).CeilToFrame();
		const int32 ExpectedFrames = FFrameRate::TransformTime(FFrameTime(EndTick - StartTick), TickResolution, Scene->GetDisplayRate()).RoundToFrame().Value;
		TestEqual(TEXT("Animation key count matches the custom range"), Anim->GetNumberOfSampledKeys(), ExpectedFrames + 1);
		TestTrue(TEXT("Animation has bone tracks"), Anim->GetDataModel()->GetNumBoneTracks() > 0);
		TestEqual(TEXT("Data model key count matches the sampled keys"), Anim->GetDataModel()->GetNumberOfKeys(), Anim->GetNumberOfSampledKeys());
	});

	It("exports a keyed actor binding to a non-empty FBX file", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
		if (!TestNotNull(TEXT("Actor spawned"), Actor))
		{
			return;
		}
		ON_SCOPE_EXIT { World->DestroyActor(Actor); };
		Actor->SetActorLabel(TEXT("FbxExportActor"));
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameNumber OneSecond = Scene->GetTickResolution().AsFrameNumber(1.0);
		Scene->SetPlaybackRange(FFrameNumber(0), OneSecond.Value);
		const FGuid BindingID = Scene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
		Sequence->BindPossessableObject(BindingID, *Actor, World);
		TestNotNull(TEXT("Keyed transform section"), UE::SequencerScripting::SequencerToolsTests::AddLinearLocationXTrack(Scene, BindingID, OneSecond));

		TStrongObjectPtr<UFbxExportOption> ExportOptions(NewObject<UFbxExportOption>());
		FSequencerExportFBXParams Params;
		Params.World = World;
		Params.Sequence = Sequence.Get();
		Params.Bindings = { FMovieSceneBindingProxy(BindingID, Sequence.Get()) };
		Params.OverrideOptions = ExportOptions.Get();
		Params.FBXFileName = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsExport-"), TEXT(".fbx"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*Params.FBXFileName); };

		ExpectSucceeds(TEXT("FBX export"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); });
		TestTrue(TEXT("FBX file written"), IFileManager::Get().FileExists(*Params.FBXFileName));
		TestTrue(TEXT("FBX file has content"), IFileManager::Get().FileSize(*Params.FBXFileName) > 0);
	});

	It("exports a camera binding whose Color and vector tracks have no property path", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		ACineCameraActor* Actor = World->SpawnActor<ACineCameraActor>();
		if (!TestNotNull(TEXT("Camera spawned"), Actor))
		{
			return;
		}
		ON_SCOPE_EXIT { World->DestroyActor(Actor); };
		Actor->SetActorLabel(TEXT("FbxUnboundPropertyCamera"));
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameNumber OneSecond = Scene->GetTickResolution().AsFrameNumber(1.0);
		Scene->SetPlaybackRange(FFrameNumber(0), OneSecond.Value);
		const FGuid BindingID = Scene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
		Sequence->BindPossessableObject(BindingID, *Actor, World);

		// Tracks with a section but no SetPropertyNameAndPath call.
		UMovieSceneColorTrack* ColorTrack = Scene->AddTrack<UMovieSceneColorTrack>(BindingID);
		UMovieSceneDoubleVectorTrack* VectorTrack = Scene->AddTrack<UMovieSceneDoubleVectorTrack>(BindingID);
		if (!TestNotNull(TEXT("Color track added"), ColorTrack) || !TestNotNull(TEXT("Vector track added"), VectorTrack))
		{
			return;
		}
		VectorTrack->SetNumChannelsUsed(3);
		UMovieSceneSection* ColorSection = ColorTrack->CreateNewSection();
		UMovieSceneSection* VectorSection = VectorTrack->CreateNewSection();
		if (!TestNotNull(TEXT("Color section created"), ColorSection) || !TestNotNull(TEXT("Vector section created"), VectorSection))
		{
			return;
		}
		ColorTrack->AddSection(*ColorSection);
		VectorTrack->AddSection(*VectorSection);

		TStrongObjectPtr<UFbxExportOption> ExportOptions(NewObject<UFbxExportOption>());
		FSequencerExportFBXParams Params;
		Params.World = World;
		Params.Sequence = Sequence.Get();
		Params.Bindings = { FMovieSceneBindingProxy(BindingID, Sequence.Get()) };
		Params.OverrideOptions = ExportOptions.Get();
		Params.FBXFileName = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsUnboundExport-"), TEXT(".fbx"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*Params.FBXFileName); };

		AddExpectedMessage(TEXT("Skipped exporting color track .*: it has no property path"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		AddExpectedMessage(TEXT("Skipped exporting vector track .*: it has no property path"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		ExpectSucceeds(TEXT("FBX export with unbound property tracks"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); });
		TestTrue(TEXT("FBX file written"), IFileManager::Get().FileExists(*Params.FBXFileName));
		TestTrue(TEXT("FBX file has content"), IFileManager::Get().FileSize(*Params.FBXFileName) > 0);
	});

	It("exports a binding's bound and keyed Color and vector tracks", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
		if (!TestNotNull(TEXT("Actor spawned"), Actor))
		{
			return;
		}
		ON_SCOPE_EXIT { World->DestroyActor(Actor); };
		Actor->SetActorLabel(TEXT("FbxBoundPropertyActor"));
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameNumber OneSecond = Scene->GetTickResolution().AsFrameNumber(1.0);
		Scene->SetPlaybackRange(FFrameNumber(0), OneSecond.Value);
		const FGuid BindingID = Scene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
		Sequence->BindPossessableObject(BindingID, *Actor, World);

		UMovieSceneColorTrack* ColorTrack = Scene->AddTrack<UMovieSceneColorTrack>(BindingID);
		UMovieSceneDoubleVectorTrack* VectorTrack = Scene->AddTrack<UMovieSceneDoubleVectorTrack>(BindingID);
		if (!TestNotNull(TEXT("Color track added"), ColorTrack) || !TestNotNull(TEXT("Vector track added"), VectorTrack))
		{
			return;
		}
		ColorTrack->SetPropertyNameAndPath(TEXT("FbxTestColor"), TEXT("FbxTestColor"));
		VectorTrack->SetPropertyNameAndPath(TEXT("FbxTestVector"), TEXT("FbxTestVector"));
		VectorTrack->SetNumChannelsUsed(3);
		UMovieSceneColorSection* ColorSection = Cast<UMovieSceneColorSection>(ColorTrack->CreateNewSection());
		UMovieSceneDoubleVectorSection* VectorSection = Cast<UMovieSceneDoubleVectorSection>(VectorTrack->CreateNewSection());
		if (!TestNotNull(TEXT("Color section created"), ColorSection) || !TestNotNull(TEXT("Vector section created"), VectorSection))
		{
			return;
		}
		ColorTrack->AddSection(*ColorSection);
		VectorTrack->AddSection(*VectorSection);
		ColorSection->GetRedChannel().AddLinearKey(FFrameNumber(0), 0.f);
		ColorSection->GetRedChannel().AddLinearKey(OneSecond, 1.f);
		const TArrayView<FMovieSceneDoubleChannel*> VectorChannels = VectorSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		if (!TestEqual(TEXT("Vector section has three channels"), VectorChannels.Num(), 3))
		{
			return;
		}
		VectorChannels[0]->AddLinearKey(FFrameNumber(0), 0.0);
		VectorChannels[0]->AddLinearKey(OneSecond, 10.0);

		TStrongObjectPtr<UFbxExportOption> ExportOptions(NewObject<UFbxExportOption>());
		FSequencerExportFBXParams Params;
		Params.World = World;
		Params.Sequence = Sequence.Get();
		Params.Bindings = { FMovieSceneBindingProxy(BindingID, Sequence.Get()) };
		Params.OverrideOptions = ExportOptions.Get();
		Params.FBXFileName = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsBoundPropertyExport-"), TEXT(".fbx"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*Params.FBXFileName); };

		ExpectSucceeds(TEXT("FBX export with bound property tracks"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); });
		TestTrue(TEXT("FBX file has content"), IFileManager::Get().FileSize(*Params.FBXFileName) > 0);
	});

	It("imports an exported FBX onto a matching binding as keyed transforms", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		AStaticMeshActor* Actor = World->SpawnActor<AStaticMeshActor>();
		if (!TestNotNull(TEXT("Actor spawned"), Actor))
		{
			return;
		}
		ON_SCOPE_EXIT { World->DestroyActor(Actor); };
		Actor->SetActorLabel(TEXT("FbxRoundTripActor"));
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameNumber OneSecond = Scene->GetTickResolution().AsFrameNumber(1.0);
		Scene->SetPlaybackRange(FFrameNumber(0), OneSecond.Value);
		const FGuid BindingID = Scene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
		Sequence->BindPossessableObject(BindingID, *Actor, World);
		TestNotNull(TEXT("Keyed transform section"), UE::SequencerScripting::SequencerToolsTests::AddLinearLocationXTrack(Scene, BindingID, OneSecond));

		TStrongObjectPtr<UFbxExportOption> ExportOptions(NewObject<UFbxExportOption>());
		FSequencerExportFBXParams Params;
		Params.World = World;
		Params.Sequence = Sequence.Get();
		Params.Bindings = { FMovieSceneBindingProxy(BindingID, Sequence.Get()) };
		Params.OverrideOptions = ExportOptions.Get();
		Params.FBXFileName = FPaths::CreateTempFilename(*FPaths::ProjectIntermediateDir(), TEXT("SequencerToolsRoundTrip-"), TEXT(".fbx"));
		ON_SCOPE_EXIT { IFileManager::Get().Delete(*Params.FBXFileName); };
		ExpectSucceeds(TEXT("FBX export"), [&Params]() { return USequencerToolsFunctionLibrary::ExportLevelSequenceFBX(Params); });
		if (!TestTrue(TEXT("FBX file has content"), IFileManager::Get().FileSize(*Params.FBXFileName) > 0))
		{
			return;
		}

		TStrongObjectPtr<ULevelSequence> ImportSequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		ImportSequence->Initialize();
		UMovieScene* ImportScene = ImportSequence->GetMovieScene();
		ImportScene->SetPlaybackRange(FFrameNumber(0), OneSecond.Value);
		const FGuid ImportBindingID = ImportScene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
		TestNull(TEXT("Fresh binding starts without a transform track"), ImportScene->FindTrack(UMovieScene3DTransformTrack::StaticClass(), ImportBindingID, NAME_None));

		TStrongObjectPtr<UMovieSceneUserImportFBXSettings> ImportSettings(NewObject<UMovieSceneUserImportFBXSettings>());
		// The exporter names the animated node after the actor only when the bound actor resolves in its fresh player; otherwise it names it after the track. Without name-only matching the importer pairs the one animated node with the one binding either way.
		ImportSettings->bMatchByNameOnly = false;
		ImportSettings->bCreateCameras = false;
		ImportSettings->bReplaceTransformTrack = true;
		ImportSettings->bReduceKeys = false;
		ImportSettings->bForceFrontXAxis = false;
		ImportSettings->ImportUniformScale = 1.f;
		const TArray<FMovieSceneBindingProxy> ImportBindings = { FMovieSceneBindingProxy(ImportBindingID, ImportSequence.Get()) };
		ULevelSequence* const LevelSequence = ImportSequence.Get();
		UMovieSceneUserImportFBXSettings* const Settings = ImportSettings.Get();
		ExpectSucceeds(TEXT("FBX import"), [&]()
		{
			return USequencerToolsFunctionLibrary::ImportLevelSequenceFBX(World, LevelSequence, ImportBindings, Settings, Params.FBXFileName);
		});

		UMovieSceneTrack* ImportedTrack = ImportScene->FindTrack(UMovieScene3DTransformTrack::StaticClass(), ImportBindingID, NAME_None);
		if (!TestNotNull(TEXT("Import created a transform track"), ImportedTrack))
		{
			return;
		}
		const TArray<UMovieSceneSection*>& Sections = ImportedTrack->GetAllSections();
		UMovieScene3DTransformSection* ImportedSection = Sections.Num() > 0 ? Cast<UMovieScene3DTransformSection>(Sections[0]) : nullptr;
		FMovieSceneDoubleChannel* LocationX = ImportedSection ? ImportedSection->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(0) : nullptr;
		if (!LocationX)
		{
			AddError(TEXT("Expected an imported Location.X channel"));
			return;
		}
		if (!TestTrue(TEXT("Imported Location.X has keys"), LocationX->GetNumKeys() >= 2))
		{
			return;
		}
		const TArrayView<const FFrameNumber> Times = LocationX->GetData().GetTimes();
		const TArrayView<const FMovieSceneDoubleValue> Values = LocationX->GetData().GetValues();
		TestEqual(TEXT("First imported key at the first frame"), Times[0].Value, 0);
		TestEqual(TEXT("Last imported key one second later"), Times.Last().Value, OneSecond.Value);
		TestEqual(TEXT("First imported key value"), Values[0].Value, 0.0, 1.0);
		TestEqual(TEXT("Last imported key value"), Values.Last().Value, 100.0, 1.0);
	});

	It("exports a custom range inside a normal playback range", [this]()
	{
		USkeletalMesh* Mesh = UE::SequencerScripting::SequencerToolsTests::LoadFixtureMesh();
		if (!TestNotNull(TEXT("Engine skeletal mesh fixture loads"), Mesh) || !TestNotNull(TEXT("Fixture mesh has a skeleton"), Mesh->GetSkeleton()))
		{
			return;
		}
		Anim.Reset(NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		ASkeletalMeshActor* Actor = World->SpawnActor<ASkeletalMeshActor>();
		if (!TestNotNull(TEXT("Skeletal actor spawned"), Actor))
		{
			return;
		}
		ON_SCOPE_EXIT { World->DestroyActor(Actor); };
		Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameNumber OneSecond = Scene->GetTickResolution().AsFrameNumber(1.0);
		Scene->SetPlaybackRange(FFrameNumber(0), OneSecond.Value);
		const FGuid BindingID = Scene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
		Sequence->BindPossessableObject(BindingID, *Actor, World);
		const FMovieSceneBindingProxy Binding(BindingID, Sequence.Get());

		Options->bUseCustomTimeRange = true;
		Options->CustomDisplayRate = FFrameRate(24, 1);
		Options->CustomStartFrame = FFrameNumber(6);
		Options->CustomEndFrame = FFrameNumber(18);
		ExpectSucceeds(TEXT("Custom range export"), [this, World, &Binding]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Sequence.Get(), Anim.Get(), Options.Get(), Binding, false);
		});
		TestEqual(TEXT("Export assigns binding skeleton"), Anim->GetSkeleton(), Mesh->GetSkeleton());
		// The baker samples one key per scene display frame of the custom span and records one more key at the start.
		const FFrameRate TickResolution = Scene->GetTickResolution();
		const FFrameNumber StartTick = FFrameRate::TransformTime(FFrameTime(Options->CustomStartFrame), Options->CustomDisplayRate, TickResolution).FloorToFrame();
		const FFrameNumber EndTick = FFrameRate::TransformTime(FFrameTime(Options->CustomEndFrame), Options->CustomDisplayRate, TickResolution).CeilToFrame();
		const int32 CustomFrames = FFrameRate::TransformTime(FFrameTime(EndTick - StartTick), TickResolution, Scene->GetDisplayRate()).RoundToFrame().Value;
		const int32 PlaybackFrames = FFrameRate::TransformTime(FFrameTime(OneSecond), TickResolution, Scene->GetDisplayRate()).RoundToFrame().Value;
		TestTrue(TEXT("Custom range is shorter than the playback range"), CustomFrames < PlaybackFrames);
		TestEqual(TEXT("Animation key count matches the custom range, not the playback range"), Anim->GetNumberOfSampledKeys(), CustomFrames + 1);
		TestTrue(TEXT("Animation has bone tracks"), Anim->GetDataModel()->GetNumBoneTracks() > 0);
	});

	It("returns null for valid assets without links and reports invalid inputs", [this]()
	{
		const UObject* AnimLink = nullptr;
		const UObject* SequenceLink = nullptr;
		const TArray<FString> Errors = UE::SequencerScripting::Tests::CaptureScriptErrors([this, &AnimLink, &SequenceLink]()
		{
			AnimLink = USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Anim.Get());
			SequenceLink = USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(Sequence.Get());
		});
		TestNull(TEXT("Unlinked animation"), AnimLink);
		TestNull(TEXT("Unlinked sequence"), SequenceLink);
		TestEqual(TEXT("Valid unlinked reads raise no error"), FString::Join(Errors, TEXT(" | ")), FString());
		ExpectNullRejected(TEXT("Null animation"), []() -> const UObject* { return USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(nullptr); },
			TEXT("A valid Sequencer asset is required"));
		ExpectNullRejected(TEXT("Null sequence"), []() -> const UObject* { return USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(nullptr); },
			TEXT("A valid Sequencer asset is required"));
	});

	It("exports with default options into an animation with no initial skeleton and creates reciprocal links", [this]()
	{
		USkeletalMesh* Mesh = UE::SequencerScripting::SequencerToolsTests::LoadFixtureMesh();
		if (!TestNotNull(TEXT("Engine skeletal mesh fixture loads"), Mesh) || !TestNotNull(TEXT("Fixture mesh has a skeleton"), Mesh->GetSkeleton()))
		{
			return;
		}
		// The export destination starts empty; the export fills it from the bound mesh.
		Anim.Reset(NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		ASkeletalMeshActor* Actor = World->SpawnActor<ASkeletalMeshActor>();
		if (!TestNotNull(TEXT("Skeletal actor spawned"), Actor))
		{
			return;
		}
		ON_SCOPE_EXIT { World->DestroyActor(Actor); };
		Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);
		UMovieScene* Scene = Sequence->GetMovieScene();
		Scene->SetPlaybackRange(FFrameNumber(0), Scene->GetTickResolution().AsFrameNumber(1.0).Value);
		const FGuid BindingID = Scene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
		if (!TestTrue(TEXT("Actor bound to sequence"), BindingID.IsValid()))
		{
			return;
		}
		Sequence->BindPossessableObject(BindingID, *Actor, World);
		TestNull(TEXT("Fresh destination has no skeleton"), Anim->GetSkeleton());

		// The actor plays an authored animation, so the export has real bone motion to reproduce.
		Scene->SetDisplayRate(FFrameRate(30, 1));
		const FName RootBone = Mesh->GetRefSkeleton().GetBoneName(0);
		const TStrongObjectPtr<UAnimSequence> SourceAnimation(UE::SequencerScripting::SequencerToolsTests::MakeMotionAnimation(GetTransientPackage(), NAME_None, RF_Transient, Mesh->GetSkeleton(), RootBone));
		UMovieSceneSkeletalAnimationTrack* AnimationTrack = Cast<UMovieSceneSkeletalAnimationTrack>(Scene->AddTrack(UMovieSceneSkeletalAnimationTrack::StaticClass(), BindingID));
		UMovieSceneSkeletalAnimationSection* AnimationSection = AnimationTrack ? Cast<UMovieSceneSkeletalAnimationSection>(AnimationTrack->CreateNewSection()) : nullptr;
		if (!TestNotNull(TEXT("Animation section"), AnimationSection))
		{
			return;
		}
		AnimationTrack->AddSection(*AnimationSection);
		AnimationSection->Params.Animation = SourceAnimation.Get();
		// The bake samples the playback range's end frame (tick 24000 here, exactly the clip's length), so the section must be
		// active on that tick. It may not be longer than the clip plus one tick: a longer section loops the clip, which would
		// wrap that last sample back to the first pose.
		AnimationSection->SetRange(TRange<FFrameNumber>(FFrameNumber(0), Scene->GetTickResolution().AsFrameNumber(1.0) + FFrameNumber(1)));

		const FMovieSceneBindingProxy Binding(BindingID, Sequence.Get());
		ExpectSucceeds(TEXT("Export with null options"), [this, World, &Binding]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Sequence.Get(), Anim.Get(), nullptr, Binding, true);
		});
		TestEqual(TEXT("Export assigns binding skeleton"), Anim->GetSkeleton(), Mesh->GetSkeleton());
		// The playback range spans one second of ticks; the baker samples one key per display frame of it, plus the start key.
		const int32 ExpectedFrames = FFrameRate::TransformTime(FFrameTime(UE::MovieScene::DiscreteSize(Scene->GetPlaybackRange())), Scene->GetTickResolution(), Scene->GetDisplayRate()).RoundToFrame().Value;
		TestEqual(TEXT("Animation key count matches the playback range"), Anim->GetNumberOfSampledKeys(), ExpectedFrames + 1);
		TestTrue(TEXT("Animation has bone tracks"), Anim->GetDataModel()->GetNumBoneTracks() > 0);
		TestEqual(TEXT("Data model key count matches the sampled keys"), Anim->GetDataModel()->GetNumberOfKeys(), Anim->GetNumberOfSampledKeys());
		TArray<FName> ExportedBones;
		Anim->GetDataModel()->GetBoneTrackNames(ExportedBones);
		if (TestTrue(TEXT("Exported animation has the animated root bone track"), ExportedBones.Contains(RootBone)))
		{
			for (const int32 Frame : { 0, UE::SequencerScripting::SequencerToolsTests::SourceAnimationFrames / 2, UE::SequencerScripting::SequencerToolsTests::SourceAnimationFrames })
			{
				const FTransform Expected = SourceAnimation->GetDataModel()->EvaluateBoneTrackTransform(RootBone, FFrameTime(Frame), EAnimInterpolationType::Linear);
				const FTransform Exported = Anim->GetDataModel()->EvaluateBoneTrackTransform(RootBone, FFrameTime(Frame), EAnimInterpolationType::Linear);
				TestEqual(*FString::Printf(TEXT("Exported root X matches the source at frame %d"), Frame), Exported.GetTranslation().X, Expected.GetTranslation().X, 0.5);
				TestTrue(*FString::Printf(TEXT("Exported root rotation matches the source at frame %d"), Frame), Exported.GetRotation().Equals(Expected.GetRotation(), 0.01));
			}
		}
		UAnimSequenceLevelSequenceLink* AnimLink = USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Anim.Get());
		ULevelSequenceAnimSequenceLink* SequenceLink = USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(Sequence.Get());
		if (TestNotNull(TEXT("Animation points to level sequence"), AnimLink))
		{
			TestEqual(TEXT("Animation link resolves the sequence"), AnimLink->ResolveLevelSequence(), Sequence.Get());
			TestEqual(TEXT("Animation link records the binding"), AnimLink->SkelTrackGuid, BindingID);
		}
		if (TestNotNull(TEXT("Level sequence points to animation"), SequenceLink) && TestEqual(TEXT("One link item"), SequenceLink->AnimSequenceLinks.Num(), 1))
		{
			TestEqual(TEXT("Link item resolves the animation"), SequenceLink->AnimSequenceLinks[0].ResolveAnimSequence(), Anim.Get());
			TestEqual(TEXT("Link item records the binding"), SequenceLink->AnimSequenceLinks[0].SkelTrackGuid, BindingID);
		}
	});

	It("exports keyed actor motion onto the root bone in world space", [this]()
	{
		USkeletalMesh* Mesh = UE::SequencerScripting::SequencerToolsTests::LoadFixtureMesh();
		if (!TestNotNull(TEXT("Engine skeletal mesh fixture loads"), Mesh) || !TestNotNull(TEXT("Fixture mesh has a skeleton"), Mesh->GetSkeleton()))
		{
			return;
		}
		// The export destination starts empty; the export fills it from the bound mesh.
		Anim.Reset(NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		ASkeletalMeshActor* Actor = World->SpawnActor<ASkeletalMeshActor>();
		if (!TestNotNull(TEXT("Skeletal actor spawned"), Actor))
		{
			return;
		}
		ON_SCOPE_EXIT { World->DestroyActor(Actor); };
		Actor->GetSkeletalMeshComponent()->SetSkeletalMeshAsset(Mesh);
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FFrameNumber OneSecond = Scene->GetTickResolution().AsFrameNumber(1.0);
		Scene->SetPlaybackRange(FFrameNumber(0), OneSecond.Value);
		const FGuid BindingID = Scene->AddPossessable(Actor->GetActorLabel(), Actor->GetClass());
		Sequence->BindPossessableObject(BindingID, *Actor, World);

		// Real motion: the actor travels 100 units along X over the playback range.
		UMovieScene3DTransformTrack* TransformTrack = Cast<UMovieScene3DTransformTrack>(Scene->AddTrack(UMovieScene3DTransformTrack::StaticClass(), BindingID));
		UMovieScene3DTransformSection* TransformSection = TransformTrack ? Cast<UMovieScene3DTransformSection>(TransformTrack->CreateNewSection()) : nullptr;
		if (!TestNotNull(TEXT("Transform section"), TransformSection))
		{
			return;
		}
		TransformTrack->AddSection(*TransformSection);
		TransformSection->SetRange(TRange<FFrameNumber>::All());
		FMovieSceneDoubleChannel* LocationX = TransformSection->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(0);
		if (!TestNotNull(TEXT("Location.X channel"), LocationX))
		{
			return;
		}
		FMovieSceneDoubleValue Start(0.0);
		Start.InterpMode = RCIM_Linear;
		FMovieSceneDoubleValue End(100.0);
		End.InterpMode = RCIM_Linear;
		LocationX->GetData().AddKey(FFrameNumber(0), Start);
		LocationX->GetData().AddKey(OneSecond, End);

		Options->bRecordInWorldSpace = true;
		const FMovieSceneBindingProxy Binding(BindingID, Sequence.Get());
		ExpectSucceeds(TEXT("World-space export"), [this, World, &Binding]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Sequence.Get(), Anim.Get(), Options.Get(), Binding, false);
		});

		const int32 ExpectedFrames = FFrameRate::TransformTime(FFrameTime(OneSecond), Scene->GetTickResolution(), Scene->GetDisplayRate()).RoundToFrame().Value;
		TestEqual(TEXT("Animation key count"), Anim->GetNumberOfSampledKeys(), ExpectedFrames + 1);
		TArray<FName> BoneTracks;
		Anim->GetDataModel()->GetBoneTrackNames(BoneTracks);
		if (!TestTrue(TEXT("Animation has bone tracks"), BoneTracks.Num() > 0))
		{
			return;
		}
		const FTransform FirstPose = Anim->GetDataModel()->EvaluateBoneTrackTransform(BoneTracks[0], FFrameTime(0), EAnimInterpolationType::Linear);
		for (const int32 Frame : { ExpectedFrames / 2, ExpectedFrames })
		{
			const FTransform Pose = Anim->GetDataModel()->EvaluateBoneTrackTransform(BoneTracks[0], FFrameTime(Frame), EAnimInterpolationType::Linear);
			TestEqual(*FString::Printf(TEXT("Root bone travelled with the sequence at frame %d"), Frame),
				Pose.GetTranslation().X - FirstPose.GetTranslation().X, 100.0 * Frame / ExpectedFrames, 1.0);
		}
	});

	It("raises a specific error when a null-options export has no skeletal mesh to sample", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		UMovieScene* Scene = Sequence->GetMovieScene();
		Scene->SetPlaybackRange(FFrameNumber(0), 30);
		const FMovieSceneBindingProxy Binding(Scene->AddPossessable(TEXT("Actor"), UObject::StaticClass()), Sequence.Get());
		ExpectRejected(TEXT("Export without a skeletal mesh"), [this, World, &Binding]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Sequence.Get(), Anim.Get(), nullptr, Binding, true);
		}, TEXT("The binding has no skeletal mesh component with a skeleton to export from"));
		TestNull(TEXT("No animation link"), USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Anim.Get()));
		TestNull(TEXT("No sequence link"), USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(Sequence.Get()));
		TestEqual(TEXT("Skeleton unchanged"), Anim->GetSkeleton(), ExpectedSkeleton);
	});

	It("rejects invalid export inputs before changing either asset", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		Scene->SetPlaybackRange(FFrameNumber(0), 30);
		const FMovieSceneBindingProxy Binding(Scene->AddPossessable(TEXT("Actor"), UObject::StaticClass()), Sequence.Get());
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		ExpectRejected(TEXT("Null world"), [this, &Binding]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(nullptr, Sequence.Get(), Anim.Get(), Options.Get(), Binding, true);
		}, TEXT("A valid world, level sequence, and animation sequence are required"));
		ExpectRejected(TEXT("Missing binding"), [this, World]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Sequence.Get(), Anim.Get(), Options.Get(), FMovieSceneBindingProxy(), true);
		}, TEXT("The binding does not belong to the level sequence"));
		Scene->SetPlaybackRange(FFrameNumber(0), 0);
		ExpectRejected(TEXT("Empty playback range"), [this, World, &Binding]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Sequence.Get(), Anim.Get(), Options.Get(), Binding, true);
		}, TEXT("The level sequence needs a non-empty, bounded playback range"));
		TestNull(TEXT("No animation link"), USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Anim.Get()));
		TestNull(TEXT("No sequence link"), USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(Sequence.Get()));
		TestEqual(TEXT("Skeleton unchanged"), Anim->GetSkeleton(), ExpectedSkeleton);
	});

	It("validates the inputs of the delegate-waiting export", [this]()
	{
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		const FMovieSceneBindingProxy Binding(Sequence->GetMovieScene()->AddPossessable(TEXT("Actor"), UObject::StaticClass()), Sequence.Get());
		const FCheckCanCompleteDelegate NoDelegate;
		ExpectRejected(TEXT("Null options"), [this, World, &Binding, &NoDelegate]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequenceWaitForDelegate(World, Sequence.Get(), Anim.Get(), nullptr, Binding, false, NoDelegate);
		}, TEXT("export options are required"));
		ExpectRejected(TEXT("Null world"), [this, &Binding, &NoDelegate]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequenceWaitForDelegate(nullptr, Sequence.Get(), Anim.Get(), Options.Get(), Binding, false, NoDelegate);
		}, TEXT("A valid world, level sequence, animation sequence, and export options are required"));
		ExpectRejected(TEXT("Binding without a sequence"), [this, World, &NoDelegate]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequenceWaitForDelegate(World, Sequence.Get(), Anim.Get(), Options.Get(), FMovieSceneBindingProxy(), false, NoDelegate);
		}, TEXT("The binding does not belong to the level sequence"));
		TestEqual(TEXT("Skeleton unchanged"), Anim->GetSkeleton(), ExpectedSkeleton);
	});

	It("links an animation once and reports invalid standalone link inputs", [this]()
	{
		UMovieScene* Scene = Sequence->GetMovieScene();
		const FGuid BindingID = Scene->AddPossessable(TEXT("Actor"), UObject::StaticClass());
		const FMovieSceneBindingProxy Binding(BindingID, Sequence.Get());
		ExpectSucceeds(TEXT("Standalone link"), [this, &Binding]()
		{
			return USequencerToolsFunctionLibrary::LinkAnimSequence(Sequence.Get(), Anim.Get(), Options.Get(), Binding);
		});
		UAnimSequenceLevelSequenceLink* AnimLink = USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Anim.Get());
		ULevelSequenceAnimSequenceLink* SequenceLink = USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(Sequence.Get());
		TestNotNull(TEXT("Animation points to sequence"), AnimLink);
		TestNotNull(TEXT("Sequence points to animation"), SequenceLink);
		if (AnimLink && SequenceLink)
		{
			TestEqual(TEXT("Animation resolves sequence"), AnimLink->ResolveLevelSequence(), Sequence.Get());
			TestEqual(TEXT("Animation link records the binding"), AnimLink->SkelTrackGuid, BindingID);
			TestEqual(TEXT("One sequence link"), SequenceLink->AnimSequenceLinks.Num(), 1);
			if (SequenceLink->AnimSequenceLinks.Num() == 1)
			{
				TestEqual(TEXT("Sequence resolves animation"), SequenceLink->AnimSequenceLinks[0].ResolveAnimSequence(), Anim.Get());
				TestEqual(TEXT("Sequence link records the binding"), SequenceLink->AnimSequenceLinks[0].SkelTrackGuid, BindingID);
			}
			ExpectSucceeds(TEXT("Link update with null options"), [this, &Binding]()
			{
				return USequencerToolsFunctionLibrary::LinkAnimSequence(Sequence.Get(), Anim.Get(), nullptr, Binding);
			});
			TestEqual(TEXT("Repeated link does not duplicate entries"), SequenceLink->AnimSequenceLinks.Num(), 1);
		}

		ExpectRejected(TEXT("Null sequence"), [this, &Binding]()
		{
			return USequencerToolsFunctionLibrary::LinkAnimSequence(nullptr, Anim.Get(), Options.Get(), Binding);
		}, TEXT("A valid level sequence and animation sequence are required"));
		ExpectRejected(TEXT("Missing binding"), [this]()
		{
			return USequencerToolsFunctionLibrary::LinkAnimSequence(Sequence.Get(), Anim.Get(), Options.Get(), FMovieSceneBindingProxy());
		}, TEXT("The binding does not belong to the level sequence"));
		TStrongObjectPtr<ULevelSequence> OtherSequence(NewObject<ULevelSequence>(GetTransientPackage()));
		OtherSequence->Initialize();
		const FMovieSceneBindingProxy ForeignBinding(BindingID, OtherSequence.Get());
		ExpectRejected(TEXT("Binding owned by another sequence"), [this, &ForeignBinding]()
		{
			return USequencerToolsFunctionLibrary::LinkAnimSequence(Sequence.Get(), Anim.Get(), Options.Get(), ForeignBinding);
		}, TEXT("The binding does not belong to the level sequence"));
		if (SequenceLink)
		{
			TestEqual(TEXT("Rejected links retain one entry"), SequenceLink->AnimSequenceLinks.Num(), 1);
		}
	});

	It("withholds a link whose other end is a hidden asset", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		const FMovieSceneBindingProxy RestrictedBinding(Restricted.Sequence->GetMovieScene()->AddPossessable(TEXT("Actor"), UObject::StaticClass()), Restricted.Sequence.Get());
		const FMovieSceneBindingProxy Binding(Sequence->GetMovieScene()->AddPossessable(TEXT("Actor"), UObject::StaticClass()), Sequence.Get());
		// The visibility check reads registry entries, so the in-memory assets are registered.
		FAssetRegistryModule::AssetCreated(Restricted.Sequence.Get());
		FAssetRegistryModule::AssetCreated(Restricted.Anim.Get());
		ExpectSucceeds(TEXT("Link the visible animation to the restricted sequence"), [this, &Restricted, &RestrictedBinding]()
		{
			return USequencerToolsFunctionLibrary::LinkAnimSequence(Restricted.Sequence.Get(), Anim.Get(), Options.Get(), RestrictedBinding);
		});
		ExpectSucceeds(TEXT("Link the visible sequence to the restricted animation"), [this, &Restricted, &Binding]()
		{
			return USequencerToolsFunctionLibrary::LinkAnimSequence(Sequence.Get(), Restricted.Anim.Get(), Options.Get(), Binding);
		});
		TestNotNull(TEXT("The animation's link is readable while the sequence is visible"), USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Anim.Get()));
		TestNotNull(TEXT("The sequence's link is readable while the animation is visible"), USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(Sequence.Get()));

		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectNullRejected(TEXT("Link to a hidden level sequence"), [this]() -> const UObject*
		{
			return USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Anim.Get());
		}, TEXT("The link refers to an asset that is not visible in this editor"));
		ExpectNullRejected(TEXT("Link to a hidden animation"), [this]() -> const UObject*
		{
			return USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(Sequence.Get());
		}, TEXT("The link refers to an asset that is not visible in this editor"));
		FAssetRegistryModule::AssetDeleted(Restricted.Anim.Get());
		FAssetRegistryModule::AssetDeleted(Restricted.Sequence.Get());
	});

	It("rejects hidden and read-only standalone link assets before mutation", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		const FGuid BindingID = Restricted.Sequence->GetMovieScene()->AddPossessable(TEXT("Actor"), UObject::StaticClass());
		const FMovieSceneBindingProxy Binding(BindingID, Restricted.Sequence.Get());
		Restricted.SequencePackage->SetDirtyFlag(false);
		auto Link = [this, &Restricted, &Binding]()
		{
			return USequencerToolsFunctionLibrary::LinkAnimSequence(Restricted.Sequence.Get(), Restricted.Anim.Get(), Options.Get(), Binding);
		};
		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectRejected(TEXT("Hidden asset link"), Link, TEXT("The owning asset is not visible in this editor"));
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(
			Restricted.Owner, Restricted.FolderPath + TEXT("/Sequence"));
		ExpectRejected(TEXT("Read-only sequence link"), Link, TEXT("The owning asset is read-only in this editor"));
		IAssetTools::Get().GetWritableFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(
			Restricted.Owner, Restricted.FolderPath + TEXT("/Animation"));
		ExpectRejected(TEXT("Read-only animation link"), Link, TEXT("The owning asset is read-only in this editor"));
		TestFalse(TEXT("Sequence package remains clean"), Restricted.SequencePackage->IsDirty());
		TestFalse(TEXT("Animation package remains clean"), Restricted.AnimPackage->IsDirty());
		TestNull(TEXT("No animation link"), USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Restricted.Anim.Get()));
		TestNull(TEXT("No sequence link"), USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(Restricted.Sequence.Get()));
	});

	It("rejects hidden reads and read-only destination writes", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		auto Export = [this, &Restricted, World]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Restricted.Sequence.Get(), Restricted.Anim.Get(), Options.Get(), FMovieSceneBindingProxy(), false);
		};
		IAssetTools::Get().GetFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath);
		ExpectNullRejected(TEXT("Hidden animation read"), [&Restricted]() -> const UObject*
		{
			return USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Restricted.Anim.Get());
		}, TEXT("The owning asset is not visible in this editor"));
		ExpectNullRejected(TEXT("Hidden sequence read"), [&Restricted]() -> const UObject*
		{
			return USequencerToolsFunctionLibrary::GetAnimSequenceLinkFromLevelSequence(Restricted.Sequence.Get());
		}, TEXT("The owning asset is not visible in this editor"));
		ExpectRejected(TEXT("Hidden source export"), Export, TEXT("The owning asset is not visible in this editor"));
		IAssetTools::Get().GetFolderPermissionList()->UnregisterOwner(Restricted.Owner);
		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(Restricted.Owner, Restricted.FolderPath + TEXT("/Animation"));
		const UObject* ReadOnlyRead = nullptr;
		const TArray<FString> ReadErrors = UE::SequencerScripting::Tests::CaptureScriptErrors([&Restricted, &ReadOnlyRead]()
		{
			ReadOnlyRead = USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Restricted.Anim.Get());
		});
		TestNull(TEXT("Read-only animation has no link"), ReadOnlyRead);
		TestEqual(TEXT("Read-only animation is readable without error"), FString::Join(ReadErrors, TEXT(" | ")), FString());
		ExpectRejected(TEXT("Read-only destination export"), Export, TEXT("The owning asset is read-only in this editor"));
		TestFalse(TEXT("Sequence package remains clean"), Restricted.SequencePackage->IsDirty());
		TestFalse(TEXT("Animation package remains clean"), Restricted.AnimPackage->IsDirty());
	});

	It("rejects replacing a link to a read-only animation before export or standalone linking", [this]()
	{
		FSequencerToolsAssetFixture Restricted;
		UMovieScene* Scene = Restricted.Sequence->GetMovieScene();
		Scene->SetPlaybackRange(FFrameNumber(0), 30);
		const FMovieSceneBindingProxy Binding(Scene->AddPossessable(TEXT("Actor"), UObject::StaticClass()), Restricted.Sequence.Get());
		IInterface_AssetUserData* SequenceUserData = Cast<IInterface_AssetUserData>(Restricted.Sequence.Get());
		IInterface_AssetUserData* OtherUserData = Cast<IInterface_AssetUserData>(Restricted.OtherAnim.Get());
		TestNotNull(TEXT("Sequence supports asset user data"), SequenceUserData);
		TestNotNull(TEXT("Animation supports asset user data"), OtherUserData);
		if (!SequenceUserData || !OtherUserData)
		{
			return;
		}
		UAnimSequenceLevelSequenceLink* OtherLink = NewObject<UAnimSequenceLevelSequenceLink>(Restricted.OtherAnim.Get());
		OtherLink->SetLevelSequence(Restricted.Sequence.Get());
		OtherLink->SkelTrackGuid = Binding.BindingID;
		OtherUserData->AddAssetUserData(OtherLink);
		ULevelSequenceAnimSequenceLink* SequenceLink = NewObject<ULevelSequenceAnimSequenceLink>(Restricted.Sequence.Get());
		FLevelSequenceAnimSequenceLinkItem LinkItem;
		LinkItem.SkelTrackGuid = Binding.BindingID;
		LinkItem.SetAnimSequence(Restricted.OtherAnim.Get());
		SequenceLink->AnimSequenceLinks.Add(LinkItem);
		SequenceUserData->AddAssetUserData(SequenceLink);
		Restricted.SequencePackage->SetDirtyFlag(false);
		Restricted.AnimPackage->SetDirtyFlag(false);
		Restricted.OtherAnimPackage->SetDirtyFlag(false);
		IAssetTools::Get().GetWritableFolderPermissionList()->AddDenyListItem(
			Restricted.Owner, Restricted.FolderPath + TEXT("/OtherAnimation"));
		UWorld* World = GEditor->GetEditorWorldContext().World();
		const FEditorWorldDirtyGuard DirtyGuard(World);
		ExpectRejected(TEXT("Replacement export"), [this, &Restricted, &Binding, World]()
		{
			return USequencerToolsFunctionLibrary::ExportAnimSequence(World, Restricted.Sequence.Get(), Restricted.Anim.Get(), Options.Get(), Binding, true);
		}, TEXT("The owning asset is read-only in this editor"));
		ExpectRejected(TEXT("Standalone replacement link"), [this, &Restricted, &Binding]()
		{
			return USequencerToolsFunctionLibrary::LinkAnimSequence(Restricted.Sequence.Get(), Restricted.Anim.Get(), Options.Get(), Binding);
		}, TEXT("The owning asset is read-only in this editor"));
		TestEqual(TEXT("Existing link count retained"), SequenceLink->AnimSequenceLinks.Num(), 1);
		if (SequenceLink->AnimSequenceLinks.Num() == 1)
		{
			TestEqual(TEXT("Existing link retained"), SequenceLink->AnimSequenceLinks[0].ResolveAnimSequence(), Restricted.OtherAnim.Get());
		}
		TestNotNull(TEXT("Reciprocal link retained"), OtherUserData->GetAssetUserData<UAnimSequenceLevelSequenceLink>());
		TestNull(TEXT("Destination remains unlinked"), USequencerToolsFunctionLibrary::GetLevelSequenceLinkFromAnimSequence(Restricted.Anim.Get()));
		TestFalse(TEXT("Sequence package remains clean"), Restricted.SequencePackage->IsDirty());
		TestFalse(TEXT("Destination package remains clean"), Restricted.AnimPackage->IsDirty());
		TestFalse(TEXT("Other animation package remains clean"), Restricted.OtherAnimPackage->IsDirty());
	});
}

#endif
