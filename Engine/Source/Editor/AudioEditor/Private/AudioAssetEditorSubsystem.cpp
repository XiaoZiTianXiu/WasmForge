// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioAssetEditorSubsystem.h"

#include "AssetImportTask.h"
#include "AssetToolsModule.h"
#include "AudioDevice.h"
#include "AudioEditorScriptingUtils.h"
#include "Editor.h"
#include "EditorReimportHandler.h"
#include "EditorFramework/AssetImportData.h"
#include "Factories/SoundFactory.h"
#include "HAL/FileManager.h"
#include "IAudioEndpoint.h"
#include "Misc/Optional.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "ScopedTransaction.h"
#include "Sound/AudioSettings.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNode.h"
#include "Sound/SoundNodeAttenuation.h"
#include "Sound/SoundNodeWaveParam.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundWave.h"
#include "SoundSubmixEditor.h"
#include "SoundSubmixGraph/SoundSubmixGraph.h"
#include "SoundSubmixGraph/SoundSubmixGraphNode.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioAssetEditorSubsystem)

#define LOCTEXT_NAMESPACE "AudioAssetEditorSubsystem"

namespace AudioAssetEditorSubsystemPrivate
{
	// The attenuation evaluation asserts on these instead of failing. The details panel can't produce them, but a script can.
	static bool CheckCanEvaluateAttenuation(const TCHAR* FunctionName, const FSoundAttenuationSettings& Settings)
	{
		using namespace UE::Audio::EditorScripting;

		if (Settings.AttenuationShape >= EAttenuationShape::Count)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("AttenuationShape %d is not an attenuation shape"), static_cast<int32>(Settings.AttenuationShape)));
			return false;
		}

		if (Settings.DistanceAlgorithm >= EAttenuationDistanceModel::Count)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("DistanceAlgorithm %d is not an attenuation function"), static_cast<int32>(Settings.DistanceAlgorithm)));
			return false;
		}

		// Written as the engine's own assert is, so NaN fails here too.
		if (Settings.DistanceAlgorithm == EAttenuationDistanceModel::NaturalSound && !(Settings.dBAttenuationAtMax <= 0.0f))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("dBAttenuationAtMax is %g; the Natural Sound attenuation function needs 0 or less"), Settings.dBAttenuationAtMax));
			return false;
		}

		return true;
	}

	// Evaluate itself ignores bAttenuate, which playback honors.
	static float GetGainAtLocation(const FSoundAttenuationSettings& Settings, const FTransform& SourceTransform, const FVector& ListenerLocation)
	{
		return Settings.bAttenuate ? Settings.Evaluate(SourceTransform, ListenerLocation) : 1.0f;
	}

	// Playback and USoundBase::GetMaxDistance read a cue's own settings as well as every Attenuation node's.
	static bool CheckCanEvaluateSoundAttenuation(const TCHAR* FunctionName, const USoundBase& Sound)
	{
		TArray<const FSoundAttenuationSettings*> AllSettings = { Sound.GetAttenuationSettingsToApply() };
		if (const USoundCue* SoundCue = Cast<USoundCue>(&Sound))
		{
			TArray<const USoundNodeAttenuation*> AttenuationNodes;
			SoundCue->RecursiveFindAttenuation(SoundCue->FirstNode, AttenuationNodes);
			for (const USoundNodeAttenuation* AttenuationNode : AttenuationNodes)
			{
				if (AttenuationNode)
				{
					AllSettings.Add(AttenuationNode->GetAttenuationSettingsToApply());
				}
			}
		}

		for (const FSoundAttenuationSettings* Settings : AllSettings)
		{
			if (Settings && !CheckCanEvaluateAttenuation(FunctionName, *Settings))
			{
				return false;
			}
		}

		return true;
	}

	// The loudest gain of any path from Node down to a source, starting from GainAbove, or unset when no source is below
	// Node. A source is a node that takes no inputs, such as a Wave Player, or a Wave Param, which plays a wave a parameter
	// supplies at runtime and only falls back to its inputs without one. As in playback, each Attenuation node on a path
	// multiplies in its own gain, and one with no settings passes the gain through.
	static TOptional<float> GetLoudestPathGain(const USoundNode& Node, float GainAbove, const FTransform& SourceTransform, const FVector& ListenerLocation)
	{
		float Gain = GainAbove;
		if (const USoundNodeAttenuation* AttenuationNode = Cast<USoundNodeAttenuation>(&Node))
		{
			if (const FSoundAttenuationSettings* Settings = AttenuationNode->GetAttenuationSettingsToApply())
			{
				Gain *= GetGainAtLocation(*Settings, SourceTransform, ListenerLocation);
			}
		}

		TOptional<float> LoudestGain;
		if (Node.GetMaxChildNodes() == 0 || Node.IsA<USoundNodeWaveParam>())
		{
			LoudestGain = Gain;
		}

		for (const USoundNode* ChildNode : Node.ChildNodes)
		{
			if (!ChildNode)
			{
				continue;
			}

			const TOptional<float> ChildGain = GetLoudestPathGain(*ChildNode, Gain, SourceTransform, ListenerLocation);
			if (ChildGain.IsSet() && (!LoudestGain.IsSet() || ChildGain.GetValue() > LoudestGain.GetValue()))
			{
				LoudestGain = ChildGain;
			}
		}

		return LoudestGain;
	}
}

