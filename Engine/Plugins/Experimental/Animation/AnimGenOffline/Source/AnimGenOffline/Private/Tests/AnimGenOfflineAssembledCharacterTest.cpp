// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Tests/AnimGenOfflineTestFixtures.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/AnimGenOfflineCharacterPlaybackFixtures.h"

#include "AnimGenOfflineCharacterContext.h"
#include "AnimGenOfflineCharacterCondition.h"
#include "Animation/AnimSequence.h"
#include "Animation/Skeleton.h"
#include "ReferenceSkeleton.h"
#include "Misc/Guid.h"
#include "AnimGenOfflineCharacterSource.h"
#include "SAnimGenOfflineAddCharacterDialog.h"
#include "Widgets/Input/SComboBox.h"
#include "AnimGenOfflineEditorSettings.h"
#include "AnimGenOfflineCharacterFavoriteUsageStore.h"
#include "Serialization/ObjectReader.h"
#include "Serialization/ObjectWriter.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/Linker.h"
#include "AnimGenOfflineCharacterFavorite.h"
#include "AnimGenOfflineCharacterFavoriteAsset.h"
#include "AnimGenOfflineCharacterFavoriteStore.h"
#include "AnimGenOfflineRegistry.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Editor.h"
#include "Engine/EngineBaseTypes.h"
#include "Framework/Application/SlateApplication.h"
#include "AnimGenOfflineComponentLocator.h"
#include "AnimGenOfflineEditorHelpers.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineActorTransformSources.h"
#include "AnimGenOfflineGeneratorTrack.h"
#include "AnimGenOfflineHelpers.h"
#include "AnimGenOfflineSplineActor.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Containers/ArrayView.h"
#include "Components/ChildActorComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Animation/SkeletalMeshActor.h"
#include "Engine/World.h"
#include "Engine/Blueprint.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "EngineUtils.h"
#include "MovieSceneSpawnRegister.h"
#include "MovieSceneCommonHelpers.h"
#include "GameFramework/Actor.h"
#include "ISequencer.h"
#include "LevelSequence.h"
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "PackageTools.h"
#include "UObject/GarbageCollection.h"
#include "UObject/SavePackage.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneBindingReferences.h"
#include "MovieScenePossessable.h"
#include "PreviewScene.h"
#include "ScopedTransaction.h"
#include "Sections/MovieScene3DAttachSection.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Sections/MovieSceneFloatSection.h"
#include "Selection.h"
#include "Tracks/MovieScene3DAttachTrack.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Tracks/MovieSceneFloatTrack.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Sections/MovieSceneBoolSection.h"
#include "UObject/Class.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace UE::AnimGenOffline::Tests
{
	static AActor* SpawnAssembledTestActor(UWorld& World, USkeletalMesh* MeshAsset = nullptr)
	{
		FActorSpawnParameters Parameters;
		Parameters.ObjectFlags = RF_Transient;
		Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AActor* Actor = World.SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Parameters);
		if (!Actor)
		{
			return nullptr;
		}
		USceneComponent* Root = NewObject<USceneComponent>(Actor, "CharacterRoot");
		Actor->AddInstanceComponent(Root);
		Actor->SetRootComponent(Root);
		Root->RegisterComponent();
		if (MeshAsset)
		{
			const FName ComponentNames[] = {"SecondaryMesh", "MainBody"};
			for (FName ComponentName : ComponentNames)
			{
				USkeletalMeshComponent* MeshComponent = NewObject<USkeletalMeshComponent>(Actor, ComponentName);
				Actor->AddInstanceComponent(MeshComponent);
				MeshComponent->SetupAttachment(Root);
				MeshComponent->SetSkeletalMeshAsset(MeshAsset);
				MeshComponent->RegisterComponent();
			}
		}
		return Actor;
	}

	TSet<TWeakObjectPtr<AActor>> CollectWorldActors(UWorld& World)
	{
		TSet<TWeakObjectPtr<AActor>> Actors;
		Actors.Reserve(128);
		for (TActorIterator<AActor> ActorIterator(&World); ActorIterator; ++ActorIterator)
		{
			Actors.Add(*ActorIterator);
		}
		return Actors;
	}

	void TestRollbackWorldActors(FAutomationTestBase& Test, UWorld& World, const TSet<TWeakObjectPtr<AActor>>& OriginalActors)
	{
		const TSet<TWeakObjectPtr<AActor>> RemainingActors = CollectWorldActors(World);
		Test.TestEqual(TEXT("Rollback restores the world's live actor count before closing the sequence"), RemainingActors.Num(), OriginalActors.Num());
		for (const TWeakObjectPtr<AActor>& Actor : RemainingActors)
		{
			Test.TestTrue(TEXT("Rollback leaves only actors present before character creation"), OriginalActors.Contains(Actor));
		}
	}

	struct FAssembledCharacterFixture
	{
		FPreviewScene PreviewScene{FPreviewScene::ConstructionValues().SetEditor(true).ShouldSimulatePhysics(false)};
		TStrongObjectPtr<USkeletalMesh> Mesh;
		TStrongObjectPtr<UBlueprint> Blueprint;
		TWeakObjectPtr<AActor> Actor;

		~FAssembledCharacterFixture()
		{
			UWorld* World = PreviewScene.GetWorld();
			if (!GEditor || !World)
			{
				return;
			}
			bool bSelectionChanged = false;
			USelection* ComponentSelection = GEditor->GetSelectedComponents();
			if (ComponentSelection)
			{
				TArray<UActorComponent*> SelectedComponents;
				ComponentSelection->GetSelectedObjects(SelectedComponents);
				for (UActorComponent* Component : SelectedComponents)
				{
					if (Component && Component->GetWorld() == World)
					{
						GEditor->SelectComponent(Component, false, false, true);
						bSelectionChanged = true;
					}
				}
			}
			USelection* ActorSelection = GEditor->GetSelectedActors();
			if (ActorSelection)
			{
				TArray<AActor*> SelectedActors;
				ActorSelection->GetSelectedObjects(SelectedActors);
				for (AActor* SelectedActor : SelectedActors)
				{
					if (SelectedActor && SelectedActor->GetWorld() == World)
					{
						GEditor->SelectActor(SelectedActor, false, false, true);
						bSelectionChanged = true;
					}
				}
			}
			if (bSelectionChanged)
			{
				GEditor->NoteSelectionChange();
			}
		}

		bool Initialize(FAutomationTestBase& Test, bool bBlueprintDefaults = false)
		{
			USkeletalMesh* LoadedMesh = LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh);
			Test.TestNotNull(TEXT("The assembled-character fixture mesh loads"), LoadedMesh);
			UWorld* World = PreviewScene.GetWorld();
			Test.TestNotNull(TEXT("The assembled-character preview world exists"), World);
			if (!LoadedMesh || !World)
			{
				return false;
			}
			Mesh.Reset(LoadedMesh);
			if (bBlueprintDefaults)
			{
				Blueprint.Reset(CreateDefaultMeshBlueprint(*LoadedMesh, "SecondaryMesh", "MainBody"));
				UBlueprint* CharacterBlueprint = Blueprint.Get();
				UClass* ActorClass = CharacterBlueprint ? CharacterBlueprint->GeneratedClass.Get() : nullptr;
				if (!ActorClass)
				{
					return false;
				}
				FText Error;
				Actor = SpawnCharacterBlueprintDefaults(*World, *ActorClass, Error);
			}
			else
			{
				Actor = SpawnAssembledTestActor(*World, LoadedMesh);
			}
			return Test.TestNotNull(TEXT("The assembled-character fixture actor spawns"), Actor.Get());
		}
	};

	static FAnimGenOfflineComponentLocator MainBodyLocator()
	{
		FAnimGenOfflineComponentLocator Locator;
		Locator.ComponentPath.Add("MainBody");
		return Locator;
	}
}

// 1. Select a hidden mesh on a two mesh actor and inspect its locator and pose relationship.
// 2. Verify followers are rejected without mutation and a destroyed target never falls back.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledLocatorTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.NonfirstHiddenTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledLocatorTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	AActor* Actor = Fixture.Actor.Get();
	if (!Actor)
	{
		return false;
	}
	TInlineComponentArray<USkeletalMeshComponent*> Components;
	Actor->GetComponents(Components);
	if (Components.Num() != 2)
	{
		AddError(TEXT("The fixture must contain two skeletal components."));
		return false;
	}
	USkeletalMeshComponent* FirstComponent = Actor->FindComponentByClass<USkeletalMeshComponent>();
	USkeletalMeshComponent* TargetComponent = Components[0] == FirstComponent ? Components[1] : Components[0];
	if (!FirstComponent || !TargetComponent)
	{
		AddError(TEXT("The fixture skeletal components must remain available."));
		return false;
	}
	TargetComponent->SetVisibility(false);
	FAnimGenOfflineComponentLocator Locator;
	TestTrue(TEXT("A nonfirst hidden component has a semantic locator"), Locator.InitializeFromComponent(*Actor, *TargetComponent));
	TestTrue(TEXT("The locator resolves the selected component rather than the first mesh"), Locator.ResolveComponent(*Actor) == TargetComponent);

	FAnimGenOfflineCharacterContext Context;
	FText Error;
	TestTrue(TEXT("A hidden independent driver is a valid target"), FAnimGenOfflineCharacterContext::Inspect(*Actor, Locator, Context, Error));
	TestTrue(TEXT("The character context retains the selected hidden component"), Context.MainMesh.Get() == TargetComponent);
	FirstComponent->SetVisibility(false);
	TargetComponent->SetLeaderPoseComponent(FirstComponent);
	TestFalse(TEXT("A Leader Pose follower cannot receive generated motion"), FAnimGenOfflineCharacterContext::Inspect(*Actor, Locator, Context, Error));
	TestTrue(TEXT("The rejection identifies the actual leader"), Error.ToString().Contains(FirstComponent->GetName()));
	TestTrue(TEXT("Inspecting a follower preserves its pose relationship"), TargetComponent->LeaderPoseComponent.Get() == FirstComponent);

	TargetComponent->SetLeaderPoseComponent(nullptr);
	TargetComponent->DestroyComponent();
	TestNull(TEXT("A missing selected component does not fall back to the other mesh"), Locator.ResolveComponent(*Actor));
	return true;
}

// 1. Create matching virtual bone poses, capture identity, then replace and restore the virtual target.
// 2. Verify stale playback is blocked and equivalent definitions restore compatibility.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineVirtualBoneIdentityTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.VirtualBoneIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineVirtualBoneIdentityTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FPreviewScene PreviewScene(FPreviewScene::ConstructionValues().SetEditor(true).ShouldSimulatePhysics(false));
	UWorld* World = PreviewScene.GetWorld();
	TStrongObjectPtr<USkeleton> SkeletonGuard(NewObject<USkeleton>(GetTransientPackage()));
	TStrongObjectPtr<USkeletalMesh> MeshGuard(NewObject<USkeletalMesh>(GetTransientPackage()));
	USkeleton* Skeleton = SkeletonGuard.Get();
	USkeletalMesh* Mesh = MeshGuard.Get();
	if (!World || !Skeleton || !Mesh)
	{
		AddError(TEXT("Virtual bone identity requires a preview world and transient skeletal assets."));
		return false;
	}
	{
		FReferenceSkeletonModifier Modifier(Skeleton);
		Modifier.Add(FMeshBoneInfo("root", TEXT("root"), INDEX_NONE), FTransform::Identity);
		Modifier.Add(FMeshBoneInfo("source", TEXT("source"), 0), FTransform(FVector(0.0, 0.0, 10.0)));
		Modifier.Add(FMeshBoneInfo("target_a", TEXT("target_a"), 0), FTransform(FVector(10.0, 0.0, 10.0)));
		Modifier.Add(FMeshBoneInfo("target_b", TEXT("target_b"), 0), FTransform(FVector(10.0, 0.0, 10.0)));
	}
	Mesh->SetSkeleton(Skeleton);
	Mesh->SetRefSkeleton(Skeleton->GetReferenceSkeleton());
	AActor* Actor = SpawnAssembledTestActor(*World);
	if (!Actor)
	{
		AddError(TEXT("Virtual bone identity requires a character actor."));
		return false;
	}
	USkeletalMeshComponent* MainBody = NewObject<USkeletalMeshComponent>(Actor, "MainBody");
	Actor->AddInstanceComponent(MainBody);
	MainBody->SetupAttachment(Actor->GetRootComponent());
	MainBody->SetSkeletalMeshAsset(Mesh);
	const FAnimGenOfflineComponentLocator Locator = MainBodyLocator();
	FAnimGenOfflineCharacterContext Context;
	FText Error;
	if (!FAnimGenOfflineCharacterContext::Inspect(*Actor, Locator, Context, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	const FString OriginalIdentity = Context.Identity;
	const FGuid OriginalSkeletonGuid = Skeleton->GetGuid();
	const int32 OriginalRawBoneCount = Mesh->GetRefSkeleton().GetRawBoneNum();
	const FName VirtualBoneName(TEXT("VB IdentityProbe"));
	if (!Skeleton->AddNewNamedVirtualBone("source", "target_a", VirtualBoneName) ||
		!FAnimGenOfflineCharacterContext::Inspect(*Actor, Locator, Context, Error))
	{
		AddError(TEXT("The virtual bone fixture could not add and inspect its initial virtual bone."));
		return false;
	}
	const FString FirstVirtualIdentity = Context.Identity;
	TestNotEqual(TEXT("Adding a virtual bone invalidates the cached identity"), FirstVirtualIdentity, OriginalIdentity);
	TestEqual(TEXT("Virtual bone changes preserve the ordinary skeleton GUID"), Skeleton->GetGuid(), OriginalSkeletonGuid);
	TestEqual(TEXT("Virtual bone changes preserve raw mesh bones"), Mesh->GetRefSkeleton().GetRawBoneNum(), OriginalRawBoneCount);
	const TArray<FTransform> FirstReferencePose = Mesh->GetRefSkeleton().GetRefBonePose();
	const FGuid FirstVirtualGuid = Skeleton->GetVirtualBoneGuid();
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> SectionGuard(NewObject<UAnimGenOfflineGeneratorSection>());
	UAnimGenOfflineGeneratorSection* Section = SectionGuard.Get();
	if (!Section)
	{
		AddError(TEXT("Virtual bone identity requires a generated section."));
		return false;
	}
	Section->ConfigureMainMesh(FGuid::NewGuid(), Locator, Context.ComponentToActor);
	UAnimGenOfflineCharacterCondition::Install(*Section, *Section, FirstVirtualIdentity + TEXT(":"), false);
	UAnimGenOfflineCharacterCondition* Condition = Cast<UAnimGenOfflineCharacterCondition>(Section->ConditionContainer.Condition);
	if (!Condition)
	{
		AddError(TEXT("Virtual bone identity requires a playback compatibility condition."));
		return false;
	}
	TestTrue(TEXT("The original virtual bone configuration permits playback"), Condition->MatchesActor(*Actor));
	const TArray<FName> VirtualBonesToRemove{VirtualBoneName};
	Skeleton->RemoveVirtualBones(VirtualBonesToRemove);
	if (!Skeleton->AddNewNamedVirtualBone("source", "target_b", VirtualBoneName) ||
		!FAnimGenOfflineCharacterContext::Inspect(*Actor, Locator, Context, Error))
	{
		AddError(TEXT("The virtual bone fixture could not replace its target bone."));
		return false;
	}
	TestNotEqual(TEXT("A virtual target change updates the virtual bone GUID"), Skeleton->GetVirtualBoneGuid(), FirstVirtualGuid);
	const TArray<FTransform>& ChangedReferencePose = Mesh->GetRefSkeleton().GetRefBonePose();
	if (ChangedReferencePose.Num() != FirstReferencePose.Num())
	{
		AddError(TEXT("Changing the virtual target must retain the same reference pose size."));
		return false;
	}
	for (int32 BoneIndex = 0; BoneIndex < FirstReferencePose.Num(); ++BoneIndex)
	{
		TestTrue(TEXT("The virtual target change retains identical reference transforms"),
			ChangedReferencePose[BoneIndex].Equals(FirstReferencePose[BoneIndex], 0.0001f));
	}
	TestNotEqual(TEXT("Different virtual targets invalidate identity despite identical reference transforms"), Context.Identity, FirstVirtualIdentity);
	TestFalse(TEXT("Changed virtual targets suppress stale body and rig playback"), Condition->MatchesActor(*Actor));
	Skeleton->RemoveVirtualBones(VirtualBonesToRemove);
	if (!Skeleton->AddNewNamedVirtualBone("source", "target_a", VirtualBoneName))
	{
		AddError(TEXT("The virtual bone fixture could not restore its original target."));
		return false;
	}
	TestTrue(TEXT("Restoring equivalent virtual bone definitions permits the existing animation"), Condition->MatchesActor(*Actor));
	Skeleton->RemoveVirtualBones(VirtualBonesToRemove);
	if (!FAnimGenOfflineCharacterContext::Inspect(*Actor, Locator, Context, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	TestEqual(TEXT("Removing virtual bones restores the original character identity"), Context.Identity, OriginalIdentity);
	return true;
}

// 1. Locate a skeletal child mesh, recreate its child actor, then change the child class.
// 2. Verify the locator follows equivalent replacements and rejects incompatible replacements.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledChildActorTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.ChildActorReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledChildActorTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	AActor* Actor = Fixture.Actor.Get();
	USkeletalMesh* MeshAsset = Fixture.Mesh.Get();
	if (!Actor || !MeshAsset)
	{
		return false;
	}
	UChildActorComponent* ChildComponent = NewObject<UChildActorComponent>(Actor, "VisualOverride");
	Actor->AddInstanceComponent(ChildComponent);
	ChildComponent->SetupAttachment(Actor->GetRootComponent());
	ChildComponent->SetChildActorClass(ASkeletalMeshActor::StaticClass());
	ChildComponent->RegisterComponent();
	ASkeletalMeshActor* FirstChild = Cast<ASkeletalMeshActor>(ChildComponent->GetChildActor());
	USkeletalMeshComponent* FirstMesh = FirstChild ? FirstChild->GetSkeletalMeshComponent() : nullptr;
	TestNotNull(TEXT("The child actor owns a skeletal component"), FirstMesh);
	if (!FirstMesh)
	{
		return false;
	}
	FirstMesh->SetSkeletalMeshAsset(MeshAsset);
	FAnimGenOfflineComponentLocator Locator;
	TestTrue(TEXT("The child actor mesh can be located from the root actor"), Locator.InitializeFromComponent(*Actor, *FirstMesh));
	TestEqual(TEXT("The locator stores a child-component hop and a mesh identity"), Locator.ComponentPath.Num(), 2);
	ChildComponent->DestroyChildActor();
	ChildComponent->CreateChildActor();
	ASkeletalMeshActor* ReplacementChild = Cast<ASkeletalMeshActor>(ChildComponent->GetChildActor());
	USkeletalMeshComponent* ReplacementMesh = ReplacementChild ? ReplacementChild->GetSkeletalMeshComponent() : nullptr;
	TestNotNull(TEXT("The replacement child owns a skeletal component"), ReplacementMesh);
	if (!ReplacementMesh)
	{
		return false;
	}
	ReplacementMesh->SetSkeletalMeshAsset(MeshAsset);
	TestTrue(TEXT("The replacement has a new component instance"), ReplacementMesh != FirstMesh);
	TestTrue(TEXT("The saved locator resolves the replacement child"), Locator.ResolveComponent(*Actor) == ReplacementMesh);
	ChildComponent->SetChildActorClass(AStaticMeshActor::StaticClass());
	TestNull(TEXT("An incompatible replacement does not select a root-actor mesh"), Locator.ResolveComponent(*Actor));
	return true;
}

// 1. Check frame scale restrictions and inspect an offset mesh under a scaled actor.
// 2. Verify the fixed component frame reproduces its world transform and rejects invalid scales.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledFrameTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.FixedFrame",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledFrameTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	const FTransform SupportedFrame(FRotator(0.0, -90.0, 0.0), FVector(12.0, -7.0, 93.0), FVector(1.25));
	TestTrue(TEXT("Fixed translation, rotation, and positive uniform scale are supported"), FAnimGenOfflineCharacterContext::IsSupportedFrame(SupportedFrame));
	TestFalse(TEXT("Nonuniform scale is rejected"), FAnimGenOfflineCharacterContext::IsSupportedFrame(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(1.0, 2.0, 1.0))));
	TestFalse(TEXT("Mirrored scale is rejected"), FAnimGenOfflineCharacterContext::IsSupportedFrame(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(-1.0))));
	TestFalse(TEXT("Singular scale is rejected"), FAnimGenOfflineCharacterContext::IsSupportedFrame(FTransform(FQuat::Identity, FVector::ZeroVector, FVector::ZeroVector)));
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	AActor* Actor = Fixture.Actor.Get();
	if (!Actor)
	{
		return false;
	}
	const FAnimGenOfflineComponentLocator Locator = MainBodyLocator();
	USkeletalMeshComponent* Component = Locator.ResolveComponent(*Actor);
	if (!Component)
	{
		AddError(TEXT("The offset fixture body is missing."));
		return false;
	}
	Actor->SetActorTransform(FTransform(FRotator(0.0, 27.0, 0.0), FVector(150.0, 210.0, 40.0), FVector(1.5)));
	Component->SetRelativeTransform(SupportedFrame);
	FAnimGenOfflineCharacterContext Context;
	FText Error;
	TestTrue(TEXT("An offset body under a scaled actor resolves"), FAnimGenOfflineCharacterContext::Inspect(*Actor, Locator, Context, Error));
	TestTrue(TEXT("The resolved frame retains the authored component offset"), Context.ComponentToActor.Equals(SupportedFrame, 0.001));
	TestTrue(TEXT("The component frame reconstructs its world transform"), (Context.ComponentToActor * Actor->GetActorTransform()).Equals(Component->GetComponentTransform(), 0.001));
	return true;
}

