// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineMovementSource.h"
#include "AnimGenOfflineTargetPoseData.h"
#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "EditorSubsystem.h"
#include "Math/Rotator.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Templates/SharedPointer.h"
#include "Templates/SubclassOf.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"

#include "AnimGenOfflineScriptingSubsystem.generated.h"

#define UE_API ANIMGENOFFLINE_API

class AActor;
class UAnimGenOfflineGeneratorSection;
class UAnimGenOfflinePoseGenerator;
class UAnimGenOfflineTrajectoryGenerator;
class UAnimSequence;
class UAsyncFunctionResultString;
class UIKRetargeter;
class ULevelSequence;
class USkeletalMesh;
struct FAnimGenOfflineInferenceInput;

namespace UE::AnimGenOffline::Scripting::GenerationHelpers
{
	class FGenerationTracker;
}

/** The space in which offsets and directions for stored target poses are given. */
UENUM(BlueprintType)
enum class EAnimGenOfflineTargetSpace : uint8
{
	// Relative to the character as it stands in that target pose: X is forward (where the hips face), Y is to its right, Z is up.
	Character,

	// World axes.
	World,

	// The bone itself: translation along the axes of its parent bone, rotation around the axes of the bone.
	Bone
};

/** Whether AddCharacter sets up an optional part of the character. */
UENUM(BlueprintType)
enum class EAnimGenOfflineCharacterFeature : uint8
{
	// What the Add Character Defaults in the project settings say. The dialog starts with them too, then applies what the user chose last.
	ProjectDefault,

	Enabled,

	Disabled
};

/** What an inference worker reports about its model. The worker sets it itself where it loads and unloads, it is never derived from memory use. */
enum class EAnimGenOfflineWorkerModelState : uint8
{
	// The worker is alive, but its script never reports a model state.
	NotReported,

	// No model is in memory. Also the state of a worker that is not running.
	NotLoaded,

	// The worker is loading its model right now.
	Loading,

	// The model is in memory.
	Loaded
};

/** The name GetWorkerStatus uses for a model state: not_reported, not_loaded, loading or loaded. */
UE_API const TCHAR* LexToString(EAnimGenOfflineWorkerModelState ModelState);

/** The state of one inference worker as GetWorkerStatus reports it, for C++ callers in pose generator plugins. */
struct FAnimGenOfflineWorkerStatus
{
	// Full path of the worker script, and the registered pose generator class that runs it when there is one.
	FString ScriptPath;
	TWeakObjectPtr<UClass> GeneratorClass;
	FString GeneratorDisplayName;

	// The status name: not_started, idle, running, done, error or canceled.
	FString Status;

	// The current phase in words, and extra detail from the worker such as a download size.
	FString StatusText;
	FString StatusDetail;

	// GPU memory the worker has allocated in bytes. Only meaningful while bIsRunning is true. It says nothing about ModelState.
	uint64 VideoMemoryBytes = 0;

	// What the worker reports about its model, and the bits its generator defines for a loaded model, such as devices.
	// The guide of the generator plugin explains the bits. ListPoseGeneratorClasses names it as agent_guide.
	EAnimGenOfflineWorkerModelState ModelState = EAnimGenOfflineWorkerModelState::NotLoaded;
	int32 ModelDetailFlags = 0;

	// The phase code the generator defines for its worker, zero for none.
	int32 StatusCode = 0;

	// Progress of the running job from 0 to 1.
	float Progress = 0.0f;

	// Whether the worker process is alive.
	bool bIsRunning = false;

	// Whether the worker was shut down and its process has not ended yet. It is alive, but takes no work and holds no model.
	bool bIsExiting = false;

	// Whether any generation is queued or running in the editor, for any worker.
	bool bIsGenerating = false;
};

/** How a request that generates nothing ended, for C++ callers in pose generator plugins. See RunWorkerControlRequest. */
struct FAnimGenOfflineWorkerControlResult
{
	// Whether the request reached a worker, and whether it ended within the wait. One that still runs holds back generations until it ends.
	bool bSent = false;
	bool bFinished = false;

	// Whether the worker reported success, and otherwise its result code and error message.
	bool bSucceeded = false;
	int32 ResultCode = -1;
	FString ErrorMessage;

	// How long the caller waited, in seconds.
	double Seconds = 0.0;
};

