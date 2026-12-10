// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Math/Color.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Misc/FrameNumber.h"
#include "Misc/Guid.h"
#include "MovieSceneTimeUnit.h"
#include "TimePosing/TimePosingTypes.h"
#include "Tools/MotionTrailOptions.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "UObject/NameTypes.h"
#include "UObject/ObjectMacros.h"

#include "SequencerAnimToolsEditorLibrary.generated.h"

#define UE_API SEQUENCERANIMTOOLS_API

class AActor;
class UControlRig;
class ULevelSequence;
class USceneComponent;

/** Motion trail display settings: every field of the Motion Trail panel. All but KeyColor are saved to the editor preferences. */
USTRUCT(BlueprintType)
struct FSequencerMotionTrailSettings
{
	GENERATED_BODY()

	/** Show trails for the selected actors and controls, not only the pinned ones. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	bool bShowSelectedTrails = false;

	/** How trails are colored. TimePosing is available only while Time Posing is active. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	EMotionTrailTrailStyle TrailStyle = EMotionTrailTrailStyle::Default;

	/** Frames a trail covers: the playback range, the selection range, or FramesBefore/FramesAfter around the current time. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	EMotionTrailRange MotionTrailRange = EMotionTrailRange::PlaybackRange;

	/** Frames drawn before the current time when MotionTrailRange is SpecifiedRange; 0 or more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	int32 FramesBefore = 10;

	/** Frames drawn after the current time when MotionTrailRange is SpecifiedRange; 0 or more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	int32 FramesAfter = 10;

	/** Trail line thickness; 0 draws the thinnest line. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	double TrailThickness = 0.0;

	/** Draw a point at each key on the trail. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	bool bShowKeys = true;

	/** Size of the key points; 0 or more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	double KeySize = 3.0;

	/** Draw a tick mark at each frame on the trail. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	bool bShowMarks = false;

	/** Size of the frame marks; 0 or more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	double MarkSize = 5.0;

	/** Size of the current-frame mark; 0 or more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	double CurrentFrameMarkSize = 5.0;

	/** Line width of the current-frame mark; 0 or more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	double CurrentFrameMarkWidth = 1.0;

	/** Maximum number of pinned trails, 5 to 100. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	int32 MaxNumberPinned = 10;

	/** Trail color for the Default style. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor DefaultColor = FLinearColor(0.22f, 0.15f, 1.0f);

	/** Color before the current time for the Time style. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor TimePreColor = FLinearColor(0.22f, 0.35f, 0.8f);

	/** Color after the current time for the Time style. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor TimePostColor = FLinearColor(0.85f, 0.25f, 0.1f);

	/** First dash color for the Dashed style. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor DashPreColor = FLinearColor(0.2f, 0.9f, 0.3f);

	/** Second dash color for the Dashed style. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor DashPostColor = FLinearColor(0.7f, 0.2f, 0.7f);

	/** Color of the key points; lasts the session only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor KeyColor = FLinearColor(1.0f, 1.0f, 1.0f);

	/** Color of selected key points. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor SelectedKeyColor = FLinearColor(0.8f, 0.8f, 0.0f);

	/** Color of the frame marks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor MarkColor = FLinearColor(0.25f, 1.0f, 0.15f);

	/** Color of the current-frame mark. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor CurrentFrameMarkColor = FLinearColor(0.4f, 0.9f, 0.1f);
};

/** A pinned motion trail. */
USTRUCT(BlueprintType)
struct FSequencerPinnedMotionTrail
{
	GENERATED_BODY()

	/** Identifies the trail in the other motion trail functions until trails are rebuilt (hidden, or a Sequencer opens or closes). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FGuid TrailId;

	/** The actor label, "Label:Socket" for a socket, or the control name. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FString Name;

	/** The trail's color. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FLinearColor Color = FLinearColor::White;

	/** Whether the trail is drawn with an offset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	bool bHasOffset = false;

	/** Label of the actor the trail is drawn relative to; empty for world space. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Motion Trails")
	FString SpaceName;
};

/**
 * The Time Posing window, as frames. Keys inside [MiddleLeft, MiddleRight] get the full offset, keys between a far and its middle get
 * a share of it given by the falloff curve, and keys at or outside the fars are not changed.
 * Requires FarLeft < MiddleLeft <= MiddleRight < FarRight; a far anchor closer than one display frame to its middle moves out to one.
 */
USTRUCT(BlueprintType)
struct FSequencerTimePosingRange
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	FFrameNumber FarLeft;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	FFrameNumber MiddleLeft;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	FFrameNumber MiddleRight;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	FFrameNumber FarRight;
};

/** Time Posing preferences, shared by every Sequencer and saved to the editor preferences. */
USTRUCT(BlueprintType)
struct FSequencerTimePosingSettings
{
	GENERATED_BODY()