// 1. Import legacy favorite settings and create an unconfigured generator section.
// 2. Verify source and rig defaults, existing choices, and absence of explicit binding references.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledLegacyTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.LegacyDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledLegacyTest::RunTest(const FString& Parameters)
{
	FAnimGenOfflineCharacterSettings Settings;
	const TCHAR* Imported = FAnimGenOfflineCharacterSettings::StaticStruct()->ImportText(
		TEXT("(bCreateSpline=False,bAddTransformTrack=True,bSetupLayeredControlRig=False)"), &Settings, nullptr, PPF_None, nullptr, TEXT("LegacyFavorite"));
	TestNotNull(TEXT("Legacy settings without source or rig-mode fields deserialize"), Imported);
	TestTrue(TEXT("An absent character source retains skeletal-mesh behavior"), Settings.Source == EAnimGenOfflineCharacterSource::SkeletalMesh);
	TestTrue(TEXT("An absent rig mode retains legacy FK interpretation"), Settings.RigSelection == EAnimGenOfflineRigSelection::Legacy);
	TestTrue(TEXT("Legacy empty rig paths remain empty"), Settings.ControlRigAssetPath.IsNull());
	TestTrue(TEXT("Legacy settings have no implicit component target"), Settings.MainMesh.IsEmpty());
	TestFalse(TEXT("The existing spline choice is preserved"), Settings.bCreateSpline);
	TStrongObjectPtr<UAnimGenOfflineGeneratorSection> Section(NewObject<UAnimGenOfflineGeneratorSection>());
	TestFalse(TEXT("Legacy sections keep the legacy resolver"), Section->HasExplicitMainMesh());
	TArray<FGuid> ReferencedBindings;
	Section->GetReferencedBindings(ReferencedBindings);
	TestTrue(TEXT("Legacy sections acquire no new binding references"), ReferencedBindings.IsEmpty());
	return true;
}

// 1. Configure an adopted generator track and create another section.
// 2. Verify target binding, locator, frame, actor ownership, and remapping references are inherited.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledSectionInheritanceTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.SectionInheritance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledSectionInheritanceTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>());
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		AddError(TEXT("The section fixture movie scene is missing."));
		return false;
	}
	const FGuid ActorBinding = MovieScene->AddPossessable(TEXT("Character"), AActor::StaticClass());
	const FGuid ComponentBinding = MovieScene->AddPossessable(TEXT("MainBody"), USkeletalMeshComponent::StaticClass());
	FMovieScenePossessable* MeshPossessable = MovieScene->FindPossessable(ComponentBinding);
	FMovieSceneBindingReferences* BindingReferences = static_cast<UMovieSceneSequence*>(Sequence.Get())->GetBindingReferences();
	if (!MeshPossessable || !BindingReferences)
	{
		AddError(TEXT("The Main Mesh binding could not be created."));
		return false;
	}
	MeshPossessable->SetParent(ActorBinding, MovieScene);
	FUniversalObjectLocator ObjectLocator;
	ObjectLocator.AddFragment<FAnimGenOfflineComponentLocator>(MainBodyLocator());
	BindingReferences->AddBinding(ComponentBinding, MoveTemp(ObjectLocator));
	UAnimGenOfflineGeneratorTrack* Track = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(ActorBinding);
	if (!Track)
	{
		AddError(TEXT("The generator track could not be created."));
		return false;
	}
	UAnimGenOfflineGeneratorSection* FirstSection = Cast<UAnimGenOfflineGeneratorSection>(Track->CreateNewSection());
	if (!FirstSection)
	{
		AddError(TEXT("The first generator section could not be created."));
		return false;
	}
	Track->UMovieSceneTrack::AddSection(*FirstSection);
	const FAnimGenOfflineComponentLocator Locator = MainBodyLocator();
	const FTransform Frame(FRotator(0.0, -90.0, 0.0), FVector(0.0, 0.0, 90.0));
	FirstSection->ConfigureMainMesh(ComponentBinding, Locator, Frame);
	FirstSection->SetOwnsCharacterActor(false);
	UAnimGenOfflineGeneratorSection* SecondSection = Cast<UAnimGenOfflineGeneratorSection>(Track->CreateNewSection());
	TestNotNull(TEXT("A second section can be created"), SecondSection);
	if (!SecondSection)
	{
		return false;
	}
	Track->UMovieSceneTrack::AddSection(*SecondSection);
	TestTrue(TEXT("New sections retain explicit component targeting"), SecondSection->HasExplicitMainMesh());
	TestEqual(TEXT("New sections inherit the Main Mesh binding"), SecondSection->GetMainMeshBinding().GetGuid(), ComponentBinding);
	TestTrue(TEXT("New sections inherit the semantic target"), SecondSection->GetMainMeshLocator() == Locator);
	TestTrue(TEXT("New sections inherit the fixed animation frame"), SecondSection->GetMainMeshToActor().Equals(Frame));
	TestFalse(TEXT("New sections preserve adopted actor ownership"), SecondSection->OwnsCharacterActor());
	TArray<FGuid> ReferencedBindings;
	SecondSection->GetReferencedBindings(ReferencedBindings);
	TestTrue(TEXT("The component binding participates in sequence remapping"), ReferencedBindings.Contains(ComponentBinding));
	return true;
}

// 1. Create an owned character from a transient assembled actor and resolve its selected mesh.
// 2. Verify persistent templates retain both meshes, then delete the character and component binding.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledSpawnableTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.PersistentSpawnable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledSpawnableTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this, true))
	{
		return false;
	}
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_AssembledPersistentSpawnable"));
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	AActor* SourceActor = Fixture.Actor.Get();
	if (!MovieScene || !Sequencer || !SourceActor)
	{
		AddError(TEXT("The spawnable fixture could not open a sequence."));
		return false;
	}
	TestTrue(TEXT("The staged actor starts transient"), SourceActor->HasAnyFlags(RF_Transient));
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
	Input.PreparedActor = SourceActor;
	Input.MainMesh = MainBodyLocator();
	Input.bCreateSpline = false;
	Input.bAddTransformTrack = false;
	Input.bSetupLayeredControlRig = false;
	Input.bCreateDefaultPoseGenerator = false;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Output;
	if (!TestTrue(TEXT("An assembled source creates a sequence-owned actor"), FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Output)))
	{
		AddError(Input.Error.ToString());
		return false;
	}
	ULevelSequence* LevelSequence = Sequence.GetLevelSequence();
	const AActor* ActorTemplate = LevelSequence
		? Cast<AActor>(MovieSceneHelpers::GetObjectTemplate(LevelSequence, Output.MainActorBinding, Sequencer->GetSharedPlaybackState())) : nullptr;
	if (!ActorTemplate)
	{
		return false;
	}
	TestFalse(TEXT("The saved actor template is not transient"), ActorTemplate->HasAnyFlags(RF_Transient));
	TInlineComponentArray<USkeletalMeshComponent*> TemplateMeshes;
	AActor* LiveActor = Output.MainActor.Get();
	if (!LiveActor)
	{
		return false;
	}
	LiveActor->GetComponents(TemplateMeshes, true);
	TestEqual(TEXT("The spawnable retains both assembled skeletal meshes"), TemplateMeshes.Num(), 2);
	UAnimGenOfflineGeneratorSection* Section = Output.GeneratorSection.Get();
	if (!Section)
	{
		AddError(TEXT("The assembled spawnable has no generator section."));
		return false;
	}
	const FGuid ComponentBinding = Section->GetMainMeshBinding().GetGuid();
	FAnimGenOfflineCharacterContext Context;
	FText Error;
	TestTrue(TEXT("The live spawnable resolves its configured Main Mesh"), FAnimGenOfflineCharacterContext::Resolve(*Section, *Sequencer, Context, Error));
	TestTrue(TEXT("Removing the owned character succeeds"), FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, Output.MainActorBinding));
	TestNull(TEXT("Removing the character removes its component possessable"), MovieScene->FindPossessable(ComponentBinding));
	return true;
}

// 1. Adopt an attached level actor with authored actor and component tracks, then remove it twice.
// 2. Verify adoption preserves placement and cleanup retains actor attachment, bindings, sections, and authored keys.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledAdoptedDeletionTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.RepeatedAdoptedDeletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledAdoptedDeletionTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_AssembledAdoptedDeletion"));
	ULevelSequence* LevelSequence = Sequence.GetLevelSequence();
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	UWorld* World = Sequencer ? FAnimGenOfflineEditorHelpers::GetSequencerWorld(*Sequencer) : nullptr;
	USkeletalMesh* MeshAsset = Fixture.Mesh.Get();
	if (!LevelSequence || !MovieScene || !Sequencer || !World || !MeshAsset)
	{
		AddError(TEXT("The adoption fixture could not open its editor world."));
		return false;
	}
	AActor* Actor = SpawnAssembledTestActor(*World, MeshAsset);
	AActor* ParentActor = SpawnAssembledTestActor(*World);
	ON_SCOPE_EXIT
	{
		if (GEditor)
		{
			bool bSelectionChanged = false;
			USelection* ComponentSelection = GEditor->GetSelectedComponents();
			if (ComponentSelection)
			{
				TArray<UActorComponent*> SelectedComponents;
				ComponentSelection->GetSelectedObjects(SelectedComponents);
				for (UActorComponent* Component : SelectedComponents)
				{
					if (Component && (Component->GetOwner() == Actor || Component->GetOwner() == ParentActor))
					{
						GEditor->SelectComponent(Component, false, false, true);
						bSelectionChanged = true;
					}
				}
			}
			if (IsValid(Actor) && Actor->IsSelected())
			{
				GEditor->SelectActor(Actor, false, false, true);
				bSelectionChanged = true;
			}
			if (IsValid(ParentActor) && ParentActor->IsSelected())
			{
				GEditor->SelectActor(ParentActor, false, false, true);
				bSelectionChanged = true;
			}
			if (bSelectionChanged)
			{
				GEditor->NoteSelectionChange();
			}
		}
		if (IsValid(Actor))
		{
			World->DestroyActor(Actor);
		}
		if (IsValid(ParentActor))
		{
			World->DestroyActor(ParentActor);
		}
	};
	if (!Actor || !ParentActor)
	{
		AddError(TEXT("The adoption fixture actors could not be spawned."));
		return false;
	}
	Actor->AttachToActor(ParentActor, FAttachmentTransformRules::KeepRelativeTransform);
	const FGuid ActorBinding = MovieScene->AddPossessable(TEXT("ExistingCharacter"), Actor->GetClass());
	LevelSequence->BindPossessableObject(ActorBinding, *Actor, World);
	UMovieScene3DTransformTrack* AuthoredTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(ActorBinding);
	if (!AuthoredTrack)
	{
		AddError(TEXT("The authored transform track could not be created."));
		return false;
	}
	UMovieScene3DTransformSection* AuthoredSection = Cast<UMovieScene3DTransformSection>(AuthoredTrack->CreateNewSection());
	if (!AuthoredSection)
	{
		AddError(TEXT("The authored transform section could not be created."));
		return false;
	}
	AuthoredSection->SetRange(TRange<FFrameNumber>::All());
	AuthoredTrack->UMovieSceneTrack::AddSection(*AuthoredSection);
	TArrayView<FMovieSceneDoubleChannel*> Channels = AuthoredSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
	if (Channels.Num() != 9 || !Channels[0])
	{
		AddError(TEXT("The authored transform channels are unavailable."));
		return false;
	}
	Channels[0]->AddLinearKey(FFrameNumber(0), 123.0);
	Channels[0]->AddLinearKey(FFrameNumber(30), 333.0);
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
	Sequencer->SetLocalTimeDirectly(FFrameNumber(0));
	Sequencer->ForceEvaluate();
	const FTransform OriginalTransform = Actor->GetActorTransform();
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
	Input.ExistingActor = Actor;
	Input.MainMesh = MainBodyLocator();
	Input.bCreateDefaultPoseGenerator = false;
	Input.bSetupLayeredControlRig = false;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Output;
	TestTrue(TEXT("The existing character can be adopted"), FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Output));
	TestEqual(TEXT("Adoption reuses the authored actor binding"), Output.MainActorBinding, ActorBinding);
	TestFalse(TEXT("Adoption does not add a spline"), Output.bCreatedSpline);
	TestTrue(TEXT("Adoption preserves placement"), Actor->GetActorTransform().Equals(OriginalTransform));
	const UAnimGenOfflineGeneratorSection* GeneratorSection = Output.GeneratorSection.Get();
	if (!GeneratorSection)
	{
		AddError(TEXT("The adopted character has no generator section."));
		return false;
	}
	const FGuid ComponentBinding = GeneratorSection->GetMainMeshBinding().GetGuid();
	UMovieScene3DTransformTrack* ComponentAuthoredTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(ComponentBinding);
	if (!ComponentAuthoredTrack)
	{
		AddError(TEXT("The authored component track could not be created."));
		return false;
	}
	UMovieSceneSection* ComponentAuthoredSection = ComponentAuthoredTrack->CreateNewSection();
	if (!ComponentAuthoredSection)
	{
		AddError(TEXT("The authored component section could not be created."));
		return false;
	}
	ComponentAuthoredTrack->UMovieSceneTrack::AddSection(*ComponentAuthoredSection);
	TestTrue(TEXT("The first removal succeeds"), FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, ActorBinding));
	TestTrue(TEXT("Removing AnimGenOffline data preserves the level actor"), IsValid(Actor) && !Actor->IsActorBeingDestroyed());
	TestTrue(TEXT("Repeated removal remains safe"), FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, ActorBinding));
	TestTrue(TEXT("Repeated removal does not destroy the adopted actor"), IsValid(Actor) && !Actor->IsActorBeingDestroyed());
	if (!IsValid(Actor))
	{
		return false;
	}
	TestTrue(TEXT("The adopted actor retains its attachment"), Actor->GetAttachParentActor() == ParentActor);
	TestTrue(TEXT("The authored actor binding remains available"), MovieScene->FindPossessable(ActorBinding) != nullptr);
	TestNotNull(TEXT("Removal preserves a component binding containing independently authored tracks"), MovieScene->FindPossessable(ComponentBinding));
	TestTrue(TEXT("Removal preserves the independently authored component track"), MovieScene->FindTrack<UMovieScene3DTransformTrack>(ComponentBinding) == ComponentAuthoredTrack);
	TestTrue(TEXT("The authored transform section remains intact"), AuthoredTrack->HasSection(*AuthoredSection));
	const FMovieSceneDoubleChannel* AuthoredChannel = Channels[0];
	if (!AuthoredChannel)
	{
		AddError(TEXT("The authored transform channel is unavailable after removal."));
		return false;
	}
	const TMovieSceneChannelData<const FMovieSceneDoubleValue> ChannelData = AuthoredChannel->GetData();
	TestEqual(TEXT("Removal preserves both authored transform keys"), ChannelData.GetTimes().Num(), 2);
	if (ChannelData.GetValues().Num() == 2)
	{
		TestEqual(TEXT("Removal preserves the authored key value"), ChannelData.GetValues()[1].Value, 333.0);
	}
	return true;
}

