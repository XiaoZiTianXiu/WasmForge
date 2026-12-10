// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/EngineVersionComparison.h"

#if WITH_DEV_AUTOMATION_TESTS && UE_VERSION_NEWER_THAN_OR_EQUAL(6,0,0)

#include "Build/CameraAssetAssembleUtils.h"
#include "Core/CameraRigAsset.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Engine/World.h"
#include "Factories/Factory.h"
#include "GameFramework/GameplayCameraRigActor.h"
#include "GameFramework/GameplayCameraRigComponent.h"
#include "GameplayCamerasEditorSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/FeedbackContext.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneBindingProxy.h"
#include "MovieScenePossessable.h"
#include "MovieSceneSequence.h"
#include "Nodes/Common/LensParametersCameraNode.h"
#include "Nodes/Common/OffsetCameraNode.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "Tracks/MovieSceneVectorTrack.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameplayCamerasEditorSubsystemParameterTrackTests,
	"AI.GameplayCameras.EditorTools.CameraParameterTracks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FGameplayCamerasEditorSubsystemParameterTrackTests::RunTest(const FString& Parameters)
{
	using namespace UE::Cameras;

	UGameplayCamerasEditorSubsystem* Subsystem = GEditor ? GEditor->GetEditorSubsystem<UGameplayCamerasEditorSubsystem>() : nullptr;
	UAssetEditorSubsystem* AssetEditorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
	UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
	if (!TestNotNull(TEXT("Gameplay Cameras editor subsystem"), Subsystem) || !TestNotNull(TEXT("Asset editor subsystem"), AssetEditorSubsystem)
		|| !TestNotNull(TEXT("Editor world"), EditorWorld))
	{
		return false;
	}

	TStrongObjectPtr<UCameraRigAsset> CameraRig(FCameraRigAssetAssembler(TEXT("ParameterTrackTestRig"))
		.MakeArrayRootNode()
			.AddArrayChild<UOffsetCameraNode>().Named(TEXT("Offset"))
				.Done()
			.AddArrayChild<ULensParametersCameraNode>().Named(TEXT("Lens"))
				.Done()
			.Done()
		.AddBlendableParameter(TEXT("OffsetParam"), ECameraVariableType::Vector3d, TEXT("Offset"), GET_MEMBER_NAME_CHECKED(UOffsetCameraNode, TranslationOffset))
		.AddBlendableParameter(TEXT("FocalLengthParam"), ECameraVariableType::Float, TEXT("Lens"), GET_MEMBER_NAME_CHECKED(ULensParametersCameraNode, FocalLength))
		.BuildCameraRig()
		.Get());

	AGameplayCameraRigActor* RigActor = EditorWorld->SpawnActor<AGameplayCameraRigActor>();
	ON_SCOPE_EXIT
	{
		if (RigActor)
		{
			EditorWorld->DestroyActor(RigActor);
		}
	};
	UGameplayCameraRigComponent* RigComponent = RigActor ? RigActor->GetCameraRigComponent() : nullptr;
	if (!TestNotNull(TEXT("Camera rig component"), RigComponent))
	{
		return false;
	}
	RigComponent->CameraRigReference.SetCameraRig(CameraRig.Get());

	// Made with the editor's own Level Sequence factory, found by path so this module needn't depend on LevelSequence.
	UClass* LevelSequenceFactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/LevelSequenceEditor.LevelSequenceFactoryNew"));
	if (!TestNotNull(TEXT("Level Sequence factory"), LevelSequenceFactoryClass))
	{
		return false;
	}
	UFactory* LevelSequenceFactory = NewObject<UFactory>(GetTransientPackage(), LevelSequenceFactoryClass);
	UPackage* Package = CreatePackage(TEXT("/Temp/GameplayCamerasEditorSubsystemTests/TestSequence"));
	TStrongObjectPtr<UMovieSceneSequence> LevelSequence(Cast<UMovieSceneSequence>(LevelSequenceFactory->FactoryCreateNew(
		LevelSequenceFactory->GetSupportedClass(), Package, MakeUniqueObjectName(Package, LevelSequenceFactory->GetSupportedClass(), TEXT("TestSequence")),
		RF_Public | RF_Transactional, nullptr, GWarn)));
	if (!TestNotNull(TEXT("Level Sequence"), LevelSequence.Get()))
	{
		return false;
	}
	const FGuid ComponentID = LevelSequence->CreatePossessable(RigComponent);
	const FGuid ActorID = LevelSequence->GetMovieScene()->FindPossessable(ComponentID) ? LevelSequence->GetMovieScene()->FindPossessable(ComponentID)->GetParent() : FGuid();
	ON_SCOPE_EXIT
	{
		AssetEditorSubsystem->CloseAllEditorsForAsset(LevelSequence.Get());
		LevelSequence->ClearFlags(RF_Public);
		Package->SetDirtyFlag(false);
	};
	if (!TestTrue(TEXT("The rig component and its actor are bound"), ComponentID.IsValid() && ActorID.IsValid()))
	{
		return false;
	}

	AssetEditorSubsystem->OpenEditorForAsset(LevelSequence.Get());
	const FMovieSceneBindingProxy ComponentBinding(ComponentID, LevelSequence.Get());

	// The parameters match the rig's exposed parameters, as the Camera Parameters menu lists them.
	const TArray<FGameplayCameraKeyableParameter> KeyableParameters = Subsystem->GetKeyableCameraParameters(ComponentBinding);
	const FGameplayCameraKeyableParameter* OffsetParameter = KeyableParameters.FindByPredicate([](const FGameplayCameraKeyableParameter& Parameter) { return Parameter.ParameterName == TEXT("OffsetParam"); });
	const FGameplayCameraKeyableParameter* FocalLengthParameter = KeyableParameters.FindByPredicate([](const FGameplayCameraKeyableParameter& Parameter) { return Parameter.ParameterName == TEXT("FocalLengthParam"); });
	TestEqual(TEXT("Both rig parameters are keyable"), KeyableParameters.Num(), 2);
	if (!TestNotNull(TEXT("Offset parameter"), OffsetParameter) || !TestNotNull(TEXT("Focal length parameter"), FocalLengthParameter))
	{
		return false;
	}
	TestTrue(TEXT("Offset path is under the rig reference's parameters"), OffsetParameter->PropertyPath.StartsWith(TEXT("CameraRigReference.Parameters.OffsetParam")));
	TestFalse(TEXT("Offset has a display name"), OffsetParameter->DisplayName.IsEmpty());
	TestFalse(TEXT("Offset has a type"), OffsetParameter->PropertyType.IsEmpty());

	// Adding tracks lets Sequencer pick and set up the track type, so a vector parameter gets all its channels.
	UMovieScenePropertyTrack* OffsetTrack = Subsystem->AddCameraParameterTrack(ComponentBinding, TEXT("OffsetParam"));
	if (!TestNotNull(TEXT("Offset track"), OffsetTrack))
	{
		return false;
	}
	TestEqual(TEXT("Offset track keys the parameter"), OffsetTrack->GetPropertyPath().ToString(), OffsetParameter->PropertyPath);
	const UMovieSceneDoubleVectorTrack* OffsetVectorTrack = Cast<UMovieSceneDoubleVectorTrack>(OffsetTrack);
	TestTrue(TEXT("Offset track is a vector track with three channels"), OffsetVectorTrack && OffsetVectorTrack->GetNumChannelsUsed() == 3);
	TestTrue(TEXT("Offset track has a section"), OffsetTrack->GetAllSections().Num() == 1);
	TestTrue(TEXT("Offset track is under the component binding"), LevelSequence->GetMovieScene()->FindBinding(ComponentID)->GetTracks().Contains(OffsetTrack));

	UMovieScenePropertyTrack* FocalLengthTrack = Subsystem->AddCameraParameterTrack(ComponentBinding, TEXT("FocalLengthParam"));
	TestTrue(TEXT("Focal length track keys the parameter"), FocalLengthTrack && FocalLengthTrack->GetPropertyPath().ToString() == FocalLengthParameter->PropertyPath);
	const int32 UndoQueueLengthBeforeRepeat = GEditor->Trans->GetQueueLength();
	TestEqual(TEXT("Adding an existing parameter returns its track"), Subsystem->AddCameraParameterTrack(ComponentBinding, TEXT("OffsetParam")), OffsetTrack);
	TestEqual(TEXT("Adding an existing parameter changes nothing"), GEditor->Trans->GetQueueLength(), UndoQueueLengthBeforeRepeat);

	// Each rejection below logs its script message followed by an empty script call stack.
	AddExpectedErrorPlain(TEXT("Script call stack"), EAutomationExpectedErrorFlags::Contains, 4);

	AddExpectedErrorPlain(TEXT("is not a keyable camera parameter"), EAutomationExpectedErrorFlags::Contains, 1);
	TestNull(TEXT("An unknown parameter fails"), Subsystem->AddCameraParameterTrack(ComponentBinding, TEXT("NoSuchParam")));

	AddExpectedErrorPlain(TEXT("must resolve to a Gameplay Camera"), EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("A binding to the actor, not the component, fails"), Subsystem->GetKeyableCameraParameters(FMovieSceneBindingProxy(ActorID, LevelSequence.Get())).IsEmpty());

	AddExpectedErrorPlain(TEXT("A valid binding is required"), EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("An empty binding fails"), Subsystem->GetKeyableCameraParameters(FMovieSceneBindingProxy()).IsEmpty());

	AssetEditorSubsystem->CloseAllEditorsForAsset(LevelSequence.Get());
	AddExpectedErrorPlain(TEXT("must be open and focused in Sequencer"), EAutomationExpectedErrorFlags::Contains, 1);
	TestTrue(TEXT("A sequence that is not open fails"), Subsystem->GetKeyableCameraParameters(ComponentBinding).IsEmpty());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