	/** Seconds of full weight around the current time; used when Time Posing is first turned on for a Sequencer. 0 or more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	double CenterWidth = 0.0;

	/** Seconds of falloff on each side; used when Time Posing is first turned on for a Sequencer. At least 0.01. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	double FalloffWidth = 0.5;

	/** Falloff curve between a far anchor and its middle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	ETimePosingFalloff Falloff = ETimePosingFalloff::EaseInEaseOut;

	/** How the window follows the current time and the selection range. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	ETimePosingLinkMode LinkMode = ETimePosingLinkMode::CurrentFrame;

	/** Key the far anchors before spreading, so keys outside the window hold their values. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	bool bSetKeyOnBoundaries = false;

	/** Color of the full-weight band. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	FLinearColor CenterColor = UE::AIE::TimePosing::DefaultCenterColor;

	/** Color of the falloff bands. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Time Posing")
	FLinearColor FalloffColor = UE::AIE::TimePosing::DefaultFalloffColor;
};

/**
 * Scripting for the Sequencer animation tools: motion trails, Time Posing and the Edit Pivot tool. Python: unreal.SequencerAnimToolsLibrary.
 * Every function raises a script error with the reason when it cannot do what was asked.
 * Functions that take a LevelSequence need it open and focused in the level editor's Sequencer.
 * Motion trail pin, space and offset functions need trails visible (SetMotionTrailsVisible); trail ids change whenever trails are
 * rebuilt (hidden and shown again, or a Sequencer opens or closes), so read them again with GetPinnedMotionTrails.
 * Frame parameters are display-rate frames unless TimeUnit is TickResolution.
 */
UCLASS(MinimalAPI, meta = (Transient, ScriptName = "SequencerAnimToolsLibrary"))
class USequencerAnimToolsEditorLibrary : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()

public:
	/**
	 * Show or hide actor and Control Rig motion trails, as the Animation Mode "Motion Paths" button does.
	 * Showing trails with nothing pinned pins the current selection. Raises when no level sequence is open in Sequencer.
	 * @param bVisible Whether trails are shown
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetMotionTrailsVisible(bool bVisible);

	/** @return Whether both actor and Control Rig motion trails are shown */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API bool AreMotionTrailsVisible();

	/** @return The motion trail display settings */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FSequencerMotionTrailSettings GetMotionTrailSettings();

	/**
	 * Set the motion trail display settings and save them to the editor preferences (KeyColor lasts the session only). The struct holds every field, so read it with
	 * GetMotionTrailSettings, change what you need and pass it back. Raises for a negative frame count or size, MaxNumberPinned
	 * outside 5 to 100, or the TimePosing style while Time Posing is off; nothing is changed then.
	 * @param InSettings The settings
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetMotionTrailSettings(const FSequencerMotionTrailSettings& InSettings);

	/**
	 * Pin an actor's motion trail without changing the actor or control selection; when the actor's trail is not drawn yet, selected
	 * trail keys are deselected. The actor needs a Transform track in the sequence. Raises when trails are hidden, the actor is not
	 * bound with a Transform track, or the trail could not be pinned, as when MaxNumberPinned trails are already pinned.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param Actor The actor
	 * @return The trail id
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API FGuid PinActorMotionTrail(ULevelSequence* LevelSequence, AActor* Actor);

	/**
	 * Pin a Control Rig control's motion trail without selecting the control. Only Transform, TransformNoScale and EulerTransform
	 * controls have trails. Raises when trails are hidden, the rig has no track in the sequence, the control is missing or has no
	 * trail, or the trail could not be pinned, as when MaxNumberPinned trails are already pinned.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param ControlRig The Control Rig
	 * @param ControlName The control
	 * @return The trail id
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API FGuid PinControlRigMotionTrail(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName);

	/**
	 * Pin the motion trail of a socket or bone, as Motion Paths > Pin Socket does. The component or its actor needs a Control Rig,
	 * skeletal animation or Transform track in the sequence. Socket trails have no keys. Pinning the same socket again replaces its trail.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param Component The component that owns the socket or bone
	 * @param SocketName A socket or bone on the component
	 * @return The trail id
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API FGuid PinSocketMotionTrail(ULevelSequence* LevelSequence, USceneComponent* Component, FName SocketName);

	/** Pin every trail currently shown for the selection, as Shift-clicking Motion Paths does. Raises when trails are hidden. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void PinSelectedMotionTrails();

	/** @return The pinned actor, control and socket trails */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FSequencerPinnedMotionTrail> GetPinnedMotionTrails();