/**
 * Authors, generates, inspects and exports AnimGenOffline Generated Animation sections for Python and AI agents.
 *
 * Canonical workflow:
 * 1. OpenOrCreateLevelSequence gives the level sequence.
 * 2. AddCharacter or AddCharacterFromFavorite (see ListCharacterFavorites) returns the section every other function takes.
 * 3. DescribeSection, then SetPoseGeneratorProperties, and SetAnimDescription or SetAnimDescriptionKeys for the text prompt.
 * 4. SetMovementSource, then SetCharacterPath for Sequencer movement or AddTargetLocationKeys for generated movement.
 * 5. AddTargetPoseKeys or AddEffectorTargetKeys, shaped with OffsetTargetPoseBones and AimTargetPoseBones.
 * 6. GenerateAnimationsAsync, whose report carries a motion summary per section.
 * 7. GetTargetErrors, GetPathErrors, GetGeneratedMotionSummary and GetGeneratedBoneTransforms for numerical evidence, then ExportAnimation.
 * AddSection adds a further section for a route in parts. RemoveCharacter takes a character out of the sequence again,
 * RemoveGeneratedAnimationTrack only its Generated Animation track.
 *
 * Functions open the level sequence in Sequencer themselves, no UI interaction is required. Frames are display rate frames of the
 * sequence, units are centimeters and degrees in world space. Rich results are compact JSON text with snake_case keys and object
 * paths as strings. Invalid input raises a script error, so Python gets an exception and AI tools get an error result. The two
 * generate functions are the exception: they return a result that completes with the error text.
 *
 * An edit of a sequence is one undoable transaction and marks the section outdated, except the trajectory generator setters, SetExportSettings,
 * SetSectionOptions, SetAutoKeyChannels and ApplyTargetPoseToControlRig. Settings and favorites are saved to disk on change and not
 * undoable, except a favorite thumbnail capture, which is one undo step.
 *
 * Every function is both PythonCallable and an MCP tool (AICallable), registered with the toolset registry when it is loaded.
 */
