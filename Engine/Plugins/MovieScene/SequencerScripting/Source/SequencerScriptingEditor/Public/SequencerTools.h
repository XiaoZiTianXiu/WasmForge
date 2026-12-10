// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "MovieSceneCaptureDialogModule.h"
#include "MovieSceneBindingProxy.h"
#include "MovieSceneTrack.h"
#include "MovieSceneTimeUnit.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "SequencerTools.generated.h"

#define UE_API SEQUENCERSCRIPTINGEDITOR_API

class IModuleInterface;
class ULevelSequence;
class UMovieSceneUserImportFBXSettings;
struct FMovieSceneEvent;
struct FSequencerScriptingRange;

class UFbxExportOption;
class UAnimSequenceExportOption;
class UAnimSequence;
class UPoseAsset;
class UMovieSceneSequencePlayer;
class UMovieScene3DTransformSection;
class UMovieScene3DTransformTrack;

class UMovieSceneEventSectionBase;
class UK2Node_CustomEvent;

class UAnimSeqExportOption;
class UMovieSceneUserImportFBXControlRigSettings;

class ULevelSequenceAnimSequenceLink;
class UAnimSequenceLevelSequenceLink;

DECLARE_DYNAMIC_DELEGATE_OneParam(FOnRenderMovieStopped, bool, bSuccess);
DECLARE_DYNAMIC_DELEGATE_RetVal(bool, FCheckCanCompleteDelegate);


USTRUCT(BlueprintType)
struct FSequencerBoundObjects
{
	GENERATED_BODY()

	FSequencerBoundObjects()
	{}

	FSequencerBoundObjects(FMovieSceneBindingProxy InBindingProxy, const TArray<UObject*>& InBoundObjects)
		: BindingProxy(InBindingProxy)
		, BoundObjects(InBoundObjects)
	{}

	UPROPERTY(BlueprintReadWrite, Category=Binding)
	FMovieSceneBindingProxy BindingProxy;

	UPROPERTY(BlueprintReadWrite, Category=Binding)
	TArray<TObjectPtr<UObject>> BoundObjects;
};

/** Wrapper around result of quick binding for event track in sequencer. */
USTRUCT(BlueprintType)
struct FSequencerQuickBindingResult
{
	GENERATED_BODY()

	FSequencerQuickBindingResult() : EventEndpoint(nullptr) {}

	/** Actual endpoint wrapped by this structure.  */
	UPROPERTY()
	TObjectPtr<UK2Node_CustomEvent> EventEndpoint;

	/** Names of the payload variables of the event. */
	UPROPERTY(BlueprintReadOnly, Category = Data)
	TArray<FString> PayloadNames;

};

USTRUCT(BlueprintType)
struct FSequencerExportFBXParams
{
	GENERATED_BODY()

	FSequencerExportFBXParams() {}
	FSequencerExportFBXParams(UWorld* InWorld, ULevelSequence* InSequence, ULevelSequence* InRootSequence, const TArray<FMovieSceneBindingProxy>& InBindings, const TArray<UMovieSceneTrack*>& InTracks, UFbxExportOption* InOverrideOptions, const FString& InFBXFileName)
		: World(InWorld)
		, Sequence(InSequence)
		, RootSequence(InRootSequence)
		, Bindings(InBindings)
		, Tracks(InTracks)
		, OverrideOptions(InOverrideOptions)
		, FBXFileName(InFBXFileName) {}
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movie Scene")
	TObjectPtr<UWorld> World;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movie Scene")
	TObjectPtr<ULevelSequence> Sequence;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movie Scene")
	TObjectPtr<ULevelSequence> RootSequence;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movie Scene")
	TArray<FMovieSceneBindingProxy> Bindings;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movie Scene")
	TArray<TObjectPtr<UMovieSceneTrack>> Tracks;
	
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movie Scene")
	TObjectPtr<UFbxExportOption> OverrideOptions;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Movie Scene")
	FString FBXFileName;
};

