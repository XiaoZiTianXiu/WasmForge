// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "KeyParams.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameTime.h"
#include "MovieSceneTimeUnit.h"
#include "MovieSceneTracksComponentTypes.h"
#include "ExtensionLibraries/MovieSceneNumericChannelTypes.h"
#include "ExtensionLibraries/MovieSceneSectionScriptingTypes.h"
#include "Templates/SubclassOf.h"
#include "ToolsetCore/ToolsetProvider.h"

#include "Channels/MovieSceneChannelProxy.h"
#include "Channels/MovieSceneChannelHandle.h"
#include "Evaluation/Blending/MovieSceneBlendType.h"
#include "Evaluation/MovieSceneCompletionMode.h"
#include "MovieSceneSectionExtensions.generated.h"

class UMovieSceneChannelOverrideContainer;
class UMovieSceneScriptingChannel;
class UMovieSceneSequence;
class UMovieSceneSubSection;
struct FSequencerScriptingRange;
struct FMovieSceneChannel;
class UMovieSceneSection;
class UMovieSceneSkeletalAnimationSection;
class UMovieSceneCameraCutSection;
class UMovieScene3DTransformSection;
struct FMovieSceneBindingProxy;

#define UE_API SEQUENCERSCRIPTING_API

/**
 * Reads and edits section channels, keys, ranges and evaluation settings. Range frames use the owning movie scene's
 * display rate; pre-roll and post-roll use its tick resolution. Bound changes use its playback range;
 * transactions are caller-owned.
 */
UCLASS()
class UMovieSceneSectionExtensions : public UBlueprintFunctionLibrary, public IToolsetProvider
{
	GENERATED_BODY()
public:
	/**
	 * Get the section's float channels followed by its double channels.
	 * Raises and returns an empty array when any channel name is ambiguous or has no live entry.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TArray<FMovieSceneNumericChannelDescriptor> GetNumericChannels(UMovieSceneSection* Section);

	/**
	 * Add a float key and return its identity.
	 * InTime is in display-rate frames unless TimeUnit is TickResolution. SubFrame is clamped to [0, 1) and ignored for tick-resolution frames.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API FMovieSceneNumericKeyDescriptor AddFloatKey(FMovieSceneNumericChannelDescriptor Channel, FFrameNumber InTime, float NewValue,
		float SubFrame = 0.f, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate,
		EMovieSceneKeyInterpolation InInterpolation = EMovieSceneKeyInterpolation::SmartAuto);

	/**
	 * Add a double key and return its identity.
	 * InTime is in display-rate frames unless TimeUnit is TickResolution. SubFrame is clamped to [0, 1) and ignored for tick-resolution frames.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API FMovieSceneNumericKeyDescriptor AddDoubleKey(FMovieSceneNumericChannelDescriptor Channel, FFrameNumber InTime, double NewValue,
		float SubFrame = 0.f, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate,
		EMovieSceneKeyInterpolation InInterpolation = EMovieSceneKeyInterpolation::SmartAuto);

	/** Return all keys, including keys outside the section range. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TArray<FMovieSceneNumericKeyDescriptor> GetKeys(FMovieSceneNumericChannelDescriptor Channel);

	/** Remove a key only if its complete channel identity and live key handle match. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void RemoveKey(FMovieSceneNumericChannelDescriptor Channel, FMovieSceneNumericKeyDescriptor Key);

	/** Return a live key's time in display-rate frames by default, or in tick-resolution frames. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API FFrameTime GetKeyTime(FMovieSceneNumericChannelDescriptor Channel, FMovieSceneNumericKeyDescriptor Key,
		EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Move a live key to NewFrameNumber. SubFrame is clamped to [0, 1) and ignored for tick-resolution frames. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetKeyTime(FMovieSceneNumericChannelDescriptor Channel, FMovieSceneNumericKeyDescriptor Key,
		FFrameNumber NewFrameNumber, float SubFrame = 0.f, EMovieSceneTimeUnit TimeUnit = EMovieSceneTimeUnit::DisplayRate);

	/** Read a live float key's value. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API float GetFloatKeyValue(FMovieSceneNumericChannelDescriptor Channel, FMovieSceneNumericKeyDescriptor Key);

	/** Set a live float key's value. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetFloatKeyValue(FMovieSceneNumericChannelDescriptor Channel, FMovieSceneNumericKeyDescriptor Key, float NewValue);

	/** Read a live double key at double precision. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API double GetDoubleKeyValue(FMovieSceneNumericChannelDescriptor Channel, FMovieSceneNumericKeyDescriptor Key);

	/** Set a live double key's value at double precision. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetDoubleKeyValue(FMovieSceneNumericChannelDescriptor Channel, FMovieSceneNumericKeyDescriptor Key, double NewValue);

	/** Whether this channel has a default value. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API bool HasDefault(FMovieSceneNumericChannelDescriptor Channel);

	/** Get the float default; use HasDefault to distinguish an absent default. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API float GetFloatDefault(FMovieSceneNumericChannelDescriptor Channel);

	/** Get the double default; use HasDefault to distinguish an absent default. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API double GetDoubleDefault(FMovieSceneNumericChannelDescriptor Channel);

	/** Set the float channel default value. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetFloatDefault(FMovieSceneNumericChannelDescriptor Channel, float InDefaultValue);

	/** Set the double channel default value. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetDoubleDefault(FMovieSceneNumericChannelDescriptor Channel, double InDefaultValue);

	/** Clear the channel's default value. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void RemoveDefault(FMovieSceneNumericChannelDescriptor Channel);

	/** Whether the channel's curve is drawn in the Sequencer track area, the Show Curve entry under Display in the section menu */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API bool GetShowCurve(const FMovieSceneNumericChannelDescriptor Channel);

