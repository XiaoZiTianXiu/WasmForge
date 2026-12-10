// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/**
 *
 * Control Rig Sequencer Exposure
 */

#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "MovieSceneBindingProxy.h"
#include "Tools/ControlRigSnapper.h"
#include "TransformNoScale.h"
#include "EulerTransform.h"
#include "MovieSceneToolsUserSettings.h"
#include "Tools/ControlRigSnapSettings.h"
#include "MovieSceneTimeUnit.h"
#include "RigSpacePickerBakeSettings.h"
#include "Filters/CurveEditorSmartReduceFilter.h"
#include "ControlRigAssetReference.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "LevelSequenceAnimSequenceLink.h"


#include "ControlRigSequencerEditorLibrary.generated.h"

#define UE_API CONTROLRIGEDITOR_API

struct FRigControlElement;
class AActor;
class UControlRigPoseAsset;
class ULevelSequence;
class UTickableConstraint;
class UTickableTransformConstraint;
class UTransformableHandle;
struct FBakingAnimationKeySettings;
struct FMergeAnimLayerSettings;
class UControlRig;
class UAnimLayer;
class UAIESelectionSets;
class UMovieSceneScriptingChannel;
class UMovieSceneControlRigParameterTrack;
class UPoseAsset;
class UAsyncFunctionResultVoid;
class UAsyncFunctionResultInt;

USTRUCT(BlueprintType)
struct FControlRigSequencerBindingProxy
{
	GENERATED_BODY()

	FControlRigSequencerBindingProxy()
		: ControlRig(nullptr)
		, Track(nullptr)
	{}

	FControlRigSequencerBindingProxy(const FMovieSceneBindingProxy& InProxy, UControlRig* InControlRig, UMovieSceneControlRigParameterTrack* InTrack)
		: Proxy(InProxy)
		, ControlRig(InControlRig)
		, Track(InTrack)
	{}

	UPROPERTY(BlueprintReadOnly, Category = ControlRig)
	FMovieSceneBindingProxy Proxy;

	UPROPERTY(BlueprintReadOnly, Category = ControlRig)
	TObjectPtr<UControlRig> ControlRig;

	UPROPERTY(BlueprintReadOnly, Category = ControlRig)
	TObjectPtr<UMovieSceneControlRigParameterTrack> Track;
};

UENUM(BlueprintType)
enum class EAnimToolBlendOperation : uint8
{
	/** Interpolates between the previous and next keys: -1 is the previous key, 0 the midpoint, 1 the next key. */
	Tween,
	/** Blends the selected keys toward the previous (negative values) or next (positive values) key's value. */
	BlendToNeighbor,
	/** Pushes the values away from (positive values) or pulls them toward (negative values) the interpolation between the previous and next keys. */
	PushPull,
	/** Moves the selected keys relative to the previous (negative values) or next (positive values) key's value. */
	BlendRelative,
	/** Blends toward the previous (negative values) or next (positive values) key's value with an ease falloff. */
	BlendToEase,
	/** Pushes adjacent blended keys together (smooth, negative values) or apart (rough, positive values); smoothing softens noise such as in motion capture. */
	SmoothRough,
	/** Scales each key toward and past its left neighbor: the neighbor at 0.5, its mirror at 1. */
	ScaleFromNeighborLeft,
	/** Scales each key toward and past its right neighbor: the neighbor at 0.5, its mirror at 1. */
	ScaleFromNeighborRight,
	/** Anchors both ends of each run of selected keys and re-spaces the keys onto an ease-in/ease-out curve. */
	EasyEase,
	/** Blends keys onto the line through the two keys before (positive values) or after (negative values) the selection. */
	BlendToTrajectory,
	/** Shifts the selected keys' curves in time. Curve Editor key selection only. */
	TimeOffset,
	/** Offsets keys by Perlin noise sampled at each key's frame. Curve Editor key selection only. */
	BlendToNoise,
	/** Offsets keys along a sine wave sampled at each key's frame. Curve Editor key selection only. */
	BlendToWave,
	/** Blends the selected keys, or every drawn curve if none are selected, toward the Curve Editor's buffered curves. */
	BlendToBuffer,
	/** Blends selected controls or keys toward their mirrored pose, using the rig's mirror table. */
	BlendToMirror,
};


USTRUCT(BlueprintType)
struct FArrayOfRigControlValues
{
	GENERATED_BODY()

	//Name of the Control
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = ControlRig)
	FName ControlName;

	//Array of control rig values, will correspond usually to a frame value
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = ControlRig)
	TArray<FRigControlValue> Values;

	//cached element used while UControlRigSequencerEditorLibrary::GetControlValues runs; null when it returns
	FRigControlElement* CachedElement = nullptr;
};

UENUM(BlueprintType)
enum class EControlRigTransformSpace : uint8
{
	Local = 0,
	Global
};

USTRUCT(BlueprintType)
struct FArrayOfRigControlTransforms
{
	GENERATED_BODY()

	//Name of the Control
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = ControlRig)
	FName ControlName;

	//Array of control rig transforms, will correspond usually to a frame value
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = ControlRig)
	TArray<FTransform> Transforms;

	//cached element used while UControlRigSequencerEditorLibrary::BatchGetControlTransforms or BatchSetControlTransforms runs; null when BatchGetControlTransforms returns
	FRigControlElement* CachedElement = nullptr;
};

/** A Control Rig control's name and value type. */
USTRUCT(BlueprintType)
struct FControlRigSequencerControlInfo
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = ControlRig)
	FName ControlName;

	/** Determines which GetLocalControlRig and SetLocalControlRig functions apply to the control. */
	UPROPERTY(BlueprintReadOnly, Category = ControlRig)
	ERigControlType ControlType = ERigControlType::Bool;
};

/**
 * Animation Mode preferences: viewport display, from the Control Rig edit mode and transform gizmo editor settings,
 * plus auto-key on release from the animation authoring settings and the tween tools' noise and wave settings.
 */
USTRUCT(BlueprintType)
struct FControlRigAnimationModeSettings
{
	GENERATED_BODY()

	/** Editor-wide transform gizmo size offset, from -10 to 150; it also affects level and Sequencer gizmos. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	float TransformGizmoSize = 0.0f;

	/** Draw hierarchy lines and dots. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bDisplayHierarchy = false;

	/** Draw nulls. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bDisplayNulls = false;

	/** Hide all control shapes and gizmos. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bHideControlShapes = false;

	/** Restrict viewport selection to Control Rig controls. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bOnlySelectRigControls = false;

	/** Transform each selected control in its own local space rather than a shared one. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bLocalTransformsInEachLocalSpace = true;

	/** Draw sockets. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bDisplaySockets = false;

	/** Show every proxy control, not only the selected ones. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bShowAllProxyControls = false;

	/** Draw control shapes on top of the scene. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bShowControlsAsOverlay = false;

	/** Draw axes on the selected elements. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bDisplayAxesOnSelection = false;

	/** Length of the selection axes; 0 or more. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	float AxisScale = 10.0f;

	/** Thickness of the selection axes; 0 or more. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	float AxisThickness = 0.0f;

	/** Restore each gizmo mode's coordinate space when switching modes in the viewport. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bCoordSystemPerWidgetMode = true;

	/** When keys are selected, mirroring controls mirrors those keys at their times, keying only their channels; otherwise only the current pose is mirrored. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bMirrorControlsOnKeys = true;

	/** With bMirrorControlsOnKeys, write the mirrored keys from the current time, each offset from the earliest selected key. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bMirrorControlsAtCurrentTime = false;

	/** With bMirrorControlsOnKeys, copy the selected keys' tangents onto the mirrored keys. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bMirrorControlsCopyTangents = true;

	/** With bMirrorControlsCopyTangents, flip the tangents on the channels whose values are mirrored. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bMirrorControlsFlipTangents = true;

	/** Draw constraints in the viewport, as Toggle Constraints Visualization does. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bShowConstraints = false;

	/** With bShowConstraints, also draw inactive constraints. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bShowInactiveConstraints = false;

	/** Key controls when a viewport drag is released rather than while dragging. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bAutoKeyOnRelease = true;

	/** Largest value offset BlendToNoise applies, at full blend. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	double TweenNoiseAmplitude = 10.0;

	/** BlendToNoise noise input units per frame; lower is smoother across frames. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	double TweenNoiseFrequency = 0.25;

	/** Largest value offset BlendToWave applies, at full blend. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	double TweenWaveAmplitude = 10.0;

	/** Seconds per BlendToWave sine cycle; 0 or less leaves the keys unchanged. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	double TweenWavePeriodSeconds = 0.25;

	/** BlendToWave phase offset, in radians; the Tween Settings' Wave Frequency Offset. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	double TweenWavePhaseOffset = 0.0;
};

/** How an anim layer blends with the layers below it. */
UENUM(BlueprintType)
enum class EControlRigAnimLayerType : uint8
{
	/** The first layer, which the other layers blend onto. */
	Base,
	/** Adds its values to the layers below. */
	Additive,
	/** Replaces the layers below, blended by its weight. */
	Override,
};

/** The Animation Layers panel's per-layer state. */
USTRUCT(BlueprintType)
struct FControlRigAnimLayerProperties
{
	GENERATED_BODY()

	/** Display name; cannot be empty. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Anim Layer")
	FString Name;

	/** False when the layer is muted and does not evaluate. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Anim Layer")
	bool bActive = true;

	/** True when the layer's sections are locked. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Anim Layer")
	bool bLock = false;

	/** Weight of the layer, where 1.0 is full contribution. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Anim Layer")
	double Weight = 1.0;

	/** Blend type; Base for the Base layer (index 0), Additive or Override for the others. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Anim Layer")
	EControlRigAnimLayerType Type = EControlRigAnimLayerType::Additive;

	/** True when new keys go to this layer; set it on another layer to change the keyed layer. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Anim Layer")
	bool bKeyed = false;
};

/** Which transform and weight channels a Control Rig section animates and keys, the section's Active Channels. */
USTRUCT(BlueprintType)
struct FControlRigSectionTransformMask
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bTranslationX = true;

	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bTranslationY = true;

	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bTranslationZ = true;

	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bRotationX = true;

	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bRotationY = true;

	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bRotationZ = true;

	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bScaleX = true;

	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bScaleY = true;

	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bScaleZ = true;

	/** The section's Weight channel. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bWeight = false;
};

/** A control's space key: from Frame on the control is in Space, given as SetControlRigSpace takes it. */
USTRUCT(BlueprintType)
struct FControlRigSpaceKey
{
	GENERATED_BODY()

	/** The key time, in the unit the getter was called with. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	FFrameNumber Frame;

	/** GetDefaultParentKey for the default parent, GetWorldSpaceReferenceKey for world space, else the rig element. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	FRigElementKey Space;
};

/** A control's rotation order in its Control Rig track: an explicit override, else the order the rig asset authors. */
USTRUCT(BlueprintType, meta = (ScriptName = "ControlRigRotationOrderInfo"))
struct FControlRigRotationOrder
{
	GENERATED_BODY()

	/** True when the control has an override, set from Anim Details or SetControlRigRotationOrderOverride. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bHasOverride = false;

	/** The override; used when bHasOverride. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	EEulerRotationOrder Override = EEulerRotationOrder::XYZ;

	/** True when the rig asset authors a rotation order for the control; when false it uses the plain FRotator order. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	bool bHasAuthoredOrder = false;

	/** The authored order; used when bHasAuthoredOrder. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	EEulerRotationOrder AuthoredOrder = EEulerRotationOrder::XYZ;
};

/** A selection set's editable properties. */
USTRUCT(BlueprintType)
struct FControlRigSelectionSetProperties
{
	GENERATED_BODY()

	/** Display name; cannot be empty. Spaces become underscores. */
	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	FString Name;

	/** The set's button color. */
	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	FLinearColor Color = FLinearColor::White;

	/** Display row, where 0 is first; moving a set shifts the sets in between. */
	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	int32 Row = 0;
};

/** A selection set of the focused level sequence. */
USTRUCT(BlueprintType)
struct FControlRigSelectionSetInfo
{
	GENERATED_BODY()

	/** The set's id, which the selection set functions take. */
	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	FGuid Id;

	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	FControlRigSelectionSetProperties Properties;

	/** The control names and actor labels in the set. */
	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	TArray<FString> Members;

	/** True when the set spans more than one actor. */
	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	bool bMultiAsset = false;
};

/** How SetSelectionSetVisibility changes a set's controls on the actors selected in the viewport. */
UENUM(BlueprintType)
enum class EControlRigSelectionSetVisibility : uint8
{
	/** Show the set's controls. */
	Show,
	/** Hide the set's controls. */
	Hide,
	/** Show only the set's controls. */
	Isolate,
	/** Show every control on the actors that match the set. */
	ShowAll
};

/** The actors selection sets act on. */
USTRUCT(BlueprintType)
struct FControlRigSelectionSetActors
{
	GENERATED_BODY()

	/** True when sets act on the actors selected in the viewport; false when they act on the actors marked active. */
	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	bool bUseViewportSelection = false;

	/** Actors bound in the focused level sequence that sets can act on. */
	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	TArray<TObjectPtr<AActor>> AllActors;

	/** Actors sets currently act on. */
	UPROPERTY(BlueprintReadWrite, Category = "Selection Set")
	TArray<TObjectPtr<AActor>> ActiveActors;
};

/** A tool of the level editor's Animation Mode, for SetAnimationModeToolOpen. */
UENUM(BlueprintType)
enum class EControlRigAnimationModeTool : uint8
{
	PoseLibrary,
	AnimLayers,
	SelectionSets,
	/** The tween overlay. */
	Tween,
	/** The Constrain panel with its Spaces and Constraints tabs. */
	Constraints,
	Snapper,
	MotionTrails,
	/** Anim Details. */
	Details,
	Outliner
};

/** A control setting override on a Control Rig instance, edited in Anim Details' override view. */
USTRUCT(BlueprintType)
struct FControlRigOverrideInfo
{
	GENERATED_BODY()

	/** The control the override applies to. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	FName ControlName;

	/** The control setting, for example TopologyControlSettings->DisplayName, ShapeColor or ShapeTransform. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	FString PropertyPath;

	/** The override value as text, in the property's text export format. */
	UPROPERTY(BlueprintReadWrite, Category = ControlRig)
	FString Value;
};

/** When AddConstraintBetween makes a new constraint active, as the Constraints panel's creation options do. */
UENUM(BlueprintType)
enum class EControlRigConstraintCreationTime : uint8
{
	/** Keyed active at the current Sequencer time. */
	CurrentFrame,
	/** Keyed active from the start of the sequence. */
	FromStart,
	/** Not keyed, so always active. */
	Infinite
};

/** Completes with one transform per requested frame once the editor world has evaluated. */
UCLASS(MinimalAPI)
class UControlRigSequencerTransformsAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = ControlRig)
	TArray<FTransform> Value;

	bool SetValue(TArray<FTransform> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Completes with each control's values per requested frame once the editor world has evaluated. */
UCLASS(MinimalAPI)
class UControlRigSequencerControlValuesAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = ControlRig)
	TArray<FArrayOfRigControlValues> Value;

	bool SetValue(TArray<FArrayOfRigControlValues> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/** Completes with each control's transforms per requested frame once the editor world has evaluated. */
UCLASS(MinimalAPI)
class UControlRigSequencerControlTransformsAsyncResult : public UAsyncFunctionResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category = ControlRig)
	TArray<FArrayOfRigControlTransforms> Value;

