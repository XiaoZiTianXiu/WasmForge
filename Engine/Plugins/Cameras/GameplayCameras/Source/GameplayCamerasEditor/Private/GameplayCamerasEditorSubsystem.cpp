// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayCamerasEditorSubsystem.h"

#include "Misc/EngineVersionComparison.h"

// Matches the header: script access needs ToolsetCore and AssetScriptingUtils, which are new in 6.0.
#if UE_VERSION_NEWER_THAN_OR_EQUAL(6,0,0)

#include "AssetScriptingUtils.h"
#include "Editor.h"
#include "GameplayCamerasEditorSubsystemScripting.h"
#include "GameFramework/GameplayCameraComponentBase.h"
#include "ISequencer.h"
#include "ISequencerModule.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Modules/ModuleManager.h"
#include "MovieScene.h"
#include "MovieSceneBinding.h"
#include "MovieSceneSequence.h"
#include "Sequencer/GameplayCameraParameterTracks.h"
#include "Tracks/MovieScenePropertyTrack.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameplayCamerasEditorSubsystem)

namespace UE::Cameras::Private
{
	void RaiseScriptingError(const FString& Message)
	{
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(Message);
		}
		else
		{
			FFrame::KismetExecutionMessage(*Message, ELogVerbosity::Error);
		}
	}

	bool CheckScriptAccess(const UObject& Object, bool bForWriting)
	{
		if (Object.IsA<UPackage>())
		{
			RaiseScriptingError(FString::Printf(TEXT("Pass an object, not the package '%s'"), *Object.GetName()));
			return false;
		}
		if (Object.GetPackage() == GetTransientPackage())
		{
			return true;
		}
		// An actor saved in its own package (one file per actor) is checked itself, not the world that outers it.
		const UObject* PackageOwner = Object.GetOutermostObject();
		for (const UObject* Outer = &Object; Outer && !Outer->IsA<UPackage>(); Outer = Outer->GetOuter())
		{
			if (Outer->IsPackageExternal())
			{
				PackageOwner = Outer;
				break;
			}
		}
		if (!PackageOwner || AssetScriptingUtils::GetAssetAccess(*PackageOwner, bForWriting) != AssetScriptingUtils::EAssetAccess::Allowed)
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' is hidden or read-only in this editor"), *Object.GetName()));
			return false;
		}
		return true;
	}

	// The parameter's name for scripts: the property naming it, plus any member path below it unless that property is a
	// camera parameter struct, which has one keyable value and is named after the parameter, as the menu names it.
	FString GetParameterName(const FPropertyPath& PropertyPath)
	{
		const FProperty* NamingProperty = PropertyPath.GetPropertyInfo(Internal::CameraParameterPropertyIndex).Property.Get();
		if (Internal::IsCameraParameterStruct(NamingProperty))
		{
			return NamingProperty->GetName();
		}

		FString ParameterName;
		for (int32 Index = Internal::CameraParameterPropertyIndex; Index < PropertyPath.GetNumProperties(); ++Index)
		{
			const FPropertyInfo& PropertyInfo = PropertyPath.GetPropertyInfo(Index);
			if (!ParameterName.IsEmpty())
			{
				ParameterName += TEXT(".");
			}
			ParameterName += PropertyInfo.Property->GetName();
			if (PropertyInfo.ArrayIndex != INDEX_NONE)
			{
				ParameterName += FString::Printf(TEXT("[%d]"), PropertyInfo.ArrayIndex);
			}
		}
		return ParameterName;
	}

	// The keyable parameter paths of the camera component the binding resolves to in Sequencer.
	bool GetKeyableParameterPaths(TSharedRef<ISequencer> Sequencer, const FGuid& BindingID, TArray<FPropertyPath>& OutPropertyPaths)
	{
		const UGameplayCameraComponentBase* CameraComponent = Cast<UGameplayCameraComponentBase>(Sequencer->FindSpawnedObjectOrTemplate(BindingID));
		if (!CameraComponent)
		{
			RaiseScriptingError(TEXT("The binding must resolve to a Gameplay Camera or Gameplay Camera Rig component"));
			return false;
		}

		Internal::GetKeyablePropertyPaths(Sequencer, CameraComponent, OutPropertyPaths);
		OutPropertyPaths.RemoveAll([](const FPropertyPath& PropertyPath) { return PropertyPath.GetNumProperties() <= Internal::CameraParameterPropertyIndex; });
		return true;
	}
}

TArray<FGameplayCameraKeyableParameter> UGameplayCamerasEditorSubsystem::GetKeyableCameraParameters(const FMovieSceneBindingProxy& Binding)
{
	using namespace UE::Cameras::Private;

	TArray<FGameplayCameraKeyableParameter> Parameters;
	const TSharedPtr<ISequencer> Sequencer = FindSequencerForBinding(Binding, false);
	TArray<FPropertyPath> PropertyPaths;
	if (!Sequencer || !GetKeyableParameterPaths(Sequencer.ToSharedRef(), Binding.BindingID, PropertyPaths))
	{
		return Parameters;
	}

	for (const FPropertyPath& PropertyPath : PropertyPaths)
	{
		const FProperty* NamingProperty = PropertyPath.GetPropertyInfo(UE::Cameras::Internal::CameraParameterPropertyIndex).Property.Get();
		const FProperty* LeafProperty = PropertyPath.GetLeafMostProperty().Property.Get();

		FGameplayCameraKeyableParameter& Parameter = Parameters.AddDefaulted_GetRef();
		Parameter.ParameterName = GetParameterName(PropertyPath);
		Parameter.DisplayName = NamingProperty->GetDisplayNameText().ToString();
		Parameter.PropertyPath = PropertyPath.ToString(TEXT("."));
		Parameter.PropertyType = LeafProperty->GetCPPType();
	}
	return Parameters;
}