	/** Set whether the channel's curve is drawn in the Sequencer track area. The Curve Editor's own curve visibility is separate. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetShowCurve(const FMovieSceneNumericChannelDescriptor Channel, const bool bInShowCurve);

	/** Add a bool key to the unique matching bool channel, including an unnamed one. Replaces a key already at Frame. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void AddBoolKey(UMovieSceneSection* Section, FName ChannelName, int32 Frame, bool Value);

	/** Add an integer key to the unique matching integer channel, including an unnamed one. Replaces a key already at Frame. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void AddIntegerKey(UMovieSceneSection* Section, FName ChannelName, int32 Frame, int32 Value);

	/** Add a string key to the unique matching string channel, including an unnamed one. Replaces a key already at Frame. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void AddStringKey(UMovieSceneSection* Section, FName ChannelName, int32 Frame, const FString& Value);

	/** Assign a camera binding. Supply RootSequence for a binding in another sequence; instances must be unique in that hierarchy. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API void SetCameraCutBinding(UMovieSceneCameraCutSection* Section, const FMovieSceneBindingProxy& CameraBinding, UMovieSceneSequence* RootSequence = nullptr);

	/** Get all scripting channel names, including NAME_None for unnamed channels. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<FString> GetChannelNames(UMovieSceneSection* Section);

	/** Snapshot keys as JSON with display frame, subframe, value, index and numeric interpolation. Binding IDs use exported text; events report their type, without Director Blueprint references; object references to assets the editor hides are reported as "<inaccessible asset>". */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FString GetChannelKeys(UMovieSceneSection* Section, FName ChannelName);

	/** Snapshot requested key indices in order. Missing indices have null frame and value. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API FString GetChannelKeysByIndex(UMovieSceneSection* Section, FName ChannelName, const TArray<int32>& Indices);

	/** Remove the first key in a display-rate frame, including its subframes. Returns false if no key matches. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"))
	static UE_API bool RemoveChannelKeyAtFrame(UMovieSceneSection* Section, FName ChannelName, int32 Frame);

	/** Most samples a single EvaluateChannelKeys call may return. */
	static constexpr int32 MaxEvaluatedChannelSamples = 100000;