	bool SetValue(TArray<FArrayOfRigControlTransforms> InValue)
	{
		return MaybeBroadcastSuccessfulCompletion(MoveTemp(InValue), Value);
	}
};

/**
* Helper functions to animate Control Rigs in level sequences from Python, Blueprints, and AI tools.
*
* Invalid inputs, inaccessible or read-only assets, and failed operations raise a script error (a Python exception)
* instead of returning a sentinel. A boolean that answers a question or reports whether anything changed (for example IsolateLinkedAnimTrack)
* is a result, not an error. Most functions need the level sequence open in Sequencer, and some need Animation Mode active.
* Frame parameters are display-rate frames unless TimeUnit is TickResolution.
* Transform spaces: Local is the control's value (relative to its parent and offset), Global is Control Rig (component) space,
* and World is world space.
* The SetLocalControlRig* setters and SetControlRigWorldTransform(s) raise, without setting or keying anything, when the rig overrides
* the value on evaluation (a control driven by rig logic, for example an FK control matched to IK). The check is one rig evaluation per
* call. SetLocalControlRig* check in the rig's current pose, so only when the frame (the first frame for plural setters) is the current time;
* SetControlRigWorldTransform(s) evaluate the sequence at the first frame first. Layered rigs, constrained controls and interactive drags are not checked.
*/
UCLASS(MinimalAPI, meta=(Transient, ScriptName="ControlRigSequencerLibrary"))
class UControlRigSequencerEditorLibrary : public UBlueprintFunctionLibrary, public IToolsetProvider
{

	public:
	GENERATED_BODY()

public:

	//~ Begin IToolsetProvider
	virtual TArray<FName> GetToolsToHide_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End IToolsetProvider

	/**
	* Get the Control Rigs shown by Animation Mode in the level editor. Requires Animation Mode to be active.
	* @return The visible Control Rigs
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<UControlRig*> GetVisibleControlRigs();

	/**
	* Get all of the control rigs and their bindings in the level sequence
	* @param LevelSequence The movie scene sequence to look for Control Rigs
	* @return returns list of Control Rigs in the level sequence.
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FControlRigSequencerBindingProxy> GetControlRigs(ULevelSequence* LevelSequence);

	/**
	* Find or create a Control Rig track of a specific class based upon the binding
	* @param World The world used to spawn into temporarily if binding is a spawnable
	* @param LevelSequence The LevelSequence to find or create
	* @param ControlRigClass The class of the Control Rig
	* @param InBinding The binding (actor or component binding) to find or create the Control Rig track
	* @return returns Return the found or created track
	*/
	UE_DEPRECATED(5.8, "Use FindOrCreateControlRigTrackFromReference that takes an FControlRigAssetStrongReference instead.")
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (DeprecatedFunction, DeprecationMessage = "Use FindOrCreateControlRigTrackFromReference that takes an FControlRigAssetStrongReference."))
	static UE_API UMovieSceneTrack* FindOrCreateControlRigTrack(UWorld* World, ULevelSequence* LevelSequence, const UClass* ControlRigClass, const FMovieSceneBindingProxy& InBinding, bool bIsLayeredControlRig = false);

	/**
	* Find or create a Control Rig Track from a Control Rig asset reference. Handles both the class-based
	* and runtime-asset-based branches of FControlRigAssetStrongReference. Track lookup matches by exact
	* class for the class branch, and by URigVMHost::GeneratedBy identity for the asset branch.
	* Creating a track activates Animation Mode in the level editor.
	* Raises instead of creating a track when the editor's asset reference filter refuses a reference from the level sequence to
	* the rig (as in UEFN).
	* @param World Unused
	* @param LevelSequence The LevelSequence to find or create the track in; the binding must belong to it
	* @param InRef Strong reference identifying the Control Rig (class or runtime asset)
	* @param InBinding The binding (actor or component binding) to find or create the Control Rig track
	* @param bIsLayeredControlRig Create a layered (additive) rig; requires the rig to have a backwards solve event, or to be an FK rig
	* @return The found or created track
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write", AutoCreateRefTerm = "InRef"))
	static UE_API UMovieSceneTrack* FindOrCreateControlRigTrackFromReference(UWorld* World, ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef, const FMovieSceneBindingProxy& InBinding, bool bIsLayeredControlRig = false);

	/**
	* Make a Control Rig reference from an asset or class path, for use with FindOrCreateControlRigTrackFromReference,
	* BakeToControlRigFromReference, and FindControlRigTracks.
	* @param AssetOrClassPath A Control Rig asset path ("/Game/Rigs/CR_Body" or "/Game/Rigs/CR_Body.CR_Body"), or a Control Rig class path
	*                         ("/Script/ControlRig.FKControlRig" or "/Game/Rigs/CR_Body.CR_Body_C")
	* @return The reference; raises if the path does not resolve to a Control Rig
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FControlRigAssetStrongReference MakeControlRigReference(const FString& AssetOrClassPath);

	/**
	* Find the Control Rig tracks in a level sequence whose Control Rig comes from the given reference.
	* @param LevelSequence The level sequence to search
	* @param InRef The Control Rig class or asset to match
	* @return The matching Control Rigs, their tracks and bindings; empty if none match
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FControlRigSequencerBindingProxy> FindControlRigTracks(ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef);

	/**
	* Get the controls of a Control Rig in hierarchy order, with each control's value type.
	* @param ControlRig The Control Rig
	* @return The rig's controls
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FControlRigSequencerControlInfo> GetControlRigControls(UControlRig* ControlRig);

	/**
	* Get the names of a Control Rig's selected controls.
	* @param ControlRig The Control Rig
	* @return The selected control names; empty if none are selected
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FName> GetSelectedControlRigControls(UControlRig* ControlRig);

	/**
	* Select or deselect controls on a Control Rig. Selection drives the selection-based functions such as TweenControlRig,
	* BlendValuesOnSelected, MirrorSelectedControls, ZeroTransforms, and AddAnimLayerFromSelection.
	* @param ControlRig The Control Rig
	* @param ControlNames The controls to select or deselect; every name must exist on the rig
	* @param bSelect True to select the controls, false to deselect them
	* @param bClearSelection When selecting, true to clear the rig's current selection first; ignored when deselecting
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SelectControlRigControls(UControlRig* ControlRig, const TArray<FName>& ControlNames, bool bSelect = true, bool bClearSelection = true);

	/**
	* Get the Animation Mode viewport display preferences. These are editor-wide user preferences and never change sequence data.
	* @return The current preferences
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FControlRigAnimationModeSettings GetAnimationModeSettings();

	/**
	* Set every Animation Mode preference and save them to the user's config. Open viewports update immediately.
	* To change some preferences only, read them with GetAnimationModeSettings, edit those fields, and pass the result back.
	* Raises a script error, changing nothing, if TransformGizmoSize is outside -10 to 150, AxisScale or AxisThickness is negative,
	* or a tween setting is not finite.
	* @param Settings The preferences to apply
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetAnimationModeSettings(const FControlRigAnimationModeSettings& Settings);

	/**
	 * C++-only helper that performs the full Control Rig track + CR instance + section setup
	 * for a binding, with the new track's creation delegated to an external callback.
	 *
	 * ADD-only: unlike FindOrCreateControlRigTrackFromReference this performs no find step
	 * and always creates a new track, so callers that don't want duplicates must check for
	 * an existing rig themselves.
	 *
	 * The caller controls WHERE the UMovieSceneControlRigParameterTrack lives. By default it
	 * is added to the object binding identified by ObjectBinding. Downstream modules that
	 * depend on Animation Mixer (e.g. MovieSceneMixedControlRigEditor) pass a callback that
	 * calls UMovieSceneAnimationMixerTrack::AddChildTrack so the CR ends up as a mixer-layer
	 * child rather than a peer of the mixer track.
	 *
	 * Editor-oriented, but callable headless: each of its three editor dependencies -
	 * Slate (menu dismissal), the active Sequencer (change notification and section
	 * selection), and the global edit-mode manager (Control Rig edit mode activation,
	 * which asserts in a commandlet) - is individually guarded. The track is created
	 * and returned either way; only those interactive side effects are skipped.
	 *
	 * Not a UFUNCTION because TFunction is not Blueprint-compatible.
	 *
	 * @param LevelSequence  The level sequence the binding lives in
	 * @param InRef  Strong reference identifying the Control Rig (class or runtime asset)
	 * @param ObjectBinding  GUID of the binding the CR is being added to
	 * @param InExistingControlRig  Optional pre-existing UControlRig to bind (nullptr = create new).
	 *                              When supplied, this - not InRef - provides the rig identity
	 *                              that gets validated.
	 * @param bIsLayeredControlRig  Whether to put the CR in additive/layered mode
	 * @param InTrackCreationCallback  How to create the underlying parameter track. Receives the
	 *                                 binding GUID and returns the new track. Pass nullptr to use
	 *                                 the default binding-owned track creation.
	 * @return  The newly created CR parameter track, or nullptr on failure. A rig the asset reference
	 *          filter refuses raises when called from a script and logs an error otherwise; several
	 *          other rejection paths return silently, so don't rely on a log line to diagnose them.
	 */
	static UE_API UMovieSceneControlRigParameterTrack* AddControlRigToBinding(
		ULevelSequence* LevelSequence,
		const FControlRigAssetStrongReference& InRef,
		FGuid ObjectBinding,
		UControlRig* InExistingControlRig,
		bool bIsLayeredControlRig,
		TFunction<UMovieSceneControlRigParameterTrack*(FGuid)> InTrackCreationCallback);

	/**
	 * Whether LevelSequence may reference the rig InRef identifies, the check AddControlRigToBinding makes before adding it.
	 * Sets OutError when it may not; raises nothing.
	 */
	static UE_API bool IsControlRigReferenceAllowed(const ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef, FString& OutError);