void UAudioAssetEditorSubsystem::SetSubmixParent(USoundSubmixBase* Submix, USoundSubmixBase* NewParent)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("SetSubmixParent");
	if (!Submix)
	{
		RaiseError(FunctionName, TEXT("Submix must not be None"));
		return;
	}

	USoundSubmixWithParentBase* SubmixWithParent = Cast<USoundSubmixWithParentBase>(Submix);
	if (!SubmixWithParent)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' is an endpoint submix and cannot have a parent"), *ToDisplayPath(Submix)));
		return;
	}

	USoundSubmixBase* OldParent = SubmixWithParent->ParentSubmix;
	if (OldParent == NewParent)
	{
		return;
	}

	if (NewParent)
	{
		if (NewParent == Submix)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' cannot be its own parent"), *ToDisplayPath(Submix)));
			return;
		}

		if (Submix->IsDynamic(false /* bIncludeAncestors */))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' is dynamic and cannot have a static parent"), *ToDisplayPath(Submix)));
			return;
		}

		if (SubmixUtils::FindInGraph(Submix, NewParent, false /* bStartFromRoot */))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("parenting '%s' to '%s' would create a loop"), *ToDisplayPath(Submix), *ToDisplayPath(NewParent)));
			return;
		}

		if (!SubmixUtils::AreSubmixFormatsCompatible(Submix, NewParent))
		{
			RaiseError(FunctionName, FString::Printf(TEXT("'%s' and '%s' have incompatible soundfield formats"), *ToDisplayPath(Submix), *ToDisplayPath(NewParent)));
			return;
		}
	}

	if (!CheckCanWriteAsset(FunctionName, Submix)
		|| (NewParent && !CheckCanWriteAsset(FunctionName, NewParent))
		|| (OldParent && !CheckCanWriteAsset(FunctionName, OldParent)))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetSubmixParent", "Set Submix Parent"));

	// SetParentSubmix modifies the child and old parent but not the new parent, whose child list it also changes.
	if (NewParent)
	{
		NewParent->Modify();
	}
	SubmixWithParent->SetParentSubmix(NewParent);

	// The change notification is what re-registers the submix with running audio devices. The override is protected
	// on the submix classes, so dispatch through UObject.
	FProperty* ParentProperty = FindFProperty<FProperty>(USoundSubmixWithParentBase::StaticClass(), GET_MEMBER_NAME_CHECKED(USoundSubmixWithParentBase, ParentSubmix));
	FPropertyChangedEvent ChangedEvent(ParentProperty);
	static_cast<UObject*>(SubmixWithParent)->PostEditChangeProperty(ChangedEvent);

	SubmixUtils::RefreshEditorForSubmix(Submix);
}

TArray<FName> UAudioAssetEditorSubsystem::GetAvailableEndpointTypes() const
{
	return IAudioEndpointFactory::GetAvailableEndpointTypes();
}