	/** Sample once per owning-sequence display frame in [StartFrame, EndFrame). Supports float, double, bool (0/1), integer and particle enum values. Raises when the range holds more than 100000 frames, so sample large ranges in chunks. No open editor is required. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"))
	static UE_API TArray<double> EvaluateChannelKeys(
		UMovieSceneSection* Section,
		FName ChannelName,
		int32 StartFrame,
		int32 EndFrame);

	/**
	 * List the names of the section's channels that are replaced by a procedural override, such as Perlin noise.
	 * Overridden channels are not returned by GetChannelNames. Only float and 3D transform sections support overrides; editor only.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TArray<FName> GetOverriddenChannelNames(UMovieSceneSection* Section);

	/** List the override classes that can replace the named channel, such as the float or double Perlin noise class. A float section's only channel is unnamed (None). */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TArray<TSubclassOf<UMovieSceneChannelOverrideContainer>> GetChannelOverrideClasses(UMovieSceneSection* Section, FName ChannelName);

	/** Get the class of the named channel's override, or None when the channel is not overridden. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API TSubclassOf<UMovieSceneChannelOverrideContainer> GetChannelOverrideClass(UMovieSceneSection* Section, FName ChannelName);

	/** Override the named channel with a new override of OverrideClass, replacing any existing override. The channel's keys are kept. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void AddChannelOverride(UMovieSceneSection* Section, FName ChannelName, TSubclassOf<UMovieSceneChannelOverrideContainer> OverrideClass);

	/** Remove the named channel's override so its keys animate it again. Raises when the channel is not overridden. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void RemoveChannelOverride(UMovieSceneSection* Section, FName ChannelName);

	/** Get the noise parameters of a channel overridden with Perlin noise. Frequency is in peaks per second and Offset in seconds. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API FPerlinNoiseParams GetPerlinNoiseParams(UMovieSceneSection* Section, FName ChannelName);

	/** Set the noise parameters of a channel overridden with Perlin noise. All values must be finite and Frequency non-negative. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetPerlinNoiseParams(UMovieSceneSection* Section, FName ChannelName, const FPerlinNoiseParams& Params);

	/**
	 * Has start frame
	 *
	 * @param Section        The section being queried
	 * @return Whether this section has a valid start frame (else infinite)
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API bool HasStartFrame(UMovieSceneSection* Section);

	/**
	 * Get the inclusive start in display-rate frames, rounded down. Raises a script error and returns -1 when unbounded.
	 *
	 * @param Section        The section within which to get the start frame
	 * @return Start frame of this section
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetStartFrame(UMovieSceneSection* Section);

	/**
	 * Get start time in seconds. Will throw an exception if section has no start frame, use HasStartFrame to check first.
	 *
	 * @param Section        The section within which to get the start time
	 * @return Start time of this section
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API float GetStartFrameSeconds(UMovieSceneSection* Section);

	/**
	 * Has end frame
	 *
	 * @param Section        The section being queried
	 * @return Whether this section has a valid end frame (else infinite)
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API bool HasEndFrame(UMovieSceneSection* Section);

	/**
	 * Get the exclusive end in display-rate frames, rounded down. Raises a script error and returns -1 when unbounded.
	 *
	 * @param Section        The section within which to get the end frame
	 * @return End frame of this section
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetEndFrame(UMovieSceneSection* Section);

	/**
	 * Get end time in seconds. Will throw an exception if section has no end frame, use HasEndFrame to check first.
	 *
	 * @param Section        The section within which to get the end time
	 * @return End time of this section
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API float GetEndFrameSeconds(UMovieSceneSection* Section);

	/**
	 * Checks to see if this section has an AutoSize implementation, and if so, if that implementation has a start frame.
	 *
	 * @param Section        The section being queried
	 * @return Whether this section has a valid autosize range, and a valid start frame
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API bool GetAutoSizeHasStartFrame(UMovieSceneSection* Section);

	/**
	 * Get start frame of the AutoSize. Will throw an exception if section has no start frame, use GetAutoSizeHasStartFrame to check first.
	 *
	 * @param Section        The section being queried
	 * @return The start frame of the AutoSize data.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API int32 GetAutoSizeStartFrame(UMovieSceneSection* Section);

	/**
	 * Get start time of the AutoSize in seconds. Will throw an exception if section has no start frame, use GetAutoSizeHasStartFrame to check first.
	 *
	 * @param Section        The section being queried
	 * @return The start frame of the AutoSize data in seconds.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API float GetAutoSizeStartFrameSeconds(UMovieSceneSection* Section);

	/**
	 * Checks to see if this section has an AutoSize implementation, and if so, if that implementation has a end frame.
	 *
	 * @param Section        The section being queried
	 * @return Whether this section has a valid autosize range, and a valid end frame
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API bool GetAutoSizeHasEndFrame(UMovieSceneSection* Section);

	/**
	 * Get end frame of the AutoSize. Will throw an exception if section has no end frame, use GetAutoSizeHasEndFrame to check first.
	 *
	 * @param Section        The section being queried
	 * @return The end frame of the AutoSize data.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API int32 GetAutoSizeEndFrame(UMovieSceneSection* Section);

	/**
	 * Get end time of the AutoSize seconds. Will throw an exception if section has no end frame, use GetAutoSizeHasEndFrame to check first.
	 *
	 * @param Section        The section being queried
	 * @return The end frame of the AutoSize data in seconds.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API float GetAutoSizeEndFrameSeconds(UMovieSceneSection* Section);

	/**
	 * Set range
	 *
	 * @param Section        The section within which to set the range
	 * @param StartFrame The desired start frame for this section
	 * @param EndFrame The exclusive end frame for this section. Equal endpoints produce an empty range; reversed endpoints are rejected.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetRange(UMovieSceneSection* Section, int32 StartFrame, int32 EndFrame);

	/**
	 * Set range in seconds
	 *
	 * @param Section        The section within which to set the range
	 * @param StartTime The desired start frame for this section
	 * @param EndTime The desired end frame for this section
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API void SetRangeSeconds(UMovieSceneSection* Section, float StartTime, float EndTime);

	/**
	 * Set start frame
	 *
	 * @param Section        The section within which to set the start frame
	 * @param StartFrame The desired start frame for this section
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API void SetStartFrame(UMovieSceneSection* Section, int32 StartFrame);

	/**
	 * Set start time in seconds
	 *
	 * @param Section        The section within which to set the start time
	 * @param StartTime The desired start time for this section
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API void SetStartFrameSeconds(UMovieSceneSection* Section, float StartTime);

	/**
	 * Set start frame bounded
	 *
	 * @param Section        The section to set whether the start frame is bounded or not
	 * @param bIsBounded Whether to reset the lower bound to the playback start (or zero), or open it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetStartFrameBounded(UMovieSceneSection* Section, bool bIsBounded);

	/**
	 * Set end frame
	 *
	 * @param Section        The section within which to set the end frame
	 * @param EndFrame The desired start frame for this section
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API void SetEndFrame(UMovieSceneSection* Section, int32 EndFrame);

	/**
	 * Set end time in seconds
	 *
	 * @param Section        The section within which to set the end time
	 * @param EndTime The desired end time for this section
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API void SetEndFrameSeconds(UMovieSceneSection* Section, float EndTime);

	/**
     * Set end frame bounded
	 *
	 * @param Section        The section to set whether the end frame is bounded or not
	 * @param bIsBounded Whether to reset the upper bound to the playback end (or zero), or open it.
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod, AICallable, AIAccessMode="Write"))
	static UE_API void SetEndFrameBounded(UMovieSceneSection* Section, bool bIsBounded);

	/**
	 * Split the section at a display-rate frame strictly inside its range and return the new section that starts there.
	 * Both parts keep every key unless bDeleteKeys is set, which drops the section's keys after Frame and the new
	 * section's keys before it, after each channel keys its value at Frame. Sections that carry an offset into their
	 * source, such as skeletal animation and sub-sequence sections, keep that offset in step. Raises when the section is
	 * open on either side or Frame is not strictly inside its range.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API UMovieSceneSection* SplitSection(UMovieSceneSection* const Section, const int32 Frame, const bool bDeleteKeys = false);

	/**
	 * Move the section's start (bTrimLeft) or exclusive end to a display-rate frame inside its range. Keys on the trimmed
	 * side of Frame are kept unless bDeleteKeys is set, which drops them after each channel keys its value at Frame.
	 * Sections that carry an offset into their source, such as skeletal animation and sub-sequence sections, keep that
	 * offset in step. Raises when the section is open on either side, Frame is outside its range, or an end trim at its
	 * start would leave it empty. Open a bound or move it past the range with SetStartFrame, SetEndFrame or the bounded
	 * setters instead.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void TrimSection(UMovieSceneSection* const Section, const int32 Frame, const bool bTrimLeft, const bool bDeleteKeys = false);

	/** Return the section's pre-roll in tick-resolution frames. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetPreRollFrames(UMovieSceneSection* Section);

	/** Set non-negative pre-roll in tick-resolution frames. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetPreRollFrames(UMovieSceneSection* Section, int32 InPreRollFrames);

	/** Return the section's post-roll in tick-resolution frames. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetPostRollFrames(UMovieSceneSection* Section);

	/** Set non-negative post-roll in tick-resolution frames. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetPostRollFrames(UMovieSceneSection* Section, int32 InPostRollFrames);

	/** Return the section's optional blend type, including whether it is set. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API FOptionalMovieSceneBlendType GetBlendType(UMovieSceneSection* Section);

	/** Set a blend type supported by the section's track. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetBlendType(UMovieSceneSection* Section, EMovieSceneBlendType InBlendType);

	/** Return how the section's animated state is handled after evaluation. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API EMovieSceneCompletionMode GetCompletionMode(UMovieSceneSection* Section);

	/** Set how the section's animated state is handled after evaluation. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetCompletionMode(UMovieSceneSection* Section, EMovieSceneCompletionMode InCompletionMode);

	/**
	 * Set the zero-based track row. A negative row is invalid, and so is any row but 0 on a track that does not support
	 * multiple rows. The owning track may also refuse a row, for example an animation mixer layer that holds a child
	 * track; the section then stays where it was and an error is raised.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetSectionRowIndex(UMovieSceneSection* Section, int32 RowIndex);

	/** Get the zero-based track row. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API int32 GetSectionRowIndex(UMovieSceneSection* Section);

	/** Assign an animation asset by content path to a skeletal animation section. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetSkeletalAnimation(UMovieSceneSkeletalAnimationSection* Section, const FString& AnimationAssetPath);

	/** Get the settings the section was last matched with. BoneName is None when the section is not matched. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API FMovieSceneSkeletalAnimationMatchSettings GetSkeletalAnimationMatchSettings(UMovieSceneSkeletalAnimationSection* Section);

	/**
	 * Get whether this section is skipped during evaluation because it is inactive, or because its track row or track has been deactivated. Local mute and solo are not included.
	 *
	 * @param Section        The section being queried
	 * @return Whether evaluation of this section is disabled
	 */
	UFUNCTION(BlueprintPure, Category = "Sequencer|Section", meta = (ScriptMethod, AICallable, AIAccessMode="Read"))
	static UE_API bool IsDeactivated(UMovieSceneSection* Section);