// 1. Inject invalid mesh scale after character bindings are authored, then attempt creation.
// 2. Verify rollback restores sequence state and releases new actors, bindings, folders, and tags.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledRollbackTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.FailedCreationRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledRollbackTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this, true))
	{
		return false;
	}
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_AssembledCreationRollback"));
	ULevelSequence* LevelSequence = Sequence.GetLevelSequence();
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	AActor* SourceActor = Fixture.Actor.Get();
	if (!LevelSequence || !MovieScene || !Sequencer || !SourceActor)
	{
		AddError(TEXT("The rollback fixture could not open a sequence."));
		return false;
	}
	const int32 NumOriginalBindings = AsConst(*MovieScene).GetBindings().Num();
	const int32 NumOriginalFolders = MovieScene->GetRootFolders().Num();
	const TRange<FFrameNumber> OriginalRange = MovieScene->GetPlaybackRange();
	const FFrameTime OriginalTime = Sequencer->GetGlobalTime().Time;
	const bool bOriginallyDirty = LevelSequence->GetPackage()->IsDirty();
	UWorld* World = FAnimGenOfflineEditorHelpers::GetSequencerWorld(*Sequencer);
	if (!World)
	{
		AddError(TEXT("The rollback fixture has no editor world."));
		return false;
	}
	const TSet<TWeakObjectPtr<AActor>> OriginalActors = CollectWorldActors(*World);
	TWeakObjectPtr<AActor> RejectedActor;
	FGuid RejectedBinding;
	bool bInjectedFailure = false;
	const FDelegateHandle InjectionHandle = Sequencer->OnMovieSceneDataChanged().AddLambda(
		[MovieScene, Sequencer, &bInjectedFailure, &RejectedActor, &RejectedBinding](EMovieSceneDataChangeType ChangeType)
		{
			if (bInjectedFailure)
			{
				return;
			}
			for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
			{
				UAnimGenOfflineGeneratorTrack* Track = MovieScene->FindTrack<UAnimGenOfflineGeneratorTrack>(Binding.GetObjectGuid());
				if (!Track || Track->MainMeshLocator.IsEmpty())
				{
					continue;
				}
				for (const TWeakObjectPtr<UObject>& BoundObject : Sequencer->FindBoundObjects(Binding.GetObjectGuid(), Sequencer->GetFocusedTemplateID()))
				{
					AActor* Actor = Cast<AActor>(BoundObject.Get());
					if (!Actor)
					{
						continue;
					}
					USkeletalMeshComponent* Component = Track->MainMeshLocator.ResolveComponent(*Actor);
					if (Component)
					{
						RejectedActor = Actor;
						RejectedBinding = Binding.GetObjectGuid();
						bInjectedFailure = true;
						Component->SetRelativeScale3D(FVector(1.0, 2.0, 1.0));
						return;
					}
				}
			}
		});
	ON_SCOPE_EXIT
	{
		Sequencer->OnMovieSceneDataChanged().Remove(InjectionHandle);
	};
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
	Input.PreparedActor = SourceActor;
	Input.MainMesh = MainBodyLocator();
	Input.bCreateSpline = true;
	Input.bAddTransformTrack = true;
	Input.bSetupLayeredControlRig = false;
	Input.bCreateDefaultPoseGenerator = false;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Output;
	{
		FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "AssembledRollback", "Assembled Character Rollback"));
		TestFalse(TEXT("An invalid reconstructed target rejects character creation"), FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Output));
		Transaction.Cancel();
	}
	TestTrue(TEXT("The fixture injected failure after bindings were authored"), bInjectedFailure);
	TestFalse(TEXT("Failed creation returns no usable character"), Output.IsValid());
	TestFalse(TEXT("Failed creation reports the target problem"), Input.Error.IsEmpty());
	TestEqual(TEXT("Rollback removes the actor, component, and spline bindings"), AsConst(*MovieScene).GetBindings().Num(), NumOriginalBindings);
	TestEqual(TEXT("Rollback removes the newly created character folder"), MovieScene->GetRootFolders().Num(), NumOriginalFolders);
	TestTrue(TEXT("Rollback restores the playback range"), MovieScene->GetPlaybackRange() == OriginalRange);
	TestTrue(TEXT("Rollback restores sequence time"), Sequencer->GetGlobalTime().Time == OriginalTime);
	TestEqual(TEXT("Rollback restores package dirtiness"), LevelSequence->GetPackage()->IsDirty(), bOriginallyDirty);
	const FMovieSceneObjectBindingIDs* RemainingTags = MovieScene->AllTaggedBindings().Find("AnimGenOfflineMainMesh");
	TestTrue(TEXT("Rollback removes component binding tags"), !RemainingTags || RemainingTags->IDs.IsEmpty());
	AActor* RemainingRejectedActor = RejectedActor.Get();
	TestTrue(TEXT("Rollback destroys the rejected actor while the sequence remains open"), !RemainingRejectedActor || RemainingRejectedActor->IsActorBeingDestroyed());
	TestFalse(TEXT("Rollback releases the rejected actor from the spawn register"), Sequencer->GetSpawnRegister().FindSpawnedObject(RejectedBinding, Sequencer->GetFocusedTemplateID()).IsValid());
	TestRollbackWorldActors(*this, *World, OriginalActors);
	return true;
}

// 1. Inject invalid scale during adoption with new and existing actor bindings.
// 2. Verify rollback preserves the actor and authored tracks, then retry and clean up successfully.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineAssembledAdoptionRollbackTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.FailedAdoptionRollback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineAssembledAdoptionRollbackTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames.Add(TEXT("NewBinding"));
	OutTestCommands.Add(TEXT("NewBinding"));
	OutBeautifiedNames.Add(TEXT("ExistingBinding"));
	OutTestCommands.Add(TEXT("ExistingBinding"));
}

bool FAnimGenOfflineAssembledAdoptionRollbackTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_AssembledAdoptionRollback"));
	ULevelSequence* LevelSequence = Sequence.GetLevelSequence();
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	UWorld* World = Sequencer ? FAnimGenOfflineEditorHelpers::GetSequencerWorld(*Sequencer) : nullptr;
	USkeletalMesh* MeshAsset = Fixture.Mesh.Get();
	if (!LevelSequence || !MovieScene || !Sequencer || !World || !MeshAsset)
	{
		AddError(TEXT("The adoption rollback fixture could not open its editor world."));
		return false;
	}
	AActor* Actor = SpawnAssembledTestActor(*World, MeshAsset);
	if (!Actor)
	{
		AddError(TEXT("The adoption rollback fixture could not spawn its level actor."));
		return false;
	}
	ON_SCOPE_EXIT
	{
		if (IsValid(Actor))
		{
			if (GEditor && Actor->IsSelected())
			{
				GEditor->SelectActor(Actor, false, true);
			}
			World->DestroyActor(Actor);
		}
	};
	USkeletalMeshComponent* MainMesh = MainBodyLocator().ResolveComponent(*Actor);
	if (!MainMesh)
	{
		AddError(TEXT("The adoption rollback fixture has no Main Mesh."));
		return false;
	}
	FGuid ActorBinding;
	UMovieScene3DTransformTrack* AuthoredTrack = nullptr;
	if (Parameters == TEXT("ExistingBinding"))
	{
		ActorBinding = MovieScene->AddPossessable(TEXT("ExistingCharacter"), Actor->GetClass());
		LevelSequence->BindPossessableObject(ActorBinding, *Actor, World);
		AuthoredTrack = MovieScene->AddTrack<UMovieScene3DTransformTrack>(ActorBinding);
		if (!AuthoredTrack)
		{
			AddError(TEXT("The adoption rollback fixture could not create an authored track."));
			return false;
		}
	}
	Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::RefreshAllImmediately);
	const int32 NumOriginalBindings = AsConst(*MovieScene).GetBindings().Num();
	const TSet<TWeakObjectPtr<AActor>> OriginalActors = CollectWorldActors(*World);
	const FVector OriginalScale = MainMesh->GetRelativeScale3D();
	bool bInjectedFailure = false;
	const FDelegateHandle InjectionHandle = Sequencer->OnMovieSceneDataChanged().AddLambda(
		[MovieScene, MainMesh, &bInjectedFailure](EMovieSceneDataChangeType ChangeType)
		{
			if (bInjectedFailure)
			{
				return;
			}
			for (const FMovieSceneBinding& Binding : AsConst(*MovieScene).GetBindings())
			{
				if (MovieScene->FindTrack<UAnimGenOfflineGeneratorTrack>(Binding.GetObjectGuid()))
				{
					bInjectedFailure = true;
					MainMesh->SetRelativeScale3D(FVector(1.0, 2.0, 1.0));
					return;
				}
			}
		});
	ON_SCOPE_EXIT
	{
		Sequencer->OnMovieSceneDataChanged().Remove(InjectionHandle);
	};
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
	Input.ExistingActor = Actor;
	Input.MainMesh = MainBodyLocator();
	Input.bCreateDefaultPoseGenerator = false;
	Input.bSetupLayeredControlRig = false;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Output;
	TestFalse(TEXT("Invalid adoption rejects character creation"), FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Output));
	TestTrue(TEXT("Adoption failed after character bindings were created"), bInjectedFailure);
	TestFalse(TEXT("Rejected adoption returns no usable output"), Output.IsValid());
	TestEqual(TEXT("Rejected adoption restores the original bindings"), AsConst(*MovieScene).GetBindings().Num(), NumOriginalBindings);
	TestTrue(TEXT("Rejected adoption preserves the level actor"), IsValid(Actor) && !Actor->IsActorBeingDestroyed());
	TestRollbackWorldActors(*this, *World, OriginalActors);
	if (AuthoredTrack)
	{
		TestTrue(TEXT("Rejected adoption preserves the independently authored track"), MovieScene->FindTrack<UMovieScene3DTransformTrack>(ActorBinding) == AuthoredTrack);
	}
	MainMesh->SetRelativeScale3D(OriginalScale);
	Sequencer->OnMovieSceneDataChanged().Remove(InjectionHandle);
	Input.Error = FText::GetEmpty();
	TestTrue(TEXT("The same level actor can be adopted after rollback"), FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Output));
	TestTrue(TEXT("Retry returns a usable character"), Output.IsValid());
	TestTrue(TEXT("Retry cleanup preserves the adopted level actor"), FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, Output.MainActorBinding));
	TestTrue(TEXT("The level actor survives retry cleanup"), IsValid(Actor) && !Actor->IsActorBeingDestroyed());
	return true;
}
// 1. Rank independent meshes by skeleton match, retarget chain coverage, exact bone overlap, and component names.
// 2. Verify pose followers cannot win and equally ranked candidates require an explicit target choice.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineMeshRecommendationTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.MeshRecommendation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineMeshRecommendationTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("Skeletal Mesh asset 'CharacterMesh' has no render data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 4);
	AddExpectedMessagePlain(TEXT("Skeletal Mesh asset 'ArmMesh' has no render data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	AddExpectedMessagePlain(TEXT("Skeletal Mesh asset 'GenerationMesh' has no render data"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

	using namespace UE::AnimGenOffline;
	using namespace Tests;
	const TArray<FName> GenerationBoneNames = {
		"root", "pelvis", "spine_01", "spine_02", "spine_03", "clavicle_l", "upperarm_l",
		"lowerarm_l", "hand_l", "index_01_l", "index_02_l", "index_03_l", "middle_01_l", "middle_02_l",
		"middle_03_l", "pinky_01_l", "pinky_02_l", "pinky_03_l", "ring_01_l", "ring_02_l", "ring_03_l",
		"thumb_01_l", "thumb_02_l", "thumb_03_l", "clavicle_r", "upperarm_r", "lowerarm_r", "hand_r",
		"index_01_r", "index_02_r", "index_03_r", "middle_01_r", "middle_02_r", "middle_03_r", "pinky_01_r",
		"pinky_02_r", "pinky_03_r", "ring_01_r", "ring_02_r", "ring_03_r", "thumb_01_r", "thumb_02_r",
		"thumb_03_r", "neck_01", "head", "thigh_l", "calf_l", "foot_l", "ball_l",
		"thigh_r", "calf_r", "foot_r", "ball_r"
	};
	const TArray<int32> GenerationParentIndices = {
		-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 8, 12, 13,
		8, 15, 16, 8, 18, 19, 8, 21, 22, 4, 24, 25, 26, 27, 28,
		29, 27, 31, 32, 27, 34, 35, 27, 37, 38, 27, 40, 41, 4, 43,
		1, 45, 46, 47, 1, 49, 50, 51
	};
	const TArray<FName> CharacterBoneNames = {
		"Hips", "Spine", "Spine1", "Spine2", "Neck", "Head", "HeadTop_End",
		"RightShoulder", "RightArm", "RightForeArm", "RightHand", "RightHandThumb1", "RightHandThumb2", "RightHandThumb3",
		"RightHandThumb4", "RightHandIndex1", "RightHandIndex2", "RightHandIndex3", "RightHandIndex4", "RightHandMiddle1", "RightHandMiddle2",
		"RightHandMiddle3", "RightHandMiddle4", "RightHandRing1", "RightHandRing2", "RightHandRing3", "RightHandRing4", "RightHandPinky1",
		"RightHandPinky2", "RightHandPinky3", "RightHandPinky4", "LeftShoulder", "LeftArm", "LeftForeArm", "LeftHand",
		"LeftHandThumb1", "LeftHandThumb2", "LeftHandThumb3", "LeftHandThumb4", "LeftHandIndex1", "LeftHandIndex2", "LeftHandIndex3",
		"LeftHandIndex4", "LeftHandMiddle1", "LeftHandMiddle2", "LeftHandMiddle3", "LeftHandMiddle4", "LeftHandRing1", "LeftHandRing2",
		"LeftHandRing3", "LeftHandRing4", "LeftHandPinky1", "LeftHandPinky2", "LeftHandPinky3", "LeftHandPinky4", "RightUpLeg",
		"RightLeg", "RightFoot", "RightToeBase", "RightToe_End", "LeftUpLeg", "LeftLeg", "LeftFoot",
		"LeftToeBase", "LeftToe_End"
	};
	const TArray<int32> CharacterParentIndices = {
		-1, 0, 1, 2, 3, 4, 5, 3, 7, 8, 9, 10, 11, 12, 13,
		10, 15, 16, 17, 10, 19, 20, 21, 10, 23, 24, 25, 10, 27, 28,
		29, 3, 31, 32, 33, 34, 35, 36, 37, 34, 39, 40, 41, 34, 43,
		44, 45, 34, 47, 48, 49, 34, 51, 52, 53, 0, 55, 56, 57, 58,
		0, 60, 61, 62, 63
	};
	const FString FixturePackageName = TEXT("/AnimGenOffline/Tests/MeshRecommendation_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const TStrongObjectPtr<UPackage> PackageGuard(CreatePackage(*FixturePackageName));
	UPackage* Package = PackageGuard.Get();
	if (!Package)
	{
		return false;
	}
	const auto CreateTemplateMesh = [Package](const TArray<FName>& BoneNames, const TArray<int32>& ParentIndices, FName MeshName, bool bArmOnly)
	{
		USkeleton* Skeleton = NewObject<USkeleton>(Package, NAME_None, RF_Public);
		USkeletalMesh* Mesh = NewObject<USkeletalMesh>(Package, MeshName, RF_Public);
		TArray<bool> IncludedBones;
		IncludedBones.Init(!bArmOnly, BoneNames.Num());
		if (bArmOnly)
		{
			for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
			{
				const FString BoneName = BoneNames[BoneIndex].ToString();
				if (!BoneName.EndsWith(TEXT("_l")) || (!BoneName.Contains(TEXT("arm")) && !BoneName.Contains(TEXT("hand")) &&
					!BoneName.Contains(TEXT("index")) && !BoneName.Contains(TEXT("middle")) && !BoneName.Contains(TEXT("pinky")) &&
					!BoneName.Contains(TEXT("ring")) && !BoneName.Contains(TEXT("thumb"))))
				{
					continue;
				}
				for (int32 AncestorIndex = BoneIndex; AncestorIndex != INDEX_NONE;
					AncestorIndex = ParentIndices[AncestorIndex])
				{
					IncludedBones[AncestorIndex] = true;
				}
			}
		}
		TArray<int32> RemappedBoneIndices;
		RemappedBoneIndices.Init(INDEX_NONE, BoneNames.Num());
		{
			FReferenceSkeletonModifier Modifier(Skeleton);
			int32 NumAddedBones = 0;
			for (int32 BoneIndex = 0; BoneIndex < BoneNames.Num(); ++BoneIndex)
			{
				if (!IncludedBones[BoneIndex])
				{
					continue;
				}
				const int32 ParentIndex = ParentIndices[BoneIndex];
				const int32 RemappedParentIndex = ParentIndex == INDEX_NONE ? INDEX_NONE : RemappedBoneIndices[ParentIndex];
				Modifier.Add(FMeshBoneInfo(BoneNames[BoneIndex], BoneNames[BoneIndex].ToString(), RemappedParentIndex), FTransform::Identity);
				RemappedBoneIndices[BoneIndex] = NumAddedBones++;
			}
		}
		Mesh->SetSkeleton(Skeleton);
		Mesh->SetRefSkeleton(Skeleton->GetReferenceSkeleton());
		return Mesh;
	};
	const TStrongObjectPtr<USkeletalMesh> GenerationMeshGuard(CreateTemplateMesh(GenerationBoneNames, GenerationParentIndices, "GenerationMesh", false));
	const TStrongObjectPtr<USkeletalMesh> CharacterMeshGuard(CreateTemplateMesh(CharacterBoneNames, CharacterParentIndices, "CharacterMesh", false));
	const TStrongObjectPtr<USkeletalMesh> ArmMeshGuard(CreateTemplateMesh(GenerationBoneNames, GenerationParentIndices, "ArmMesh", true));
	USkeletalMesh* GenerationMesh = GenerationMeshGuard.Get();
	USkeletalMesh* CharacterMesh = CharacterMeshGuard.Get();
	USkeletalMesh* ArmMesh = ArmMeshGuard.Get();
	if (!GenerationMesh || !CharacterMesh || !ArmMesh)
	{
		return false;
	}
	FPreviewScene PreviewScene(FPreviewScene::ConstructionValues().SetEditor(true).ShouldSimulatePhysics(false));
	UWorld* World = PreviewScene.GetWorld();
	if (!World)
	{
		return false;
	}
	AActor* Actor = SpawnAssembledTestActor(*World, CharacterMesh);
	if (!Actor)
	{
		return false;
	}
	USkeletalMeshComponent* MainMesh = MainBodyLocator().ResolveComponent(*Actor);
	USkeletalMeshComponent* SecondaryMesh = FindObject<USkeletalMeshComponent>(Actor, TEXT("SecondaryMesh"));
	if (!MainMesh || !SecondaryMesh)
	{
		return false;
	}
	FAnimGenOfflineCharacterSettings Settings;
	Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
	Settings.ActorClassPath = FSoftClassPath(Actor->GetClass());
	FAnimGenOfflinePreparedCharacter Prepared;
	if (!Prepared.PrepareExisting(*Actor, Settings))
	{
		AddError(Prepared.GetError().ToString());
		return false;
	}
	TestTrue(TEXT("Equal skeletons prefer a Body component"), Prepared.GetRecommendedMainMesh(GenerationMesh) == MainBodyLocator());
	TestTrue(TEXT("A Body name provides a fallback without a generator mesh"), Prepared.GetRecommendedMainMesh(nullptr) == MainBodyLocator());
	FAnimGenOfflineComponentLocator SecondaryLocator;
	SecondaryLocator.ComponentPath.Add("SecondaryMesh");
	MainMesh->SetSkeletalMeshAsset(ArmMesh);
	if (!Prepared.PrepareExisting(*Actor, Settings))
	{
		return false;
	}
	int32 NumArmExactMatches = 0;
	int32 NumCharacterExactMatches = 0;
	for (const FMeshBoneInfo& Bone : ArmMesh->GetRefSkeleton().GetRefBoneInfo())
	{
		NumArmExactMatches += GenerationMesh->GetRefSkeleton().FindBoneIndex(Bone.Name) != INDEX_NONE ? 1 : 0;
	}
	for (const FMeshBoneInfo& Bone : CharacterMesh->GetRefSkeleton().GetRefBoneInfo())
	{
		NumCharacterExactMatches += GenerationMesh->GetRefSkeleton().FindBoneIndex(Bone.Name) != INDEX_NONE ? 1 : 0;
	}
	TestTrue(TEXT("The partial arm has more exact bone names than the differently named body"), NumArmExactMatches > NumCharacterExactMatches);
	TestTrue(TEXT("Automatic retarget chain coverage recommends the differently named full body"), Prepared.GetRecommendedMainMesh(GenerationMesh) == SecondaryLocator);
	SecondaryMesh->SetLeaderPoseComponent(MainMesh);
	if (!Prepared.PrepareExisting(*Actor, Settings))
	{
		return false;
	}
	TestTrue(TEXT("A pose follower cannot win the recommendation"), Prepared.GetRecommendedMainMesh(GenerationMesh) == MainBodyLocator());
	SecondaryMesh->SetLeaderPoseComponent(nullptr);
	MainMesh->SetSkeletalMeshAsset(CharacterMesh);
	SecondaryMesh->SetSkeletalMeshAsset(GenerationMesh);
	if (!Prepared.PrepareExisting(*Actor, Settings))
	{
		return false;
	}
	TestTrue(TEXT("Exact generator bone overlap breaks equal retarget coverage before a Body name"), Prepared.GetRecommendedMainMesh(GenerationMesh) == SecondaryLocator);
	SecondaryMesh->SetSkeletalMeshAsset(CharacterMesh);
	if (!MainMesh->Rename(TEXT("FirstCandidate"), Actor, REN_DontCreateRedirectors | REN_NonTransactional))
	{
		return false;
	}
	if (!Prepared.PrepareExisting(*Actor, Settings))
	{
		return false;
	}
	TestTrue(TEXT("Equally ranked candidates retain an explicit choice"), Prepared.GetRecommendedMainMesh(GenerationMesh).IsEmpty());
	return true;
}

// 1. Configure sibling generator tracks including an empty track, then update the target and undo.
// 2. Verify bindings, locators, and frames propagate to every track and section and undo restores them.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledTargetSynchronizationTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.TargetSynchronization",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledTargetSynchronizationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;
	if (!GEditor)
	{
		AddError(TEXT("The target transaction requires an editor."));
		return false;
	}
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return false;
	}
	const FGuid ActorBinding = MovieScene->AddPossessable(TEXT("Character"), AActor::StaticClass());
	TArray<UAnimGenOfflineGeneratorTrack*, TInlineAllocator<3>> Tracks;
	TArray<UAnimGenOfflineGeneratorSection*, TInlineAllocator<4>> Sections;
	for (int32 TrackIndex = 0; TrackIndex < 3; ++TrackIndex)
	{
		UAnimGenOfflineGeneratorTrack* Track = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(ActorBinding);
		if (!Track)
		{
			AddError(TEXT("A sibling generator track could not be created."));
			return false;
		}
		Tracks.Add(Track);
		const int32 NumSections = TrackIndex < 2 ? 2 : 0;
		for (int32 SectionIndex = 0; SectionIndex < NumSections; ++SectionIndex)
		{
			UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(Track->CreateNewSection());
			if (!Section)
			{
				AddError(TEXT("A sibling generator section could not be created."));
				return false;
			}
			Track->UMovieSceneTrack::AddSection(*Section);
			Sections.Add(Section);
		}
	}
	UAnimGenOfflineGeneratorSection* FirstSection = Sections[0];
	if (!FirstSection)
	{
		return false;
	}
	const FGuid OriginalBinding = FGuid::NewGuid();
	const FAnimGenOfflineComponentLocator OriginalLocator = MainBodyLocator();
	FirstSection->ConfigureMainMesh(OriginalBinding, OriginalLocator, FTransform::Identity);
	FAnimGenOfflineComponentLocator UpdatedLocator;
	UpdatedLocator.ComponentPath.Add("HiddenBodyDriver");
	const FGuid UpdatedBinding = FGuid::NewGuid();
	const FTransform UpdatedFrame(FRotator(0.0, -90.0, 0.0), FVector(0.0, 0.0, 87.0), FVector(1.25));
	{
		FScopedTransaction Transaction(NSLOCTEXT("AnimGenOfflineTests", "SynchronizeCharacterTarget", "Configure character target test"));
		FirstSection->ConfigureMainMesh(UpdatedBinding, UpdatedLocator, UpdatedFrame);
	}
	for (const UAnimGenOfflineGeneratorTrack* Track : Tracks)
	{
		if (!Track)
		{
			return false;
		}
		TestEqual(TEXT("All sibling tracks including the empty track share the target binding"), Track->MainMeshBinding.GetGuid(), UpdatedBinding);
		TestTrue(TEXT("All sibling tracks share the semantic target"), Track->MainMeshLocator == UpdatedLocator);
		TestTrue(TEXT("All sibling tracks share the animation frame"), Track->MainMeshToActor.Equals(UpdatedFrame));
	}
	for (const UAnimGenOfflineGeneratorSection* Section : Sections)
	{
		if (!Section)
		{
			return false;
		}
		TestEqual(TEXT("All sibling sections share the target binding"), Section->GetMainMeshBinding().GetGuid(), UpdatedBinding);
		TestTrue(TEXT("All sibling sections share the semantic target"), Section->GetMainMeshLocator() == UpdatedLocator);
		TestTrue(TEXT("All sibling sections share the animation frame"), Section->GetMainMeshToActor().Equals(UpdatedFrame));
	}
	TestTrue(TEXT("Target configuration is undoable"), GEditor->UndoTransaction());
	for (const UAnimGenOfflineGeneratorTrack* Track : Tracks)
	{
		if (!Track)
		{
			return false;
		}
		TestEqual(TEXT("Undo restores every track binding"), Track->MainMeshBinding.GetGuid(), OriginalBinding);
		TestTrue(TEXT("Undo restores every track locator"), Track->MainMeshLocator == OriginalLocator);
		TestTrue(TEXT("Undo restores every track frame"), Track->MainMeshToActor.Equals(FTransform::Identity));
	}
	for (const UAnimGenOfflineGeneratorSection* Section : Sections)
	{
		if (!Section)
		{
			return false;
		}
		TestEqual(TEXT("Undo restores every section binding"), Section->GetMainMeshBinding().GetGuid(), OriginalBinding);
		TestTrue(TEXT("Undo restores every section locator"), Section->GetMainMeshLocator() == OriginalLocator);
		TestTrue(TEXT("Undo restores every section frame"), Section->GetMainMeshToActor().Equals(FTransform::Identity));
	}
	return true;
}