/** 
 * This is a set of helper functions to access various parts of the Sequencer API via Python. Because Sequencer itself is not suitable for exposing, most functionality
 * gets wrapped by UObjects that have an easier API to work with. This UObject provides access to these wrapper UObjects where needed. 
 */
UCLASS(MinimalAPI, Transient, meta=(ScriptName="SequencerTools"))
class USequencerToolsFunctionLibrary : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()
public:
	virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;

	/**
	* Attempts to render a sequence to movie based on the specified settings. This will automatically detect
	* if we're rendering via a PIE instance or a new process based on the passed in settings. Will return false
	* if the state is not valid (ie: null or missing required parameters, capture in progress, etc.), true otherwise.
	*/
	UE_DEPRECATED(5.3, "SequencerTools::RenderMovie has been deprecated, please use Movie Render Queue")
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Movie Rendering", meta=(DeprecatedFunction))
	static UE_API bool RenderMovie(class UMovieSceneCapture* InCaptureSettings, FOnRenderMovieStopped OnFinishedCallback);

	/** 
	* Returns if Render to Movie is currently in progress.
	*/
	UE_DEPRECATED(5.3, "SequencerTools::IsRenderingMovie has been deprecated, please use Movie Render Queue")
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Movie Rendering", meta=(DeprecatedFunction))
	static bool IsRenderingMovie()
	{
		IMovieSceneCaptureDialogModule& MovieSceneCaptureModule = FModuleManager::Get().LoadModuleChecked<IMovieSceneCaptureDialogModule>("MovieSceneCaptureDialog");
		return MovieSceneCaptureModule.GetCurrentCapture().IsValid();
	}

	/**
	* Attempts to cancel an in-progress Render to Movie. Does nothing if there is no render in progress.
	*/
	UE_DEPRECATED(5.3, "SequencerTools::CancelMovieRender has been deprecated, please use Movie Render Queue")
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Movie Rendering", meta=(DeprecatedFunction))
	static UE_API void CancelMovieRender();

public:

	/*
	 * Retrieve all objects currently bound to the specified binding identifiers. The sequence will be evaluated in lower bound of the specified range, 
	 * which allows for retrieving spawnables in that period of time.
	 */
	UE_DEPRECATED(5.3, "SequencerTools::GetBoundObjects has been deprecated because it doesn't work with Spawnables, please use ULevelSequenceEditorBlueprintLibrary::GetBoundObjects which operates on the currently opened sequence in Editor")
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools", meta=(DeprecatedFunction))
	static UE_API TArray<FSequencerBoundObjects> GetBoundObjects(UWorld* InWorld, ULevelSequence* InSequence, const TArray<FMovieSceneBindingProxy>& InBindings, const FSequencerScriptingRange& InRange);

	/*
	 * Get the object bindings for the requested object. The sequence will be evaluated in lower bound of the specified range, 
	 * which allows for retrieving spawnables in that period of time.
	 */
	UE_DEPRECATED(5.3, "SequencerTools::GetObjectBindings has been deprecated because it doesn't work with Spawnables, please use ULevelSequenceEditorBlueprintLibrary::GetObjectBindings which operates on the currently opened sequence in Editor")
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools", meta=(DeprecatedFunction))
	static UE_API TArray<FSequencerBoundObjects> GetObjectBindings(UWorld* InWorld, ULevelSequence* InSequence, const TArray<UObject*>& InObject, const FSequencerScriptingRange& InRange);