	/**
	 * Offset the section's root motion so Settings.BoneName lines up with the previous or next section on the track at Frame.
	 * Frame is in display-rate frames; to match with the previous section, use a frame where both sections overlap or
	 * the section's start frame. Replaces any earlier match. Both sections must use animation sequences.
	 */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void MatchSkeletalAnimationSection(UMovieSceneSkeletalAnimationSection* Section, const FMovieSceneSkeletalAnimationMatchSettings& Settings, int32 Frame);

	/** Remove the section's match offsets and reset its match bone. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void ClearSkeletalAnimationMatch(UMovieSceneSkeletalAnimationSection* Section);

	/** Get the channels a 3D transform section animates. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API FMovieSceneScriptingTransformChannels GetTransformMask(UMovieScene3DTransformSection* Section);

	/** Set the channels a 3D transform section animates. Disabled channels keep their keys. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetTransformMask(UMovieScene3DTransformSection* Section, const FMovieSceneScriptingTransformChannels& Channels);

	/** Get the transform channels a shot or subsequence section's origin override animates. Scale and weight are always false. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API FMovieSceneScriptingTransformChannels GetOriginOverrideMask(UMovieSceneSubSection* Section);

	/** Set the transform channels a shot or subsequence section's origin override animates. Only translation and rotation are supported. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetOriginOverrideMask(UMovieSceneSubSection* Section, const FMovieSceneScriptingTransformChannels& Channels);

	/** Get the time of a camera cut or cinematic shot section's thumbnail, in seconds from the section start. Editor only. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Read"))
	static UE_API float GetThumbnailReferenceOffset(UMovieSceneSection* Section);

	/** Set the time of a camera cut or cinematic shot section's thumbnail, in seconds from the section start. Editor only. */
	UFUNCTION(meta=(PythonCallable, AICallable, AIAccessMode="Write"))
	static UE_API void SetThumbnailReferenceOffset(UMovieSceneSection* Section, float OffsetSeconds);