// 1. Resolve a copied empty track against remapped component bindings and create a section.
// 2. Verify resolution is read only, authoring records the current binding, and ambiguous matches fail.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledEmptyTrackBindingTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.EmptyTrackBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledEmptyTrackBindingTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>());
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	FMovieSceneBindingReferences* References = static_cast<UMovieSceneSequence*>(Sequence.Get())->GetBindingReferences();
	if (!MovieScene || !References)
	{
		return false;
	}
	const FGuid ActorBinding = MovieScene->AddPossessable(TEXT("Character"), AActor::StaticClass());
	const FGuid CurrentBinding = MovieScene->AddPossessable(TEXT("MainBody"), USkeletalMeshComponent::StaticClass());
	FMovieScenePossessable* Possessable = MovieScene->FindPossessable(CurrentBinding);
	UAnimGenOfflineGeneratorTrack* Track = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(ActorBinding);
	if (!Possessable || !Track)
	{
		return false;
	}
	Possessable->SetParent(ActorBinding, MovieScene);
	FUniversalObjectLocator ObjectLocator;
	ObjectLocator.AddFragment<FAnimGenOfflineComponentLocator>(MainBodyLocator());
	References->AddBinding(CurrentBinding, MoveTemp(ObjectLocator));
	const FGuid OldBinding = FGuid::NewGuid();
	Track->MainMeshBinding = UE::MovieScene::FRelativeObjectBindingID(OldBinding);
	Track->MainMeshLocator = MainBodyLocator();
	const bool bWasDirty = Sequence->GetPackage()->IsDirty();
	TestEqual(TEXT("An empty copied track resolves the remapped semantic component"), Track->ResolveMainMeshBinding().GetGuid(), CurrentBinding);
	TestEqual(TEXT("Resolving the empty track does not dirty the sequence"), Sequence->GetPackage()->IsDirty(), bWasDirty);
	TestEqual(TEXT("Resolving the empty track does not mutate serialized state"), Track->MainMeshBinding.GetGuid(), OldBinding);
	UAnimGenOfflineGeneratorSection* Section = Cast<UAnimGenOfflineGeneratorSection>(Track->CreateNewSection());
	if (!Section)
	{
		return false;
	}
	TestEqual(TEXT("New sections use the current semantic binding"), Section->GetMainMeshBinding().GetGuid(), CurrentBinding);
	TestEqual(TEXT("Authoring a section records the current binding on the track"), Track->MainMeshBinding.GetGuid(), CurrentBinding);
	const FGuid AmbiguousBinding = MovieScene->AddPossessable(TEXT("DuplicateBody"), USkeletalMeshComponent::StaticClass());
	FMovieScenePossessable* AmbiguousPossessable = MovieScene->FindPossessable(AmbiguousBinding);
	if (!AmbiguousPossessable)
	{
		return false;
	}
	AmbiguousPossessable->SetParent(ActorBinding, MovieScene);
	FUniversalObjectLocator AmbiguousLocator;
	AmbiguousLocator.AddFragment<FAnimGenOfflineComponentLocator>(MainBodyLocator());
	References->AddBinding(AmbiguousBinding, MoveTemp(AmbiguousLocator));
	TestFalse(TEXT("Ambiguous semantic bindings require repair"), Track->ResolveMainMeshBinding().IsValid());
	return true;
}

namespace UE::AnimGenOffline
{
	// 1. Duplicate a Blueprint favorite to disk and reopen it through a fresh package.
	// 2. Verify Blueprint class, mesh, and rig settings survive duplication and reopening.
	// 3. Release the reopened package reference and remove temporary saved files.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledFavoriteDuplicateTest,
		"Animation.AnimGenOffline.Core.Character.Assembled.FavoriteDuplicate",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineAssembledFavoriteDuplicateTest::RunTest(const FString& Parameters)
	{
		const FString TestId = TEXT("AssembledDuplicate_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> SourceGuard(NewObject<UAnimGenOfflineCharacterFavoriteAsset>());
		UAnimGenOfflineCharacterFavoriteAsset* SourceAsset = SourceGuard.Get();
		if (!SourceAsset)
		{
			return false;
		}
		SourceAsset->Favorite.FavoriteId = FName(*TestId);
		SourceAsset->Favorite.Name = TestId;
		SourceAsset->Favorite.Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		SourceAsset->Favorite.Settings.ActorClassPath = FSoftClassPath(AAnimGenOfflineCharacterTestActor::StaticClass());
		SourceAsset->Favorite.Settings.MainMesh = Tests::MainBodyLocator();
		SourceAsset->Favorite.Settings.PoseGeneratorClass = FSoftClassPath(TEXT("/Script/TestGenerator.PoseGenerator"));
		const FAnimGenOfflineCharacterSettings OriginalSettings = SourceAsset->Favorite.Settings;
		const FAnimGenOfflineCharacterSettings ExpectedSettings = OriginalSettings;
		const FString SaveDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/FavoriteDuplicate") / TestId);
		const FString SaveFilename = SaveDirectory / TEXT("FavoriteCopy.uasset");
		TStrongObjectPtr<UPackage> ReopenedPackage;
		IFileManager::Get().MakeDirectory(*SaveDirectory, true);
		ON_SCOPE_EXIT
		{
			UPackage* LoadedPackage = ReopenedPackage.Get();
			if (LoadedPackage)
			{
				ResetLoaders(LoadedPackage);
			}
			ReopenedPackage.Reset();
			IFileManager::Get().Delete(*SaveFilename, false, true);
			IFileManager::Get().DeleteDirectory(*SaveDirectory, false, false);
		};
		FAnimGenOfflineRegistry Registry;
		FAnimGenOfflineCharacterFavoriteStore Store(Registry);
		const FAssetData SourceData(SourceAsset);
		Store.LoadAssets(MakeArrayView(&SourceData, 1));
		Store.PrepareFavoriteFile = [](const FString&, FText&)
		{
			return true;
		};
		Store.SaveFavoriteFile = [&SaveFilename](UAnimGenOfflineCharacterFavoriteAsset& Asset)
		{
			FSavePackageArgs SaveArguments;
			SaveArguments.TopLevelFlags = RF_Public | RF_Standalone;
			SaveArguments.SaveFlags = SAVE_NoError;
			const bool bSaved = UPackage::SavePackage(Asset.GetPackage(), &Asset, *SaveFilename, SaveArguments);
			return FAnimGenOfflineCharacterFavoriteSaveResult{bSaved, bSaved ? FText::GetEmpty() : FText::FromString(TEXT("The duplicated favorite could not be serialized."))};
		};
		ON_SCOPE_EXIT
		{
			for (const FAnimGenOfflineStoredCharacterFavorite& Favorite : Store.GetFavorites())
			{
				UAnimGenOfflineCharacterFavoriteAsset* SavedAsset = Favorite.Asset.Get();
				if (!SavedAsset || SavedAsset == SourceAsset)
				{
					continue;
				}
				FAssetRegistryModule::AssetDeleted(SavedAsset);
				SavedAsset->GetPackage()->SetDirtyFlag(false);
				SavedAsset->MarkAsGarbage();
			}
		};
		FAnimGenOfflineCharacterFavorite Duplicate = SourceAsset->Favorite;
		Duplicate.FavoriteId = FName(*(TestId + TEXT("Copy")));
		Duplicate.Name += TEXT(" Copy");
		const FAnimGenOfflineCharacterFavoriteSaveResult Result = Store.DuplicateFavorite(SourceAsset->Favorite.FavoriteId, Duplicate);
		if (!Result.bSaved)
		{
			AddError(Result.Error.ToString());
			return false;
		}
		UAnimGenOfflineCharacterFavoriteAsset* DuplicatedAsset = Store.LoadFavoriteAsset(Duplicate.FavoriteId);
		if (!DuplicatedAsset)
		{
			return false;
		}
		TestTrue(TEXT("Duplicating a Blueprint favorite stores Blueprint default options"), DuplicatedAsset->Favorite.Settings == ExpectedSettings);
		TestTrue(TEXT("Duplication preserves source settings"), SourceAsset->Favorite.Settings == OriginalSettings);
		ReopenedPackage.Reset(CreatePackage(*(TEXT("/Temp/FavoriteDuplicateReopened_") + TestId)));
		UPackage* LoadedPackage = ReopenedPackage.Get();
		if (!LoadedPackage || !LoadPackage(LoadedPackage, *SaveFilename, LOAD_ForDiff))
		{
			return false;
		}
		UAnimGenOfflineCharacterFavoriteAsset* ReopenedAsset = FindObject<UAnimGenOfflineCharacterFavoriteAsset>(LoadedPackage, *DuplicatedAsset->GetName());
		if (!ReopenedAsset)
		{
			return false;
		}
		TestTrue(TEXT("Reopened favorites retain Blueprint default options"), ReopenedAsset->Favorite.Settings == ExpectedSettings);
		return true;
	}

}

// 1. Inspect an actor, reuse settings, replace components and actors, then cancel after destruction.
// 2. Verify mesh choices, replacement identity, and cancellation.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledPreparationLifecycleTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.PreparationLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledPreparationLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	AActor* Actor = Fixture.Actor.Get();
	UWorld* World = Fixture.PreviewScene.GetWorld();
	if (!Actor || !World)
	{
		return false;
	}
	FAnimGenOfflineCharacterSettings Settings;
	Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
	Settings.ActorClassPath = FSoftClassPath(AActor::StaticClass());
	Settings.MainMesh = MainBodyLocator();
	FAnimGenOfflinePreparedCharacter Prepared;
	if (!TestTrue(TEXT("Existing character setup succeeds"), Prepared.PrepareExisting(*Actor, Settings)))
	{
		return false;
	}
	TestTrue(TEXT("Constructed meshes are ready"), Prepared.GetState() == EAnimGenOfflinePreparationState::Ready);
	TestEqual(TEXT("Ready state exposes the skeletal components"), Prepared.GetMeshChoices().Num(), 2);
	Prepared.Refresh();
	TestTrue(TEXT("Refreshing keeps the actor ready"), Prepared.GetState() == EAnimGenOfflinePreparationState::Ready);
	if (!TestTrue(TEXT("Stored settings can be reused"), Prepared.PrepareExisting(*Actor, Prepared.GetSettings())))
	{
		return false;
	}
	TestTrue(TEXT("Repreparation preserves stored settings"), Prepared.GetSettings() == Settings);
	USkeletalMeshComponent* MainMesh = MainBodyLocator().ResolveComponent(*Actor);
	if (!MainMesh)
	{
		return false;
	}
	TMap<UObject*, UObject*> ReplacedComponents;
	ReplacedComponents.Add(MainMesh, MainMesh);
	FCoreUObjectDelegates::OnObjectsReplaced.Broadcast(ReplacedComponents);
	Prepared.Refresh();
	TestTrue(TEXT("Component reinstancing refreshes the live actor"), Prepared.GetState() == EAnimGenOfflinePreparationState::Ready);
	AActor* ReplacementActor = SpawnAssembledTestActor(*World, Fixture.Mesh.Get());
	if (!ReplacementActor)
	{
		return false;
	}
	TMap<UObject*, UObject*> ReplacedActors;
	ReplacedActors.Add(Actor, ReplacementActor);
	FCoreUObjectDelegates::OnObjectsReplaced.Broadcast(ReplacedActors);
	Prepared.Refresh();
	TestTrue(TEXT("The replacement actor becomes ready"), Prepared.GetState() == EAnimGenOfflinePreparationState::Ready);
	TestTrue(TEXT("Setup follows the replacement actor"), Prepared.GetActor() == ReplacementActor);
	World->DestroyActor(ReplacementActor);
	Prepared.Cancel();
	TestNull(TEXT("Cancellation releases the actor"), Prepared.GetActor());
	TestTrue(TEXT("Cancellation clears mesh choices"), Prepared.GetMeshChoices().IsEmpty());
	return true;
}