	/**
	* Find or create a Control Rig track for each Control Rig component on the bound actor
	* Raises, adding no track, when the editor's asset reference filter refuses a rig that needs a new track (as in UEFN).
	* @param World The world used to spawn into temporarily if binding is a spawnable
	* @param LevelSequence The LevelSequence to find or create the tracks in; the binding must belong to it
	* @param InBinding The binding (actor binding) whose Control Rig components get tracks
	* @return The found or created tracks; empty if the bound actor has no Control Rig components
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API TArray<UMovieSceneTrack*> FindOrCreateControlRigComponentTrack(UWorld* World, ULevelSequence* LevelSequence, const FMovieSceneBindingProxy& InBinding);
	
	/**
	 * Export the binding's animation to an Anim Sequence, using the level sequence focused in Sequencer. Use this instead of
	 * USequencerToolsFunctionLibrary::ExportAnimSequence when you may be exporting an anim sequence from a Spawnable that can't be created dynamically
	 * in a closed system.
	 *
	 * With bCreateLink, raises, changing nothing, when USequencerToolsFunctionLibrary::CanLinkAnimSequence refuses the link: a read-only level
	 * sequence, a read-only AnimSequence the link would replace, or an asset reference filter that refuses the link (as in UEFN).
	 * @param AnimSequence The existing AnimSequence asset to write into
	 * @param ExportOption The export options for the sequence, or null for defaults
	 * @param Binding Binding to export; must belong to the focused sequence and have a skeletal mesh component
	 * @param bCreateLink If true will create a link between the animation sequence and the level sequence
	 * @return True when the animation was exported (and linked, if requested)
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool ExportAnimSequenceFromSequencer(UAnimSequence* AnimSequence, UAnimSeqExportOption* ExportOption, const FMovieSceneBindingProxy& Binding, bool bCreateLink);

	/**
	 * Remove the links between a binding and every AnimSequence linked to it, on both assets.
	 * Raises a script error if the binding has no level sequence or no linked AnimSequence.
	 * @param Binding The binding whose linked AnimSequences should be unlinked
	 * @return True if linked AnimSequences were found and unlinked
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool DeleteLinkedAnimSequence(const FMovieSceneBindingProxy& Binding);

	/**
	* Get the Anim Sequences linked to a binding, with each link's export settings, as Create Linked Animation Sequence and
	* Edit in Sequencer's link settings store them on the level sequence.
	* Raises a script error if the binding has no level sequence.
	* @param Binding The binding
	* @return The links; PathToAnimSequence names each Anim Sequence and bAutoBake is whether it bakes when the level sequence is saved
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FLevelSequenceAnimSequenceLinkItem> GetLinkedAnimSequences(const FMovieSceneBindingProxy& Binding);

	/**
	* Set a linked Anim Sequence's export settings, as Edit in Sequencer's Modify Level Sequence Link Settings does; the link's binding
	* and Anim Sequence path are kept. Turning bAutoBake on adds the linked animation track that bakes when the level sequence is saved,
	* as Add Auto Bake does; turning it off removes it.
	* Raises a script error if the binding has no level sequence, the Anim Sequence is null or not linked to the binding, bAutoBake
	* changes while the level sequence is not open in Sequencer, or bAutoBake turns on and the editor's asset reference filter refuses
	* a reference from the level sequence to the Anim Sequence (as in UEFN).
	* @param Binding The binding
	* @param AnimSequence The linked Anim Sequence
	* @param Settings The export settings
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetLinkedAnimSequenceSettings(const FMovieSceneBindingProxy& Binding, UAnimSequence* AnimSequence, const FLevelSequenceAnimSequenceLinkItem& Settings);

	/**
	* Remove the link between a binding and one linked Anim Sequence, on both assets.
	* Raises a script error if the binding has no level sequence or the Anim Sequence is null.
	* @param Binding The binding
	* @param AnimSequence The linked Anim Sequence
	* @return True if the Anim Sequence was linked to the binding and is now unlinked
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool UnlinkAnimSequence(const FMovieSceneBindingProxy& Binding, UAnimSequence* AnimSequence);

	/**
	* Export the binding's animation again into every Anim Sequence linked to it, each with its link's settings, as saving the level
	* sequence does. The Anim Sequences are not saved.
	* Raises a script error if the binding does not belong to the level sequence focused in Sequencer.
	* @param Binding The binding
	* @return The number of linked Anim Sequences exported
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API int32 RebakeLinkedAnimSequences(const FMovieSceneBindingProxy& Binding);

	/**
	 * Remove the linked animation track and its linked animation sequence for the given binding.
	 * @param Binding The binding whose linked track and anim sequence should be removed
	 * @return True if a linked track was found and removed
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool DeleteLinkedAnimTrack(const FMovieSceneBindingProxy& Binding);

	/**
	 * Get the linked animation track for the given binding (read-only lookup).
	 * @param InBinding The binding to look up
	 * @return The linked UMovieSceneTrack, or nullptr if none exists
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API UMovieSceneTrack* GetLinkedAnimTrack(const FMovieSceneBindingProxy& InBinding);

	/**
	 * Find or create the linked animation track for the given binding. Same as Configure AutoBake in the UI.
	 * Creates the necessary track structure, linked anim sequence, and section if none exist. A binding with no linked anim sequence gets one
	 * from CreateLinkedAnimSequence's defaults instead of the UI's asset dialog.
	 * Raises a script error, removing any track and anim sequence it added, if the binding is not in the focused level sequence, the linked
	 * anim sequence or one its auto bake links bake into is read-only, the linked anim sequence can't be created, the editor's asset reference
	 * filter refuses it (as in UEFN), or the track can't be created.
	 * @param InBinding The binding to find or create the linked track for
	 * @return The linked UMovieSceneTrack, or nullptr on failure
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API UMovieSceneTrack* GetOrCreateLinkedAnimTrack(const FMovieSceneBindingProxy& InBinding);

	/**
	 * Create an AnimSequence for a skeletal mesh binding, bake the binding's animation into it and link it to the binding, as the UI's
	 * Create Linked Animation Sequence does. An empty PackagePath uses the mesh's folder, and an empty AssetName a "<Mesh>_Sequence" name unique
	 * in the folder, as the UI's dialog offers.
	 * Raises a script error, creating nothing, if the binding is not in the focused level sequence, has no skeleton or already has a linked anim
	 * sequence, the path or name is invalid, an asset already exists at the path, the folder is not visible or writable or the path is not
	 * allowed (as in UEFN), or the export or link fails.
	 * @param Binding Skeletal mesh binding in the level sequence focused in Sequencer
	 * @param PackagePath Folder for the new asset, e.g. /Game/Animations, or empty for the UI's default
	 * @param AssetName Name of the new asset, or empty for the UI's default
	 * @return The linked AnimSequence, or nullptr on failure
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAnimSequence* CreateLinkedAnimSequence(const FMovieSceneBindingProxy& Binding, const FString& PackagePath = TEXT(""), const FString& AssetName = TEXT(""));

	/**
	* Bake a skeletal mesh binding's pose at a frame into a new Pose Asset, as the binding's Bake Pose Asset menu does. Empty PackagePath and
	* AssetName use the skeleton's folder and a "<Skeleton>_PoseAsset" name unique in the folder, as the menu's dialog offers.
	* Raises a script error, creating nothing, if the binding is not in the level sequence focused in Sequencer or has no skeletal mesh
	* component, the editor's class filter does not allow Pose Assets, the path or name is invalid, an asset already exists at the path, or the
	* folder is not visible or writable or the path is not allowed (as in UEFN).
	* @param Binding Skeletal mesh binding in the level sequence focused in Sequencer
	* @param Frame Frame to bake the pose at
	* @param PackagePath Folder for the new asset, e.g. /Game/Poses, or empty for the menu's default
	* @param AssetName Name of the new asset, or empty for the menu's default
	* @param TimeUnit Unit of Frame
	* @return The Pose Asset with the one baked pose, or nullptr on failure
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UPoseAsset* BakePoseAsset(const FMovieSceneBindingProxy& Binding, FFrameNumber Frame, const FString& PackagePath = TEXT(""), const FString& AssetName = TEXT(""),
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Set up auto-bake recorders for the linked anim sequences on the given bindings.
	 * Equivalent to the "Add AutoBake" context-menu entry in the Sequencer UI. A binding with no linked anim sequence gets one from
	 * CreateLinkedAnimSequence's defaults instead of the UI's asset dialog.
	 * Raises a script error, changing nothing, if a binding is not in the focused level sequence or is repeated, a linked anim sequence or one
	 * an auto bake link bakes into is read-only, a linked anim sequence can't be created, or the editor's asset reference filter refuses one
	 * (as in UEFN). Raises after removing a binding's added tracks and anim sequence if auto bake could not be set up for it.
	 * @param InBindings The bindings to configure for auto-baking
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void AddAutoBake(const TArray<FMovieSceneBindingProxy>& InBindings);

	/**
	 * Same as AddAutoBake, but links pre-created anim sequences instead of prompting for new ones.
	 * No asset creation or export options dialogs are shown. Everything is validated first: if anything is invalid an error is
	 * raised and nothing is changed. That includes a binding that already has a linked anim sequence, a null, incompatible,
	 * repeated or already linked anim sequence, or an anim sequence the editor's asset reference filter refuses to link (as in UEFN).
	 * The anim sequences are only linked, not baked here: like AddAutoBake the level sequence is dirtied and the auto-bake runs when
	 * the linked track is toggled to, overwriting each anim sequence. The current export options are recorded on the link.
	 * To undo this for a binding, call DeleteLinkedAnimTrack, which removes the recorder, the link and the linked track.
	 * @param InBindings The bindings to configure for auto-baking
	 * @param InAnimSequences The anim sequences to link, one per binding in the same order. Must be the same length as InBindings,
	 *        and each entry must be compatible with the skeleton of its binding and not used for another binding.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void AddAutoBakeWithAnimSequences(const TArray<FMovieSceneBindingProxy>& InBindings, const TArray<UAnimSequence*>& InAnimSequences);

	/**
	 * Isolate or un-isolate the linked animation track for the given binding.
	 * When isolating: enables the linked anim track and disables other anim/control rig tracks.
	 * When un-isolating: restores the previous evaluation state.
	 * @param InBinding The binding whose linked track to isolate
	 * @param bIsolate True to isolate, false to un-isolate
	 * @return True if any track evaluation state was changed
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool IsolateLinkedAnimTrack(const FMovieSceneBindingProxy& InBinding, bool bIsolate);

	/**
	 * Isolate or un-isolate the linked animation tracks for every binding in the focused Sequencer movie scene.
	 * @param bIsolate True to isolate, false to un-isolate
	 * @return True if any track evaluation state was changed
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Animation", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool IsolateLinkedAnimTracksForAllBindings(bool bIsolate);

	/**
	* Load anim sequence into this control rig section. For the load dialog's Smart Reduce or Bake reduce types, pass bKeyReduce
	* false, then call SmartReduceSection or BakeKeys on the section.
	* @param MovieSceneSection The Control Rig section to load into
	* @param AnimSequence The Sequence to load
	* @param SkelMeshComp The skeletal mesh component the Control Rig is bound to; if null it is found from the section's binding, which requires the section's sequence to be focused in Sequencer
	* @param InStartFrame Frames after the playback range start to insert the animation at; ignored when the section has both a start and an end bound, where the animation starts at the section's start
	* @param bUseCustomAnimRange If true we will load in a specific animation range from the anim sequence
	* @param AnimStartRange  First frame of the anim sequence to load, in the anim sequence's own frames; used if bUseCustomAnimRange is true
	* @param AnimEndRange Last frame of the anim sequence to load, in the anim sequence's own frames; used if bUseCustomAnimRange is true
	* @param TimeUnit Unit for InStartFrame, either in display rate or tick resolution; does not apply to AnimStartRange or AnimEndRange
	* @param bKeyReduce If true do key reduction based upon Tolerance, if false don't
	* @param Tolerance If reducing keys, tolerance about which keys will be removed, smaller tolerance, more keys usually.
	* @param Interpolation The key interpolation type to set the keys, defaults to EMovieSceneKeyInterpolation::SmartAuto
	* @param bResetControls If true will reset all controls to initial value on every frame
	* @param bOntoSelectedControls if true will only load onto selected controls on the Control Rig, otherwise will load onto all controls that aren't masked out
	* @return returns True if successful, False otherwise
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool LoadAnimSequenceIntoControlRigSectionWithRange(UMovieSceneSection* MovieSceneSection, UAnimSequence* AnimSequence, USkeletalMeshComponent* SkelMeshComp,
		FFrameNumber InStartFrame, bool bUseCustomAnimRange, FFrameNumber AnimStartRange, FFrameNumber AnimEndRange,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bKeyReduce = false, float Tolerance = 0.001f,
		EMovieSceneKeyInterpolation Interpolation = EMovieSceneKeyInterpolation::SmartAuto, bool bResetControls = true,
		bool bOntoSelectedControls = false);

	UE_DEPRECATED(5.6, "Use LoadAnimSequenceIntoControlRigSectionWithRange that takes UseCustomTimeRange")
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (DeprecatedFunction, DeprecationMessage = "Use LoadAnimSequenceIntoControlRigSectionWithRange that takes UseCustomTimeRange"))
	static UE_API bool LoadAnimSequenceIntoControlRigSection(UMovieSceneSection* MovieSceneSection, UAnimSequence* AnimSequence, USkeletalMeshComponent* SkelMeshComp,
		FFrameNumber InStartFrame, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bKeyReduce = false, float Tolerance = 0.001f,
		EMovieSceneKeyInterpolation Interpolation = EMovieSceneKeyInterpolation::SmartAuto, bool bResetControls = true);

	/** Copy the internal parameter curves from vector control rig curves to transform curves, this is needed if a vector type is changed to transform type
	* You would run this script first, resave, and then on next reload the curves should now show up on correct curves in the transform control
	* @param InTrack Control Rig track to convert
	* @param InControlName The name of the existing Vector type control
	* @param InType The type of the control to convert, ERigControlType::Position,Rotator, or Scale
	* @return True if at least one section was converted
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool ControlRigCopyVectorParameterCurvesToTransform(UMovieSceneControlRigParameterTrack* InTrack,
		const FName& InControlName, ERigControlType InType);

	/**
	* Bake the current animation in the binding to a Control Rig track
	* @param World The active world
	* @param LevelSequence The LevelSequence we are baking
	* @param ControlRigClass The class of the Control Rig
	* @param ExportOptions Export options for creating an animation sequence
	* @param bKeyReduce If true do key reduction based upon Tolerance, if false don't
	* @param Tolerance If reducing keys, tolerance about which keys will be removed, smaller tolerance, more keys usually.
	* @param Binding The binding upon which to bake
	* @param bResetControls If true will reset all controls to initial value on every frame
	* @return returns True if successful, False otherwise
	*/
	UE_DEPRECATED(5.8, "Use BakeToControlRigFromReference that takes an FControlRigAssetStrongReference instead.")
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (DeprecatedFunction, DeprecationMessage = "Use BakeToControlRigFromReference that takes an FControlRigAssetStrongReference."))
	static UE_API bool BakeToControlRig(UWorld* World, ULevelSequence* LevelSequence, UClass* ControlRigClass, UAnimSeqExportOption* ExportOptions, bool bReduceKeys, float Tolerance,
			const FMovieSceneBindingProxy& Binding, bool bResetControls = true);

	/**
	* Bake the current animation in the binding to a Control Rig track, replacing any existing Control Rig tracks on the binding
	* and disabling its skeletal animation track. Handles both the class-based and runtime-asset-based branches of FControlRigAssetStrongReference.
	* The rig needs a backwards solve event unless it is an FK rig. For the bake dialog's Smart Reduce or Bake reduce types, pass
	* bReduceKeys false, then call SmartReduceSection or BakeKeys on the new section (FindControlRigTracks finds its track).
	* Raises, changing nothing, when the editor's asset reference filter refuses a reference from the level sequence to the rig
	* (as in UEFN).
	* @param World The active world
	* @param LevelSequence The LevelSequence we are baking; the binding must belong to it
	* @param InRef Strong reference identifying the Control Rig (class or runtime asset)
	* @param ExportOptions Export options for creating an animation sequence
	* @param bReduceKeys If true do key reduction based upon Tolerance, if false don't
	* @param Tolerance If reducing keys, tolerance about which keys will be removed, smaller tolerance, more keys usually.
	* @param Binding The binding upon which to bake
	* @param bResetControls If true will reset all controls to initial value on every frame
	* @return returns True if successful, False otherwise
	*/
	// AutoCreateRefTerm on InRef lets the const-reference pin accept an inline literal, so the Control Rig
	// reference picker (SControlRigAssetReferenceGraphPin) is shown on the pin instead of being hidden.
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write", AutoCreateRefTerm = "InRef"))
	static UE_API bool BakeToControlRigFromReference(UWorld* World, ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef, UAnimSeqExportOption* ExportOptions, bool bReduceKeys, float Tolerance,
			const FMovieSceneBindingProxy& Binding, bool bResetControls = true);