	/**
	* Find all channels that belong to the specified UMovieSceneSection. Some sections have many channels (such as
	* Transforms containing 9 double channels to represent Translation/Rotation/Scale), and a section may have mixed
	* channel types.
	*
	* @param Section       The section to use.
	* @return An array containing any key channels that match the type specified
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta=(ScriptMethod, DevelopmentOnly))
	static UE_API TArray<UMovieSceneScriptingChannel*> GetAllChannels(UMovieSceneSection* Section);

	/**
	* Find all channels that belong to the specified UMovieSceneSection that match the specific type. This will filter out any children who do not inherit
	* from the specified type for you.
	*
	* @param Section        The section to use.
	* @param ChannelType	The class type to look for.
	* @return An array containing any key channels that match the type specified
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod, DeterminesOutputType="TrackType", DevelopmentOnly))
	static UE_API TArray<UMovieSceneScriptingChannel*> GetChannelsByType(UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType);

	/**
	* Get channel from specified section and channel name
	*
	* @param Section        The section to use.
	* @param ChannelName	The name of the channel.
	* @return The channel if it exists 
	*/
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod, DeterminesOutputType = "TrackType", DevelopmentOnly))
	static UE_API UMovieSceneScriptingChannel* GetChannel(UMovieSceneSection* Section, const FName& ChannelName);

	/**
	 * Get the frame in the space of its parent sequence
	 *
	 * @param Section        The section that the InFrame is local to
	 * @param InFrame The desired local frame
	 * @param ParentSequence The parent sequence to traverse from
	 * @return The frame at the parent sequence
	 */
	UFUNCTION(BlueprintCallable, Category = "Sequencer|Section", meta = (ScriptMethod))
	static UE_API int32 GetParentSequenceFrame(UMovieSceneSubSection* Section, int32 InFrame, UMovieSceneSequence* ParentSequence);