void UAudioAssetEditorSubsystem::SetSubmixEndpointType(UEndpointSubmix* Submix, FName EndpointType)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("SetSubmixEndpointType");
	if (!Submix)
	{
		RaiseError(FunctionName, TEXT("Submix must not be None"));
		return;
	}

	// Store the registered spelling, since FName comparison ignores case but keeps whichever spelling the caller passed.
	const TArray<FName> AvailableTypes = GetAvailableEndpointTypes();
	const FName* AvailableType = AvailableTypes.FindByKey(EndpointType);
	if (!AvailableType)
	{
		const FString AvailableList = FString::JoinBy(AvailableTypes, TEXT(", "), [](const FName& Type) { return Type.ToString(); });
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' is not an available endpoint type for '%s'; available types are: %s"),
			*EndpointType.ToString(), *ToDisplayPath(Submix), *AvailableList));
		return;
	}

	if (Submix->EndpointType.IsEqual(*AvailableType, ENameCase::CaseSensitive))
	{
		return;
	}

	if (!CheckCanWriteAsset(FunctionName, Submix))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetSubmixEndpointType", "Set Submix Endpoint Type"));

	// The submix PreEditChange override doesn't call Modify, so record the undo state here.
	Submix->Modify();

	// The change notification is what re-registers the submix with running audio devices. PreEditChange is protected
	// on the submix classes, so dispatch through UObject.
	FProperty* EndpointTypeProperty = FindFProperty<FProperty>(UEndpointSubmix::StaticClass(), GET_MEMBER_NAME_CHECKED(UEndpointSubmix, EndpointType));
	static_cast<UObject*>(Submix)->PreEditChange(EndpointTypeProperty);
	Submix->EndpointType = *AvailableType;
	FPropertyChangedEvent ChangedEvent(EndpointTypeProperty, EPropertyChangeType::ValueSet);
	Submix->PostEditChangeProperty(ChangedEvent);
}

namespace UE::Audio::AudioAssetEditorSubsystem::Private
{
	// Ask the open editors for their graphs: a submix's SoundSubmixGraph can belong to a closed editor, or be replaced
	// by another editor after a reparent. A graph can also show a submix from another tree, such as a dropped-in root.
	TArray<USoundSubmixGraphNode*> FindOpenGraphNodes(USoundSubmixBase* Submix)
	{
		TArray<USoundSubmixGraphNode*> GraphNodes;
		UAssetEditorSubsystem* AssetEditors = GEditor ? GEditor->GetEditorSubsystem<UAssetEditorSubsystem>() : nullptr;
		if (!AssetEditors)
		{
			return GraphNodes;
		}

		const FName SubmixEditorName(TEXT("SoundSubmixEditor"));
		for (UObject* EditedAsset : AssetEditors->GetAllEditedAssets())
		{
			if (!Cast<USoundSubmixBase>(EditedAsset))
			{
				continue;
			}

			for (IAssetEditorInstance* Editor : AssetEditors->FindEditorsForAsset(EditedAsset))
			{
				if (!Editor || Editor->GetEditorName() != SubmixEditorName)
				{
					continue;
				}

				const USoundSubmixGraph* Graph = Cast<USoundSubmixGraph>(static_cast<FSoundSubmixEditor*>(Editor)->GetGraph());
				if (USoundSubmixGraphNode* GraphNode = Graph ? Graph->FindExistingNode(Submix) : nullptr)
				{
					GraphNodes.AddUnique(GraphNode);
				}
			}
		}
		return GraphNodes;
	}
}

FAudioSubmixComment UAudioAssetEditorSubsystem::GetSubmixComment(USoundSubmixBase* Submix) const
{
	using namespace UE::Audio::EditorScripting;

	FAudioSubmixComment Comment;

	const TCHAR* FunctionName = TEXT("GetSubmixComment");
	if (!Submix)
	{
		RaiseError(FunctionName, TEXT("Submix must not be None"));
		return Comment;
	}

	if (!CheckCanReadAsset(FunctionName, Submix))
	{
		return Comment;
	}

	Comment.Text = Submix->Comment;
	Comment.bVisible = Submix->bCommentBubbleVisible;
	return Comment;
}