	/**
	 * Unpin a motion trail; it stays drawn while its actor or control is selected. Raises when the trail is not pinned.
	 * @param TrailId The trail id, from a pin function or GetPinnedMotionTrails
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void UnpinMotionTrail(FGuid TrailId);

	/** Unpin the pinned trails of the selected actors and controls, as Alt-clicking Motion Paths does. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void UnpinSelectedMotionTrails();

	/** Unpin every actor, control and socket trail. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void UnpinAllMotionTrails();

	/**
	 * Draw a pinned trail relative to another actor, or to one of its components, sockets or bones, instead of world space.
	 * Raises when the trail is not pinned or SpaceActor is null.
	 * @param TrailId The pinned trail
	 * @param SpaceActor The actor to draw relative to
	 * @param ComponentOrSocketName A component, socket or bone of SpaceActor; None, or a name that does not resolve, uses its root component
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetMotionTrailSpace(FGuid TrailId, AActor* SpaceActor, FName ComponentOrSocketName);

	/**
	 * Draw a pinned trail in world space again. Raises when the trail is not pinned.
	 * @param TrailId The pinned trail
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void ClearMotionTrailSpace(FGuid TrailId);

	/**
	 * Draw a pinned trail moved by an offset, in the space of the object at each frame, without changing any keys.
	 * Raises when the trail is not pinned or trails are hidden.
	 * @param TrailId The pinned trail
	 * @param Offset The offset
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetMotionTrailOffset(FGuid TrailId, FVector Offset);

	/**
	 * Remove a pinned trail's offset. Raises when the trail is not pinned.
	 * @param TrailId The pinned trail
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void ClearMotionTrailOffset(FGuid TrailId);

	/**
	 * Turn Time Posing on or off for a sequence. Turning it on places the window by LinkMode: around the current time, around the
	 * selection range, or on the selected keys for Fixed. While it is on, keyed edits at the current time spread across the window.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param bActive Whether Time Posing is on
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetTimePosingActive(ULevelSequence* LevelSequence, bool bActive);

	/**
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @return Whether Time Posing is on for the sequence
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API bool IsTimePosingActive(ULevelSequence* LevelSequence);

	/**
	 * Get the Time Posing window. Raises when Time Posing is off for the sequence.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param TimeUnit Unit for the returned frames
	 * @return The four anchors
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FSequencerTimePosingRange GetTimePosingRange(ULevelSequence* LevelSequence, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Set the Time Posing window, one undoable step; anchors snap to display frames. With LinkMode CurrentFrame the window then moves
	 * with the current time. Raises when Time Posing is off, LinkMode is AroundRange (its far anchors follow the selection range),
	 * or the anchors are out of order.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param InRange The four anchors
	 * @param TimeUnit Unit for the frames
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetTimePosingRange(ULevelSequence* LevelSequence, const FSequencerTimePosingRange& InRange, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Fit the full-weight band of the Time Posing window to the selected keys, keeping the falloff widths, one undoable step. Uses
	 * the Curve Editor's key selection while its panel is open, else Sequencer's. Raises when Time Posing is off, LinkMode is
	 * AroundRange, or no keys are selected.
	 * @param LevelSequence The level sequence focused in Sequencer
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void FrameTimePosingRangeOnSelectedKeys(ULevelSequence* LevelSequence);

	/**
	 * Get the share of a Time Posing offset applied at a frame: 1 in the full-weight band, the falloff curve between a far anchor and
	 * its middle, 0 at or outside the far anchors. Raises when Time Posing is off for the sequence.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param Frame The frame
	 * @param TimeUnit Unit for Frame
	 * @return The weight, 0 to 1
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API double GetTimePosingWeight(ULevelSequence* LevelSequence, FFrameNumber Frame, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Key an actor's world transform at a frame and spread the change across the Time Posing window by weight, as moving the actor
	 * with Time Posing on does. One undoable step. Raises when Time Posing is off, the frame is not strictly inside the far anchors,
	 * or SetActorWorldTransform raises.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param Actor The actor, bound in the sequence with a Transform track
	 * @param Frame The frame to key, inside the window
	 * @param WorldTransform The world transform to reach at Frame
	 * @param TimeUnit Unit for Frame
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void TimePoseActorWorldTransform(ULevelSequence* LevelSequence, AActor* Actor, FFrameNumber Frame, const FTransform& WorldTransform,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Key a Control Rig control's world transform at a frame and spread the change across the Time Posing window by weight, as moving
	 * the control with Time Posing on does; the keys go to the control's section to key, so Anim Layers apply. One undoable step.
	 * Raises when Time Posing is off, the frame is not strictly inside the far anchors, or SetControlRigWorldTransform raises.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param ControlRig The Control Rig
	 * @param ControlName The control
	 * @param Frame The frame to key, inside the window
	 * @param WorldTransform The world transform to reach at Frame
	 * @param TimeUnit Unit for Frame
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void TimePoseControlRigWorldTransform(ULevelSequence* LevelSequence, UControlRig* ControlRig, FName ControlName, FFrameNumber Frame,
		const FTransform& WorldTransform, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** @return The Time Posing preferences */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FSequencerTimePosingSettings GetTimePosingSettings();