namespace UE::AnimGenOffline
{
	// 1. Prepare and adopt a placed character with configured tick groups.
	// 2. Verify adoption preserves the existing actor, placement, tick groups, and chosen Main Mesh.
	IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineSelectedActorTickAdoptionTest,
		"Animation.AnimGenOffline.Core.Character.Assembled.SelectedActorTickAdoption",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	void FAnimGenOfflineSelectedActorTickAdoptionTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
	{
		OutBeautifiedNames.Add(TEXT("Assembled"));
		OutTestCommands.Add(TEXT("Assembled"));
	}

	bool FAnimGenOfflineSelectedActorTickAdoptionTest::RunTest(const FString& Parameters)
	{
		using namespace Tests;
		FAssembledCharacterFixture Fixture;
		if (!Fixture.Initialize(*this))
		{
			return false;
		}
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		if (!UserState)
		{
			return false;
		}
		TArray<uint8> SavedUserState;
		FObjectWriter Snapshot(UserState, SavedUserState, false, false, false);
		const FString UsageFilename = FPaths::CreateTempFilename(*(FPaths::ProjectIntermediateDir() / TEXT("AnimGenOffline/Tests")), TEXT("TickAdoptionUsage"), TEXT(".json"));
		const TSharedRef<FAnimGenOfflineCharacterFavoriteUsageStore> UsageStore = MakeShared<FAnimGenOfflineCharacterFavoriteUsageStore>(UsageFilename);
		ON_SCOPE_EXIT
		{
			FObjectReader Restore(UserState, SavedUserState);
			UserState->SaveConfig();
			IFileManager::Get().Delete(*UsageFilename, false);
		};
		FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_SelectedActorTickAdoption"));
		const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
		UWorld* World = Sequencer ? FAnimGenOfflineEditorHelpers::GetSequencerWorld(*Sequencer) : nullptr;
		USkeletalMesh* MeshAsset = Fixture.Mesh.Get();
		UEditorEngine* Editor = GEditor;
		if (!Editor)
		{
			AddError(TEXT("Selected actor adoption requires an editor instance."));
			return false;
		}
		USelection* ActorSelection = Editor->GetSelectedActors();
		if (!Sequencer || !World || !MeshAsset || !ActorSelection)
		{
			AddError(TEXT("Selected actor adoption requires an editor world, sequence, mesh and actor selection."));
			return false;
		}
		TArray<AActor*> SelectedActors;
		ActorSelection->GetSelectedObjects(SelectedActors);
		TArray<TWeakObjectPtr<AActor>> OriginalSelection;
		OriginalSelection.Reserve(SelectedActors.Num());
		for (AActor* SelectedActor : SelectedActors)
		{
			OriginalSelection.Add(SelectedActor);
		}
		const FAnimGenOfflineComponentLocator MainLocator = MainBodyLocator();
		AActor* Actor = SpawnAssembledTestActor(*World, MeshAsset);
		if (!Actor)
		{
			AddError(TEXT("The selected actor fixture could not spawn its character."));
			return false;
		}
		ON_SCOPE_EXIT
		{
			Sequence.Close();
			if (GEditor)
			{
				GEditor->SelectNone(false, true, false);
				for (const TWeakObjectPtr<AActor>& SelectedActor : OriginalSelection)
				{
					AActor* SelectionActor = SelectedActor.Get();
					if (SelectionActor)
					{
						GEditor->SelectActor(SelectionActor, true, false, true);
					}
				}
				GEditor->NoteSelectionChange();
			}
			if (IsValid(Actor))
			{
				World->DestroyActor(Actor);
			}
		};
		Actor->SetActorTransform(FTransform(FRotator(0.0, 37.0, 0.0), FVector(300.0, -200.0, 50.0), FVector(1.25)));
		const FTransform OriginalTransform = Actor->GetActorTransform();
		USkeletalMeshComponent* MainMesh = MainLocator.ResolveComponent(*Actor);
		if (!MainMesh)
		{
			AddError(TEXT("The selected actor fixture requires a Main Mesh."));
			return false;
		}
		MainMesh->PrimaryComponentTick.TickGroup = TG_PostPhysics;
		MainMesh->PrimaryComponentTick.EndTickGroup = TG_PostUpdateWork;
		Editor->SelectNone(false, true, false);
		Editor->SelectActor(Actor, true, true, true);
		FAnimGenOfflineCharacterSettings Settings;
		Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		Settings.ActorClassPath = FSoftClassPath(Actor->GetClass());
		Settings.MainMesh = MainLocator;
		FAnimGenOfflinePreparedCharacter PreparedCharacter;
		if (!PreparedCharacter.PrepareExisting(*Actor, Settings))
		{
			AddError(PreparedCharacter.GetError().ToString());
			return false;
		}
		AActor* PreparedActor = PreparedCharacter.GetActor();
		USkeletalMeshComponent* PreparedMesh = PreparedActor ? MainLocator.ResolveComponent(*PreparedActor) : nullptr;
		if (!PreparedActor || !PreparedMesh)
		{
			AddError(TEXT("Actor adoption requires a prepared actor and Main Mesh."));
			return false;
		}
		TestTrue(TEXT("Actor adoption prepares the existing character"), PreparedActor == Actor);
		TestTrue(TEXT("Actor adoption inspects the existing Main Mesh"), PreparedMesh == MainMesh);
		TestTrue(TEXT("Preparation preserves the Main Mesh tick group"), MainMesh->PrimaryComponentTick.TickGroup == TG_PostPhysics);
		TestTrue(TEXT("Preparation preserves the Main Mesh end tick group"), MainMesh->PrimaryComponentTick.EndTickGroup == TG_PostUpdateWork);
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
		Input.PreparedActor = PreparedActor;
		Input.ExistingActor = Actor;
		Input.bAdoptExistingActor = true;
		Input.MainMesh = MainLocator;
		Input.bCreateSpline = false;
		Input.bCreateDefaultPoseGenerator = false;
		Input.bSetupLayeredControlRig = false;
		FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Creation;
		if (!FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Creation))
		{
			AddError(Input.Error.ToString());
			return false;
		}
		UAnimGenOfflineGeneratorSection* Section = Creation.GeneratorSection.Get();
		FAnimGenOfflineCharacterContext Context;
		FText Error;
		if (!Section || !FAnimGenOfflineCharacterContext::Resolve(*Section, *Sequencer, Context, Error))
		{
			AddError(Error.ToString());
			return false;
		}
		TestTrue(TEXT("Adoption binds the existing level actor"), Context.Actor.Get() == Actor);
		TestTrue(TEXT("Adoption binds the selected Main Mesh"), Context.MainMesh.Get() == MainMesh);
		TestTrue(TEXT("Adoption preserves actor placement"), Actor->GetActorTransform().Equals(OriginalTransform));
		TestFalse(TEXT("Adoption creates no spline"), Creation.bCreatedSpline);
		TestTrue(TEXT("Adoption preserves the Main Mesh tick group"), MainMesh->PrimaryComponentTick.TickGroup == TG_PostPhysics);
		TestTrue(TEXT("Adoption preserves the Main Mesh end tick group"), MainMesh->PrimaryComponentTick.EndTickGroup == TG_PostUpdateWork);
		return true;
	}

	// 1. Select each independent mesh through the real combo, then compile a leader and follower relationship.
	// 2. Verify component labels, target locators, optional rig diagnostics, and preservation of original pose drivers.
	// 3. Restore editor user state and destroy the dialog.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAnimationTargetSelectionTest,
		"Animation.AnimGenOffline.Core.Character.Assembled.AnimationTargetSelection",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineAnimationTargetSelectionTest::RunTest(const FString& Parameters)
	{
		using namespace Tests;
		FAssembledCharacterFixture Fixture;
		if (!Fixture.Initialize(*this))
		{
			return false;
		}
		USkeletalMesh* Mesh = Fixture.Mesh.Get();
		if (!Mesh)
		{
			return false;
		}
		const TStrongObjectPtr<UBlueprint> BlueprintGuard(CreateDefaultMeshBlueprint(*Mesh, "TargetAlpha", "TargetBeta"));
		UBlueprint* Blueprint = BlueprintGuard.Get();
		USimpleConstructionScript* ConstructionScript = Blueprint ? Blueprint->SimpleConstructionScript.Get() : nullptr;
		USCS_Node* AlphaNode = ConstructionScript ? ConstructionScript->FindSCSNode("TargetAlpha") : nullptr;
		USCS_Node* BetaNode = ConstructionScript ? ConstructionScript->FindSCSNode("TargetBeta") : nullptr;
		USkeletalMeshComponent* AlphaMesh = AlphaNode ? Cast<USkeletalMeshComponent>(AlphaNode->ComponentTemplate.Get()) : nullptr;
		USkeletalMeshComponent* BetaMesh = BetaNode ? Cast<USkeletalMeshComponent>(BetaNode->ComponentTemplate.Get()) : nullptr;
		UAnimGenOfflineEditorUserState* UserState = GetMutableDefault<UAnimGenOfflineEditorUserState>();
		UAnimGenOfflineEditorSettings* EditorSettings = GetMutableDefault<UAnimGenOfflineEditorSettings>();
		if (!Blueprint || !AlphaMesh || !BetaMesh || !UserState || !EditorSettings)
		{
			AddError(TEXT("Animation target selection requires Blueprint default components and editor settings."));
			return false;
		}
		FBoolProperty* SetupRigProperty = FindFProperty<FBoolProperty>(EditorSettings->GetClass(), "bSetupLayeredControlRigForNewCharacter");
		if (!SetupRigProperty)
		{
			AddError(TEXT("Animation target selection requires the Control Rig setup default."));
			return false;
		}
		TArray<uint8> SavedUserState;
		FObjectWriter Snapshot(UserState, SavedUserState, false, false, false);
		const bool bSavedSetupRig = SetupRigProperty->GetPropertyValue_InContainer(EditorSettings);
		ON_SCOPE_EXIT
		{
			SetupRigProperty->SetPropertyValue_InContainer(EditorSettings, bSavedSetupRig);
			FObjectReader Restore(UserState, SavedUserState);
			UserState->SaveConfig();
		};
		SetupRigProperty->SetPropertyValue_InContainer(EditorSettings, false);
		UserState->SetLastCharacterSettings(FAnimGenOfflineCharacterSettings());
		UserState->SetCharacterSourceMode(EAnimGenOfflineCharacterSourceMode::Blueprint);
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog);
		ON_SCOPE_EXIT
		{
			FSlateApplication::Get().RequestDestroyWindow(Dialog);
		};
		Dialog->Options.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		Dialog->Options.ActorClassPath = FSoftClassPath(Blueprint->GeneratedClass.Get());
		Dialog->Options.bSetupLayeredControlRig = false;
		Dialog->Options.MainMesh = FAnimGenOfflineComponentLocator();
		Dialog->PrepareCharacterSource();
		if (!Dialog->MainMeshCombo || !Dialog->Options.PreparedCharacter)
		{
			AddError(TEXT("Animation target selection requires a real target combo and prepared source."));
			return false;
		}
		if (!TestTrue(TEXT("Both independent skeletal meshes prepare successfully"),
			Dialog->Options.PreparedCharacter->GetState() == EAnimGenOfflinePreparationState::Ready))
		{
			AddError(Dialog->Options.PreparedCharacter->GetError().ToString());
			return false;
		}
		if (!TestEqual(TEXT("Both independent meshes appear in the target combo"), Dialog->CharacterMeshChoices.Num(), 2))
		{
			return false;
		}
		const TSharedPtr<FAnimGenOfflineCharacterMeshChoice> AlphaChoice = Dialog->CharacterMeshChoices[0];
		const TSharedPtr<FAnimGenOfflineCharacterMeshChoice> BetaChoice = Dialog->CharacterMeshChoices[1];
		if (!AlphaChoice || !BetaChoice)
		{
			AddError(TEXT("Both animation target entries require valid choices."));
			return false;
		}
		TestTrue(TEXT("Target diagnostics do not gate the Add request"), Dialog->IsOkEnabled());
		TestTrue(TEXT("An unresolved target explains why Add is disabled"), !Dialog->GetCharacterSourceStatusText().IsEmpty());
		TestFalse(TEXT("Targets using the same mesh asset retain distinct component labels"), AlphaChoice->Label.EqualTo(BetaChoice->Label));
		const TSharedPtr<FAnimGenOfflineCharacterMeshChoice> IndependentChoices[] = {AlphaChoice, BetaChoice};
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : IndependentChoices)
		{
			if (!Choice)
			{
				AddError(TEXT("Independent animation target choice expired."));
				return false;
			}
			TestTrue(TEXT("Each independent mesh is a valid generation target"), Choice->bCanGenerate);
			Dialog->MainMeshCombo->SetSelectedItem(Choice);
			TestTrue(TEXT("Real combo selection updates the Main Mesh locator"), Dialog->Options.MainMesh == Choice->Locator);
			Dialog->RefreshCharacterMeshChoices();
			TestTrue(TEXT("Refreshing preserves a manual Main Mesh choice"), Dialog->Options.MainMesh == Choice->Locator);
			TestTrue(TEXT("Real combo selection displays the selected component label"), Dialog->GetAnimationTargetText().EqualTo(Choice->Label));
			if (!TestTrue(TEXT("Either independent mesh enables Add Character"), Dialog->IsOkEnabled()))
			{
				AddError(Dialog->GetCharacterSourceStatusText().ToString());
			}
		}
		Dialog->Options.bSetupLayeredControlRig = true;
		Dialog->Options.RigSelection = EAnimGenOfflineRigSelection::Explicit;
		Dialog->Options.ControlRigAssetPath.Reset();
		Dialog->RefreshCharacterRigSelection();
		TestTrue(TEXT("Optional Control Rig selection allows confirmation with a usable mesh"), Dialog->IsOkEnabled());
		TestTrue(TEXT("An empty explicit rig selection is informational"),
			Dialog->GetCharacterRigStatusSeverity() == SAnimGenOfflineAddCharacterDialog::ECharacterRigStatusSeverity::Information);
		TestTrue(TEXT("An unresolved optional rig has an actionable selection prompt"),
			Dialog->CharacterRigStatus.ToString().Contains(TEXT("Select a Control Rig asset")));
		Dialog->Options.bSetupLayeredControlRig = false;
		Dialog->RefreshCharacterRigSelection();
		TestTrue(TEXT("Disabling optional Control Rig setup restores Add for the selected mesh"), Dialog->IsOkEnabled());
		TestTrue(TEXT("Disabling optional Control Rig setup clears its target status"), Dialog->GetCharacterSourceStatusText().IsEmpty());
		TestNull(TEXT("Independent target selection preserves the first mesh pose driver"), AlphaMesh->LeaderPoseComponent.Get());
		TestNull(TEXT("Independent target selection preserves the second mesh pose driver"), BetaMesh->LeaderPoseComponent.Get());

		BetaMesh->SetLeaderPoseComponent(AlphaMesh);
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		Dialog->Options.ActorClassPath = FSoftClassPath(Blueprint->GeneratedClass.Get());
		Dialog->Options.MainMesh = FAnimGenOfflineComponentLocator();
		Dialog->AutomaticallySelectedMainMesh = FAnimGenOfflineComponentLocator();
		Dialog->PrepareCharacterSource();
		if (!Dialog->Options.PreparedCharacter)
		{
			AddError(TEXT("Leader and follower selection requires a prepared source."));
			return false;
		}
		AActor* PreparedActor = Dialog->Options.PreparedCharacter->GetActor();
		if (!PreparedActor)
		{
			AddError(Dialog->Options.PreparedCharacter->GetError().ToString());
			return false;
		}
		USkeletalMeshComponent* PreparedAlphaMesh = FindObject<USkeletalMeshComponent>(PreparedActor, TEXT("TargetAlpha"));
		USkeletalMeshComponent* PreparedBetaMesh = FindObject<USkeletalMeshComponent>(PreparedActor, TEXT("TargetBeta"));
		if (!PreparedAlphaMesh || !PreparedBetaMesh)
		{
			AddError(TEXT("The prepared source requires both named skeletal mesh components."));
			return false;
		}
		TestTrue(TEXT("A true leader and follower pair automatically selects the leader"),
			Dialog->Options.MainMesh.ResolveComponent(*PreparedActor) == PreparedAlphaMesh);
		TestTrue(TEXT("The automatically selected leader enables Add Character"), Dialog->IsOkEnabled());
		TSharedPtr<FAnimGenOfflineCharacterMeshChoice> FollowerChoice;
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : Dialog->CharacterMeshChoices)
		{
			if (Choice && Choice->Locator.ResolveComponent(*PreparedActor) == PreparedBetaMesh)
			{
				FollowerChoice = Choice;
				break;
			}
		}
		if (!FollowerChoice)
		{
			AddError(TEXT("The target combo must retain the follower with its rejection reason."));
			return false;
		}
		TestFalse(TEXT("A follower cannot receive independent generated animation"), FollowerChoice->bCanGenerate);
		const TWeakObjectPtr<USkinnedMeshComponent> OriginalPreparedLeader = PreparedBetaMesh->LeaderPoseComponent;
		Dialog->MainMeshCombo->SetSelectedItem(FollowerChoice);
		TestTrue(TEXT("An explicit follower choice remains selected for its diagnostic"), Dialog->Options.MainMesh == FollowerChoice->Locator);
		TestTrue(TEXT("An explicit follower can be confirmed for authoritative creation validation"), Dialog->IsOkEnabled());
		TestTrue(TEXT("The selected follower displays its actionable rejection reason"),
			!FollowerChoice->Error.IsEmpty() && Dialog->GetCharacterSourceStatusText().EqualTo(FollowerChoice->Error));
		TestTrue(TEXT("Follower selection preserves the original actor pose relationship"), BetaMesh->LeaderPoseComponent.Get() == AlphaMesh);
		TestTrue(TEXT("Follower selection preserves the prepared actor pose relationship"), PreparedBetaMesh->LeaderPoseComponent == OriginalPreparedLeader);
		TestNull(TEXT("Follower selection does not assign a driver to the original leader"), AlphaMesh->LeaderPoseComponent.Get());
		TestNull(TEXT("Follower selection does not assign a driver to the prepared leader"), PreparedAlphaMesh->LeaderPoseComponent.Get());
		return true;
	}

	// 1. Restore a Blueprint preset after its target is removed, with two replacements and later with no remaining meshes.
	// 2. Verify the saved locator persists and blocks Add until an explicit replacement submits one request.
	// 3. Destroy the dialog after checking missing target diagnostics and invalid replacement choices.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineMissingPresetTargetTest,
		"Animation.AnimGenOffline.Core.Character.Assembled.MissingPresetTarget",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineMissingPresetTargetTest::RunTest(const FString& Parameters)
	{
		using namespace Tests;
		FAssembledCharacterFixture Fixture;
		if (!Fixture.Initialize(*this))
		{
			return false;
		}
		USkeletalMesh* Mesh = Fixture.Mesh.Get();
		if (!Mesh)
		{
			return false;
		}
		const TStrongObjectPtr<UBlueprint> BlueprintGuard(CreateDefaultMeshBlueprint(*Mesh, "MainBody", "SecondaryMesh"));
		UBlueprint* Blueprint = BlueprintGuard.Get();
		USimpleConstructionScript* ConstructionScript = Blueprint ? Blueprint->SimpleConstructionScript.Get() : nullptr;
		USCS_Node* RootNode = ConstructionScript ? ConstructionScript->FindSCSNode("CharacterRoot") : nullptr;
		USCS_Node* MainBodyNode = ConstructionScript ? ConstructionScript->FindSCSNode("MainBody") : nullptr;
		if (!Blueprint || !Blueprint->GeneratedClass || !ConstructionScript || !RootNode || !MainBodyNode)
		{
			AddError(TEXT("Missing preset targets require Blueprint default components."));
			return false;
		}
		int32 NumAddRequests = 0;
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog)
			.OnAddCharacter(SAnimGenOfflineAddCharacterDialog::FOnAddCharacter::CreateLambda(
				[&NumAddRequests](const FAnimGenOfflineAddCharacterOptions& ConfirmedOptions)
				{
					++NumAddRequests;
					return false;
				}));
		ON_SCOPE_EXIT
		{
			FSlateApplication::Get().RequestDestroyWindow(Dialog);
		};
		FAnimGenOfflineCharacterSettings SavedSettings;
		SavedSettings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		SavedSettings.ActorClassPath = FSoftClassPath(Blueprint->GeneratedClass.Get());
		SavedSettings.bSetupLayeredControlRig = false;
		Dialog->ApplyCharacterSettings(SavedSettings);
		TestTrue(TEXT("Multiple meshes prefer the named Main Body"), Dialog->Options.MainMesh == MainBodyLocator());
		TestTrue(TEXT("The original preset target is supported"), Dialog->IsCharacterSourceReady());
		SavedSettings = Dialog->CaptureCharacterSettings();

		ConstructionScript->RemoveNodeAndPromoteChildren(MainBodyNode);
		USCS_Node* ReplacementNode = ConstructionScript->CreateNode(USkeletalMeshComponent::StaticClass(), "Body");
		USkeletalMeshComponent* ReplacementTemplate = ReplacementNode ? Cast<USkeletalMeshComponent>(ReplacementNode->ComponentTemplate.Get()) : nullptr;
		if (!ReplacementNode || !ReplacementTemplate)
		{
			AddError(TEXT("The modified Blueprint requires a replacement mesh component."));
			return false;
		}
		ReplacementTemplate->SetSkeletalMeshAsset(Mesh);
		RootNode->AddChildNode(ReplacementNode);
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		Dialog->ApplyCharacterSettings(SavedSettings);
		TestEqual(TEXT("The modified Blueprint retains two replacement choices"), Dialog->CharacterMeshChoices.Num(), 2);
		TestTrue(TEXT("Applying the preset preserves its removed target"), Dialog->Options.MainMesh == SavedSettings.MainMesh);
		TestTrue(TEXT("The removed target displays an actionable diagnostic"),
			Dialog->GetCharacterSourceStatusText().ToString().Contains(TEXT("Saved animation target no longer exists")));
		TestFalse(TEXT("A missing preset target cannot show full verification"), Dialog->GetValidationSuccessVisibility() == EVisibility::Visible);
		TestFalse(TEXT("The removed preset target blocks Add Character"), Dialog->IsOkEnabled());
		Dialog->OnOkClicked();
		TestEqual(TEXT("Blocked Add does not submit a request"), NumAddRequests, 0);
		Dialog->RefreshCharacterMeshChoices();
		TestTrue(TEXT("Repeated refresh preserves the removed target"), Dialog->Options.MainMesh == SavedSettings.MainMesh);
		if (!Dialog->MainMeshCombo)
		{
			AddError(TEXT("The removed preset target requires a replacement dropdown."));
			return false;
		}
		const TSharedRef<FAnimGenOfflineCharacterMeshChoice> UnstableChoice = MakeShared<FAnimGenOfflineCharacterMeshChoice>();
		UnstableChoice->Label = FText::FromString(TEXT("Unstable component"));
		Dialog->CharacterMeshChoices.Add(UnstableChoice);
		Dialog->MainMeshCombo->RefreshOptions();
		Dialog->MainMeshCombo->SetSelectedItem(UnstableChoice);
		TestTrue(TEXT("An entry without component identity preserves the missing target"), Dialog->Options.MainMesh == SavedSettings.MainMesh);
		TestFalse(TEXT("An entry without component identity cannot enable Add"), Dialog->IsOkEnabled());
		Dialog->RefreshCharacterMeshChoices();

		FAnimGenOfflineComponentLocator ReplacementTarget;
		ReplacementTarget.ComponentPath.Add("Body");
		TSharedPtr<FAnimGenOfflineCharacterMeshChoice> ReplacementChoice;
		for (const TSharedPtr<FAnimGenOfflineCharacterMeshChoice>& Choice : Dialog->CharacterMeshChoices)
		{
			if (Choice && Choice->Locator == ReplacementTarget)
			{
				ReplacementChoice = Choice;
				break;
			}
		}
		if (!Dialog->MainMeshCombo || !ReplacementChoice)
		{
			AddError(TEXT("The removed target requires a selectable replacement."));
			return false;
		}
		Dialog->MainMeshCombo->SetSelectedItem(ReplacementChoice);
		TestTrue(TEXT("The combo explicitly replaces the missing target"), Dialog->Options.MainMesh == ReplacementChoice->Locator);
		TestTrue(TEXT("The replacement target is supported"), Dialog->IsCharacterSourceReady());
		TestTrue(TEXT("The replacement clears the diagnostic"), Dialog->GetCharacterSourceStatusText().IsEmpty());
		TestTrue(TEXT("The replacement enables Add Character"), Dialog->IsOkEnabled());
		Dialog->OnOkClicked();
		TestEqual(TEXT("The repaired configuration submits one Add request"), NumAddRequests, 1);

		USCS_Node* SecondaryNode = ConstructionScript->FindSCSNode("SecondaryMesh");
		if (!SecondaryNode)
		{
			AddError(TEXT("The empty Blueprint case requires its secondary component."));
			return false;
		}
		ConstructionScript->RemoveNodeAndPromoteChildren(SecondaryNode);
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		Dialog->ApplyCharacterSettings(SavedSettings);
		Dialog->RefreshCharacterMeshChoices();
		TestTrue(TEXT("A sole skeletal mesh preserves a missing saved target"), Dialog->Options.MainMesh == SavedSettings.MainMesh);
		TestTrue(TEXT("Missing target diagnostics explain the required replacement"),
			Dialog->GetCharacterSourceStatusText().ToString().Contains(TEXT("Saved animation target no longer exists")));
		TestFalse(TEXT("A missing saved target blocks Add Character"), Dialog->IsOkEnabled());
		TestTrue(TEXT("A sole replacement remains selectable"), Dialog->GetAnimationTargetPickerVisibility() == EVisibility::Visible);
		TestTrue(TEXT("Settings capture preserves the missing target"), Dialog->CaptureCharacterSettings().MainMesh == SavedSettings.MainMesh);
		if (!Dialog->MainMeshCombo || Dialog->CharacterMeshChoices.Num() != 1 || !Dialog->CharacterMeshChoices[0])
		{
			AddError(TEXT("A missing target requires a selectable replacement component."));
			return false;
		}
		Dialog->MainMeshCombo->SetSelectedItem(Dialog->CharacterMeshChoices[0]);
		TestTrue(TEXT("Explicit replacement selects the sole mesh"), Dialog->Options.MainMesh == ReplacementTarget);
		TestTrue(TEXT("Explicit replacement clears the missing target diagnostic"), Dialog->GetCharacterSourceStatusText().IsEmpty());
		TestTrue(TEXT("Explicit replacement enables Add Character"), Dialog->IsOkEnabled());
		TestTrue(TEXT("A resolved sole target needs no dropdown"), Dialog->GetAnimationTargetPickerVisibility() == EVisibility::Collapsed);
		TestTrue(TEXT("Explicit replacement fills the mesh asset path"), Dialog->Options.SkeletalMeshPath == FSoftObjectPath(Mesh));
		Dialog->Options.MainMesh = SavedSettings.MainMesh;
		Dialog->SelectCharacterAsset(FAssetData(Blueprint));
		TestTrue(TEXT("Selecting a Blueprint replaces the stale target with its sole skeletal mesh"), Dialog->Options.MainMesh == ReplacementTarget);

		ConstructionScript->RemoveNodeAndPromoteChildren(ReplacementNode);
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		Dialog->ApplyCharacterSettings(SavedSettings);
		TestTrue(TEXT("A preset without remaining meshes retains its saved target"), Dialog->Options.MainMesh == SavedSettings.MainMesh);
		TestTrue(TEXT("A preset without replacement meshes explains its missing target"),
			Dialog->GetCharacterSourceStatusText().ToString().Contains(TEXT("Saved animation target no longer exists")));
		TestFalse(TEXT("A preset without replacement meshes blocks Add Character"), Dialog->IsOkEnabled());
		return true;
	}

	// 1. Apply Blueprint favorite settings to Blueprint defaults and refresh saved favorite settings.
	// 2. Verify class and mesh selection survive saving and refreshing.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledSourceIntentTest,
		"Animation.AnimGenOffline.Core.Character.Assembled.SourceIntent",
		EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FAnimGenOfflineAssembledSourceIntentTest::RunTest(const FString& Parameters)
	{
		using namespace Tests;
		const TStrongObjectPtr<USkeletalMesh> MeshGuard(LoadObject<USkeletalMesh>(nullptr, TestAssetPaths::MannyMesh));
		USkeletalMesh* Mesh = MeshGuard.Get();
		if (!Mesh)
		{
			return false;
		}
		const TStrongObjectPtr<UBlueprint> BlueprintGuard(CreateDefaultMeshBlueprint(*Mesh, "MainBody"));
		UBlueprint* Blueprint = BlueprintGuard.Get();
		if (!Blueprint || !Blueprint->GeneratedClass)
		{
			return false;
		}
		const TSharedRef<SAnimGenOfflineAddCharacterDialog> Dialog = SNew(SAnimGenOfflineAddCharacterDialog).AsyncInitialize(true);
		Dialog->bInitializing = false;
		Dialog->bAsyncInitialization = false;
		ON_SCOPE_EXIT
		{
			FSlateApplication::Get().RequestDestroyWindow(Dialog);
		};
		FAnimGenOfflineCharacterSettings SavedSettings;
		SavedSettings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
		SavedSettings.ActorClassPath = FSoftClassPath(Blueprint->GeneratedClass.Get());
		SavedSettings.MainMesh = MainBodyLocator();
		SavedSettings.bSetupLayeredControlRig = false;
		Dialog->ApplyCharacterSettings(SavedSettings);
		TestTrue(TEXT("Saved settings select Blueprint defaults"), Dialog->Options.Source == EAnimGenOfflineCharacterSource::ActorBlueprint);
		TestTrue(TEXT("Saved options prepare usable Blueprint defaults"), Dialog->IsCharacterSourceReady());
		TestTrue(TEXT("Settings capture retains the Blueprint class"), Dialog->CaptureCharacterSettings().ActorClassPath == SavedSettings.ActorClassPath);
		const FString PackageName = FAnimGenOfflineCharacterFavoriteStore::GetProjectFavoritePackagePath().ToString() +
			TEXT("/CF_AssembledSourceIntent_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UPackage* Package = CreatePackage(*PackageName);
		if (!Package)
		{
			return false;
		}
		const TStrongObjectPtr<UAnimGenOfflineCharacterFavoriteAsset> AssetGuard(NewObject<UAnimGenOfflineCharacterFavoriteAsset>(Package,
			*FPackageName::GetLongPackageAssetName(PackageName), RF_Public));
		UAnimGenOfflineCharacterFavoriteAsset* Asset = AssetGuard.Get();
		if (!Asset)
		{
			return false;
		}
		Asset->Favorite.FavoriteId = "AssembledSourceIntent";
		Asset->Favorite.Name = TEXT("Source Intent Test");
		Asset->Favorite.Settings = SavedSettings;
		FAnimGenOfflineRegistry Registry;
		Dialog->FavoriteStore = MakeShared<FAnimGenOfflineCharacterFavoriteStore>(Registry);
		FAssetRegistryModule::AssetCreated(Asset);
		ON_SCOPE_EXIT
		{
			FAssetRegistryModule::AssetDeleted(Asset);
		};
		const FAssetData FavoriteAssetData(Asset);
		Dialog->FavoriteStore->LoadAssets(MakeArrayView(&FavoriteAssetData, 1), false);
		if (Dialog->FavoriteStore->LoadFavoriteAsset(Asset->Favorite.FavoriteId) != Asset)
		{
			AddError(TEXT("The public favorite-loading API must find the source intent fixture."));
			return false;
		}
		Dialog->SynchronizeSavedFavoriteSettings(Asset->Favorite.FavoriteId);
		TestTrue(TEXT("Saved favorite refresh retains the selected class and mesh"),
			Dialog->Options.ActorClassPath == SavedSettings.ActorClassPath && Dialog->Options.MainMesh == SavedSettings.MainMesh);
		TestTrue(TEXT("Reading a Blueprint favorite preserves its serialized settings"), Asset->Favorite.Settings == SavedSettings);
		TestTrue(TEXT("Reading a Blueprint favorite creates no package changes"), !Package->IsDirty());
		Dialog->FavoriteStore.Reset();
		return true;
	}

}