public:
	/**
	* Utility function to get channel from a section and a name
	*/
	static UE_API FMovieSceneChannel* GetMovieSceneChannel(UMovieSceneSection* InSection, const FName& InName);

	/**
	* Function to add a channel type for a section
	* @param CustommFunc function to get called when asking for custom channels
	* @return the Guid used to remove it later
	**/
	static UE_API FGuid SetGetCustomChannelsFunction(TFunction<bool(UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType, TArray<UMovieSceneScriptingChannel*>& OutChannels)> CustommFunc);

	/**
	* Function to remove custom channels function
	* @param InGuid guid to remove that was returned with SetGetCustomChannelsFunction
	**/
	static UE_API void RemoveGetCustomChannelsFunction(const FGuid& InGuid);

private:

	static TMap<FGuid,TFunction<bool(UMovieSceneSection* Section, TSubclassOf<UMovieSceneScriptingChannel> ChannelType, TArray<UMovieSceneScriptingChannel*>& OutChannels)>> CustomChannelsCallbacks;
};

/**
*   Set of template functions that will help with making custom channel types
*/

template<typename ChannelType, typename ScriptingChannelType>
void SetScriptingChannelHandle(ScriptingChannelType* ScriptingChannel, FMovieSceneChannelProxy& ChannelProxy, int32 ChannelIndex)
{
	ScriptingChannel->ChannelHandle = ChannelProxy.MakeHandle<ChannelType>(ChannelIndex);
}