UMovieScenePropertyTrack* UGameplayCamerasEditorSubsystem::AddCameraParameterTrack(const FMovieSceneBindingProxy& Binding, const FString& ParameterName)
{
	using namespace UE::Cameras::Private;

	const TSharedPtr<ISequencer> Sequencer = FindSequencerForBinding(Binding, true);
	TArray<FPropertyPath> PropertyPaths;
	if (!Sequencer || !GetKeyableParameterPaths(Sequencer.ToSharedRef(), Binding.BindingID, PropertyPaths))
	{
		return nullptr;
	}

	const FPropertyPath* PropertyPath = PropertyPaths.FindByPredicate([&ParameterName](const FPropertyPath& Candidate) { return GetParameterName(Candidate) == ParameterName; });
	if (!PropertyPath)
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not a keyable camera parameter of the binding; see GetKeyableCameraParameters"), *ParameterName));
		return nullptr;
	}

	const FString PropertyPathString = PropertyPath->ToString(TEXT("."));
	auto FindParameterTrack = [&Binding, &PropertyPathString]() -> UMovieScenePropertyTrack*
	{
		if (const FMovieSceneBinding* MovieSceneBinding = Binding.Sequence->GetMovieScene()->FindBinding(Binding.BindingID))
		{
			for (UMovieSceneTrack* Track : MovieSceneBinding->GetTracks())
			{
				UMovieScenePropertyTrack* PropertyTrack = Cast<UMovieScenePropertyTrack>(Track);
				if (PropertyTrack && PropertyTrack->GetPropertyPath().ToString() == PropertyPathString)
				{
					return PropertyTrack;
				}
			}
		}
		return nullptr;
	};

	// Keying an existing track would add a key at the current time and could extend its section.
	if (UMovieScenePropertyTrack* ExistingTrack = FindParameterTrack())
	{
		return ExistingTrack;
	}

	const int32 NamingPropertyIndex = UE::Cameras::Internal::CameraParameterPropertyIndex;
	const bool bNameTrackAfterParameter = UE::Cameras::Internal::IsCameraParameterStruct(PropertyPath->GetPropertyInfo(NamingPropertyIndex).Property.Get());
	UE::Cameras::Internal::AddCameraParameterTrack(Sequencer.ToSharedRef(), Binding.BindingID, *PropertyPath, bNameTrackAfterParameter ? NamingPropertyIndex : INDEX_NONE);

	if (UMovieScenePropertyTrack* NewTrack = FindParameterTrack())
	{
		return NewTrack;
	}

	RaiseScriptingError(FString::Printf(TEXT("Sequencer did not add a track for camera parameter '%s'"), *ParameterName));
	return nullptr;
}

TSharedPtr<ISequencer> UGameplayCamerasEditorSubsystem::FindSequencerForBinding(const FMovieSceneBindingProxy& Binding, bool bRequireWritable)
{
	using namespace UE::Cameras::Private;

	UMovieSceneSequence* Sequence = Binding.Sequence;
	UMovieScene* MovieScene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!MovieScene || !Binding.BindingID.IsValid())
	{
		RaiseScriptingError(TEXT("A valid binding is required"));
		return nullptr;
	}
	if (Sequence->GetOutermost() != GetTransientPackage()
		&& AssetScriptingUtils::GetAssetAccess(*Sequence->GetOutermostObject(), bRequireWritable) != AssetScriptingUtils::EAssetAccess::Allowed)
	{
		RaiseScriptingError(TEXT("The binding's sequence is hidden or read-only in this editor"));
		return nullptr;
	}
	if (bRequireWritable && MovieScene->IsReadOnly())
	{
		RaiseScriptingError(TEXT("The binding's sequence is read-only"));
		return nullptr;
	}

	Sequencers.RemoveAll([](const TWeakPtr<ISequencer>& WeakSequencer) { return !WeakSequencer.IsValid(); });
	for (const TWeakPtr<ISequencer>& WeakSequencer : Sequencers)
	{
		const TSharedPtr<ISequencer> Sequencer = WeakSequencer.Pin();
		if (Sequencer->GetFocusedMovieSceneSequence() == Sequence)
		{
			return Sequencer;
		}
	}

	RaiseScriptingError(TEXT("The binding's sequence must be open and focused in Sequencer"));
	return nullptr;
}

void UGameplayCamerasEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	ISequencerModule& SequencerModule = FModuleManager::LoadModuleChecked<ISequencerModule>("Sequencer");
	OnSequencerCreatedHandle = SequencerModule.RegisterOnSequencerCreated(FOnSequencerCreated::FDelegate::CreateUObject(this, &UGameplayCamerasEditorSubsystem::OnSequencerCreated));
}

void UGameplayCamerasEditorSubsystem::Deinitialize()
{
	if (ISequencerModule* SequencerModule = FModuleManager::GetModulePtr<ISequencerModule>("Sequencer"))
	{
		SequencerModule->UnregisterOnSequencerCreated(OnSequencerCreatedHandle);
	}
	OnSequencerCreatedHandle.Reset();
	Sequencers.Reset();

	Super::Deinitialize();
}

UObject* UGameplayCamerasEditorSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UGameplayCamerasEditorSubsystem>() : nullptr;
}

void UGameplayCamerasEditorSubsystem::OnSequencerCreated(TSharedRef<ISequencer> InSequencer)
{
	Sequencers.Add(InSequencer);
}

#endif  // >=6.0.0