// 1. Save, unload, and reload legacy and explicitly configured generator content.
// 2. Verify bindings, frame data, variations, provenance, and typed settings, then remove temporary files.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineAssembledPersistenceTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.ScenePersistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineAssembledPersistenceTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline::Tests;
	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString PackageRoot = TEXT("/Temp/Automation/CharacterPersistence/") + TestId + TEXT("/");
	const FString TestDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/CharacterPersistence") / TestId) + TEXT("/");
	const FString PackageName = PackageRoot + TEXT("Characters");
	const FString Filename = TestDirectory + TEXT("Characters.uasset");
	IFileManager::Get().MakeDirectory(*TestDirectory, true);
	ON_SCOPE_EXIT
	{
		if (UPackage* LoadedPackage = FindPackage(nullptr, *PackageName))
		{
			LoadedPackage->SetDirtyFlag(false);
			const TArray<UPackage*> PackagesToUnload{LoadedPackage};
			UPackageTools::FUnloadPackageParams UnloadParameters(PackagesToUnload);
			UnloadParameters.bResetTransBuffer = false;
			UPackageTools::UnloadPackages(UnloadParameters);
		}
		IFileManager::Get().Delete(*Filename, false, true);
		IFileManager::Get().DeleteDirectory(*TestDirectory, false, false);
	};
	UPackage* Package = CreatePackage(*PackageName);
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(Package, "Characters", RF_Public | RF_Standalone));
	Sequence->Initialize();
	UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return false;
	}
	const FGuid ActorBinding = MovieScene->AddPossessable(TEXT("LegacyCharacter"), AActor::StaticClass());
	UAnimGenOfflineGeneratorTrack* LegacyTrack = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(ActorBinding);
	if (!LegacyTrack)
	{
		return false;
	}
	UAnimGenOfflineGeneratorSection* LegacySection = Cast<UAnimGenOfflineGeneratorSection>(LegacyTrack->CreateNewSection());
	if (!LegacySection)
	{
		return false;
	}
	LegacyTrack->UMovieSceneTrack::AddSection(*LegacySection);
	LegacySection->SetRange(TRange<FFrameNumber>(100, 1100));
	LegacySection->SetSourceCharacterFavoriteId("LegacyFavoriteIdentity");
	FAnimGenOfflineFrameData Data(2, {"root"}, FFrameRate(30, 1));
	Data.SetBoneTransform(1, 0, FTransform(FVector(42.0, 0.0, 0.0)));
	TArray<FAnimGenOfflineGeneratedVariation> Variations;
	FAnimGenOfflineGeneratedVariation& Variation = Variations.AddDefaulted_GetRef();
	Variation.FrameData = Data;
	Variation.BatchSeed = 321;
	LegacySection->SetGeneratedVariations(MoveTemp(Variations), 0);
	const FGuid ConfiguredBinding = MovieScene->AddPossessable(TEXT("ConfiguredCharacter"), AActor::StaticClass());
	const FGuid ComponentBinding = MovieScene->AddPossessable(TEXT("MainBody"), USkeletalMeshComponent::StaticClass());
	FMovieScenePossessable* ComponentPossessable = MovieScene->FindPossessable(ComponentBinding);
	FMovieSceneBindingReferences* References = static_cast<UMovieSceneSequence*>(Sequence.Get())->GetBindingReferences();
	UAnimGenOfflineGeneratorTrack* ConfiguredTrack = MovieScene->AddTrack<UAnimGenOfflineGeneratorTrack>(ConfiguredBinding);
	if (!ComponentPossessable || !References || !ConfiguredTrack)
	{
		return false;
	}
	ComponentPossessable->SetParent(ConfiguredBinding, MovieScene);
	FUniversalObjectLocator ObjectLocator;
	ObjectLocator.AddFragment<FAnimGenOfflineComponentLocator>(MainBodyLocator());
	References->AddBinding(ComponentBinding, MoveTemp(ObjectLocator));
	UAnimGenOfflineGeneratorSection* ConfiguredSection = Cast<UAnimGenOfflineGeneratorSection>(ConfiguredTrack->CreateNewSection());
	if (!ConfiguredSection)
	{
		return false;
	}
	ConfiguredTrack->UMovieSceneTrack::AddSection(*ConfiguredSection);
	ConfiguredSection->ConfigureMainMesh(ComponentBinding, MainBodyLocator(), FTransform(FVector(0.0, 0.0, 80.0)));
	FAnimGenOfflineCharacterSettings Settings;
	Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
	Settings.MainMesh = MainBodyLocator();
	ConfiguredTrack->CharacterSettings.InitializeAs<FAnimGenOfflineCharacterSettings>(Settings);
	ConfiguredSection->CharacterSettings.InitializeAs<FAnimGenOfflineCharacterSettings>(Settings);
	FSavePackageArgs SaveArguments;
	SaveArguments.TopLevelFlags = RF_Public | RF_Standalone;
	if (!UPackage::SavePackage(Package, Sequence.Get(), *Filename, SaveArguments))
	{
		AddError(TEXT("The character fixture package could not be saved."));
		return false;
	}
	Package->SetDirtyFlag(false);
	const TWeakObjectPtr<ULevelSequence> OldSequence = Sequence.Get();
	Sequence.Reset();
	const TArray<UPackage*> PackagesToUnload{Package};
	UPackageTools::FUnloadPackageParams UnloadParameters(PackagesToUnload);
	UnloadParameters.bResetTransBuffer = false;
	if (!UPackageTools::UnloadPackages(UnloadParameters))
	{
		AddError(UnloadParameters.OutErrorMessage.ToString());
		return false;
	}
	TestFalse(TEXT("Persistence validation actually unloads the original sequence"), OldSequence.IsValid());
	Package = LoadPackage(nullptr, *PackageName, LOAD_None);
	ULevelSequence* Reloaded = Package ? FindObject<ULevelSequence>(Package, TEXT("Characters")) : nullptr;
	if (!Package || !Reloaded)
	{
		AddError(TEXT("The character fixture package could not be reopened."));
		return false;
	}
	Sequence.Reset(Reloaded);
	MovieScene = Reloaded->GetMovieScene();
	if (!MovieScene)
	{
		return false;
	}
	const FMovieSceneBinding* LegacyBinding = MovieScene->FindBinding(ActorBinding);
	const FMovieSceneBinding* ExplicitBinding = MovieScene->FindBinding(ConfiguredBinding);
	LegacyTrack = LegacyBinding && !LegacyBinding->GetTracks().IsEmpty() ? Cast<UAnimGenOfflineGeneratorTrack>(LegacyBinding->GetTracks()[0]) : nullptr;
	ConfiguredTrack = ExplicitBinding && !ExplicitBinding->GetTracks().IsEmpty() ? Cast<UAnimGenOfflineGeneratorTrack>(ExplicitBinding->GetTracks()[0]) : nullptr;
	LegacySection = LegacyTrack && !LegacyTrack->GetAllSections().IsEmpty() ? Cast<UAnimGenOfflineGeneratorSection>(LegacyTrack->GetAllSections()[0]) : nullptr;
	ConfiguredSection = ConfiguredTrack && !ConfiguredTrack->GetAllSections().IsEmpty() ? Cast<UAnimGenOfflineGeneratorSection>(ConfiguredTrack->GetAllSections()[0]) : nullptr;
	if (!LegacySection || !ConfiguredSection)
	{
		return false;
	}
	TestFalse(TEXT("Reopening legacy content does not migrate its target bindings"), LegacySection->HasExplicitMainMesh());
	TestEqual(TEXT("Legacy favorite identity survives save and reopen"), LegacySection->GetSourceCharacterFavoriteId(), FName("LegacyFavoriteIdentity"));
	TestEqual(TEXT("Legacy keyed section range survives save and reopen"), LegacySection->GetRange().GetLowerBoundValue(), FFrameNumber(100));
	TestEqual(TEXT("Legacy generated variations survive save and reopen"), LegacySection->GetNumGeneratedVariations(), 1);
	const FAnimGenOfflineFrameData& ReloadedData = LegacySection->GetFrameData();
	if (!ReloadedData.IsValid() || ReloadedData.GetNumFrames() != 2 || ReloadedData.GetNumBones() != 1)
	{
		AddError(TEXT("Legacy frame data must retain its original frame and bone counts."));
		return false;
	}
	TestEqual(TEXT("Legacy frame motion survives save and reopen"), ReloadedData.GetTransformForBone(1, 0).GetTranslation().X, 42.0);
	TestEqual(TEXT("Explicit component binding survives save and reopen"), ConfiguredSection->GetMainMeshBinding().GetGuid(), ComponentBinding);
	const FAnimGenOfflineCharacterSettings* ReloadedSettings = ConfiguredSection->CharacterSettings.GetPtr<FAnimGenOfflineCharacterSettings>();
	TestTrue(TEXT("Sequence-owned typed configuration survives save and reopen"), ReloadedSettings && *ReloadedSettings == Settings);
	TestFalse(TEXT("Loading either scene format does not dirty the package"), Package->IsDirty());
	return true;
}