	/**
	* Perform the Smart Reduce filter over the specified control rig section in the current open level sequence. Note existing
	* functions like LoadAnimSequenceIntoControlRigSection and BakeToControlRig, will still use the old key reduction algorithm,
	* so if you want to bake and then key reduce with the new function, set the bKeyReduce param as false with those functions,
	* but then call this function after.
	* ReduceParams is an output-only parameter in Blueprint and Python, so the default parameters are always used; use SmartReduceSection to pass parameters.
	* @param ReduceParams Key reduction parameters
	* @param MovieSceneSection The Control rig section we want to reduce
	* @return True if the section was reduced
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig")
	static UE_API bool SmartReduce(FSmartReduceParams& ReduceParams, UMovieSceneSection* MovieSceneSection);

	/**
	* Perform the Smart Reduce filter over a Control Rig section in the level sequence open in Sequencer.
	* @param MovieSceneSection The Control Rig section to reduce
	* @param ReduceParams Key reduction parameters
	* @return True if the section was reduced
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool SmartReduceSection(UMovieSceneSection* MovieSceneSection, const FSmartReduceParams& ReduceParams);

	/**
	* Bake (resample) all keys on the specified control rig section at a fixed display-frame interval.
	* @param BakeInterval The interval, in display-rate frames, between baked keys; must be at least 1
	* @param MovieSceneSection The Control rig section we want to bake
	* @return True if the section was baked
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool BakeKeys(FFrameNumber BakeInterval, UMovieSceneSection* MovieSceneSection);


	/**
	* Bake the constraint to keys based on the passed in frames. This will use the open sequencer to bake. See ConstraintsScriptingLibrary to get the list of available constraints
	* @param World The active world
	* @param Constraint The Constraint to bake. After baking it will be keyed to be inactive of the range of frames that are baked
	* @param Frames The frames to bake, if the array is empty it will use the active time ranges of the constraint to determine where it should bake
	* @param TimeUnit Unit for all frame and time values, either in display rate or tick resolution
	* @return Returns True if successful, False otherwise
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool BakeConstraint(UWorld* World, UTickableConstraint* Constraint, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Bake the constraint to keys based on the passed in settings. This will use the open sequencer to bake. See ConstraintsScriptingLibrary to get the list of available constraints
	* InConstraints is an output-only parameter in Blueprint and Python, so no constraints can be passed; use BakeConstraintsWithSettings instead.
	* @param World The active world
	* @param InConstraints The Constraints to bake.  After baking they will be keyed to be inactive of the range of frames that are baked
	* @param InSettings Settings to use for baking
	* @return True if the constraints were baked
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig")
	static UE_API bool BakeConstraints(UWorld* World, TArray<UTickableConstraint*>& InConstraints,const FBakingAnimationKeySettings& InSettings);

	/**
	* Bake transform constraints to keys over the frame range in Settings, using the level sequence open in Sequencer.
	* After baking, each constraint is keyed inactive over the baked range.
	* @param World The active world
	* @param Constraints The transform constraints to bake
	* @param Settings Frame range and key settings for baking; frames are in tick resolution
	* @return True if the constraints were baked
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool BakeConstraintsWithSettings(UWorld* World, const TArray<UTickableConstraint*>& Constraints, const FBakingAnimationKeySettings& Settings);

	/**
	* Add a constraint. When a level sequence is open in Sequencer the constraint is keyed active at the current time, otherwise it is added as a static constraint.
	* Raises a script error if a handle is null or invalid, the child is the parent, or the parent is constrained to the child, directly or through a chain of constraints.
	* @param World The active world
	* @param InType Type of constraint to create
	* @param InChild The handle to the transformable to be constrained
	* @param InParent The handle to the parent of the constraint
	* @param bMaintainOffset Whether to maintain offset between child and parent when setting the constraint
	* @return The created constraint
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API UTickableConstraint* AddConstraint(UWorld* World, ETransformConstraintType InType, UTransformableHandle* InChild, UTransformableHandle* InParent, const bool bMaintainOffset);

	/**
	* Add a constraint between two objects, creating their transformable handles; the constraint owns the handles.
	* Each object is a Control Rig with a control name as its attachment, a scene component with an optional socket, or an actor (its root component, optional socket).
	* When a level sequence is open in Sequencer the constraint is keyed active at CreationTime, as the Constraints panel's creation options do; otherwise it is added as a static constraint.
	* Raises a script error if an object is null or not transformable, a control or socket does not exist, a control's type cannot be constrained
	* (Bool, Float, ScaleFloat, Integer), the child is the parent, the parent is constrained to the child, directly or through a chain of constraints, or the constraint cannot be added.
	* @param World The active world
	* @param Type Type of constraint to create
	* @param ChildObject The object to constrain
	* @param ChildAttachment Control name for a Control Rig, or optional socket name for a component or actor
	* @param ParentObject The parent of the constraint
	* @param ParentAttachment Control name for a Control Rig, or optional socket name for a component or actor
	* @param bMaintainOffset Whether to keep the child's current offset from the parent
	* @param CreationTime Key the constraint active at the current time, from the start of the sequence, or with no keys so it is always active
	* @return The created constraint
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UTickableConstraint* AddConstraintBetween(UWorld* World, ETransformConstraintType Type, UObject* ChildObject, FName ChildAttachment,
		UObject* ParentObject, FName ParentAttachment, bool bMaintainOffset, EControlRigConstraintCreationTime CreationTime = EControlRigConstraintCreationTime::CurrentFrame);

	/**
	* Get the constraints whose child is an object, identified the same way as in AddConstraintBetween.
	* Raises a script error if the world or object is null or the object is not transformable.
	* @param World The world whose constraints to search
	* @param Object The constrained object: a Control Rig, a scene component or an actor
	* @param Attachment Control name for a Control Rig, or optional socket name for a component or actor
	* @return The constraints whose child is this object; empty if it is not constrained
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<UTickableConstraint*> GetConstraintsForObject(UWorld* World, UObject* Object, FName Attachment);

	/**
	* Get the constraints in the world in the order they evaluate, as the Constraints panel lists them.
	* Raises a script error if the world is null.
	* @param World The world whose constraints to list
	* @return The constraints, the first to evaluate first
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<UTickableConstraint*> GetConstraintEvaluationOrder(UWorld* World);

	/**
	* Move a constraint to an index in the evaluation order, as dragging it in the Constraints panel does: it is set to tick before or after
	* each constraint it passes, which overrides a dependency on a constraint it passes. As in the panel, the new order is not saved with the
	* level and cannot be undone.
	* Raises a script error if the world or constraint is null, the constraint is not in the world, or the index is outside the evaluation
	* order. If the evaluation order still does not put it at the index, every constraint's tick order is restored and a script error is raised.
	* @param World The world the constraint is in
	* @param Constraint The constraint to move
	* @param Index Its new index in GetConstraintEvaluationOrder, 0 to evaluate first
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void MoveConstraintToIndex(UWorld* World, UTickableConstraint* Constraint, int32 Index);

	/**
	* Get the constraint keys for the specified constraint
	* @param InConstraint The constraint to get
	* @param ConstraintSection Section containing the constraint channel; null uses the section keyed for the constraint's child
	* @param OutBools Array of whether or not it's active at the specified times
	* @param OutFrames The Times for the keys
	* @param TimeUnit Unit for the time params, either in display rate or tick resolution
	* @return True if the keys were read; both arrays are empty when the channel has no keys
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API bool GetConstraintKeys(UTickableConstraint* InConstraint, UMovieSceneSection* ConstraintSection,TArray<bool>& OutBools, TArray<FFrameNumber>& OutFrames, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);
	
	/**
	* Set the constraint active key in the current open Sequencer
	* @param InConstraint The constraint to set the key
	* @param bActive Whether or not it's active
	* @param InFrame Time to set the value
	* @param TimeUnit Unit for the time params, either in display rate or tick resolution
	* @return True if a key was set; false when the constraint already has that active state at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool SetConstraintActiveKey(UTickableConstraint* InConstraint, bool bActive, FFrameNumber InFrame, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get all constraints for this object, which is described by a transformable handle
	* @param InWorld The world whose constraints to search
	* @param InChild A handle to the object to look for constraints controlling it; any handle to the same object and attachment matches
	* @return The constraints whose child is that object; empty if it is not constrained
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray <UTickableConstraint*> GetConstraintsForHandle(UWorld* InWorld, const UTransformableHandle* InChild);

	/** Move the constraint active key in the current open Sequencer, as dragging it does: the child's compensation key one tick before moves with it,
	* and keys the switch passes are re-expressed to keep their world transform. A LookAt constraint keys no compensation, so its child's keys are left as they are.
	* @param Constraint The constraint whose key to move
	* @param ConstraintSection Section containing the constraint channel; null uses the section keyed for the constraint's child
	* @param InTime Original time of the constraint key
	* @param InNewTime New time for the constraint key
	* @param TimeUnit Unit for the time params, either in display rate or tick resolution
	* @return True if the key was moved
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool MoveConstraintKey(UTickableConstraint* Constraint, UMovieSceneSection* ConstraintSection, FFrameNumber InTime, FFrameNumber InNewTime, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Delete the Key for the Constraint at the specified time, as deleting it in Sequencer does: the child's compensation key one tick before is removed
	* and the keys after it are re-expressed to keep their world transform.
	* @param Constraint The constraint whose key to delete
	* @param ConstraintSection Section containing the constraint channel; null uses the section keyed for the constraint's child
	* @param InTime Time of the key to delete
	* @param TimeUnit Unit for the InTime, either in display rate or tick resolution
	* @return True if the key was deleted
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool DeleteConstraintKey(UTickableConstraint* Constraint, UMovieSceneSection* ConstraintSection, FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Remove a constraint, as deleting it in the Constraints panel does. With bCompensate the child keeps its world transform where the constraint was active.
	* Raises a script error if the world or constraint is null, or the constraint is not in that world.
	* @param World The world holding the constraint
	* @param Constraint The constraint to remove
	* @param bCompensate If true re-key the child to keep its world transform, if false leave its keys as they are
	* @return True if the constraint was removed
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool RemoveConstraint(UWorld* World, UTickableConstraint* Constraint, bool bCompensate = true);
	/**
	* Compensate the constrained animation at the specified time so the child keeps its world transform across the constraint switch.
	* @param InConstraint The transform constraint to compensate
	* @param InTime Time to compensate
	* @param TimeUnit Unit for the InTime, either in display rate or tick resolution
	* @return True once compensation ran
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool Compensate(UTickableConstraint* InConstraint,  FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Compensate the constrained animation at every key of the constraint's active channel.
	* @param InConstraint The transform constraint to compensate
	* @return True once compensation ran
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool CompensateAll(UTickableConstraint* InConstraint);

	/**
	* Perform a Tween operation on the Control Rig's selected controls at the current Sequencer time.
	* @param LevelSequence The LevelSequence focused in Sequencer
	* @param ControlRig The Control Rig to tween.
	* @param TweenValue The tween value to use, range from -1(blend to previous) to 1(blend to next)
	* @return True once the tween was applied
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool TweenControlRig(ULevelSequence* LevelSequence, UControlRig* ControlRig, float TweenValue);
	
	/**
	* Perform the specified blend operation on the selected keys in the curve editor, or on the selected Control Rig controls at the current time.
	* TimeOffset, BlendToNoise and BlendToWave need keys selected in the curve editor; they do not fall back to selected Control Rig controls.
	* BlendToBuffer needs buffered curves and blends the key selection, or every curve drawn in the curve editor if no key is selected.
	* BlendToMirror blends the curve editor key selection, falling back to a Sequencer key selection and then to the selected Control Rig
	* controls at the current time, toward their mirrored pose.
	* Requires Animation Mode to be active. Raises a script error when there is nothing to blend.
	* @param LevelSequence The LevelSequence focused in Sequencer
	* @param BlendOperation The operation to perform
	* @param BlendValue The blend value to use, range from -1(blend to previous) to 1(blend to next)
	* @return True if something was blended. Raises when the selection has no keys the operation can change, including buffered curves that
	* match none of the selected curves by name or count.
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool BlendValuesOnSelected(ULevelSequence* LevelSequence, EAnimToolBlendOperation BlendOperation,
		float BlendValue);

	/**
	* Move, rotate or scale Control Rig controls about a pivot, keying them at each frame. At every frame a control's new world
	* transform is World * Pivot^-1 * Delta * Pivot: Delta is applied in the pivot's space, so a 90 degree yaw turns the controls
	* about the pivot's up axis. Controls are keyed with SetControlRigWorldTransforms, so constraints and spaces are compensated.
	* Raises a script error if the sequence is not focused, a control does not exist, Frames is empty, or PivotObject names more than one object.
	* Every control is checked for being driven by the rig at the first frame before any is keyed; if keying still fails partway, the controls
	* keyed before the failure stay keyed, in the call's single transaction, so one undo reverts the whole call.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param ControlRig The Control Rig whose controls move
	* @param ControlNames The controls to transform
	* @param Frames The frames to key
	* @param Delta The transform to apply in pivot space
	* @param PivotObject One actor or one Control Rig control to pivot about, sampled at every frame; empty to pivot about PivotTransform in world space
	* @param PivotTransform The world-space pivot when PivotObject is empty; otherwise an offset in the pivot object's space
	* @param TimeUnit Unit for Frames: display rate frames or tick resolution
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void TransformControlsAboutPivot(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames,
		const TArray<FFrameNumber>& Frames, const FTransform& Delta, const FControlRigSnapperSelection& PivotObject, const FTransform& PivotTransform,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Peform a Snap operation to snap the children to the parent. 
	* @param LevelSequence Active Sequence to snap
	* @param StartFrame Beginning of the snap
	* @param EndFrame End of the snap
	* @param ChildrenToSnap The children objects that snap and get keys set onto. They need to live in an active Sequencer in the level editor
	* @param ParentToSnap The parent object to snap relative to. If animated, it needs to live in an active Sequencer in the level editor
	* @param SnapSettings Settings to use. With BakingKeySettings KeysOnly, the default, only frames keyed on the children or the parent
	*                     between StartFrame and EndFrame are snapped, and it raises when there are none; AllFrames snaps every frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return True if the snap succeeded
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool SnapControlRig(ULevelSequence* LevelSequence, FFrameNumber StartFrame, FFrameNumber EndFrame, const FControlRigSnapperSelection& ChildrenToSnap,
		const FControlRigSnapperSelection& ParentToSnap, const UControlRigSnapSettings* SnapSettings, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);
	
	/**
	* Get Actors World Transform at a specific time
	* @param LevelSequence Active Sequence to get transform for
	* @param Actor The actor
	* @param Frame Time to get the transform
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns World Transform
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FTransform GetActorWorldTransform(ULevelSequence* LevelSequence,AActor* Actor, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get Actors World Transforms at specific times
	* @param LevelSequence Active Sequence to get transform for
	* @param Actor The actor
	* @param Frames Times to get the transform
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns World Transforms
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FTransform> GetActorWorldTransforms(ULevelSequence* LevelSequence, AActor* Actor, const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Key an actor's world transform at a frame in the level sequence focused in Sequencer. The key is expressed in the actor's
	* attach parent and, where the actor is the child of an active constraint, in that constraint's space, so the actor reaches the transform.
	* Raises a script error for the cases SetActorWorldTransforms raises for.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param Actor The actor, bound in the sequence
	* @param Frame The frame to key
	* @param WorldTransform The world transform to reach
	* @param TimeUnit Unit for Frame, either display rate or tick resolution
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetActorWorldTransform(ULevelSequence* LevelSequence, AActor* Actor, FFrameNumber Frame, const FTransform& WorldTransform,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Key an actor's world transforms at frames in the level sequence focused in Sequencer, adding a Transform track and section if
	* needed. Each key is expressed in the actor's attach parent and, where the actor is the child of an active constraint, in that
	* constraint's space, so the actor reaches the transform. Location, rotation and scale are keyed.
	* Raises a script error if the sequence is not the one focused in Sequencer, the actor is null or not bound in it, or the counts differ.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param Actor The actor, bound in the sequence
	* @param Frames The frames to key
	* @param WorldTransforms The world transform to reach at each frame
	* @param TimeUnit Unit for Frames, either display rate or tick resolution
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetActorWorldTransforms(ULevelSequence* LevelSequence, AActor* Actor, const TArray<FFrameNumber>& Frames, const TArray<FTransform>& WorldTransforms,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Remove every key on controls, as Anim Details' Remove All Keys does: in the section keyed for each control, each of its channels
	* loses its keys and keeps the first key's value as its default.
	* Raises a script error if the sequence is not the one focused in Sequencer, the Control Rig has no track in it, or a control does not exist.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param ControlRig The Control Rig with the controls
	* @param ControlNames The controls
	* @return The number of keys removed
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API int32 DeleteControlRigControlKeys(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames);

	/**
	* Set controls to their initial values at the current Sequencer time, as Anim Details' Reset To Default does; this covers every control
	* type, where ZeroTransforms covers transforms.
	* Raises a script error if the sequence is not the one focused in Sequencer or a control does not exist.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param ControlRig The Control Rig with the controls
	* @param ControlNames The controls
	* @param bSetKey If true key the reset values; if false set them, keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void ResetControlRigControlsToDefault(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames, bool bSetKey = true);

	/**
	* Get SkeletalMeshComponent World Transform at a specific time
	* @param LevelSequence Active Sequence to get transform for
	* @param SkeletalMeshComponent The SkeletalMeshComponent
	* @param Frame Time to get the transform
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param ReferenceName Optional socket or bone name on the component; NAME_None returns the component's transform
	* @return Returns World Transform
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FTransform GetSkeletalMeshComponentWorldTransform(ULevelSequence* LevelSequence, USkeletalMeshComponent* SkeletalMeshComponent, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate,FName ReferenceName = NAME_None);

	/**
	* Get SkeletalMeshComponents World Transforms at specific times. The scene is evaluated at its current time again afterwards.
	* @param LevelSequence Active Sequence to get transform for
	* @param SkeletalMeshComponent The SkeletalMeshComponent
	* @param Frames Times to get the transform
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param ReferenceName Optional socket or bone name on the component; NAME_None returns the component's transform
	* @return Returns World Transforms
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FTransform> GetSkeletalMeshComponentWorldTransforms(ULevelSequence* LevelSequence, USkeletalMeshComponent* SkeletalMeshComponent, const TArray<FFrameNumber>& Frames, 
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate,FName ReferenceName = NAME_None);

	/**
	* Sets the interaction state of the single-frame SetLocalControlRig* functions (default is False). The multi-frame setters ignore it.
	* @param bIsInteracting If True the single-frame SetLocalControlRig* functions behave as if the control were being interacted with, so interaction events fire.
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig")
	static UE_API void SetInteraction(bool bIsInteracting);

	/**
	* Get an array per frame of specified control rig values for the specified control names. Use URigHierarchy::Get*FromControlValue functions to convert these
	* FRigControlValue to Bool,Rotator,EulerTransform, etc..
	* @param LevelSequence Active Sequence to get values for, if not set will use the level sequence open in Sequencer
	* @param ControlRig The ControlRig
	* @param ControlNames Names of the Controls
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns an array per control containing control values for each frame. Note that that lhe length of this array may not be equal to the length of the Control Names array
	* if there are invalid ControlNames
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FArrayOfRigControlValues> GetControlValues(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames, const TArray<FFrameNumber>& Frames, 
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);
	

	/**
	* Get an array per frame of specified control rig transforms for the specified control names. 
	* @param LevelSequence Active Sequence to get values for, if not set will use the level sequence open in Sequencer
	* @param ControlRig The ControlRig
	* @param ControlNames Names of the Controls
	* @param Frames Times to get the values
	* @param Space Local returns each control's value (relative to its parent and offset); Global returns Control Rig (component) space, not world space
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns an array per control containing transforms for each frame. Note that that lhe length of this array may not be equal to the length of the ControlNames array
	* if there are invalid Control names
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FArrayOfRigControlTransforms> BatchGetControlTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames, const TArray<FFrameNumber>& Frames,
		EControlRigTransformSpace Space, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set from Control transforms for different controls in the specified space at different frames
	* @param LevelSequence Level sequence to key; it must be open and focused in Sequencer. If null the focused sequence is used
	* @param ControlRig The ControlRig
	* @param Controls The set of Controls with their transforms
	* @param Frames Times to set the transforms; each control must have one transform per frame
	* @param Space Local sets each control's value (relative to its parent and offset); Global sets Control Rig (component) space, not world space
	* @param OptionalSectionToSet The section that should get the keys, if not set, it will use the current section to key setup on the track.
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns true if successful, false otherwise
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool BatchSetControlTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FArrayOfRigControlTransforms>& Controls, const TArray<FFrameNumber>& Frames,
		EControlRigTransformSpace Space, UMovieSceneControlRigParameterSection* OptionalSectionToSet = nullptr, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's World Transform at a specific time
	* @param LevelSequence Active Sequence to get transform for
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control
	* @param Frame Time to get the transform
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns World Transform
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FTransform GetControlRigWorldTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's World Transforms at specific times. The scene is evaluated at its current time again afterwards.
	* @param LevelSequence Active Sequence to get transform for
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control 
	* @param Frames Times to get the transform
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns World Transforms
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FTransform> GetControlRigWorldTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's World Transform at a specific time
	* @param LevelSequence Active Sequence to set transforms for. Must be loaded in Level Editor.
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control
	* @param Frame Time to set the transform
	* @param WorldTransform World Transform to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key; if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetControlRigWorldTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, const FTransform& WorldTransform,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bSetKey = true);

	/**
	* Set ControlRig Control's World Transforms at a specific times.
	* @param LevelSequence Active Sequence to set transforms for. Must be loaded in Level Editor.
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control
	* @param Frames Times to set the transform
	* @param WorldTransforms World Transforms to set, one per entry in Frames; nothing is set if the counts differ
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetControlRigWorldTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, 
		 const TArray<FTransform>& WorldTransforms, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);
	
	/**
	* Get ControlRig Control's float value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a float control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API float GetLocalControlRigFloat(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's float values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a float control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<float> GetLocalControlRigFloats(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's float value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a float control
	* @param Frame Time to set the value
	* @param Value The value to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigFloat(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, float Value,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate,bool bSetKey = true);

	/**
	* Set ControlRig Control's float values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a float control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigFloats(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<float> Values,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's bool value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a bool control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API bool GetLocalControlRigBool(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's bool values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a bool control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<bool> GetLocalControlRigBools(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's bool value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a bool control
	* @param Frame Time to set the value
	* @param Value The value to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigBool(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, bool Value,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bSetKey = true);

	/**
	* Set ControlRig Control's bool values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a bool control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigBools(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		const TArray<bool> Values, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's integer value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a integer control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API int32 GetLocalControlRigInt(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, 
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's integer values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a intteger control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<int32> GetLocalControlRigInts(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's int value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a int control
	* @param Frame Time to set the value
	* @param Value The value to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigInt(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, int32 Value,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate,bool bSetKey = true);


	/**
	* Set ControlRig Control's int values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a int control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigInts(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<int32> Values,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Vector2D value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Vector2D control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FVector2D GetLocalControlRigVector2D(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Vector2D values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Vector2D control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FVector2D> GetLocalControlRigVector2Ds(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's Vector2D value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Vector2D control
	* @param Frame Time to set the value
	* @param Value The value to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigVector2D(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, FVector2D Value,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate,bool bSetKey = true);


	/**
	* Set ControlRig Control's Vector2D values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Vector2D control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigVector2Ds(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<FVector2D> Values,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Position value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Position control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FVector GetLocalControlRigPosition(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Position values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Position control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FVector> GetLocalControlRigPositions(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's Position value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Position control
	* @param Frame Time to set the value
	* @param Value The value to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigPosition(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, FVector Value,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bSetKey = true);

	/**
	* Set ControlRig Control's Position values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Position control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigPositions(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<FVector> Values,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Rotator value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Rotator control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FRotator GetLocalControlRigRotator(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Rotator values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Rotator control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FRotator> GetLocalControlRigRotators(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's Rotator value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Rotator control
	* @param Frame Time to set the value
	* @param Value The value to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigRotator(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, FRotator Value, 
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bSetKey = true);

	/**
	* Set ControlRig Control's Rotator values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Rotator control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigRotators(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<FRotator> Values,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Scale value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Scale control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FVector GetLocalControlRigScale(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Scale values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Scale control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FVector> GetLocalControlRigScales(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's Scale value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Scale control
	* @param Frame Time to set the value
	* @param Value The value to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigScale(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, FVector Value, 
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bSetKey = true);

	/**
	* Set ControlRig Control's Scale values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Scale control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigScales(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<FVector> Values,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);


	/**
	* Get ControlRig Control's EulerTransform value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a EulerTransfom control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FEulerTransform GetLocalControlRigEulerTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's EulerTransform values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a EulerTransform control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FEulerTransform> GetLocalControlRigEulerTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's EulerTransform value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a EulerTransform control
	* @param Frame Time to set the value
	* @param Value The value to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigEulerTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, FEulerTransform Value,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bSetKey = true);

	/**
	* Set ControlRig Control's EulerTransform values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a EulerTransform control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigEulerTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<FEulerTransform> Values,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's TransformNoScale value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a TransformNoScale control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FTransformNoScale GetLocalControlRigTransformNoScale(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's TransformNoScale values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a TransformNoScale control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FTransformNoScale> GetLocalControlRigTransformNoScales(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's TransformNoScale value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a TransformNoScale control
	* @param Frame Time to set the value
	* @param Value The value to set
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigTransformNoScale(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, FTransformNoScale Value, 
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bSetKey = true);

	/**
	* Set ControlRig Control's TransformNoScale values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a TransformNoScale control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigTransformNoScales(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<FTransformNoScale> Values,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Transform value at a specific time
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Transform control
	* @param Frame Time to get the value
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Value at that time
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FTransform GetLocalControlRigTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, 
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get ControlRig Control's Transform values at specific times
	* @param LevelSequence The LevelSequence focused in Sequencer; raises if a different sequence is focused
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Transform control
	* @param Frames Times to get the values
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @return Returns Values at those times
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FTransform> GetLocalControlRigTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Set ControlRig Control's Transform value at specific time
	* @param LevelSequence The LevelSequence to set the value in; it must be open and focused in Sequencer when bSetKey is true
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Transform control
	* @param Frame Time to set the value
	* @param Value The value to set 
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	* @param bSetKey If True set a key (requires the sequence to be focused in Sequencer); if false set the value, which is keyed only when Sequencer's auto-key is on
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame, FTransform Value, 
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bSetKey = true);

	/**
	* Set ControlRig Control's Transform values at specific times
	* @param LevelSequence The LevelSequence to key; it must be open and focused in Sequencer. Every value is keyed
	* @param ControlRig The ControlRig
	* @param ControlName Name of the Control, should be a Transform control
	* @param Frames Times to set the values
	* @param Values The values to set at those times; must have one value per frame
	* @param TimeUnit Unit for frame values, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetLocalControlRigTransforms(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, const TArray<FFrameNumber>& Frames, const TArray<FTransform> Values,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Import FBX animation onto a control rig with the specified track and section.
	 *
	 * @param World Unused
	 * @param InSequence Sequence that owns the track
	 * @param InTrack Track to import onto
	 * @param InSection Section to import onto, may be null in which case we use the track's section to key
	 * @param SelectedControlRigNames  List of selected control rig names. Will use them if  ImportFBXControlRigSettings->bImportOntoSelectedControls is true
	 * @param ImportFBXControlRigSettings Settings to control import.
	 * @param ImportFilename Path of the existing FBX file to read
	 * @return True if the animation was imported
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | FBX", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool ImportFBXToControlRigTrack(UWorld* World, ULevelSequence* InSequence, UMovieSceneControlRigParameterTrack* InTrack, UMovieSceneControlRigParameterSection* InSection,
			const TArray<FString>& SelectedControlRigNames,
			UMovieSceneUserImportFBXControlRigSettings* ImportFBXControlRigSettings,
			const FString& ImportFilename);

	/**
	 * Export the given Control Rig section's animation to an FBX file. Hidden from restricted (UEFN) AI hosts.
	 * @param Sequence Sequence that owns the section
	 * @param Section The Control Rig section to export; only selected controls are exported when the track has a selection
	 * @param ExportFBXControlRigSettings Export settings, including the output file name
	 * @return True if the file was written
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | FBX", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool ExportFBXFromControlRigSection(ULevelSequence* Sequence, const UMovieSceneControlRigParameterSection* Section,
	                                    const UMovieSceneUserExportFBXControlRigSettings* ExportFBXControlRigSettings);

	/**
	 * Collapse and bake all sections and layers on a control rig track to just one section, over the focused sequence's playback range.
	 *
	 * @param InSequence Unused; the track is collapsed in the sequence open in Sequencer
	 * @param InTrack Track for layers to collapse
	 * @param bKeyReduce If true do key reduction based upon Tolerance, if false don't
	 * @param Tolerance If reducing keys, tolerance about which keys will be removed, smaller tolerance, more keys usually.
	 * @return True if the track was collapsed
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool CollapseControlRigAnimLayers(ULevelSequence* InSequence,UMovieSceneControlRigParameterTrack* InTrack, bool bKeyReduce = false, float Tolerance = 0.001f);

	/**
	 * Collapse and bake all sections and layers on a control rig track to just one section using passed in settings.
	 *
	 * @param InSequence Unused; the track is collapsed in the sequence open in Sequencer
	 * @param InTrack Track for layers to collapse
	 * @param InSettings Settings that determine how to collapse; frames are in tick resolution
	 * @return True if the track was collapsed
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool CollapseControlRigAnimLayersWithSettings(ULevelSequence* InSequence, UMovieSceneControlRigParameterTrack* InTrack, const FBakingAnimationKeySettings& InSettings);

	/**
	 * Remove the time warp from a section
	 *
	 * @param InSection Section to remove time warp from; it must have a time warp
	 * @return True if the time warp was removed
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool DeleteTimeWarp(UMovieSceneControlRigParameterSection* InSection);

	/**
	 * Bake a section's time warp into its keys and remove the time warp
	 *
	 * @param InSection Section to bake time warp from; it must have a time warp
	 * @return True if the time warp was baked
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool BakeTimeWarp(UMovieSceneControlRigParameterSection* InSection);

	/**
	 * Get the space channel for the specified control rig and control name. Spaces always live on the first section.
	 * By default this adds a space channel to the section if the control has none.
	 * Keys added through the returned channel are not compensated; use SetControlRigSpace for compensated space switches.
	 *
	 * @param InSequence Sequence that has the Control Rig's track
	 * @param InControlRig ControlRig with the Control
	 * @param InControlName Name of control to have space channel
	 * @param bCreateIfNeeded Create the channel if it doesn't exist
	 * @return The space channel, or null if the control has none and bCreateIfNeeded is false
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API UMovieSceneScriptingChannel* GetSpaceChannel(UMovieSceneSequence* InSequence, UControlRig* InControlRig, FName InControlName, bool bCreateIfNeeded = true);

	/** Get the key that names a control's default parent, for use as a space in SetControlRigSpace. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FRigElementKey GetDefaultParentKey();

	/** Get the key that names world space, for use as a space in SetControlRigSpace. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API FRigElementKey GetWorldSpaceReferenceKey();

	/**
	 * Key the Control Rig Space for the Control at the specified time, compensating so the control keeps its world transform.
	 * If the control has no space channel and the space is its current parent, nothing is keyed.
	 *
	 * @param InSequence Sequence to set the space
	 * @param InControlRig ControlRig with the Control
	 * @param InControlName The name of the Control
	 * @param InSpaceKey  The new space for the Control: another element, GetDefaultParentKey, or GetWorldSpaceReferenceKey
	 * @param InTime Time to change the space.
	 * @param TimeUnit Unit for the InTime, either in display rate or tick resolution
	 * @return True if the space was keyed or already current
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool SetControlRigSpace(ULevelSequence* InSequence, UControlRig* InControlRig, FName InControlName, const FRigElementKey& InSpaceKey, FFrameNumber InTime,  EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Bake specified Control Rig Controls to a specified Space based upon the current settings. Every control needs a space channel.
	* @param InSequence Unused; the bake uses the sequence open in Sequencer
	* @param InControlRig ControlRig to bake
	* @param InControlNames The name of the Controls to bake
	* @param InSettings  The settings for the bake, e.g, how long to bake, to key reduce etc.
	* @param TimeUnit Unit for the start and end times in the InSettings parameter.
	* @return True once the controls were baked
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool BakeControlRigSpace(ULevelSequence* InSequence, UControlRig* InControlRig, const TArray<FName>& InControlNames, FRigSpacePickerBakeSettings InSettings, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);
	
	/** Perform compensation for any spaces at the specified time for the specified control rig
	* @param InControlRig Control Rig to compensate
	* @param InTime  The time to look for a space key to compensate
	* @param TimeUnit Unit for the InTime
	* @return True once compensation ran
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool SpaceCompensate(UControlRig* InControlRig, FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Perform compensation for all spaces for the specified control rig
	* @param InControlRig Control Rig to compensate
	* @return Will return false if function fails
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool SpaceCompensateAll(UControlRig* InControlRig);

	/** Delete the Control Rig Space Key for the Control at the specified time. This will delete any attached Control Rig keys at this time and will perform any needed compensation to the new space.
	*
	* @param InSequence Sequence to set the space
	* @param InControlRig ControlRig with the Control
	* @param InControlName The name of the Control
	* @param InTime Time to delete the space.
	* @param TimeUnit Unit for the InTime, either in display rate or tick resolution
	* @return Will return false if function fails,  for example if there is no key at this time it will fail.
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool DeleteControlRigSpace(ULevelSequence* InSequence, UControlRig* InControlRig, FName InControlName, FFrameNumber InTime, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Move the Control Rig Space Key for the Control at the specified time to the new time. This will also move any Control Rig keys at this space switch boundary.
	*
	* @param InSequence Sequence to set the space
	* @param InControlRig ControlRig with the Control
	* @param InControlName The name of the Control
	* @param InTime Original time of the space key
	* @param InNewTime New time for the space key
	* @param TimeUnit Unit for the time params, either in display rate or tick resolution
	* @return Will return false if function fails, for example if there is no key at this time it will fail, or if the new time is invalid it could fail also
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool MoveControlRigSpace(ULevelSequence* InSequence, UControlRig* InControlRig, FName InControlName, FFrameNumber InTime, FFrameNumber InNewTime, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get the control's space keys in time order, each with the space as SetControlRigSpace takes it.
	* Raises a script error if the sequence is not the one focused in Sequencer or the control does not exist.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param ControlRig The Control Rig with the control
	* @param ControlName The name of the control
	* @param TimeUnit Unit for the returned frames, either display rate or tick resolution
	* @return The space keys; empty when the control has no space channel
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FControlRigSpaceKey> GetControlRigSpaceKeys(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Get the spaces the level editor's space picker lists for a control after its default parent and world, in picker order:
	* the spaces added to this Control Rig instance, then the rig asset's available spaces that were not removed.
	* Raises a script error if the Control Rig is null or the control does not exist.
	* @param ControlRig The Control Rig with the control
	* @param ControlName The name of the control
	* @return The listed spaces
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FRigElementKey> GetControlRigAvailableSpaces(UControlRig* ControlRig, FName ControlName);

	/**
	* Add a space to the end of a control's space picker list, as the level editor's Add Space does.
	* Raises a script error if the Control Rig is null, the control or space does not exist in the rig, or the space is world or the control's default parent.
	* @param ControlRig The Control Rig with the control
	* @param ControlName The name of the control
	* @param Space The rig element to list
	* @return True if the space was added; false when it is already listed
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool AddControlRigAvailableSpace(UControlRig* ControlRig, FName ControlName, FRigElementKey Space);

	/**
	* Remove a space from a control's space picker list, as the level editor's Delete does; a space the rig asset lists stays removed for this instance.
	* Raises a script error if the Control Rig is null, the control does not exist, or the space is world or the default parent.
	* @param ControlRig The Control Rig with the control
	* @param ControlName The name of the control
	* @param Space The listed space to remove
	* @return True if the space was removed; false when it is not listed
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool RemoveControlRigAvailableSpace(UControlRig* ControlRig, FName ControlName, FRigElementKey Space);

	/**
	* Reorder a control's space picker list, as moving spaces up and down in the level editor does.
	* Raises a script error if the Control Rig is null, the control does not exist, or Spaces is not the listed spaces in some order.
	* @param ControlRig The Control Rig with the control
	* @param ControlName The name of the control
	* @param Spaces Every space GetControlRigAvailableSpaces returns, in the new order
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetControlRigAvailableSpacesOrder(UControlRig* ControlRig, FName ControlName, const TArray<FRigElementKey>& Spaces);

	/**
	* Get a control's rotation order in its Control Rig track: its override, if any, and the order the rig asset authors.
	* Raises a script error if the sequence is not the one focused in Sequencer, the Control Rig has no track in it, or the control does not exist or has no rotation.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param ControlRig The Control Rig with the control
	* @param ControlName The name of the control
	* @return The control's rotation orders
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FControlRigRotationOrder GetControlRigRotationOrder(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName);

	/**
	* Override a control's rotation order, as the Anim Details rotation order dropdown does: its keys are re-baked into the new order so the rotations
	* stay the same, and the rig evaluates in that order. Layered (additive) Control Rigs do not support overrides.
	* Raises a script error for the cases GetControlRigRotationOrder raises for, or when the Control Rig is layered.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param ControlRig The Control Rig with the control
	* @param ControlName The name of the control
	* @param RotationOrder The order to use
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetControlRigRotationOrderOverride(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, EEulerRotationOrder RotationOrder);

	/**
	* Clear a control's rotation order override, returning it to the authored order; its keys are re-baked so the rotations stay the same.
	* Raises a script error for the cases SetControlRigRotationOrderOverride raises for.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param ControlRig The Control Rig with the control
	* @param ControlName The name of the control
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void ClearControlRigRotationOrderOverride(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName);

	/** Replace the Control Rig on the track with a new Control Rig. Note it will now be owned by the track.
	* When the track's sequence is focused in Sequencer, a rig with no bound object is bound to the track's skeletal mesh and initialized,
	* and the new rig replaces the old one in Sequencer and Animation Mode, so setting its values keys it. The new rig is constructed with the
	* track's settings and rotation order overrides, and the controls selected on the old rig are selected on it. One undoable step.
	* Raises a script error if the track is not a writable Control Rig track, the rig is already on it or on another track, the rig's current
	* outer is read-only, one is layered and the other is not, or the editor's asset reference filter refuses a reference from the track's
	* sequence to the rig's asset (as in UEFN).
	* ReplaceControlRigFromReference creates the new rig from a Control Rig class or asset.
	* @param InControlRigTrack ControlRigTrack to replace
	* @param NewControlRig ControlRig to put on track
	* @return Return true if the function succeeds, false if it doesn't
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool ReplaceControlRig(UMovieSceneTrack* InControlRigTrack, UControlRig* NewControlRig);

	/**
	* Replace the Control Rig on a Control Rig track with a new rig created from a Control Rig class or asset, as
	* FindOrCreateControlRigTrackFromReference creates one. Keys on controls the new rig also has are kept, a layered track stays layered,
	* an FK rig keeps the old FK rig's apply mode, and the track is renamed after the new rig when it comes from a different class or asset.
	* The new rig is constructed with the track's settings and rotation order overrides, and the controls selected on the old rig are selected on it.
	* When the track's sequence is focused in Sequencer, the new rig is bound to the track's skeletal mesh and replaces the old one in
	* Sequencer and Animation Mode, so it can be read and keyed at once. One undoable step.
	* Raises a script error if the track is not a writable Control Rig track, the reference is not a Control Rig class or asset,
	* the track is layered and the new rig is not an FK rig and has no backwards solve event, or the editor's asset reference filter
	* refuses a reference from the track's sequence to the rig (as in UEFN).
	* @param InTrack The Control Rig track
	* @param InRef The Control Rig class or asset to create the new rig from
	* @return The new Control Rig
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UControlRig* ReplaceControlRigFromReference(UMovieSceneControlRigParameterTrack* InTrack, const FControlRigAssetStrongReference& InRef);

	/** Rename the Control Rig Channels in Sequencer to the specified new control names, which should be present on the Control Rig
	* @param InSequence Sequence to rename controls
	* @param InControlRig ControlRig to rename controls
	* @param InOldControlNames The name of the old Control Rig Control Channels to change. Will be replaced by the corresponding name in the InNewControlNames array
	* @param InNewControlNames  The name of the new Control Rig Channels
	* @return Return true if the function succeeds, false if it doesn't which can happen if the name arrays don't match in size or any of the new Control Names aren't valid
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool RenameControlRigControlChannels(ULevelSequence* InSequence, UControlRig* InControlRig, const TArray<FName>& InOldControlNames, const TArray<FName>& InNewControlNames);

	/** Whether the section animates the given control (true) or has it masked out (false). */
	UFUNCTION(BlueprintPure, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API bool GetControlsMask(UMovieSceneSection* InSection, FName ControlName);

	/** Set whether the section animates the given controls (bVisible true) or masks them out (false). */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetControlsMask(UMovieSceneSection* InSection, const TArray<FName>& ControlNames, bool bVisible);

	/** Clear the Control Rig control selection. Requires Animation Mode to be active. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void ClearSelection();

	/** Frame the viewport on the selected controls. Requires Animation Mode to be active. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void FrameSelection();

	/** Replace the selection with the mirrored counterparts of the selected controls. Requires Animation Mode to be active. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SelectMirroredControls();

	/** Add the mirrored counterparts of the selected controls to the selection. Requires Animation Mode to be active. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void AddMirroredControlsToSelection();

	/** Set the selected controls to the mirror of their counterparts' pose. Requires Animation Mode to be active. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void MirrorSelectedControls();

	/** Set the unselected counterparts to the mirror of the selected controls' pose. Requires Animation Mode to be active. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void MirrorUnselectedControls();

	/** Reset Transforms to default values, usually zero values but which may not be zero if initial values are present.
	Applies at the current time only. Requires Animation Mode to be active.
	@param bSelectionOnly Only onto rigs with selected controls
	@param bIncludeChannels Include channels in addition to parent controls
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void ZeroTransforms(bool bSelectionOnly, bool bIncludeChannels);

	/** Invert Input Pose, this will set layered controls rigs to default pose, for non-layered same as ZeroTransforms.
	Requires Animation Mode to be active.
	@param bSelectionOnly Only onto rigs with selected controls
	@param bIncludeChannels Include channels in addition to parent controls
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void InvertInputPose(bool bSelectionOnly, bool bIncludeChannels);

	/**
	* Bake the inversion of a layered Control Rig's input pose into its keys over the playback range, as the track's Bake Inverted Pose menu does.
	* Raises a script error if the level sequence is not focused in Sequencer or is read-only, the rig has no track in it or the track or the
	* section it keys is read-only or locked, the rig is not layered or is an FK Control Rig (the menu is not offered for those), or it is not
	* bound to a skeletal mesh component.
	* @param LevelSequence Level sequence focused in Sequencer
	* @param ControlRig Layered Control Rig on a track in the level sequence
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void BakeInvertedPose(ULevelSequence* LevelSequence, UControlRig* ControlRig);

	/** Opens the Control Rig Pose Library panel. Requires Animation Mode to be active. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void OpenPoseLibraryTab();

	/** Closes the Control Rig Pose Library panel. Requires Animation Mode to be active. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void ClosePoseLibraryTab();

	/**
	* Key the controls on the section at the current Sequencer time, using the values their channels evaluate to at that time
	* @param InSection The Control Rig section to key
	* @param ControlNames The controls to key; every name must exist on the section's Control Rig
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void KeyControls(UMovieSceneSection* InSection, const TArray<FName>& ControlNames);

	/**
	* Key the controls on the section at each of the specified times, using the values the section evaluates to at those times
	* @param InSection The Control Rig section to key
	* @param ControlNames The controls to key; every name must exist on the section's Control Rig
	* @param AtTimes The times to key
	* @param TimeUnit Unit for AtTimes, either in display rate or tick resolution
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void KeyControlsAtFrames(UMovieSceneSection* InSection, const TArray<FName>& ControlNames , const TArray<FFrameNumber>& AtTimes, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Unmask every control on the section so all of them are animated. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void ShowAllControls(UMovieSceneSection* InSection);

	/** Mask out every control on the section so none of them are animated. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void HideAllControls(UMovieSceneSection* InSection);

	/**
	* Get which transform and weight channels a Control Rig section animates (its Active Channels).
	* @param InSection The Control Rig section
	* @return The section's channel mask
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FControlRigSectionTransformMask GetControlRigSectionTransformMask(UMovieSceneSection* InSection);

	/**
	* Set which transform and weight channels a Control Rig section animates (its Active Channels). Disabled channels stop
	* animating and are not keyed; their keys are kept.
	* @param InSection The Control Rig section
	* @param Mask The channels to enable
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetControlRigSectionTransformMask(UMovieSceneSection* InSection, const FControlRigSectionTransformMask& Mask);

	/**
	* Key every control on a Control Rig section, or only the selected controls, to its zero value at a frame.
	* @param InSection The Control Rig section
	* @param Frame The frame to key
	* @param bSelectedControlsOnly True to key only the controls selected on the section's Control Rig
	* @param TimeUnit Unit for Frame: display rate frames or tick resolution
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void KeyControlRigSectionZeroValue(UMovieSceneSection* InSection, FFrameNumber Frame, bool bSelectedControlsOnly = false,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	* Key a Control Rig section's Weight channel at a frame, enabling the Weight channel if the section's mask leaves it out.
	* @param InSection The Control Rig section
	* @param Frame The frame to key
	* @param Weight The weight to key, typically 0 to 1
	* @param TimeUnit Unit for Frame: display rate frames or tick resolution
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void KeyControlRigSectionWeight(UMovieSceneSection* InSection, FFrameNumber Frame, float Weight,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Set the Control Rig track's priority order; tracks with a higher priority evaluate first. Raises a script error if PriorityOrder is negative. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API void SetControlRigPriorityOrder(UMovieSceneTrack* InTrack,int32 PriorityOrder);

	/** Get the Control Rig track's priority order; tracks with a higher priority evaluate first. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API int32 GetControlRigPriorityOrder(UMovieSceneTrack* InTrack);

	/**	Whether or not the control rig is an FK Control Rig.
	@param InControlRig Rig to test to see if FK Control Rig
	**/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API bool IsFKControlRig(UControlRig* InControlRig);

	/**	Whether or not the control rig is an Layered Control Rig.
	@param InControlRig Rig to test to see if Layered Control Rig
	**/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API bool IsLayeredControlRig(UControlRig* InControlRig);

	/**
	 * Mark the layered mode of a control rig on the color and display name of a track
	 * @param InTrack The track to modify the color and display name if necessary
	 */
	static UE_API bool MarkLayeredModeOnTrackDisplay(UMovieSceneControlRigParameterTrack* InTrack);

	/**
	 * Convert the control rig track into absolute or layered rig. This is destructive: non-FK rigs reset their control values and
	 * every section clears its animation and is recreated, and the track is renamed to the rig's class name.
	 * Converting to layered requires a backwards solve event unless the rig is an FK rig.
	 *
	 * @param InTrack Control rig track to convert
	 * @param bSetIsLayered Convert to layered rig if true, or absolute if false
	 * @return True if the track was converted
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool SetControlRigLayeredMode(UMovieSceneControlRigParameterTrack* InTrack, bool bSetIsLayered);

	/**	Get FKControlRig Apply Mode. The rig must be an FK Control Rig.
	@param InControlRig Rig to test
	@return The EControlRigFKRigExecuteMode mode it is in, either Replace,Additive or Direct
	**/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API EControlRigFKRigExecuteMode  GetFKControlRigApplyMode(UControlRig* InControlRig);

	/**	Set the FK Control Rig to apply mode
	@param InControlRig Rig to set 
	@param InApplyMode Set the EControlRigFKRigExecuteMode mode (Replace, Additive or Direct)
	@return True if the mode was set; only FK Control Rigs support apply modes
	**/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool SetControlRigApplyMode(UControlRig* InControlRig, EControlRigFKRigExecuteMode InApplyMode);

	/**
	* Get the controls an FK Control Rig animates, as its Select Bones To Animate dialog shows them checked.
	* Raises a script error if the Control Rig is null or not an FK Control Rig.
	* @param ControlRig The FK Control Rig
	* @return The active controls
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FName> GetFKControlRigActiveControls(UControlRig* ControlRig);

	/**
	* Set whether an FK Control Rig animates controls, as its Select Bones To Animate dialog does: inactive controls stop driving their
	* bones and are masked out of the rig's sections in the focused level sequence.
	* Raises a script error if the sequence is not the one focused in Sequencer, the Control Rig is not an FK Control Rig, or a control does not exist.
	* @param LevelSequence The level sequence focused in Sequencer
	* @param ControlRig The FK Control Rig
	* @param ControlNames The controls
	* @param bActive Whether they are animated
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetFKControlRigControlsActive(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames, bool bActive);

	/**
	 * Recreate a control rig track with new settings
	 *
	 * @param InTrack Track to recreate Control Rig
	 * @param InSettingsToOverride Map of public variable name and value strings that should be applied to the rig.
	 * @return True if the rig was recreated
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool RecreateControlRigWithNewSettings(UMovieSceneControlRigParameterTrack* InTrack, const TMap<FName, FString>& InSettingsToOverride);
	
	/**
	* Delete anim layer at specified index in the level sequence open in Sequencer. Deleting the last layer above the Base layer
	* also removes the Base layer and the sequence's anim layer data.
	* @param Index The index where the anim layer exists; the Base layer (index 0) cannot be deleted
	* @return True if the layer was deleted
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Animation Layers", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool DeleteAnimLayer(int32 Index);

	/**
	* Duplicate anim layer at specified index in the level sequence open in Sequencer
	* @param Index The index where the anim layer exists
	* @return The index of the new layer
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Animation Layers", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API int32 DuplicateAnimLayer(int32 Index);

	/**
	* Extract the controls/objects currently selected in the editor out of the anim layer at the specified index into a
	* new layer. For a normal layer the selected items (and their keys) are removed from the source layer. For the Base
	* Layer (index 0) the items are duplicated into a new Override layer and only their keys are removed from the Base Layer.
	* @param Index The index of the anim layer to extract from
	* @return The index of the new layer
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Animation Layers", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API int32 ExtractAnimLayer(int32 Index);

	/**
	* Add an anim layer containing the controls and objects selected in Sequencer, adding the Base layer first if the sequence has no layers.
	* With nothing selected it adds an empty layer named "Empty Layer <N>".
	* @return The index of the created anim layer
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Animation Layers", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API int32 AddAnimLayerFromSelection();

	/**
	* Create anim layers from the rows of the tracks selected in Sequencer, same-named rows share a layer
	* @param bAddToExistingLayers If a layer with the same name exists, add to it if true, otherwise create a new layer with a number added to the name
	* @return True if anim layers were created
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Animation Layers", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool CreateAnimLayersFromSelectedTracks(bool bAddToExistingLayers = false);

	/**
	* Move Anim Layer to new index, this will also change evaluation order
	* @param OldIndex The old index where the anim layer exists, can not be zero, can not move the base layer
	* @param NewIndex The new where the anim layer exists, can not be zero, can not move into the base layer.
	* @return True if the layer was moved
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Animation Layers", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool ReorderAnimLayers(int32 OldIndex, int32 NewIndex);


	UE_DEPRECATED(5.6, "Use MergeAnimLayersWithSettings that takes FMergeAnimLayerSettings")
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | AnimationLayers", meta = (DeprecatedFunction, DeprecationMessage = "Use MergeAnimLayersWithSettings that takes FMergeAnimLayerSettings"))
	static UE_API bool MergeAnimLayers(const TArray<int32>& Indices);

	/**
	* Merge specified anim layers into one layer. Will merge onto the anim layer with the lowest index
	* @param Indices The indices to merge
	* @param MergeAnimLayerSettings Settings with per frame or key options and key reduction
	* @return True if the layers were merged
	*/

	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Animation Layers", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API bool MergeAnimLayersWithSettings(const TArray<int32>& Indices, const FMergeAnimLayerSettings& MergeAnimLayerSettings);

	/**
	* Get the anim layers of the level sequence open in Sequencer. With the default bAddIfDoesNotExist this adds anim layer data (a Base layer)
	* to the sequence when it has none, so pass false for a read-only query.
	* @param bAddIfDoesNotExist If it doesn't exist create it
	* @return The anim layers; empty when the sequence has none and bAddIfDoesNotExist is false
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Animation Layers", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API TArray<UAnimLayer*> GetAnimLayers(bool bAddIfDoesNotExist = true);
	
	/**
	* Get the index of an anim layer in the level sequence open in Sequencer
	* @param AnimLayer The anim layer to get the index for; it must belong to that sequence
	* @return The anim layer's index
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Animation Layers", meta = (AICallable, AIAccessMode = "Read"))
	static UE_API int32 GetAnimLayerIndex(UAnimLayer* AnimLayer);

	/**
	* Key an anim layer's current values at the current Sequencer time, on the layer's selected controls and objects or, if none
	* are selected, on all of them.
	* @param Index The index of the anim layer in the level sequence open in Sequencer
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetAnimLayerKey(int32 Index);

	/**
	* Set a passthrough key on an anim layer at the current Sequencer time, on the layer's selected controls and objects or, if
	* none are selected, on all of them. A passthrough key makes the layer contribute nothing at that time: additive layers key
	* zero and override layers key the value of the layers below. On the Base layer this keys the inverted input pose instead.
	* @param Index The index of the anim layer in the level sequence open in Sequencer
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetAnimLayerPassthroughKey(int32 Index);

	/**
	* Adjustment blend an anim layer into the Base layer, as the Animation Layers panel's Adjustment Blend does.
	* @param Index The index of the anim layer to blend; the Base layer (index 0) cannot be blended into itself
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void AdjustmentBlendAnimLayer(int32 Index);

	/**
	* Get an anim layer's name, mute, lock, weight, type and keyed state, as the Animation Layers panel shows them.
	* Raises a script error if no level sequence is open in Sequencer, it has no anim layers, or Index is out of range.
	* @param Index The index of the anim layer; 0 is the Base layer
	* @return The layer's properties
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FControlRigAnimLayerProperties GetAnimLayerProperties(int32 Index);

	/**
	* Set an anim layer's name, mute, lock, weight, type and keyed state; only the properties that differ from the layer's are applied, in one undo step.
	* Raises a script error, changing nothing, if no level sequence is open in Sequencer, Index is out of range, the name is empty,
	* the type is not Base for the Base layer or is Base for another layer, or bKeyed is false on the keyed layer.
	* @param Index The index of the anim layer; 0 is the Base layer
	* @param Properties The properties to set, typically from GetAnimLayerProperties with fields changed
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetAnimLayerProperties(int32 Index, const FControlRigAnimLayerProperties& Properties);

	/**
	* Add the controls and objects selected in Sequencer to an anim layer, as the panel's Add Selected does.
	* Raises a script error if Index is out of range or nothing is selected.
	* @param Index The index of the anim layer
	* @return True if anything was added, false if everything selected was already in the layer
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool AddSelectedToAnimLayer(int32 Index);

	/**
	* Remove the controls and objects selected in Sequencer from an anim layer, as the panel's Remove Selected does. A layer left empty is deleted.
	* Raises a script error if Index is out of range or is the Base layer, or nothing is selected.
	* @param Index The index of the anim layer; not the Base layer
	* @return True if anything was removed
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool RemoveSelectedFromAnimLayer(int32 Index);

	/**
	* Select the controls and objects in an anim layer, as the panel's Select Objects does.
	* Raises a script error if Index is out of range or the layer has no controls or objects.
	* @param Index The index of the anim layer
	* @param bClearSelection Whether to clear the current selection first
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SelectAnimLayerObjects(int32 Index, bool bClearSelection = true);

	/**
	* Select an anim layer's weight channels in Sequencer, as the panel's weight button does.
	* Raises a script error if Index is out of range.
	* @param Index The index of the anim layer
	* @param bClearSelection Whether to clear Sequencer's selection first
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SelectAnimLayerWeightChannel(int32 Index, bool bClearSelection = true);

	/**
	* Get the selection sets of the level sequence open in Sequencer. With the default bAddIfDoesNotExist this adds selection set data
	* to the sequence when it has none, so pass false for a read-only query.
	* @param bAddIfDoesNotExist If it doesn't exist create it
	* @return The selection sets object for the sequence, or null when it has none and bAddIfDoesNotExist is false
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Sequencer Tools | Control Rig | Selection Sets", meta = (AICallable, AIAccessMode = "Write"))
	static UE_API UAIESelectionSets* GetSelectionSets(bool bAddIfDoesNotExist = true);

	/**
	* Get the selection sets of the level sequence focused in Sequencer, sorted by row.
	* Raises a script error if no level sequence is open in Sequencer.
	* @return The sets; empty when the sequence has none
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FControlRigSelectionSetInfo> GetSelectionSetInfos();

	/**
	* Create a selection set from the controls and actors selected in Sequencer, as the Selection Sets panel's Add Set does.
	* Raises a script error if no level sequence is open in Sequencer or nothing is selected.
	* @return The new set's id
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API FGuid CreateSelectionSetFromSelection();

	/**
	* Create a selection set with the mirrored control names of an existing set, as the panel's Create Mirror does.
	* Raises a script error if no level sequence is open in Sequencer or the set does not exist.
	* @param Id The set to mirror
	* @return The new set's id
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API FGuid CreateMirroredSelectionSet(FGuid Id);

	/**
	* Add the controls and actors selected in Sequencer to a selection set.
	* Raises a script error if no level sequence is open in Sequencer, the set does not exist, or nothing is selected.
	* @param Id The set to add to
	* @return True if anything was added
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool AddSelectionToSelectionSet(FGuid Id);

	/**
	* Remove the controls and actors selected in Sequencer from a selection set.
	* Raises a script error if no level sequence is open in Sequencer, the set does not exist, or nothing is selected.
	* @param Id The set to remove from
	* @return True if anything was removed
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool RemoveSelectionFromSelectionSet(FGuid Id);

	/**
	* Set a selection set's name, color and row. Only the fields that differ are applied, in one undo step.
	* Raises a script error, changing nothing, if no level sequence is open in Sequencer, the set does not exist, the name is empty, or the row is negative.
	* @param Id The set to change
	* @param Properties The new properties
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetSelectionSetProperties(FGuid Id, const FControlRigSelectionSetProperties& Properties);

	/**
	* Delete a selection set, showing its controls first.
	* Raises a script error if no level sequence is open in Sequencer or the set does not exist.
	* @param Id The set to delete
	* @return True if the set was deleted
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool DeleteSelectionSet(FGuid Id);

	/**
	* Delete every selection set of the focused level sequence, showing their controls first.
	* Raises a script error if no level sequence is open in Sequencer.
	* @return True if any sets were deleted
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool DeleteAllSelectionSets();

	/**
	* Select or deselect a selection set's controls and actors on the actors sets act on, as clicking the set does.
	* Raises a script error if no level sequence is open in Sequencer or the set does not exist.
	* @param Id The set to select
	* @param bMirror Use the mirrored control names, as Select Mirror does
	* @param bAdd Add to the current selection instead of replacing it
	* @param bToggle Toggle each item's selection instead of setting it
	* @param bSelect Select (true) or deselect (false)
	* @return True if any active actor matched the set
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool SelectSelectionSet(FGuid Id, bool bMirror = false, bool bAdd = false, bool bToggle = false, bool bSelect = true);

	/**
	* Show, hide or isolate a selection set's controls on the actors selected in the viewport, as the set's Hide, Show, Isolate and
	* Show All menu entries do. Not undoable.
	* Raises a script error if no level sequence is open in Sequencer, the set does not exist, or Animation Mode is not active.
	* @param Id The set
	* @param Visibility What to show or hide
	* @param bMirror For Show and Hide, use the mirrored control names
	* @return True if any selected actor matched the set
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool SetSelectionSetVisibility(FGuid Id, EControlRigSelectionSetVisibility Visibility, bool bMirror = false);

	/**
	* Key a selection set's controls and actors on the actors sets act on, at the current Sequencer time.
	* Raises a script error if no level sequence is open in Sequencer, the set does not exist, or Animation Mode is not active.
	* @param Id The set to key
	* @return True if anything was keyed
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool KeySelectionSet(FGuid Id);

	/**
	* Write every selection set of the focused level sequence to a JSON string, as Export Sets does.
	* Raises a script error if no level sequence is open in Sequencer.
	* @return The JSON, with a top-level "sets" array; empty sets when the sequence has none
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FString ExportSelectionSetsToJson();

	/**
	* Add the selection sets in a JSON string written by ExportSelectionSetsToJson, as Import Sets does.
	* Raises a script error if no level sequence is open in Sequencer or the string is not selection sets JSON.
	* @param Json The JSON to import
	* @return The ids of the sets added
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API TArray<FGuid> ImportSelectionSetsFromJson(const FString& Json);

	/**
	* Get the actors selection sets act on in the focused level sequence.
	* Raises a script error if no level sequence is open in Sequencer.
	* @return The bound actors, the active ones, and whether viewport selection decides which are active
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FControlRigSelectionSetActors GetSelectionSetActors();

	/**
	* Mark an actor active or inactive for selection sets, as its checkbox in the panel does. Ignored while sets use the viewport selection.
	* Raises a script error if no level sequence is open in Sequencer or the actor is null.
	* @param Actor The actor
	* @param bActive Whether sets act on it
	* @return True if the actor is bound in the focused level sequence
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool SetSelectionSetActorActive(AActor* Actor, bool bActive);

	/**
	* Set whether selection sets act on the actors selected in the viewport, or on the actors marked active.
	* Raises a script error if no level sequence is open in Sequencer.
	* @param bUseViewportSelection True to act on the viewport selection
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetSelectionSetsUseViewportSelection(bool bUseViewportSelection);

	/**
	* Show every control on an actor's Control Rigs, as the actor's Show All in the Selection Sets panel does. Not undoable.
	* Raises a script error if no level sequence is open in Sequencer, the actor is null, or it is not bound in the focused level sequence.
	* @param Actor The actor
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void ShowAllSelectionSetActorControls(AActor* Actor);

	/**
	* Save the pose of the selected controls to Animation Mode's pose clipboard, as Save Current Pose does, and the world-space pose of every
	* control on their rigs to the world pose clipboard. With bWholePose, save every control of the rig with a selected control, or else of the
	* selected bound actor's rig, to both clipboards, as Save Pose does. With keys selected (Curve Editor first, else Sequencer), save one pose
	* per selected key frame.
	* Raises a script error if Animation Mode is not active, or without bWholePose if no control is selected.
	* @param bWholePose Save every control of the selected controls' rig, or the selected actor's rig, instead of only the selected controls
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SaveControlRigPoseToClipboard(bool bWholePose = false);

	/**
	* Whether Animation Mode's pose clipboard holds a saved pose.
	* Raises a script error if Animation Mode is not active.
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API bool HasControlRigPoseInClipboard();

	/**
	* Paste the pose in Animation Mode's pose clipboard onto the selected controls, as Paste Pose and Paste Mirror Pose do. A pose saved
	* from selected keys is keyed starting at the current time, keeping its key spacing.
	* Raises a script error if Animation Mode is not active or the clipboard is empty.
	* @param bMirror Paste each control's mirrored counterpart
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void PasteControlRigPoseFromClipboard(bool bMirror = false);

	/**
	* Select the controls in Animation Mode's pose clipboard, as Select Pose and Select Mirror Pose do.
	* Raises a script error if Animation Mode is not active or the clipboard is empty.
	* @param bMirror Select each control's mirrored counterpart
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SelectControlRigPoseClipboardControls(bool bMirror = false);

	/**
	* Whether Animation Mode's world pose clipboard holds a saved pose. SaveControlRigPoseToClipboard fills it.
	* Raises a script error if Animation Mode is not active.
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API bool HasControlRigWorldPoseInClipboard();

	/**
	* Paste the world-space pose in Animation Mode's world pose clipboard, as Paste Selected World Pose does: onto the selected controls, or
	* with no control selected, onto every saved control of the selected bound actor's rig. Each control goes back to its saved world
	* transform, making up for any move of the actor since the save. A pose saved from selected keys is keyed starting at the current time,
	* keeping its key spacing; otherwise the pose is keyed onto the selected keys (Curve Editor first, else Sequencer), or else set at the
	* current time, keyed when auto-key is on.
	* With bRelative, as Paste Selected World Pose Relative: each pasted control keeps its saved world offset from the last selected control,
	* which is not pasted, so select at least one other control first.
	* Raises a script error if Animation Mode is not active, the clipboard is empty, nothing is selected, or with bRelative, no control is selected.
	* @param bRelative Paste relative to the last selected control instead of at the saved world transforms
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void PasteControlRigWorldPoseFromClipboard(bool bRelative = false);

	/**
	* Select every control on the Control Rigs in Animation Mode.
	* Raises a script error if Animation Mode is not active or has no Control Rigs, or if bAlreadySelected is true and no Control Rig
	* in it has a selected control.
	* @param bAlreadySelected If true, only select on the Control Rigs that already have a selected control, as the Select All Controls command does
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SelectAllControlRigControls(bool bAlreadySelected = false);

	/**
	* Create a pose asset from a Control Rig's controls, as the Pose Library's Create Pose does; a unique name is used if the asset exists.
	* Raises a script error if the Control Rig is null, the path is not a valid long package path, the folder is not visible or not
	* writable in this editor (as in UEFN), or bUseAllControls is false and no control is selected.
	* @param ControlRig The Control Rig to read
	* @param PackagePath The folder, for example /Game/Poses
	* @param AssetName The asset name
	* @param bUseAllControls Store every animatable control instead of only the selected ones
	* @return The new pose asset
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UControlRigPoseAsset* CreateControlRigPoseAsset(UControlRig* ControlRig, const FString& PackagePath, const FString& AssetName, bool bUseAllControls = false);

	/**
	* Replace a pose asset's pose with a Control Rig's current values, as the Pose Library's Update Pose does.
	* Raises a script error if the pose asset or Control Rig is null, or bUseAllControls is false and no control is selected.
	* @param PoseAsset The pose asset to update
	* @param ControlRig The Control Rig to read
	* @param bUseAllControls Store every animatable control instead of only the selected ones
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void UpdateControlRigPoseAsset(UControlRigPoseAsset* PoseAsset, UControlRig* ControlRig, bool bUseAllControls = false);

	/**
	* Paste a pose asset onto a Control Rig's selected controls, as the Pose Library's Paste Pose and Paste Mirror Pose do.
	* Raises a script error if the pose asset or Control Rig is null, or no control is selected.
	* @param PoseAsset The pose to paste
	* @param ControlRig The Control Rig to paste onto
	* @param bKey Key the pasted controls at the current Sequencer time
	* @param bMirror Paste each control's mirrored counterpart
	* @param bAdditive Add the pose on top of the current values
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void PasteControlRigPoseAsset(UControlRigPoseAsset* PoseAsset, UControlRig* ControlRig, bool bKey = false, bool bMirror = false, bool bAdditive = false);

	/**
	* Blend a Control Rig's selected controls from their current values toward a pose asset, as dragging the Pose Library's blend slider does.
	* Raises a script error if the pose asset or Control Rig is null, or no control is selected.
	* @param PoseAsset The pose to blend toward
	* @param ControlRig The Control Rig to blend
	* @param BlendValue 0 keeps the current values, 1 pastes the pose
	* @param bKey Key the blended controls at the current Sequencer time
	* @param bMirror Blend toward each control's mirrored counterpart
	* @param bAdditive Blend the pose on top of the current values
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void BlendControlRigPoseAsset(UControlRigPoseAsset* PoseAsset, UControlRig* ControlRig, float BlendValue, bool bKey = false, bool bMirror = false, bool bAdditive = false);

	/**
	* Select the controls stored in a pose asset, as the Pose Library's Select Controls does.
	* Raises a script error if the pose asset or Control Rig is null, or none of the pose's controls exist on the rig.
	* @param PoseAsset The pose
	* @param ControlRig The Control Rig whose controls are selected
	* @param bMirror Select each control's mirrored counterpart
	* @param bClearSelection Clear the current selection first
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SelectControlRigPoseAssetControls(UControlRigPoseAsset* PoseAsset, UControlRig* ControlRig, bool bMirror = false, bool bClearSelection = true);

	/**
	* Get the names of the controls stored in a pose asset.
	* Raises a script error if the pose asset is null.
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FName> GetControlRigPoseAssetControls(UControlRigPoseAsset* PoseAsset);

	/**
	* Rename a control stored in a pose asset, for pasting onto a rig with other control names, as the Pose Library's Rename Controls does.
	* Raises a script error if the pose asset is null, CurrentName is not in the pose, or NewName is empty or already in it.
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void RenameControlRigPoseAssetControl(UControlRigPoseAsset* PoseAsset, FName CurrentName, FName NewName);

	/**
	* Whether a Control Rig's control shapes are visible in the viewport; with ModuleName, a module of a modular rig.
	* Raises a script error if the Control Rig is null, or ModuleName is set and the rig is not modular or has no such module.
	* @param ControlRig The Control Rig
	* @param ModuleName A module of a modular rig, or empty for the rig itself
	* @return True when its controls are visible
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API bool GetControlRigControlsVisible(UControlRig* ControlRig, const FString& ModuleName = TEXT(""));

	/**
	* Show or hide a Control Rig's control shapes in the viewport, as Toggle Controls Visibility does for the selected rigs and
	* Toggle Module Controls Visibility for modules; hiding all shapes at once is SetAnimationModeSettings' bHideControlShapes.
	* Raises a script error for the cases GetControlRigControlsVisible raises for.
	* @param ControlRig The Control Rig
	* @param bVisible Whether its controls are visible
	* @param ModuleName A module of a modular rig, or empty for the rig itself
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetControlRigControlsVisible(UControlRig* ControlRig, bool bVisible, const FString& ModuleName = TEXT(""));

	/**
	* Open or close one of Animation Mode's tools, as its toolbar button or command does.
	* Raises a script error if Animation Mode is not active.
	* @param Tool The tool
	* @param bOpen Open (true) or close (false) it
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetAnimationModeToolOpen(EControlRigAnimationModeTool Tool, bool bOpen);

	/**
	* Whether one of Animation Mode's tools is open.
	* Raises a script error if Animation Mode is not active.
	* @param Tool The tool
	* @return True when it is open
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API bool IsAnimationModeToolOpen(EControlRigAnimationModeTool Tool);

	/**
	* Get the control setting overrides on a Control Rig instance, from every override asset linked to it.
	* Raises a script error if the Control Rig is null.
	* @param ControlRig The Control Rig
	* @return The overrides; when several assets override the same setting, the last one applies
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FControlRigOverrideInfo> GetControlRigOverrides(UControlRig* ControlRig);

	/**
	* Override a control setting on a Control Rig instance, as Anim Details' override view does: with an empty Value the setting's
	* current value is captured (Add Override), otherwise the setting takes Value (Edit Override Value). The override goes in the rig's
	* last linked override asset, creating one in the developer folder when it has none, and the rig is reconstructed so it applies.
	* PropertyPath is a control setting path such as TopologyControlSettings->DisplayName, TopologyControlSettings->bShapeVisible,
	* ShapeName, ShapeColor or ShapeTransform; Anim Details' names DisplayName, Shape->bVisible, Shape->Name, Shape->Color and
	* Shape->Transform are accepted too.
	* Raises a script error if overrides are disabled (ControlRig.Overrides), the Control Rig is null, the control does not exist,
	* the path is not a setting of the control, Value cannot be read as that setting, the override asset to edit is read-only, or an
	* override asset must be created and the rig has no asset or the developer folder is not visible or not writable in this editor
	* (as in UEFN).
	* @param ControlRig The Control Rig
	* @param ControlName The control
	* @param PropertyPath The control setting
	* @param Value The value as text, or empty to capture the current value
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetControlRigOverride(UControlRig* ControlRig, FName ControlName, const FString& PropertyPath, const FString& Value = TEXT(""));

	/**
	* Remove a control setting override from the Control Rig's override assets, as Anim Details' Clear Override does, and reconstruct
	* the rig so the setting returns to the rig's value.
	* Raises a script error, removing nothing, if the Control Rig is null or an override asset holding the override is read-only
	* in this editor (as in UEFN).
	* @param ControlRig The Control Rig
	* @param ControlName The control
	* @param PropertyPath The control setting, in the forms SetControlRigOverride takes
	* @return True if an override was removed
	*/
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool RemoveControlRigOverride(UControlRig* ControlRig, FName ControlName, const FString& PropertyPath);

	/*
	* Async variants. Each validates its inputs immediately, then runs the matching synchronous function after the next
	* editor world tick, so edits made just before the call are evaluated first. Canceling before then skips the work.
	* Edits are captured in the call's undo step. Edit variants complete after one more world tick so the result reflects
	* the evaluated edit; read variants complete with their value. The result fails with the error the synchronous function
	* would raise, or when an input is destroyed before the work runs. Canceling or timing out after an edit has run still fails
	* the result, but the edit stays applied.
	*/

	/** BakeToControlRigFromReference as an async operation. See BakeToControlRigFromReference for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* BakeToControlRigFromReferenceAsync(UWorld* World, ULevelSequence* LevelSequence, const FControlRigAssetStrongReference& InRef,
		UAnimSeqExportOption* ExportOptions, bool bReduceKeys, float Tolerance, const FMovieSceneBindingProxy& Binding, bool bResetControls = true);

	/** LoadAnimSequenceIntoControlRigSectionWithRange as an async operation. See LoadAnimSequenceIntoControlRigSectionWithRange for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* LoadAnimSequenceIntoControlRigSectionWithRangeAsync(UMovieSceneSection* MovieSceneSection, UAnimSequence* AnimSequence,
		USkeletalMeshComponent* SkelMeshComp, FFrameNumber InStartFrame, bool bUseCustomAnimRange, FFrameNumber AnimStartRange, FFrameNumber AnimEndRange,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, bool bKeyReduce = false, float Tolerance = 0.001f,
		EMovieSceneKeyInterpolation Interpolation = EMovieSceneKeyInterpolation::SmartAuto, bool bResetControls = true, bool bOntoSelectedControls = false);

	/** BakeControlRigSpace as an async operation. See BakeControlRigSpace for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* BakeControlRigSpaceAsync(ULevelSequence* InSequence, UControlRig* InControlRig, const TArray<FName>& InControlNames,
		FRigSpacePickerBakeSettings InSettings, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** BakeConstraintsWithSettings as an async operation. See BakeConstraintsWithSettings for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* BakeConstraintsWithSettingsAsync(UWorld* World, const TArray<UTickableConstraint*>& Constraints, const FBakingAnimationKeySettings& Settings);

	/** BakeInvertedPose as an async operation. See BakeInvertedPose for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* BakeInvertedPoseAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig);

	/** CollapseControlRigAnimLayersWithSettings as an async operation. See CollapseControlRigAnimLayersWithSettings for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* CollapseControlRigAnimLayersWithSettingsAsync(ULevelSequence* InSequence, UMovieSceneControlRigParameterTrack* InTrack,
		const FBakingAnimationKeySettings& InSettings);

	/** MergeAnimLayersWithSettings as an async operation. See MergeAnimLayersWithSettings for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* MergeAnimLayersWithSettingsAsync(const TArray<int32>& Indices, const FMergeAnimLayerSettings& MergeAnimLayerSettings);

	/** SnapControlRig as an async operation. See SnapControlRig for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* SnapControlRigAsync(ULevelSequence* LevelSequence, FFrameNumber StartFrame, FFrameNumber EndFrame,
		const FControlRigSnapperSelection& ChildrenToSnap, const FControlRigSnapperSelection& ParentToSnap, const UControlRigSnapSettings* SnapSettings,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** ExportAnimSequenceFromSequencer as an async operation. See ExportAnimSequenceFromSequencer for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* ExportAnimSequenceFromSequencerAsync(UAnimSequence* AnimSequence, UAnimSeqExportOption* ExportOption,
		const FMovieSceneBindingProxy& Binding, bool bCreateLink);

	/** ImportFBXToControlRigTrack as an async operation. See ImportFBXToControlRigTrack for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* ImportFBXToControlRigTrackAsync(UWorld* World, ULevelSequence* InSequence, UMovieSceneControlRigParameterTrack* InTrack,
		UMovieSceneControlRigParameterSection* InSection, const TArray<FString>& SelectedControlRigNames,
		UMovieSceneUserImportFBXControlRigSettings* ImportFBXControlRigSettings, const FString& ImportFilename);

	/** ExportFBXFromControlRigSection as an async operation. See ExportFBXFromControlRigSection for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* ExportFBXFromControlRigSectionAsync(ULevelSequence* Sequence, const UMovieSceneControlRigParameterSection* Section,
		const UMovieSceneUserExportFBXControlRigSettings* ExportFBXControlRigSettings);

	/** RebakeLinkedAnimSequences as an async operation; the result holds the number of Anim Sequences re-baked. See RebakeLinkedAnimSequences for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultInt* RebakeLinkedAnimSequencesAsync(const FMovieSceneBindingProxy& Binding);

	/** SetActorWorldTransforms as an async operation. See SetActorWorldTransforms for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* SetActorWorldTransformsAsync(ULevelSequence* LevelSequence, AActor* Actor, const TArray<FFrameNumber>& Frames,
		const TArray<FTransform>& WorldTransforms, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** TransformControlsAboutPivot as an async operation. See TransformControlsAboutPivot for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API UAsyncFunctionResultVoid* TransformControlsAboutPivotAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames,
		const TArray<FFrameNumber>& Frames, const FTransform& Delta, const FControlRigSnapperSelection& PivotObject, const FTransform& PivotTransform,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** GetActorWorldTransforms read after the next editor world tick. See GetActorWorldTransforms for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UControlRigSequencerTransformsAsyncResult* GetActorWorldTransformsAsync(ULevelSequence* LevelSequence, AActor* Actor, const TArray<FFrameNumber>& Frames,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** GetSkeletalMeshComponentWorldTransforms read after the next editor world tick. See GetSkeletalMeshComponentWorldTransforms for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UControlRigSequencerTransformsAsyncResult* GetSkeletalMeshComponentWorldTransformsAsync(ULevelSequence* LevelSequence, USkeletalMeshComponent* SkeletalMeshComponent,
		const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate, FName ReferenceName = NAME_None);

	/** GetControlRigWorldTransforms read after the next editor world tick. See GetControlRigWorldTransforms for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UControlRigSequencerTransformsAsyncResult* GetControlRigWorldTransformsAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName,
		const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** GetControlValues read after the next editor world tick. See GetControlValues for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UControlRigSequencerControlValuesAsyncResult* GetControlValuesAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig, const TArray<FName>& ControlNames,
		const TArray<FFrameNumber>& Frames, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** BatchGetControlTransforms read after the next editor world tick. See BatchGetControlTransforms for the parameters. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API UControlRigSequencerControlTransformsAsyncResult* BatchGetControlTransformsAsync(ULevelSequence* LevelSequence, UControlRig* ControlRig,
		const TArray<FName>& ControlNames, const TArray<FFrameNumber>& Frames, EControlRigTransformSpace Space, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);
};

#undef UE_API