public:

	/** Export bindings and tracks to an FBX file. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | FBX", meta=(AICallable, AIAccessMode="Write"))
	static UE_API bool ExportLevelSequenceFBX(const FSequencerExportFBXParams& InParams);
	
	/**
	 * Export Passed in Binding as an Anim Sequence. Note use this when you want to export without an open Level Sequence in Sequencer, and
	 * know that all spawnables that may be dynamically created and destroyed will be valid. If the spawnable won't be fully created and you have
	 * an open Sequencer use UControlRigSequencerEditorLibrary::ExportAnimSequenceFromSequencer instead.
	 *
	 * The animation asset must be writable, as must ExportOptions when provided. The binding must belong to Sequence.
	 * The exported range is the sequence's playback range, which must be non-empty and bounded, unless ExportOptions
	 * enables a custom time range; that range must then have a positive display rate and an end frame at or after its start.
	 * Creating a link also requires a writable sequence.
	 *
	 * @param World World in which to evaluate the sequence.
	 * @param Sequence Source level sequence.
	 * @param AnimSequence Existing animation asset to overwrite.
	 * @param ExportOptions Animation export settings, or null to use the default settings. A class default object is copied, never modified.
	 * @param Binding Skeletal-mesh binding owned by Sequence.
	 * @param bCreateLink Whether to add reciprocal links after a successful export.
	 * @return True if export succeeds; false, with a script error, if validation or export fails.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta=(AICallable, AIAccessMode="Write"))
	static UE_API bool ExportAnimSequence(UWorld* World, ULevelSequence*  Sequence, UAnimSequence* AnimSequence, UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding, bool bCreateLink);
	
	/*
	* Version of ExportAnimSequence, which will spawn in all actors in the sequence and then wait for the provided Delegate to return true before exporting.
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation")
	static UE_API bool ExportAnimSequenceWaitForDelegate(UWorld* World, ULevelSequence* Sequence, UAnimSequence* AnimSequence, UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding, bool bCreateLink, const FCheckCanCompleteDelegate Delegate);

	/**
	 * Links a LevelSequence's SkeletalMesh binding to an existing anim sequence.
	 * Both assets must be writable, and the binding must belong to the sequence.
	 * @param Sequence Level sequence to link from.
	 * @param AnimSequence Animation asset to link to.
	 * @param ExportOptions Settings to use when the link triggers an animation update, or null to use the default settings.
	 * @param Binding Binding owned by Sequence.
	 * @return True if reciprocal links are created or updated; false if validation or linking fails.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta=(AICallable, AIAccessMode="Write"))
	static UE_API bool LinkAnimSequence(ULevelSequence* Sequence, UAnimSequence* AnimSequence, const UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding);

	/**
	 * Checks everything LinkAnimSequence checks before linking, without raising: valid assets, a writable level sequence and AnimSequence,
	 * a binding in the sequence, a writable AnimSequence the link would replace, and an asset reference filter that allows the link.
	 * Returns false and fills OutError with the error LinkAnimSequence would raise. Null ExportOptions means the default settings.
	 */
	static UE_API bool CanLinkAnimSequence(ULevelSequence* Sequence, UAnimSequence* AnimSequence, const UAnimSeqExportOption* ExportOptions, const FMovieSceneBindingProxy& Binding, FString& OutError);

	/**
	 * Imports an Anim Sequence's root bone animation as keys on a new additive section of a Transform track, as the Transform track's
	 * Import Anim Sequence menu does, with the first key at StartFrame instead of the current time.
	 * Raises a script error, adding nothing, if the track is null, read-only or not in a movie scene, or the Anim Sequence is null, not visible
	 * (as in UEFN) or has no bone tracks.
	 * @param TransformTrack Transform track to add the section to.
	 * @param AnimSequence Anim Sequence whose root bone animation to import.
	 * @param StartFrame Frame of the first key.
	 * @param TimeUnit Unit of StartFrame.
	 * @return The new section, or null on failure.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UMovieScene3DTransformSection* ImportAnimSequenceTransforms(UMovieScene3DTransformTrack* TransformTrack, UAnimSequence* AnimSequence, FFrameNumber StartFrame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/*
	 * Clear all linked anim sequences between this level sequence and any linked anim sequences
	 *
	 * @InLevelSequence LevelSequence to clean links for
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation")
	static UE_API void ClearLinkedAnimSequences(ULevelSequence* InLevelSequence);

	/**
	 * Get the link to the level sequence if it exists on this anim sequence
	 * @param InAnimSequence Animation asset to inspect.
	 * @return The link, or nullptr when a valid asset has no link or access is denied.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta=(AICallable, AIAccessMode="Read"))
	static UE_API UAnimSequenceLevelSequenceLink* GetLevelSequenceLinkFromAnimSequence(UAnimSequence* InAnimSequence);

	/**
	 * Get the links to the anim sequences if they exist on this level sequence
	 * @param InLevelSequence Level sequence to inspect.
	 * @return The links, or nullptr when a valid asset has no links or access is denied.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta=(AICallable, AIAccessMode="Read"))
	static UE_API ULevelSequenceAnimSequenceLink* GetAnimSequenceLinkFromLevelSequence(ULevelSequence* InLevelSequence);

	/**
	 * Import animation and cameras from an FBX file onto bindings of a level sequence, as one undoable transaction.
	 * The sequence and World must be writable and the sequence's movie scene must not be read-only. Every binding must
	 * belong to InSequence; child bindings of the passed bindings are imported too.
	 *
	 * @param InWorld World used to resolve and spawn bound objects.
	 * @param InSequence Level sequence to import into.
	 * @param InBindings Bindings, owned by InSequence, that receive the imported data.
	 * @param InImportFBXSettings Settings that control the import.
	 * @param InImportFilename Path to an existing FBX file to import from.
	 * @param ActorContext Optional level sequence actor in InWorld that plays InSequence. Its sequence player is used for the import;
	 *        when null, a temporary player is created and destroyed afterwards.
	 * @return True if the import succeeds; false, with a script error, if validation or the import fails.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | FBX", meta=(AICallable, AIAccessMode="Write"))
	static UE_API bool ImportLevelSequenceFBX(UWorld* InWorld, ULevelSequence* InSequence, const TArray<FMovieSceneBindingProxy>& InBindings, UMovieSceneUserImportFBXSettings* InImportFBXSettings, const FString& InImportFilename, ALevelSequenceActor* ActorContext = nullptr);

	/**
	 * Import an Edit Decision List (EDL) file onto a level sequence's cinematic shot track, as one undoable transaction.
	 * The sequence's movie scene must be writable. Fails, leaving the shot track unchanged, if the file has no
	 * recognized shot events and the track was not already empty.
	 *
	 * @param Sequence Level sequence to import into.
	 * @param ImportFilename Path to an existing EDL file to import from.
	 * @return True if the import succeeds. Returns false, with a script error, if validation or the import fails.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API bool ImportLevelSequenceEDL(ULevelSequence* const Sequence, const FString& ImportFilename);

	/**
	 * Import a Final Cut Pro 7 XML file onto a level sequence's cinematic shot and audio tracks, as one undoable transaction.
	 * The sequence's movie scene must be writable.
	 *
	 * @param Sequence Level sequence to import into.
	 * @param ImportFilename Path to an existing FCPXML file to import from.
	 * @return True if the import succeeds. Returns false, with a script error, if validation or the import fails.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API bool ImportLevelSequenceFCPXML(ULevelSequence* const Sequence, const FString& ImportFilename);

	/**
	 * Export a level sequence's cinematic shot track to an Edit Decision List (EDL) file. Audio tracks are not exported.
	 * Also writes sibling .rv and .bat files at the same base path, replacing SaveFilename's own extension.
	 * Fails if the sequence has no cinematic shot track or no active, fully-ranged shot sections.
	 *
	 * @param Sequence Level sequence to export.
	 * @param SaveFilename Path to write the .edl file to.
	 * @param HandleFrames Extra frames of handle included before and after each shot. Must not be negative.
	 * @param MovieExtension Movie file extension recorded for each shot's referenced movie file, for example ".avi" or ".mov".
	 * @return True if the export succeeds. Returns false, with a script error, if validation or the export fails.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API bool ExportLevelSequenceEDL(ULevelSequence* const Sequence
		, const FString& SaveFilename
		, const int32 HandleFrames = 8
		, const FString& MovieExtension = TEXT(".avi"));

	/**
	 * Export a level sequence's cinematic shot and audio tracks to a Final Cut Pro 7 XML file.
	 *
	 * @param Sequence Level sequence to export.
	 * @param SaveFilename Path to write the .xml file to.
	 * @param FilenameFormat Filename pattern recorded for each shot's referenced movie file. A value other than "{shot_name}" adds a warning message to the log, since that is the only format FCP 7 XML import expects.
	 * @param ResX Resolution width recorded in the exported file. Must be positive.
	 * @param ResY Resolution height recorded in the exported file. Must be positive.
	 * @param HandleFrames Extra frames of handle included before and after each shot. Must not be negative.
	 * @param MovieExtension Movie file extension recorded for each shot's referenced movie file, for example ".avi" or ".mov".
	 * @return True if the export succeeds. Returns false, with a script error, if validation or the export fails.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API bool ExportLevelSequenceFCPXML(ULevelSequence* const Sequence
		, const FString& SaveFilename
		, const FString& FilenameFormat = TEXT("{shot_name}")
		, const int32 ResX = 1280
		, const int32 ResY = 720
		, const int32 HandleFrames = 8
		, const FString& MovieExtension = TEXT(".avi"));

public:
	/**
	 * Create an event from a previously created blueprint endpoint and a payload. The resulting event should be added only
	 * to a channel of the section that was given as a parameter.
	 * @param InSequence Main level sequence that holds the event track and to which the resulting event should be added.
	 * @param InSection Section of the event track of the main sequence.
	 * @param InEndpoint Previously created endpoint.
	 * @param InPayload Values passed as payload to event, count must match the numbers of payload variable names in @InEndpoint.
	 * @return The created movie event.
	 * @see CreateQuickBinding
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation")
	static UE_API FMovieSceneEvent CreateEvent(UMovieSceneSequence* InSequence, UMovieSceneEventSectionBase* InSection, const FSequencerQuickBindingResult& InEndpoint, const TArray<FString>& InPayload);

	/**
	 * Check if an endpoint is valid and can be used to create movie scene event.
	 * @param InEndpoint Endpoint to check.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation")
	static UE_API bool IsEventEndpointValid(const FSequencerQuickBindingResult& InEndpoint);

	/**
	 * Create a quick binding to an actor's member method to be used in an event sequence.
	 * @param InActor Actor that will be bound
	 * @param InFunctionName Name of the method, as it is displayed in the Blueprint Editor. eg. "Set Actor Scale 3D"
	 * @param bCallInEditor Should the event be callable in editor.
	 * @return The created binding.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation")
	static UE_API FSequencerQuickBindingResult CreateQuickBinding(UMovieSceneSequence* InSequence, UObject* InObject, const FString& InFunctionName, bool bCallInEditor);

	/*
	 * Import FBX onto a control rig with the specified track name
	 *
	 * @InWorld World to import to
	 * @InSequence InSequence to import
	 * @ActorWithControlRigTrack ActorWithControlRigTrack The name of the actor with the control rig track we are importing onto
	 * @SelectedControlRigNames  List of selected control rig names. Will use them if  ImportFBXControlRigSettings->bImportOntoSelectedControls is true
	 * @ImportFBXControlRigSettings Settings to control import.
	 * @InImportFileName Path to fbx file to create
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | FBX")
	static UE_API bool ImportFBXToControlRig(UWorld* World, ULevelSequence* InSequence, const FString& ActorWithControlRigTrack, const TArray<FString>& SelectedControlRigNames,
		UMovieSceneUserImportFBXControlRigSettings* ImportFBXControlRigSettings,
		const FString& ImportFilename);

	/** Exports an FBX from the section to key of the control rig track of the actor with the given name. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | FBX")
	static UE_API bool ExportFBXFromControlRig(ULevelSequence* Sequence, const FString& ActorWithControlRigTrack, const UMovieSceneUserExportFBXControlRigSettings* ExportFBXControlRigSettings);
};

#undef UE_API