UCLASS(MinimalAPI)
class UAnimGenOfflineScriptingSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;

	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;

	/** Lists the character favorites of the Add Character dialog as JSON: id, name, completeness, mesh or actor class with main_mesh, pose generator, Control Rig and retargeters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString ListCharacterFavorites();

	/** Saves a new project favorite and returns its id. A name a favorite or plugin default has is refused. A rig asset or FK turns the rig on.
	 * bAddToSourceControl marks the file for add. A failed add logs a warning, the id still returns. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FName CreateCharacterFavorite(
		const FString& Name,
		USkeletalMesh* SkeletalMesh = nullptr,
		TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass = nullptr,
		bool bCreateSpline = true,
		bool bAddTransformTrack = true,
		bool bSetupControlRig = false,
		UObject* ControlRigAsset = nullptr,
		TSubclassOf<AActor> ActorClass = nullptr,
		FName MainMeshComponentName = NAME_None,
		bool bUseFKControls = false,
		UIKRetargeter* ForwardRetargeter = nullptr,
		UIKRetargeter* ReverseRetargeter = nullptr,
		bool bAddToSourceControl = false);

	/** Sets the favorite settings a JSON object names and saves, checking a tracked file out. A plugin default gets a project override. A new
	 * pose_generator_class resets retargeters, mesh and rig. Returns it with source_control_action. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString UpdateCharacterFavorite(const FString& NameOrId, const FString& SettingsJson);

	/** Renames a favorite and saves it, checking a tracked file out. A plugin default gets a project override. A name of a favorite or default is refused.
	 * Returns the favorite with source_control_action. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString RenameCharacterFavorite(const FString& NameOrId, const FString& NewName);

	/** Copies a favorite with its thumbnail and returns the id of the copy. An empty name takes the first free of Copy, Copy 2 and so on.
	 * bAddToSourceControl marks the file for add. A failed add logs a warning, the id still returns. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FName DuplicateCharacterFavorite(const FString& NameOrId, const FString& NewName = TEXT(""), bool bAddToSourceControl = false);

	/** Saves the level viewport as the thumbnail of a project favorite, checking a tracked file out. One undo step. Plugin defaults are refused,
	 * overridden ones too. Returns the favorite with source_control_action. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString CaptureCharacterFavoriteThumbnail(const FString& NameOrId);

	/** Marks the file of a project favorite for add, as Mark for Add does. Never submits. Raises when source control is off or the file is unsaved,
	 * added or tracked. Returns id, name, file and source_control_action as JSON. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString AddCharacterFavoriteToSourceControl(const FString& NameOrId);

	/** Deletes a project favorite. That reverts a file marked for add or opens a tracked one for delete. Removing the override of a plugin default
	 * restores it. Returns JSON with source_control_action, or an empty string when none matches. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString RemoveCharacterFavorite(const FString& NameOrId);

	/** Opens the level sequence at an asset path in Sequencer, creating it unsaved if missing. 0 takes the project rate and duration. An existing one
	 * keeps its values. Read only folders are refused except /Temp. Never prompts or saves. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API ULevelSequence* OpenOrCreateLevelSequence(const FString& AssetPath, float DisplayRate = 0.0f, float DurationSeconds = 0.0f);

	/** Returns a level sequence as JSON: created_by_last_open_or_create, exists_on_disk, is_dirty, is_open_in_sequencer, display rate, tick resolution,
	 * start and end frame and duration in seconds. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString DescribeLevelSequence(ULevelSequence* Sequence);

	/** Adds a character as the dialog does. None takes the default mesh and generator. ActorClass is a Blueprint, MainMeshComponentName its mesh.
	 * A rig asset or bUseFKControls sets the rig up. Retargeters are optional. Returns the section. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API UAnimGenOfflineGeneratorSection* AddCharacter(
		ULevelSequence* Sequence,
		USkeletalMesh* SkeletalMesh = nullptr,
		TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass = nullptr,
		EAnimGenOfflineCharacterFeature CreateSpline = EAnimGenOfflineCharacterFeature::ProjectDefault,
		EAnimGenOfflineCharacterFeature AddTransformTrack = EAnimGenOfflineCharacterFeature::ProjectDefault,
		EAnimGenOfflineCharacterFeature SetupControlRig = EAnimGenOfflineCharacterFeature::ProjectDefault,
		UObject* ControlRigAsset = nullptr,
		TSubclassOf<AActor> ActorClass = nullptr,
		FName MainMeshComponentName = NAME_None,
		bool bUseFKControls = false,
		UIKRetargeter* ForwardRetargeter = nullptr,
		UIKRetargeter* ReverseRetargeter = nullptr);

	/** Adds the character of a favorite (id or name from ListCharacterFavorites) with its mesh or Blueprint, generator, rig and retargeters, and returns
	 * its section. Notes the use for the recent list of the dialog. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API UAnimGenOfflineGeneratorSection* AddCharacterFromFavorite(ULevelSequence* Sequence, const FString& FavoriteNameOrId);

	/** Removes the character of a section and DESTROYS its actor, with binding, sections, unshared spline and empty folder. An actor that was there
	 * before stays and only the track goes (removed_scope). One undo step. Returns JSON. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString RemoveCharacter(UAnimGenOfflineGeneratorSection* Section, bool bRemoveSpline = true);

	/** Removes the Generated Animation track of a section with the tracks it made, or only the section when the track holds more. The actor,
	 * its binding and all other tracks stay. One undo step. Returns what was removed as JSON. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString RemoveGeneratedAnimationTrack(UAnimGenOfflineGeneratorSection* Section);

	/** Returns the character of a section as JSON: binding, actor, mesh, main mesh, spline actor, transform tracks, Control Rig track,
	 * retargeters, edit mode, source favorite, volatile_fields. Opens the sequence in Sequencer if needed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString DescribeCharacter(UAnimGenOfflineGeneratorSection* Section);

	/** Sets up the Control Rig track for authoring target poses. None chooses the rig automatically, which fails when several rigs fit.
	 * bUseFKControls sets up FK bone controls. Does nothing when the character already has its authoring rig. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API void SetupControlRig(UAnimGenOfflineGeneratorSection* Section, UObject* ControlRigAsset = nullptr, bool bUseFKControls = false);

	/** Switches the character between edit mode (true, the Control Rig drives it) and view mode (the generated animation drives it). Needs a Control Rig. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API void SetCharacterEditing(UAnimGenOfflineGeneratorSection* Section, bool bEditing);

	/** Returns true when the character of the section is in edit mode, false in view mode or without a Control Rig. Opens the sequence in Sequencer when needed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API bool IsCharacterEditing(UAnimGenOfflineGeneratorSection* Section);

	/** Adds one character per animation sequence that follows the root motion trajectory of that sequence, like the Batch Import window. Returns the new sections in input order. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API TArray<UAnimGenOfflineGeneratorSection*> BatchImportAnimTrajectories(
		ULevelSequence* Sequence,
		const TArray<UAnimSequence*>& AnimSequences,
		USkeletalMesh* SkeletalMesh = nullptr,
		TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass = nullptr,
		bool bAutoArrange = true,
		double Padding = 150.0,
		const FString& ExportFolder = TEXT(""),
		bool bStartAtOrigin = true,
		bool bIncludeInBatchExport = true);

	/** Returns every setting once as JSON: live_update_enabled, editor_settings, user_state and global_settings keyed by property name or setting id,
	 * plus info with display names and types unless bIncludeInfo is false. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetSettings(bool bIncludeInfo = true);

	/** Sets settings from JSON names and values or the GetSettings shape and saves them in the user config, not a default file.
	 * Returns them with clamped. A wrong name, type, value or read only config raises an error and changes nothing. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetSettings(const FString& SettingsJson);

	/** Turns Live Updates on or off. While on, sections regenerate in the background when an input changes. Turn it off for scripted edits and generate explicitly. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API void SetLiveUpdateEnabled(bool bEnabled);

	/** Returns whether Live Updates is on. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API bool IsLiveUpdateEnabled();

	/** Returns the inference workers as JSON: script, generator class, is_running, is_exiting, model_state, vram_bytes, status, progress,
	 * VRAM totals and is_generating. The agent_guide of a generator explains its model_detail_flags bits. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetWorkerStatus();

	/** Cancels every generation, stops all inference workers and frees their models. The next generation starts its worker again. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "AnimGenOffline")
	UE_API void ShutdownWorkers();

	/** Returns the Generated Animation sections of a level sequence in the order their tracks were added this session, those of a track
	 * by start. A Character (binding guid or display name, as in the reports) keeps only its sections. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API TArray<UAnimGenOfflineGeneratorSection*> GetGeneratedAnimationSections(ULevelSequence* Sequence, const FString& Character = TEXT(""));

	/** Returns everything about a section as JSON: range, generators, anim description or held_anim_description, channels, auto key channels,
	 * retargeters, export, options, targets, generation state, volatile_fields (they change with no edit). */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString DescribeSection(UAnimGenOfflineGeneratorSection* Section);

	/** Lists the pose generator classes as JSON: capabilities, strengths, recommended_max_duration_seconds, follows_path, can_strafe,
	 * variation count, seed_property, agent_skill, agent_guide, agent_guide_file and the trajectory generator classes. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString ListPoseGeneratorClasses();

	/** Sets a pose generator of the class or none. What the new one supports carries over, none holds the anim description for the next one.
	 * Returns carried, dropped and held_anim_description. bUpdateCharacterMesh swaps a mesh that cannot play it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetPoseGenerator(UAnimGenOfflineGeneratorSection* Section, TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass,
		bool bUpdateCharacterMesh = false);

	/** Adds a Generated Animation track with a five second section to an existing binding, given by guid or display name, as the add track menu does.
	 * Returns the section. None for the class gives it the default pose generator. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API UAnimGenOfflineGeneratorSection* AddGeneratedAnimationTrack(ULevelSequence* Sequence, const FString& Binding,
		TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass = nullptr);

	/** Adds another Generated Animation section on the track of Section, StartFrame up to but without EndFrame, for a route in parts.
	 * None takes the class of Section. Overlaps with the character's sections are refused. Returns the new section. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API UAnimGenOfflineGeneratorSection* AddSection(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame, int32 EndFrame,
		TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass = nullptr);

	/** Returns the editable pose generator properties as JSON: class, display_name, properties by C++ name, and info with type, enum values, range
	 * and edit condition. bIncludeInfo false leaves out info. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetPoseGeneratorProperties(UAnimGenOfflineGeneratorSection* Section, bool bIncludeInfo = true);

	/** Sets pose generator properties from JSON by C++ name, enums by name, all or none, passing edit conditions. Returns changed, applied
	 * (every named one), previous (their values before), clamped, needs_regenerate, properties and warnings. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetPoseGeneratorProperties(UAnimGenOfflineGeneratorSection* Section, const FString& PropertiesJson);

	/** Replaces the trajectory generator of a section with a new instance of the class and returns it. None removes it. The path only changes when GenerateTrajectory runs. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API UAnimGenOfflineTrajectoryGenerator* SetTrajectoryGenerator(UAnimGenOfflineGeneratorSection* Section,
		TSubclassOf<UAnimGenOfflineTrajectoryGenerator> TrajectoryGeneratorClass);

	/** Returns the editable trajectory generator properties as JSON in the shape of GetPoseGeneratorProperties. bIncludeInfo false leaves out info. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetTrajectoryGeneratorProperties(UAnimGenOfflineGeneratorSection* Section, bool bIncludeInfo = true);

	/** Sets trajectory generator properties from JSON by C++ name and returns changed, applied, previous, clamped and properties as JSON.
	 * The path only changes when GenerateTrajectory runs. A refusal for another Mode names the Mode to send. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetTrajectoryGeneratorProperties(UAnimGenOfflineGeneratorSection* Section, const FString& PropertiesJson);

	/** Runs Generate Trajectory, optionally with a class and properties, switches to Sequencer movement and returns the path like
	 * GetCharacterPath plus clamped. It may resize the section. Target keys left outside the new range are removed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString GenerateTrajectory(UAnimGenOfflineGeneratorSection* Section,
		TSubclassOf<UAnimGenOfflineTrajectoryGenerator> TrajectoryGeneratorClass = nullptr,
		const FString& PropertiesJson = TEXT(""));

	/** Moves the character along world points at Speed in cm/s, 0 keeps the section length. FacingYawOffset -90 strafes right.
	 * CornerRadius rounds corners. Seconds: ramp up, ramp down, hold. Turn angles turn on the spot at each end, clockwise. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetCharacterPath(UAnimGenOfflineGeneratorSection* Section,
		const TArray<FVector>& WorldPoints,
		float Speed = 138.889f,
		bool bFaceAlongPath = true,
		float FacingYawOffset = 0.0f,
		float CornerRadius = 50.0f,
		float AccelerationSeconds = 0.0f,
		float DecelerationSeconds = 0.0f,
		float HoldSecondsAtEnd = 0.0f,
		bool bClearTargetKeys = false,
		float TurnAngleAtStart = 0.0f,
		float TurnSecondsAtStart = 1.0f,
		float TurnAngleAtEnd = 0.0f,
		float TurnSecondsAtEnd = 1.0f);

	/** Returns the Sequencer path as JSON: path_length and end up to the section end, peak_speed of the fastest frame, quality warnings,
	 * heading change, samples every N model frames. frame_rate is the model rate, frames are display frames. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetCharacterPath(UAnimGenOfflineGeneratorSection* Section, int32 SampleEveryFrames = 0);

	/** Sets the movement mode. Sequencer follows the Sequencer transform, a spline path or transform track. GeneratedAnimation lets the generator move the character, steered by target transforms. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API void SetMovementSource(UAnimGenOfflineGeneratorSection* Section, EAnimGenOfflineMovementSource MovementSource);

	/** Sets the forward (generator to character) and reverse (character to generator) IK Retargeter assets of a section. None means an automatically built retargeter. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API void SetRetargeters(UAnimGenOfflineGeneratorSection* Section, UIKRetargeter* ForwardRetargeter, UIKRetargeter* ReverseRetargeter);

	/** Turns the automatic retargeters into unsaved, editable IK Rig and IK Retargeter assets in the folder, assigns them and returns the retargeters as JSON. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString CreateRetargeterAssets(UAnimGenOfflineGeneratorSection* Section, const FString& FolderPath);

	/** Changes the export settings a JSON object names: include_in_batch_export, start_at_origin, output_asset_path. Others keep their value.
	 * A null path clears the output asset. The section stays up to date. Returns the export settings. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetExportSettings(UAnimGenOfflineGeneratorSection* Section, const FString& SettingsJson);

	/** Sets the section to StartFrame up to but without EndFrame. Keys and its own spline path move with the start, a new length leaves
	 * the path. Outdates the animation. Target keys left outside raise an error. Returns the range and warnings. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetSectionRange(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame, int32 EndFrame);

	/** Sets the section length in seconds and keeps its start, with the checks, effects and JSON result of SetSectionRange. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetSectionDuration(UAnimGenOfflineGeneratorSection* Section, float DurationSeconds);

	/** Changes the section options a JSON object names: auto_generate_on_change, show_foot_contacts, show_retarget_debug, mixed_animation_priority,
	 * mixed_animation_target. Others keep their value. The section stays up to date. Returns the options. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetSectionOptions(UAnimGenOfflineGeneratorSection* Section, const FString& OptionsJson);

	/** Sets which pose target channels get a key when a rig control is posed or a generated pose is captured: exactly the listed ids, see
	 * auto_key_channels in DescribeSection. Returns the auto key channels as JSON. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetAutoKeyChannels(UAnimGenOfflineGeneratorSection* Section, const TArray<FName>& ChannelIds);

	/** Returns the keys of a text channel as JSON: channel, display_name and keys with frame and text. An empty name picks the only text channel of the section. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetTextChannelKeys(UAnimGenOfflineGeneratorSection* Section, FName ChannelName = NAME_None);

	/** Replaces all keys of a text channel so the text switches at the given frames, one text per frame, and returns the keys as JSON.
	 * Empty arrays remove every key. For the anim description (prompt) of a generator use SetAnimDescriptionKeys. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetTextChannelKeys(UAnimGenOfflineGeneratorSection* Section, FName ChannelName, const TArray<int32>& Frames, const TArray<FString>& Texts);

	/** Returns the anim description (text prompt) of a section as JSON: supported, supports_keys, source, text, keys, keys_ignored, warnings and
	 * the segments the generator gets, each with auto_split, source_segment and source_key_index. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetAnimDescription(UAnimGenOfflineGeneratorSection* Section);

	/** Sets one anim description (text prompt) for the whole section and returns the result of GetAnimDescription. It wins over keys while
	 * set. An empty text clears it. A generator without anim descriptions raises an error that names its class. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetAnimDescription(UAnimGenOfflineGeneratorSection* Section, const FString& Text);

	/** Replaces the keyed anim descriptions (text prompts), one text per frame, and clears a text that would hide them. Returns the result of
	 * GetAnimDescription. Empty arrays remove every key. Raises when the generator cannot key it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetAnimDescriptionKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames, const TArray<FString>& Texts);

	/** Adds full body target pose keys storing the pose the character shows. A frame with a stored pose keeps it unless bRecapture.
	 * Returns the targets, warnings, recaptured_frames, control_rig_keyed, control_rig_pinned and max_position_error. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString AddTargetPoseKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames, bool bRecapture = false);

	/** Adds target keys for single effectors (hands, feet, hips) and returns the targets like AddTargetPoseKeys. A frame with a stored pose keeps it.
	 * bRecapture stores the shown pose again, bFromGeneratedPose the generated pose. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString AddEffectorTargetKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<EAnimGenOfflineEffector>& Effectors, const TArray<int32>& Frames,
		bool bFromGeneratedPose = false, bool bRecapture = false);

	/** Adds target keys on pose target channels by id: FullBody and the effector channels, the keyable entries of pose_target_channels in GetTargets.
	 * Any other channel is refused. Options and result as AddEffectorTargetKeys. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString AddPoseTargetChannelKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<FName>& ChannelIds, const TArray<int32>& Frames,
		bool bFromGeneratedPose = false, bool bRecapture = false);

	/** Adds target transform keys (2D location plus yaw relative to the generator facing axis) in GeneratedAnimation movement mode.
	 * Returns the targets with warnings. Empty Transforms captures the visible character at each frame. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString AddTargetTransformKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames, const TArray<FTransform>& Transforms);

	/** Adds target transform keys from world locations in cm and world facing yaws in degrees (0 is +X, 90 is +Y) in GeneratedAnimation
	 * movement mode. Returns the targets as GetTargets does plus warnings. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString AddTargetLocationKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames, const TArray<FVector>& Locations,
		const TArray<float>& FacingYaws);

	/** Rewrites the stored target transform of the key at a frame. Only X, Y and the yaw are used, the stored height stays. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API void SetTargetTransform(UAnimGenOfflineGeneratorSection* Section, int32 Frame, const FTransform& Transform);

	/** Removes pose target keys (full body and effectors) and target transform keys at the frames with their stored targets. Empty Frames
	 * removes all. Returns the targets as GetTargets does plus num_removed_keys and warnings. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString RemoveTargetKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames, bool bPoseTargets = true, bool bTransformTargets = true);

	/** Moves target keys from FromFrames to ToFrames with their stored targets. A keyed destination blocks its move unless bOverwrite.
	 * The Control Rig is keyed to match. Returns the targets, moved, blocked_moves, control_rig_keyed and warnings. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString MoveTargetKeys(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& FromFrames, const TArray<int32>& ToFrames,
		bool bPoseTargets = true, bool bTransformTargets = true, bool bOverwrite = false);

	/** Returns the stored targets as JSON: pose and transform keyframes, pose_target_channels, bone names, effector bones and chains, optionally all bone transforms.
	 * Changes nothing. is_stale means keys changed outside these functions. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetTargets(UAnimGenOfflineGeneratorSection* Section, bool bIncludeBoneTransforms = false);

	/** Places bones of the stored target pose of a frame at world transforms, limbs by IK. BoneNames: bone_names of GetTargets or effector names.
	 * PinnedBoneNames keep their place. An unreachable limb end is an error. Keys the Control Rig to match. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString SetTargetPoseBoneTransforms(UAnimGenOfflineGeneratorSection* Section, int32 Frame, const TArray<FName>& BoneNames,
		const TArray<FTransform>& WorldTransforms, const TArray<FName>& PinnedBoneNames);

	/** Offsets bones of the stored target pose at a frame in Character (X forward, Y right, Z up), World or Bone space, with limb IK.
	 * Moving a bone other than hips or limb ends stretches it. Names, pins, rig keys as SetTargetPoseBoneTransforms. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString OffsetTargetPoseBones(UAnimGenOfflineGeneratorSection* Section, int32 Frame, const TArray<FName>& BoneNames,
		const TArray<FRotator>& RotationOffsets, const TArray<FVector>& TranslationOffsets, const TArray<FName>& PinnedBoneNames,
		EAnimGenOfflineTargetSpace Space = EAnimGenOfflineTargetSpace::Character);

	/** Points bones of the target pose at a frame along directions in Character (+X forward, +Y right, +Z up) or World space. Returns
	 * aimed and direction_warnings for a vector that looks like world space. Pins as SetTargetPoseBoneTransforms. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString AimTargetPoseBones(UAnimGenOfflineGeneratorSection* Section, int32 Frame, const TArray<FName>& BoneNames,
		const TArray<FVector>& Directions, const TArray<FName>& PinnedBoneNames,
		EAnimGenOfflineTargetSpace Space = EAnimGenOfflineTargetSpace::Character);

	/** Copies the stored target pose of a frame to another frame and returns the targets like GetTargets plus warnings. bFollowCharacter
	 * moves the copy with the character, CharacterSpaceOffset adds cm. Rig keys as in SetTargetPoseBoneTransforms. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString CopyTargetPose(UAnimGenOfflineGeneratorSection* Section, int32 SourceFrame, int32 DestinationFrame,
		bool bFollowCharacter = true, FVector CharacterSpaceOffset = FVector::ZeroVector);

	/** Writes the stored target poses of the frames, or of all with empty Frames, to the Control Rig keys there. Stored poses stay, stale ones update first.
	 * Returns rig, control_rig_keyed and max_position_error in cm, overall and per frame. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString ApplyTargetPoseToControlRig(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames);

	/** Captures frames of the generated animation as target pose keys on the Auto Key Channels, Full Body when none is on, and keys a rig.
	 * Returns the targets plus keyed_channels, full_body_fallback, control_rig_keyed and warnings. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString AddKeysFromGeneratedPose(UAnimGenOfflineGeneratorSection* Section, const TArray<int32>& Frames);

	/** Generates sections of one sequence, each with section, character, status (generated, up_to_date, blocked, failed, canceled,
	 * queued or running past MaxWaitSeconds), stage, error, motion_summary, generator_facts. bForce regenerates. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "AnimGenOffline")
	UE_API UAsyncFunctionResultString* GenerateAnimationsAsync(const TArray<UAnimGenOfflineGeneratorSection*>& Sections,
		bool bForce = false,
		float MaxWaitSeconds = 540.0f);

	/** Runs GenerateAnimationsAsync for every Generated Animation section of a level sequence and completes with the same JSON report. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "AnimGenOffline")
	UE_API UAsyncFunctionResultString* GenerateAllAnimationsAsync(ULevelSequence* Sequence,
		bool bForce = false,
		float MaxWaitSeconds = 540.0f);

	/** Returns the generation state as JSON: state (idle, queued, running, retargeting), stage (such as loading_model, generating), job_is_current, progress, phase,
	 * warnings with code and last_result. None gives the state of the whole queue. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetGenerationStatus(UAnimGenOfflineGeneratorSection* Section = nullptr);

	/** Returns the generation state of every Generated Animation section of a level sequence as JSON: character, state, stage, progress and
	 * needs_regenerate per section, the totals, all_up_to_date and the state of the whole sequence. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetSequenceGenerationStatus(ULevelSequence* Sequence);

	/** Cancels the queued or running generation of a section, or every generation when Section is None. A running job is asked to stop and
	 * stays running until its worker answers. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "AnimGenOffline")
	UE_API void CancelGeneration(UAnimGenOfflineGeneratorSection* Section = nullptr);

	/** Clears the generated animation and its variations in one undoable step, after canceling a generation of the section.
	 * The section becomes outdated and needs a closed range. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API void ClearAnimation(UAnimGenOfflineGeneratorSection* Section);

	/** Makes the stored variation with this zero based index the active one and bakes it onto the character.
	 * The section needs an animation with variations and a closed range. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API void SetActiveVariation(UAnimGenOfflineGeneratorSection* Section, int32 VariationIndex);

	/** Exports the active variation as an Anim Sequence at the package path, which becomes the section's output asset. An empty path uses the stored one.
	 * Unsaved unless bSave is set. Returns JSON with asset, saved, replaced_existing, num_frames, num_keys, frame_rate and duration_seconds. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString ExportAnimation(UAnimGenOfflineGeneratorSection* Section,
		const FString& OutputAssetPath = TEXT(""),
		bool bSave = false);

	/** Exports every stored variation as an Anim Sequence named prefix_0, prefix_1 and so on. Active variation and output asset stay.
	 * Unsaved unless bSave is set. Returns JSON with an entry per asset like ExportAnimation with its variation_index. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString ExportAllVariations(UAnimGenOfflineGeneratorSection* Section,
		const FString& OutputAssetPathPrefix = TEXT(""),
		bool bSave = false);

	/** Exports StartFrame to EndFrame of the active variation as an Anim Sequence, in whole generated frames. It ends on the pose of EndFrame unless that is the section end.
	 * Unsaved unless bSave is set. Returns JSON with the frames it holds. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString ExportAnimationRange(UAnimGenOfflineGeneratorSection* Section,
		int32 StartFrame,
		int32 EndFrame,
		const FString& OutputAssetPath,
		bool bSave = false);

	/** Exports every section that is in batch export and has an animation and an output asset, unsaved unless bSave is set. Stored output paths
	 * become object paths in one undo step. Returns JSON with the result and reason per section. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "AnimGenOffline")
	UE_API FString ExportAllAnimations(ULevelSequence* Sequence, bool bSave = false);

	/** Returns bone transforms of the baked animation as JSON, per frame with root, facing_yaw and speed in cm per second, in world space or relative to the root.
	 * Empty Frames reads every frame, empty BoneNames reads the pelvis. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetGeneratedBoneTransforms(UAnimGenOfflineGeneratorSection* Section,
		const TArray<int32>& Frames,
		const TArray<FName>& BoneNames,
		bool bWorldSpace = true);

	/** Root motion as JSON: distances, speeds (peak, lowest over 0.25 s), facing, net_heading_change summed per frame, pelvis,
	 * step_count, motion_warnings. StartFrame to EndFrame, both read, end_frame_exclusive too. Equal frames read all. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetGeneratedMotionSummary(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame = 0, int32 EndFrame = 0);

	/** Compares two frames such as loop ends: bones, pelvis, root travel, speed_a and speed_b leaving the earlier and arriving at the later frame over
	 * VelocityWindowSeconds (0 for 1 s), edge_speed_a and edge_speed_b of the pelvis over about 0.1 s. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetGeneratedPoseDifference(UAnimGenOfflineGeneratorSection* Section, int32 FrameA, int32 FrameB, const TArray<FName>& BoneNames,
		float VelocityWindowSeconds = 0.0f);

	/** Checks the loop seam of an Anim Sequence asset: root speed_start and speed_end over VelocityWindowSeconds (0 for 1 s), pelvis edge speeds
	 * over about 0.1 s, last_key_repeats_previous and the bone rotation difference. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetAnimationLoopSeam(UAnimSequence* AnimSequence, float VelocityWindowSeconds = 0.0f);

	/** Returns as JSON how far the generated animation is from each stored target at its frame, in cm and degrees, per effector,
	 * full body and target transform. StartFrame to EndFrame, both included, limits the targets. Equal frames read all. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetTargetErrors(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame = 0, int32 EndFrame = 0);

	/** Returns as JSON how far the generated root is from the Sequencer path: max and mean horizontal position and facing error and
	 * the frame of each max. StartFrame to EndFrame, both included, limits the frames. Equal frames read all. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "AnimGenOffline")
	UE_API FString GetPathErrors(UAnimGenOfflineGeneratorSection* Section, int32 StartFrame = 0, int32 EndFrame = 0);

	/** C++ only. Fills the status of every inference worker that runs or can start, as GetWorkerStatus lists them. Returns false when they cannot be read. */
	UE_API bool GetWorkerStatuses(TArray<FAnimGenOfflineWorkerStatus>& OutStatuses);

	/** C++ only. Fills the status of the inference worker that runs this script. Returns false when no worker or registered generator uses it. */
	UE_API bool FindWorkerStatusByScript(const FString& WorkerScriptPath, FAnimGenOfflineWorkerStatus& OutStatus);

	/** C++ only. Fills the status of the inference worker of this pose generator class. Returns false when the class runs no inference worker. */
	UE_API bool FindWorkerStatusByGeneratorClass(const UClass* PoseGeneratorClass, FAnimGenOfflineWorkerStatus& OutStatus);

	/** C++ only. Sends the worker of a generator class a request that generates nothing, such as a model load, and waits up to TimeoutSeconds.
	 * False with OutError when refused. bLaunchWorker false skips a stopped worker with true and bSent false. */
	UE_API bool RunWorkerControlRequest(TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass, const FAnimGenOfflineInferenceInput& Input,
		double TimeoutSeconds, bool bLaunchWorker, FAnimGenOfflineWorkerControlResult& OutResult, FString& OutError);

private:
	UE::AnimGenOffline::Scripting::GenerationHelpers::FGenerationTracker& GetOrCreateGenerationTracker();
	void ShutdownGenerationTracker();

	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;

	// Waits for generation jobs on behalf of pending script results and remembers the last result per section.
	TSharedPtr<UE::AnimGenOffline::Scripting::GenerationHelpers::FGenerationTracker> GenerationTracker;

	// Set once the subsystem was shut down. A generation that is started afterwards ends at once.
	bool bIsDeinitialized = false;
};

#undef UE_API