template<typename ChannelType, typename ScriptingChannelType>
void GetScriptingChannelsForChannel(FMovieSceneChannelProxy& ChannelProxy, TWeakObjectPtr<UMovieSceneSequence> Sequence, TWeakObjectPtr<UMovieSceneSection> Section, TArray<UMovieSceneScriptingChannel*>& OutChannels)
{
	const FMovieSceneChannelEntry* Entry = ChannelProxy.FindEntry(ChannelType::StaticStruct()->GetFName());
	if (Entry)
	{
#if WITH_EDITORONLY_DATA
		TArrayView<const FMovieSceneChannelMetaData> MetaData = Entry->GetMetaData();
		for (int32 Index = 0; Index < MetaData.Num(); ++Index)
		{
			if (MetaData[Index].bEnabled)
			{
				const FName ChannelName = MetaData[Index].Name;
				FName UniqueChannelName = MakeUniqueObjectName(GetTransientPackage(), ScriptingChannelType::StaticClass(), ChannelName);
				ScriptingChannelType* ScriptingChannel = NewObject<ScriptingChannelType>(GetTransientPackage(), UniqueChannelName);
				SetScriptingChannelHandle<ChannelType, ScriptingChannelType>(ScriptingChannel, ChannelProxy, Index);
				ScriptingChannel->OwningSection = Section;
				ScriptingChannel->OwningSequence = Sequence;
				ScriptingChannel->ChannelName = ChannelName;

				OutChannels.Add(ScriptingChannel);
			}
		}
#endif
	}
}

template<typename ChannelType, typename ScriptingChannelType>
UMovieSceneScriptingChannel* GetScriptingChannelForChannel(const FMovieSceneChannel* MovieSceneChannel, FMovieSceneChannelProxy& ChannelProxy, const FMovieSceneChannelHandle& ChanneHandle, TWeakObjectPtr<UMovieSceneSequence> Sequence, TWeakObjectPtr<UMovieSceneSection> Section, const FName& ChannelName)
{
	FName UniqueChannelName = MakeUniqueObjectName(GetTransientPackage(), ScriptingChannelType::StaticClass(), ChannelName);
	ScriptingChannelType* ScriptingChannel = NewObject<ScriptingChannelType>(GetTransientPackage(), UniqueChannelName);
	int32 Index = ChannelProxy.FindIndex(ChanneHandle.GetChannelTypeName(), MovieSceneChannel);
	SetScriptingChannelHandle<ChannelType, ScriptingChannelType>(ScriptingChannel, ChannelProxy, Index);
	ScriptingChannel->OwningSection = Section;
	ScriptingChannel->OwningSequence = Sequence;
	ScriptingChannel->ChannelName = ChannelName;
	return ScriptingChannel;
}

#undef UE_API