void UAudioAssetEditorSubsystem::SetSubmixComment(USoundSubmixBase* Submix, const FString& Text, bool bVisible)
{
	using namespace UE::Audio::AudioAssetEditorSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("SetSubmixComment");
	if (!Submix)
	{
		RaiseError(FunctionName, TEXT("Submix must not be None"));
		return;
	}

	if (!CheckCanWriteAsset(FunctionName, Submix))
	{
		return;
	}

	const bool bShowBubble = bVisible && !Text.IsEmpty();
	if (Submix->Comment.Equals(Text, ESearchCase::CaseSensitive) && Submix->bCommentBubbleVisible == bShowBubble)
	{
		return;
	}

	// Graph-only: the comment doesn't reach audio, so there's no change notification to send.
	const FScopedTransaction Transaction(LOCTEXT("SetSubmixComment", "Comment Submix"));
	Submix->Modify();
	Submix->Comment = Text;
	Submix->bCommentBubbleVisible = bShowBubble;

	// A graph copies the comment only when it builds a node, so update open editors' nodes as well. A graph lives in its
	// root's package, and the editor doesn't count graph edits as changes to save, so neither does this.
	for (USoundSubmixGraphNode* GraphNode : FindOpenGraphNodes(Submix))
	{
		UPackage* GraphPackage = GraphNode->GetPackage();
		const bool bWasDirty = GraphPackage->IsDirty();
		GraphNode->Modify();
		GraphNode->NodeComment = Text;
		GraphNode->bCommentBubbleVisible = bShowBubble;
		GraphNode->GetGraph()->NotifyGraphChanged();
		if (!bWasDirty)
		{
			GraphPackage->SetDirtyFlag(false);
		}
	}
}

void UAudioAssetEditorSubsystem::SaveAudioSettings()
{
	UAudioSettings* Settings = GetMutableDefault<UAudioSettings>();
	UE::Audio::EditorScripting::SaveDefaultConfig(TEXT("SaveAudioSettings"), *Settings, Settings->GetDefaultConfigFilename());
}

void UAudioAssetEditorSubsystem::ReimportSoundWave(USoundWave* SoundWave, const FString& SourceFile)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("ReimportSoundWave");
	if (!SoundWave)
	{
		RaiseError(FunctionName, TEXT("SoundWave must not be None"));
		return;
	}

	if (!CheckCanWriteAsset(FunctionName, SoundWave))
	{
		return;
	}

	UAssetImportData* ImportData = SoundWave->AssetImportData;
	if (!ImportData)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no import data"), *ToDisplayPath(SoundWave)));
		return;
	}

	const FString PreviousFile = ImportData->GetFirstFilename();
	const FString Filename = SourceFile.IsEmpty() ? PreviousFile : FPaths::ConvertRelativePathToFull(SourceFile);
	if (Filename.IsEmpty())
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no source file; pass SourceFile"), *ToDisplayPath(SoundWave)));
		return;
	}

	if (!IFileManager::Get().FileExists(*Filename))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("source file '%s' does not exist"), *Filename));
		return;
	}

	// Point the import data at the new file up front: handing it to the reimport manager as a preferred file instead
	// makes the sound reimport handler prompt when the extension changes.
	const bool bChangesFile = Filename != PreviousFile;
	if (bChangesFile)
	{
		ImportData->UpdateFilenameOnly(Filename);
	}

	if (!FReimportManager::Instance()->Reimport(SoundWave, false /* bAskForNewFileIfMissing */, false /* bShowNotification */, FString(), nullptr, INDEX_NONE, false /* bForceNewFile */, true /* bAutomated */))
	{
		if (bChangesFile)
		{
			ImportData->UpdateFilenameOnly(PreviousFile);
		}
		RaiseError(FunctionName, FString::Printf(TEXT("failed to reimport '%s' from '%s'; the output log has details"), *ToDisplayPath(SoundWave), *Filename));
	}
}