// 1. Create Blueprint default characters from an actor with instance payloads, first without and then with an explicit rig.
// 2. Verify standard spawnable playback, class default components, valid drivers, and no instance data or reconstruction warning.
// 3. Delete both created characters after validating their sequence structure.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAnimGenOfflineBlueprintDefaultsCreationTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.BlueprintDefaultsCreation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FAnimGenOfflineBlueprintDefaultsCreationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	UWorld* World = Fixture.PreviewScene.GetWorld();
	USkeletalMesh* Mesh = Fixture.Mesh.Get();
	if (!World || !Mesh)
	{
		return false;
	}
	const TStrongObjectPtr<UBlueprint> BlueprintGuard(FKismetEditorUtilities::CreateBlueprint(
		AAnimGenOfflineCharacterTestActor::StaticClass(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), "DefaultCreationBlueprint"), BPTYPE_Normal));
	UBlueprint* Blueprint = BlueprintGuard.Get();
	if (!Blueprint)
	{
		return false;
	}
	FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
	UClass* ActorClass = Blueprint->GeneratedClass.Get();
	AAnimGenOfflineCharacterTestActor* DefaultActor = ActorClass ? Cast<AAnimGenOfflineCharacterTestActor>(ActorClass->GetDefaultObject()) : nullptr;
	USkeletalMeshComponent* DefaultBody = DefaultActor ? DefaultActor->MainBody.Get() : nullptr;
	if (!ActorClass || !DefaultActor || !DefaultBody)
	{
		AddError(TEXT("Blueprint default creation requires a compiled actor and mesh fixtures."));
		return false;
	}
	DefaultBody->SetSkeletalMeshAsset(Mesh);
	AAnimGenOfflineCharacterTestActor* SourceActor = World->SpawnActor<AAnimGenOfflineCharacterTestActor>(ActorClass);
	if (!SourceActor)
	{
		return false;
	}
	SourceActor->InstancePayload = FInstancedStruct::Make<FAnimGenOfflineGeneratorComponentData>();
	SourceActor->InstancePayload.GetMutable<FAnimGenOfflineGeneratorComponentData>().AnimSequence =
		NewObject<UAnimSequence>(GetTransientPackage(), NAME_None, RF_Transient);
	USceneComponent* InstanceOnlyComponent = NewObject<USceneComponent>(SourceActor, "InstanceOnlyComponent", RF_Transient);
	if (!InstanceOnlyComponent)
	{
		return false;
	}
	SourceActor->AddInstanceComponent(InstanceOnlyComponent);
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_BlueprintDefaultsCreation"));
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	if (!Sequencer || !MovieScene)
	{
		return false;
	}
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
	Input.PreparedActor = SourceActor;
	Input.MainMesh = MainBodyLocator();
	FAnimGenOfflineCharacterSettings Settings;
	Settings.Source = EAnimGenOfflineCharacterSource::ActorBlueprint;
	Settings.ActorClassPath = FSoftClassPath(SourceActor->GetClass());
	Settings.MainMesh = Input.MainMesh;
	Settings.bSetupLayeredControlRig = false;
	Input.CharacterSettings.InitializeAs<FAnimGenOfflineCharacterSettings>(Settings);
	Input.bCreateSpline = false;
	Input.bAddTransformTrack = false;
	Input.bSetupLayeredControlRig = false;
	Input.bCreateDefaultPoseGenerator = false;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Output;
	if (!FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Output))
	{
		AddError(Input.Error.ToString());
		return false;
	}
	ULevelSequence* LevelSequence = Sequence.GetLevelSequence();
	FMovieSceneBindingReferences* References = LevelSequence ? LevelSequence->UMovieSceneSequence::GetBindingReferences() : nullptr;
	if (!References)
	{
		return false;
	}
	TestNotNull(TEXT("Blueprint defaults use a standard Sequencer actor template"),
		MovieSceneHelpers::GetObjectTemplate(LevelSequence, Output.MainActorBinding, Sequencer->GetSharedPlaybackState()));
	UMovieSceneSpawnTrack* SpawnTrack = MovieScene->FindTrack<UMovieSceneSpawnTrack>(Output.MainActorBinding);
	if (!SpawnTrack || SpawnTrack->GetAllSections().Num() != 1)
	{
		AddError(TEXT("Blueprint defaults require one standard spawn section."));
		return false;
	}
	UMovieSceneBoolSection* SpawnSection = Cast<UMovieSceneBoolSection>(SpawnTrack->GetAllSections()[0]);
	if (!SpawnSection)
	{
		AddError(TEXT("Blueprint defaults require a boolean spawn section."));
		return false;
	}
	TestTrue(TEXT("The default character spawns throughout the sequence"),
		SpawnSection->GetRange() == TRange<FFrameNumber>::All() && SpawnSection->GetChannel().GetDefault().Get(false));
	UAnimGenOfflineGeneratorSection* Section = Output.GeneratorSection.Get();
	if (!Section)
	{
		return false;
	}
	FAnimGenOfflineCharacterContext Context;
	FText Error;
	if (!FAnimGenOfflineCharacterContext::Resolve(*Section, *Sequencer, Context, Error))
	{
		AddError(Error.ToString());
		return false;
	}
	AAnimGenOfflineCharacterTestActor* CreatedActor = Cast<AAnimGenOfflineCharacterTestActor>(Context.Actor.Get());
	USkeletalMeshComponent* CreatedBody = Context.MainMesh.Get();
	if (!CreatedActor || !CreatedBody)
	{
		return false;
	}
	TestTrue(TEXT("The default actor retains its native skeletal mesh component"), CreatedActor->MainBody.Get() == CreatedBody && CreatedBody->GetSkeletalMeshAsset() == Mesh);
	TInlineComponentArray<UActorComponent*> DefaultComponents;
	TInlineComponentArray<UActorComponent*> CreatedComponents;
	DefaultActor->GetComponents(DefaultComponents);
	CreatedActor->GetComponents(CreatedComponents);
	TestEqual(TEXT("The created actor retains every class-default component"), CreatedComponents.Num(), DefaultComponents.Num());
	TestFalse(TEXT("The created actor ignores transient instance payloads"), CreatedActor->InstancePayload.IsValid());
	TestNull(TEXT("The created actor ignores instance-only components"), FindObject<USceneComponent>(CreatedActor, TEXT("InstanceOnlyComponent")));
	TestTrue(TEXT("The default actor keeps valid animation drivers"), FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*Section, *Sequencer, Error));
	if (!TestTrue(TEXT("The created default character can be removed"), FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, Output.MainActorBinding)))
	{
		return false;
	}
	Input.Error = FText::GetEmpty();
	Input.bSetupLayeredControlRig = true;
	Input.ControlRigAssetPath = FSoftObjectPath(TestAssetPaths::MannequinBodyControlRig);
	Settings.bSetupLayeredControlRig = true;
	Settings.RigSelection = EAnimGenOfflineRigSelection::Explicit;
	Settings.ControlRigAssetPath = Input.ControlRigAssetPath;
	Input.CharacterSettings.InitializeAs<FAnimGenOfflineCharacterSettings>(Settings);
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput RigOutput;
	if (!FAnimGenOfflineEditorHelpers::CreateCharacter(Input, RigOutput))
	{
		AddError(Input.Error.ToString());
		return false;
	}
	FString RigError;
	if (!FAnimGenOfflineCharacterChecks::CheckControlRig(*Sequencer, RigOutput.MainActorBinding, true, Input.ControlRigAssetPath, RigError))
	{
		AddError(RigError);
		return false;
	}
	UAnimGenOfflineGeneratorSection* RigSection = RigOutput.GeneratorSection.Get();
	if (!RigSection)
	{
		return false;
	}
	TestTrue(TEXT("The requested Blueprint default rig leaves valid animation drivers"),
		FAnimGenOfflineCharacterContext::ValidateAnimationDrivers(*RigSection, *Sequencer, Error));
	TestTrue(TEXT("The default character with an explicit rig can be removed"),
		FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, RigOutput.MainActorBinding));
	return true;
}

// 1. Create and respawn mesh and Blueprint defaults with identity or offset mesh frames.
// 2. Verify placement, optional transform tracks, source preservation, and binding deletion across 18 scenarios.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineCharacterSplineOrientationTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.SplineOrientation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineCharacterSplineOrientationTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames = {
		TEXT("SkeletalMesh.Tangent.TransformTrack"),
		TEXT("SkeletalMesh.PointRotation.NoTransformTrack"),
		TEXT("SkeletalMesh.NoSpline.NoTransformTrack"),
		TEXT("BlueprintDefaultsIdentity.Tangent.NoTransformTrack"),
		TEXT("BlueprintDefaultsIdentity.PointRotation.TransformTrack"),
		TEXT("BlueprintDefaultsIdentity.NoSpline.NoTransformTrack"),
		TEXT("BlueprintDefaultsOffset.Tangent.TransformTrack"),
		TEXT("BlueprintDefaultsOffset.PointRotation.NoTransformTrack"),
		TEXT("BlueprintDefaultsOffset.NoSpline.TransformTrack")};
	OutTestCommands = OutBeautifiedNames;
}

bool FAnimGenOfflineCharacterSplineOrientationTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	UWorld* World = Fixture.PreviewScene.GetWorld();
	USkeletalMesh* Mesh = Fixture.Mesh.Get();
	if (!World || !Mesh)
	{
		return false;
	}
	const bool bSkeletalMesh = Parameters.StartsWith(TEXT("SkeletalMesh."));
	const bool bMeshOffset = Parameters.Contains(TEXT("Offset."));
	const bool bCreateSpline = !Parameters.Contains(TEXT(".NoSpline."));
	const bool bUsePointRotation = Parameters.Contains(TEXT(".PointRotation."));
	const bool bAddTransformTrack = Parameters.EndsWith(TEXT(".TransformTrack"));
	TStrongObjectPtr<UBlueprint> BlueprintGuard;
	AActor* SourceActor = nullptr;
	const FTransform MeshOffset(FRotator(0.0f, bMeshOffset ? -90.0f : 0.0f, 0.0f), FVector(12.0, -8.0, 36.0));
	if (!bSkeletalMesh)
	{
		BlueprintGuard.Reset(CreateDefaultMeshBlueprint(*Mesh, "MainBody"));
		UBlueprint* Blueprint = BlueprintGuard.Get();
		USimpleConstructionScript* ConstructionScript = Blueprint ? Blueprint->SimpleConstructionScript.Get() : nullptr;
		if (!Blueprint || !ConstructionScript)
		{
			return false;
		}
		for (USCS_Node* Node : ConstructionScript->GetAllNodes())
		{
			USkeletalMeshComponent* MeshTemplate = Node ? Cast<USkeletalMeshComponent>(Node->ComponentTemplate.Get()) : nullptr;
			if (MeshTemplate)
			{
				MeshTemplate->SetRelativeTransform(MeshOffset);
			}
		}
		FKismetEditorUtilities::CompileBlueprint(Blueprint, EBlueprintCompileOptions::SkipGarbageCollection);
		UClass* ActorClass = Blueprint->GeneratedClass.Get();
		if (!ActorClass)
		{
			return false;
		}
		FActorSpawnParameters SpawnParameters;
		SpawnParameters.ObjectFlags = RF_Transient;
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		SourceActor = World->SpawnActor<AActor>(ActorClass, FTransform::Identity, SpawnParameters);
		if (!SourceActor)
		{
			return false;
		}
	}
	const FTransform SourceTransform = SourceActor ? SourceActor->GetActorTransform() : FTransform::Identity;
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_CharacterSplineOrientation"));
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	ULevelSequence* LevelSequence = Sequence.GetLevelSequence();
	if (!Sequencer || !MovieScene || !LevelSequence)
	{
		return false;
	}
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
	Input.SkeletalMesh = bSkeletalMesh ? Mesh : nullptr;
	Input.bSpawnable = true;
	Input.PreparedActor = SourceActor;
	Input.MainMesh = bSkeletalMesh ? FAnimGenOfflineComponentLocator() : MainBodyLocator();
	Input.bCreateSpline = bCreateSpline;
	Input.bUseSplinePointRotation = bUsePointRotation;
	Input.bAddTransformTrack = bAddTransformTrack;
	Input.bSetupLayeredControlRig = false;
	Input.bCreateDefaultPoseGenerator = false;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Output;
	if (!FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Output))
	{
		AddError(Input.Error.ToString());
		return false;
	}
	if (!Sequencer->GetSpawnRegister().DestroySpawnedObject(Output.MainActorBinding,
		Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState(), 0))
	{
		AddError(TEXT("The character must support respawning for the placement check."));
		return false;
	}
	Sequencer->InvalidateCachedData();
	Sequencer->ForceEvaluate();
	Output.MainActor = Cast<AActor>(Sequencer->FindSpawnedObjectOrTemplate(Output.MainActorBinding));
	const FQuat ExpectedMeshRotation = bCreateSpline && !bUsePointRotation
		? FRotator(0.0f, -90.0f, 0.0f).Quaternion()
		: (bSkeletalMesh ? FQuat::Identity : MeshOffset.GetRotation());
	const FQuat ExpectedActorRotation = bSkeletalMesh ? ExpectedMeshRotation : ExpectedMeshRotation * MeshOffset.GetRotation().Inverse();
	for (const bool bInspectTemplate : {true, false})
	{
		AActor* CharacterActor = bInspectTemplate
			? Cast<AActor>(MovieSceneHelpers::GetObjectTemplate(LevelSequence, Output.MainActorBinding, Sequencer->GetSharedPlaybackState()))
			: Output.MainActor.Get();
		USceneComponent* Root = CharacterActor ? CharacterActor->GetRootComponent() : nullptr;
		USkeletalMeshComponent* MainMesh = CharacterActor
			? (bSkeletalMesh ? CharacterActor->FindComponentByClass<USkeletalMeshComponent>() : Input.MainMesh.ResolveComponent(*CharacterActor))
			: nullptr;
		if (!CharacterActor || !Root)
		{
			AddError(FString::Printf(TEXT("Missing %s actor or root for %s."), bInspectTemplate ? TEXT("template") : TEXT("live"), *Parameters));
			return false;
		}
		TestTrue(TEXT("The actor accounts for its authored mesh rotation"), Root->GetRelativeRotation().Quaternion().Equals(ExpectedActorRotation, 0.001));
		if (bInspectTemplate)
		{
			continue;
		}
		if (!MainMesh)
		{
			AddError(TEXT("The live character must resolve its animation mesh."));
			return false;
		}
		const FQuat MeshToActorRotation = CharacterActor->GetActorQuat().Inverse() * MainMesh->GetComponentQuat();
		TestTrue(TEXT("The animation mesh has the requested spline frame"), (Root->GetRelativeRotation().Quaternion() * MeshToActorRotation).Equals(ExpectedMeshRotation, 0.001));
		if (!bSkeletalMesh)
		{
			TestTrue(TEXT("The authored mesh offset is preserved"), MainMesh->GetRelativeTransform().Equals(MeshOffset, 0.001));
		}
	}
	if (SourceActor)
	{
		TestTrue(TEXT("Adding a character preserves its source placement"), SourceActor->GetActorTransform().Equals(SourceTransform));
	}
	UMovieScene3DTransformTrack* TransformTrack = MovieScene->FindTrack<UMovieScene3DTransformTrack>(Output.MainActorBinding);
	TestEqual(TEXT("The transform track remains optional"), TransformTrack != nullptr, bAddTransformTrack);
	if (TransformTrack)
	{
		const TArray<UMovieSceneSection*>& Sections = TransformTrack->GetAllSections();
		UMovieScene3DTransformSection* TransformSection = Sections.Num() == 1 ? Cast<UMovieScene3DTransformSection>(Sections[0]) : nullptr;
		if (!TransformSection)
		{
			return false;
		}
		const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		if (Channels.Num() < 6 || !Channels[5])
		{
			return false;
		}
		TestTrue(TEXT("Transform defaults agree with the stored orientation"), FMath::IsNearlyEqual(Channels[5]->GetDefault().Get(1000.0), ExpectedActorRotation.Rotator().Yaw, 0.001));
	}
	TestTrue(TEXT("The character binding can be removed"), FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, Output.MainActorBinding));
	return true;
}