	/**
	 * Set the Time Posing preferences and save them to the editor preferences. The struct holds every field, so read it with
	 * GetTimePosingSettings, change what you need and pass it back. Raises for a negative or non-finite CenterWidth, or a FalloffWidth
	 * below 0.01 or non-finite; nothing is changed then.
	 * @param InSettings The settings
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetTimePosingSettings(const FSequencerTimePosingSettings& InSettings);

	/**
	 * Key actors transformed about a pivot at each frame, as the Edit Pivot tool does in Pose mode: the new world transform is
	 * World * Pivot^-1 * Delta * Pivot. With bKeepOrientation the actors orbit the pivot and keep their rotation and scale, as Shift
	 * does in the tool. Keys the actors in one undoable step. An actor that cannot be keyed (not bound in the sequence, or its
	 * Transform track has no Absolute section) is skipped and the reason is logged as an error. Raises when the sequence is not
	 * focused or is read-only, Actors or Frames is empty, an actor is null, or no actor can be keyed; nothing is keyed then.
	 * @param LevelSequence The level sequence focused in Sequencer
	 * @param Actors The actors, bound in the sequence
	 * @param Frames The frames to key
	 * @param Delta The transform applied in the pivot's space
	 * @param PivotTransform The pivot in world space
	 * @param bKeepOrientation Move only the locations
	 * @param TimeUnit Unit for Frames
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void TransformActorsAboutPivot(ULevelSequence* LevelSequence, const TArray<AActor*>& Actors, const TArray<FFrameNumber>& Frames,
		const FTransform& Delta, const FTransform& PivotTransform, bool bKeepOrientation = false, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/**
	 * Turn the Edit Pivot tool on or off in the level editor, as the Animation Mode "Temporary Pivot" button does. It works on the
	 * selected actors and Control Rig controls, so select them first; it turns itself off when the selection changes. It shares the
	 * level editor's tool slot with motion trails: turning it on stops motion trails, and SetMotionTrailsVisible(true) turns it off.
	 * Raises when no level sequence is open in Sequencer, or the tool does not start.
	 * @param bActive Whether the tool is on
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetEditPivotToolActive(bool bActive);

	/** @return Whether the Edit Pivot tool is on in the level editor */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API bool IsEditPivotToolActive();
};

#undef UE_API