USoundWave* UAudioAssetEditorSubsystem::ImportSoundWave(
	const FString& SourceFile,
	const FString& PackagePath,
	const FString& AssetName,
	USoundWave* TemplateSoundWave)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("ImportSoundWave");
	FString InternalPackagePath;
	if (!CheckCanCreateAssetClass(FunctionName, USoundWave::StaticClass())
		|| !CheckCanCreateAsset(FunctionName, PackagePath, AssetName, InternalPackagePath)
		|| (TemplateSoundWave && !CheckCanReadAsset(FunctionName, TemplateSoundWave)))
	{
		return nullptr;
	}

	if (SourceFile.IsEmpty())
	{
		RaiseError(FunctionName, TEXT("SourceFile must not be empty"));
		return nullptr;
	}

	const FString Filename = FPaths::ConvertRelativePathToFull(SourceFile);
	if (!IFileManager::Get().FileExists(*Filename))
	{
		RaiseError(FunctionName, FString::Printf(TEXT("source file '%s' does not exist"), *Filename));
		return nullptr;
	}

	// An automated import skips the factory's own template lookup, which reads the Content Browser selection.
	USoundFactory* Factory = NewObject<USoundFactory>();
	Factory->SuppressImportDialogs();
	Factory->SetTemplateSoundWave(TemplateSoundWave);

	const TStrongObjectPtr<UAssetImportTask> Task(NewObject<UAssetImportTask>());
	Task->Filename = Filename;
	Task->DestinationPath = InternalPackagePath;
	Task->DestinationName = AssetName;
	Task->Factory = Factory;
	Task->bAutomated = true;
	Task->bSave = false;
	FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().ImportAssetTasks({ Task.Get() });

	for (UObject* Imported : Task->GetObjects())
	{
		if (USoundWave* SoundWave = Cast<USoundWave>(Imported))
		{
			return SoundWave;
		}
	}
	RaiseError(FunctionName, FString::Printf(TEXT("failed to import '%s'; the output log has details"), *Filename));
	return nullptr;
}

float UAudioAssetEditorSubsystem::GetAttenuationGainAtLocation(const FSoundAttenuationSettings& Settings, const FTransform& SourceTransform, const FVector& ListenerLocation) const
{
	using namespace AudioAssetEditorSubsystemPrivate;

	if (!CheckCanEvaluateAttenuation(TEXT("GetAttenuationGainAtLocation"), Settings))
	{
		return 0.0f;
	}

	return GetGainAtLocation(Settings, SourceTransform, ListenerLocation);
}

float UAudioAssetEditorSubsystem::GetAttenuationMaxDistance(const FSoundAttenuationSettings& Settings) const
{
	using namespace AudioAssetEditorSubsystemPrivate;

	if (!CheckCanEvaluateAttenuation(TEXT("GetAttenuationMaxDistance"), Settings))
	{
		return 0.0f;
	}

	return Settings.bAttenuate ? Settings.GetMaxDimension() : static_cast<float>(FAudioDevice::GetMaxWorldDistance());
}

float UAudioAssetEditorSubsystem::GetSoundAttenuationGainAtLocation(const USoundBase* Sound, const FTransform& SourceTransform, const FVector& ListenerLocation) const
{
	using namespace UE::Audio::EditorScripting;
	using namespace AudioAssetEditorSubsystemPrivate;

	const TCHAR* FunctionName = TEXT("GetSoundAttenuationGainAtLocation");
	if (!Sound)
	{
		RaiseError(FunctionName, TEXT("Sound must not be None"));
		return 0.0f;
	}

	if (!CheckCanReadAsset(FunctionName, Sound) || !CheckCanEvaluateSoundAttenuation(FunctionName, *Sound))
	{
		return 0.0f;
	}

	const FSoundAttenuationSettings* SoundSettings = Sound->GetAttenuationSettingsToApply();
	const float SoundGain = SoundSettings ? GetGainAtLocation(*SoundSettings, SourceTransform, ListenerLocation) : 1.0f;

	const USoundCue* SoundCue = Cast<USoundCue>(Sound);
	if (!SoundCue || !SoundCue->FirstNode)
	{
		return SoundGain;
	}

	return GetLoudestPathGain(*SoundCue->FirstNode, SoundGain, SourceTransform, ListenerLocation).Get(SoundGain);
}

float UAudioAssetEditorSubsystem::GetSoundMaxDistance(const USoundBase* Sound) const
{
	using namespace UE::Audio::EditorScripting;
	using namespace AudioAssetEditorSubsystemPrivate;

	const TCHAR* FunctionName = TEXT("GetSoundMaxDistance");
	if (!Sound)
	{
		RaiseError(FunctionName, TEXT("Sound must not be None"));
		return 0.0f;
	}

	if (!CheckCanReadAsset(FunctionName, Sound) || !CheckCanEvaluateSoundAttenuation(FunctionName, *Sound))
	{
		return 0.0f;
	}

	return Sound->GetMaxDistance();
}

#undef LOCTEXT_NAMESPACE