// 1. Create a spawnable skeletal mesh character on a spline that follows the spline tangent, with a transform track, without one, or with the authoring and generated transform tracks of a generated trajectory.
// 2. Move the spline actor and its spawnable template away from the origin and turn them in pitch, yaw and roll. For the SequencerDelete cases also key the rail to start a quarter along the spline and give it a facing yaw offset of 20 degrees. Sample the character's world transform at the start of its section. Verify the character stands at the moved spline start and faces along it, or for the SequencerDelete cases that it starts away from that start and turned, so the placement comes from the spline and its tracks.
// 3. Delete the spline binding through the plugin, or for the SequencerDelete cases move the playhead to the middle of the section and remove the spline spawnable and destroy its spawned actor the way Sequencer's own delete does, inside a transaction and followed by its data changed notification. Verify the attach track is gone and the generated animation section is marked outdated.
//    The ConvertedBinding case instead points the attach section at a new binding before the notification, as converting a binding between spawnable and possessable does. It verifies the attach track, the spline relative yaw and the generated animation state are untouched, deletes the character binding and ends there.
// 4. Evaluate the section start and verify the character still has the sampled world transform, allowing 0.01 centimeters and 0.01 degrees.
// 5. With a transform track, verify the location and rotation defaults of its authoring section hold that world transform. Without one, verify the spawnable template holds it.
// 6. Respawn the character and verify the new actor has the same world transform.
// 7. Delete the character binding.
IMPLEMENT_COMPLEX_AUTOMATION_TEST(FAnimGenOfflineSplineRemovalPlacementTest,
	"Animation.AnimGenOffline.Core.Character.Assembled.SplineRemovalKeepsPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

void FAnimGenOfflineSplineRemovalPlacementTest::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames = {TEXT("TransformTrack"), TEXT("NoTransformTrack"), TEXT("TransformSources"),
		TEXT("SequencerDelete.TransformTrack"), TEXT("SequencerDelete.NoTransformTrack"), TEXT("SequencerDelete.ConvertedBinding")};
	OutTestCommands = OutBeautifiedNames;
}

bool FAnimGenOfflineSplineRemovalPlacementTest::RunTest(const FString& Parameters)
{
	using namespace UE::AnimGenOffline;
	using namespace Tests;
	FAssembledCharacterFixture Fixture;
	if (!Fixture.Initialize(*this))
	{
		return false;
	}
	USkeletalMesh* Mesh = Fixture.Mesh.Get();
	if (!Mesh)
	{
		return false;
	}
	const bool bSequencerDelete = Parameters.StartsWith(TEXT("SequencerDelete."));
	const bool bConvertedBinding = Parameters.EndsWith(TEXT("ConvertedBinding"));
	const bool bAddTransformSources = Parameters == TEXT("TransformSources");
	const bool bAddTransformTrack = bAddTransformSources || !Parameters.EndsWith(TEXT("NoTransformTrack"));
	FAnimGenOfflineTestLevelSequence Sequence(TEXT("LS_SplineRemovalKeepsPlacement"));
	const TSharedPtr<ISequencer> Sequencer = Sequence.GetSequencer();
	UMovieScene* MovieScene = Sequence.GetMovieScene();
	ULevelSequence* LevelSequence = Sequence.GetLevelSequence();
	if (!Sequencer || !MovieScene || !LevelSequence)
	{
		return false;
	}
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterInput Input;
	Input.SkeletalMesh = Mesh;
	Input.bSpawnable = true;
	Input.bCreateSpline = true;
	Input.bUseSplinePointRotation = false;
	Input.bAddTransformTrack = bAddTransformTrack;
	Input.bSetupLayeredControlRig = false;
	Input.bCreateDefaultPoseGenerator = false;
	FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput Output;
	if (!FAnimGenOfflineEditorHelpers::CreateCharacter(Input, Output))
	{
		AddError(Input.Error.ToString());
		return false;
	}
	UAnimGenOfflineGeneratorSection* GeneratorSection = Output.GeneratorSection.Get();
	AActor* SplineActor = Output.SplineActor.Get();
	AActor* SplineTemplate = Cast<AActor>(MovieSceneHelpers::GetObjectTemplate(LevelSequence, Output.SplineActorBinding, Sequencer->GetSharedPlaybackState()));
	AActor* CharacterActor = Output.MainActor.Get();
	if (!TestNotNull(TEXT("Generated animation section"), GeneratorSection) || !TestNotNull(TEXT("Spline actor"), SplineActor) ||
		!TestNotNull(TEXT("Spline template"), SplineTemplate) || !TestNotNull(TEXT("Character actor"), CharacterActor) ||
		!GeneratorSection || !SplineActor || !SplineTemplate || !CharacterActor)
	{
		return false;
	}

	// The generated transform track then evaluates copies of the authoring sections in place of the authoring track.
	if (bAddTransformSources && !TestTrue(TEXT("Generated transform tracks are set up"),
		EnsureActorTransformSources(*GeneratorSection, *Sequencer) && RebuildGeneratedActorTransforms(*GeneratorSection, nullptr, false, Sequencer.Get())))
	{
		return false;
	}

	const FVector SplineLocation(150.0, -80.0, 20.0);
	const FRotator SplineRotation(10.0, 35.0, 5.0);
	SplineActor->SetActorLocationAndRotation(SplineLocation, SplineRotation);
	SplineTemplate->SetActorRelativeTransform(FTransform(SplineRotation, SplineLocation));
	GeneratorSection->SetNeedsRegenerate(false);

	// The rail then starts a quarter along the spline with the character turned, which only its tracks can tell.
	if (bSequencerDelete)
	{
		UMovieSceneFloatTrack* PositionTrack = FAnimGenOfflineHelpers::FindFloatTrack(MovieScene, Output.SplineActorBinding, FName("CurrentPositionOnRail"));
		UMovieSceneFloatSection* PositionSection = PositionTrack && PositionTrack->GetAllSections().Num() == 1
			? Cast<UMovieSceneFloatSection>(PositionTrack->GetAllSections()[0]) : nullptr;
		UMovieSceneFloatTrack* FacingTrack = FAnimGenOfflineHelpers::FindOrCreateFloatTrack(MovieScene, Output.SplineActorBinding, FName("FacingYawOffset"));
		UMovieSceneFloatSection* FacingSection = FacingTrack ? Cast<UMovieSceneFloatSection>(FacingTrack->CreateNewSection()) : nullptr;
		if (!TestNotNull(TEXT("Rail position section"), PositionSection) || !TestNotNull(TEXT("Facing yaw offset track"), FacingTrack) ||
			!TestNotNull(TEXT("Facing yaw offset section"), FacingSection) || !PositionSection || !FacingTrack || !FacingSection)
		{
			return false;
		}
		PositionSection->GetChannel().Reset();
		PositionSection->GetChannel().AddLinearKey(GeneratorSection->GetInclusiveStartFrame(), 0.25f);
		PositionSection->GetChannel().AddLinearKey(GeneratorSection->GetExclusiveEndFrame() - 1, 1.0f);
		FacingSection->SetRange(TRange<FFrameNumber>::All());
		FacingSection->GetChannel().SetDefault(20.0f);
		FacingTrack->AddSection(*FacingSection);
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
	}

	const TArray<FFrameNumber> StartFrames = {GeneratorSection->GetInclusiveStartFrame()};
	TArray<FTransform> AttachedTransforms;
	FAnimGenOfflineEditorHelpers::SampleActorTransforms(CharacterActor, *Sequencer, MovieScene->GetDisplayRate(), StartFrames, AttachedTransforms, false);
	if (!TestEqual(TEXT("The attached character transform is sampled"), AttachedTransforms.Num(), 1))
	{
		return false;
	}
	const FTransform AttachedTransform = AttachedTransforms[0];
	const double StartDistance = FVector::Dist(AttachedTransform.GetLocation(), SplineLocation);
	const double StartTurnDegrees = FMath::RadiansToDegrees(AttachedTransform.GetRotation().AngularDistance(SplineRotation.Quaternion()));
	if (bSequencerDelete)
	{
		TestTrue(*FString::Printf(TEXT("The attached character starts partway along the spline (%.3f cm from its start)"), StartDistance), StartDistance > 10.0);
		TestTrue(*FString::Printf(TEXT("The attached character starts turned away from the spline (%.3f degrees)"), StartTurnDegrees), StartTurnDegrees > 10.0);
	}
	else
	{
		TestTrue(*FString::Printf(TEXT("The attached character stands at the moved spline start (%.3f cm off)"), StartDistance), StartDistance < 0.5);
		TestTrue(*FString::Printf(TEXT("The attached character faces along the turned spline (%.3f degrees off)"), StartTurnDegrees), StartTurnDegrees < 0.5);
	}

	if (bSequencerDelete)
	{
		// The playhead sits in the middle of the section, so the character is partway along the spline when it goes.
		const FFrameNumber MiddleFrame((GeneratorSection->GetInclusiveStartFrame().Value + GeneratorSection->GetExclusiveEndFrame().Value) / 2);
		Sequencer->SetGlobalTime(MiddleFrame);
		Sequencer->ForceEvaluate();
		FAnimGenOfflineEditorHelpers::UpdateAttachParentRails(*CharacterActor);
		TestFalse(TEXT("The character has moved along the spline before the spline is removed"),
			CharacterActor->GetActorLocation().Equals(AttachedTransform.GetLocation(), 10.0));

		const FScopedTransaction Transaction(FText::FromString(TEXT("Delete Node")));
		MovieScene->Modify();
		TestTrue(TEXT("The spline spawnable can be removed the way Sequencer removes it"), MovieScene->RemoveSpawnable(Output.SplineActorBinding));
		if (bConvertedBinding)
		{
			// Converting a binding removes its old guid and points the attach sections at the new one before it notifies.
			UMovieScene3DAttachTrack* AttachTrack = MovieScene->FindTrack<UMovieScene3DAttachTrack>(Output.MainActorBinding);
			if (!TestNotNull(TEXT("Attach track of the character"), AttachTrack) || !AttachTrack)
			{
				return false;
			}
			const FGuid ConvertedBinding = FGuid::NewGuid();
			for (UMovieSceneSection* AttachTrackSection : AttachTrack->GetAllSections())
			{
				if (UMovieScene3DAttachSection* AttachSection = Cast<UMovieScene3DAttachSection>(AttachTrackSection))
				{
					AttachSection->SetConstraintBindingID(FMovieSceneObjectBindingID(ConvertedBinding));
				}
			}
			Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemsChanged);

			TestNotNull(TEXT("A converted spline keeps the attach track"), MovieScene->FindTrack<UMovieScene3DAttachTrack>(Output.MainActorBinding));
			TestFalse(TEXT("A converted spline leaves the generated animation as it was"), GeneratorSection->GetNeedsRegenerate());
			const UMovieScene3DTransformTrack* RelativeTrack = MovieScene->FindTrack<UMovieScene3DTransformTrack>(Output.MainActorBinding);
			const UMovieScene3DTransformSection* RelativeSection = RelativeTrack && RelativeTrack->GetAllSections().Num() == 1
				? Cast<UMovieScene3DTransformSection>(RelativeTrack->GetAllSections()[0]) : nullptr;
			if (!TestNotNull(TEXT("The transform track keeps its one section"), RelativeSection) || !RelativeSection)
			{
				return false;
			}
			const TArrayView<FMovieSceneDoubleChannel*> RelativeChannels = RelativeSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
			if (!TestTrue(TEXT("The transform section has a yaw channel"), RelativeChannels.Num() >= 6 && RelativeChannels[5] != nullptr))
			{
				return false;
			}
			TestTrue(TEXT("A converted spline leaves the spline relative yaw in place"),
				FMath::IsNearlyEqual(RelativeChannels[5]->GetDefault().Get(1000.0), -90.0, 0.001));
			Sequencer->GetSpawnRegister().DestroySpawnedObject(Output.SplineActorBinding,
				Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState(), 0);
			TestTrue(TEXT("The character binding can be removed"), FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, Output.MainActorBinding));
			return true;
		}
		Sequencer->GetSpawnRegister().DestroySpawnedObject(Output.SplineActorBinding,
			Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState(), 0);
		Sequencer->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemRemoved);
	}
	else
	{
		TestTrue(TEXT("The spline binding can be removed"), FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, Output.SplineActorBinding));
	}
	TestNull(TEXT("The attach track goes with the spline"), MovieScene->FindTrack<UMovieScene3DAttachTrack>(Output.MainActorBinding));
	TestTrue(TEXT("The generated animation is outdated without its spline"), GeneratorSection->GetNeedsRegenerate());

	constexpr double MaxLocationError = 0.01;
	constexpr double MaxRotationErrorDegrees = 0.01;
	const auto TestPlacement = [this, &AttachedTransform, MaxLocationError, MaxRotationErrorDegrees](const TCHAR* What, const FTransform& Transform)
	{
		const double LocationError = FVector::Dist(Transform.GetLocation(), AttachedTransform.GetLocation());
		const double RotationErrorDegrees = FMath::RadiansToDegrees(Transform.GetRotation().AngularDistance(AttachedTransform.GetRotation()));
		TestTrue(*FString::Printf(TEXT("%s keeps the location it had on the spline (%.4f cm off)"), What, LocationError), LocationError < MaxLocationError);
		TestTrue(*FString::Printf(TEXT("%s keeps the facing it had on the spline (%.4f degrees off)"), What, RotationErrorDegrees),
			RotationErrorDegrees < MaxRotationErrorDegrees);
	};

	Sequencer->SetGlobalTime(StartFrames[0]);
	Sequencer->ForceEvaluate();
	CharacterActor = Cast<AActor>(Sequencer->FindSpawnedObjectOrTemplate(Output.MainActorBinding));
	if (!TestNotNull(TEXT("Character actor after the spline removal"), CharacterActor) || !CharacterActor)
	{
		return false;
	}
	TestPlacement(TEXT("The character"), CharacterActor->GetActorTransform());

	const UAnimGenOfflineGeneratorTrack* TransformSources = FindActorTransformSources(MovieScene, Output.MainActorBinding);
	TestEqual(TEXT("Generated transform tracks exist only when they were set up"), TransformSources != nullptr, bAddTransformSources);
	UMovieScene3DTransformTrack* TransformTrack = TransformSources
		? TransformSources->AuthoringTransformTrack.Get()
		: MovieScene->FindTrack<UMovieScene3DTransformTrack>(Output.MainActorBinding);
	TestEqual(TEXT("The transform track remains optional"), TransformTrack != nullptr, bAddTransformTrack);
	if (TransformTrack)
	{
		const TArray<UMovieSceneSection*>& Sections = TransformTrack->GetAllSections();
		UMovieScene3DTransformSection* TransformSection = Sections.Num() == 1 ? Cast<UMovieScene3DTransformSection>(Sections[0]) : nullptr;
		if (!TestNotNull(TEXT("The transform track keeps its one section"), TransformSection) || !TransformSection)
		{
			return false;
		}
		const TArrayView<FMovieSceneDoubleChannel*> Channels = TransformSection->GetChannelProxy().GetChannels<FMovieSceneDoubleChannel>();
		if (!TestTrue(TEXT("The transform section has location and rotation channels"), Channels.Num() >= 6))
		{
			return false;
		}
		double Defaults[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
		for (int32 ChannelIndex = 0; ChannelIndex < 6; ++ChannelIndex)
		{
			if (!Channels[ChannelIndex])
			{
				AddError(TEXT("A transform channel is missing."));
				return false;
			}
			Defaults[ChannelIndex] = Channels[ChannelIndex]->GetDefault().Get(1000.0);
		}
		TestPlacement(TEXT("The transform track default"), FTransform(FRotator(Defaults[4], Defaults[5], Defaults[3]),
			FVector(Defaults[0], Defaults[1], Defaults[2])));
	}
	else
	{
		const AActor* CharacterTemplate = Cast<AActor>(MovieSceneHelpers::GetObjectTemplate(LevelSequence, Output.MainActorBinding, Sequencer->GetSharedPlaybackState()));
		const USceneComponent* TemplateRoot = CharacterTemplate ? CharacterTemplate->GetRootComponent() : nullptr;
		if (!TestNotNull(TEXT("Character template root"), TemplateRoot) || !TemplateRoot)
		{
			return false;
		}
		TestPlacement(TEXT("The spawnable template"), TemplateRoot->GetRelativeTransform());
	}

	if (!Sequencer->GetSpawnRegister().DestroySpawnedObject(Output.MainActorBinding,
		Sequencer->GetFocusedTemplateID(), Sequencer->GetSharedPlaybackState(), 0))
	{
		AddError(TEXT("The character must support respawning for the placement check."));
		return false;
	}
	Sequencer->InvalidateCachedData();
	Sequencer->ForceEvaluate();
	const AActor* RespawnedActor = Cast<AActor>(Sequencer->FindSpawnedObjectOrTemplate(Output.MainActorBinding));
	if (!TestNotNull(TEXT("Respawned character actor"), RespawnedActor) || !RespawnedActor)
	{
		return false;
	}
	TestPlacement(TEXT("The respawned character"), RespawnedActor->GetActorTransform());

	TestTrue(TEXT("The character binding can be removed"), FAnimGenOfflineEditorHelpers::DeleteBindingAndActor(*Sequencer, *MovieScene, Output.MainActorBinding));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
