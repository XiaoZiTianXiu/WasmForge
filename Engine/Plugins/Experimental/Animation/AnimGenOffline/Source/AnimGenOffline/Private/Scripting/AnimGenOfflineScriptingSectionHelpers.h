// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimGenOfflineTrajectoryLimits.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "CoreTypes.h"
#include "Editor.h"
#include "Internationalization/Text.h"
#include "Math/Range.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Misc/FrameNumber.h"
#include "Misc/FrameRate.h"
#include "Misc/FrameTime.h"
#include "Misc/Optional.h"
#include "ScopedTransaction.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FJsonObject;
class FJsonValue;
class ISequencer;
class UAnimGenOfflineGeneratorSection;
class UAnimGenOfflinePoseGenerator;
class UClass;
class UMovieScene;
class USceneComponent;
struct FMovieSceneAudioTriggerChannel;

// Helpers shared by the section and the target functions of the scripting subsystem.
namespace UE::AnimGenOffline::Scripting::SectionHelpers
{
	// How many names an error lists before it is cut off.
	constexpr int32 MaxNumListedNames = 60;

	// How many characters of text the caller passed an error quotes before it cuts the text off.
	constexpr int32 MaxNumQuotedTextCharacters = 120;

	// The largest world coordinate a location argument may have, in cm. This is 100 km from the origin.
	constexpr double MaxWorldCoordinate = MaxTrajectoryCoordinate;

	// The longest path a path function accepts, in cm, and the longest time a path or a section may take, in seconds.
	constexpr double MaxPathLength = MaxTrajectoryPathLength;
	constexpr double MaxPathDurationSeconds = MaxTrajectoryDurationSeconds;

	// The section a script function works on with the objects every function needs.
	struct FSectionContext
	{
		TSharedPtr<ISequencer> Sequencer;
		UMovieScene* MovieScene = nullptr;
	};

	// A warning a status result reports. Code is a stable identifier such as AnimGenOffline.NoPathInSequencerMode.
	struct FStatusWarning
	{
		FString Code;
		FString Message;
		bool bBlocksGeneration = false;

		// The channel the warning names and the number of its keys the warning is about. Empty and INDEX_NONE for a warning about the section.
		FString ChannelName;
		int32 NumChannelKeys = INDEX_NONE;
	};

	// The transaction of a script function. Canceling only discards the undo record, and inside a transaction
	// of the caller it would discard the caller's record too, so only an outermost transaction is ever canceled.
	class FScriptingTransaction
	{
	public:
		explicit FScriptingTransaction(const FText& Text)
			: bJoinedTransaction(GEditor != nullptr && GEditor->IsTransactionActive())
		{
			Transaction.Emplace(Text);
		}

		// Drops the undo entry of a call that left everything as it was.
		void CancelUnchanged()
		{
			if (!bJoinedTransaction && Transaction.IsSet())
			{
				Transaction->Cancel();
			}
		}

		// Ends the transaction and undoes it, for a call that failed after its first write. Returns whether nothing of the call is left.
		// While another transaction is open the edits stay and this returns false.
		bool RollBack();

	private:
		bool bJoinedTransaction = false;
		TOptional<FScopedTransaction> Transaction;
	};

	// The error of a call that failed after its first write: rolls the call back and says in the text what became of its edits.
	// With a Sequencer, a character the undone call had attached to a spline actor of its own is free again afterwards.
	FString MakeRolledBackError(FScriptingTransaction& Transaction, const FString& Error, ISequencer* Sequencer = nullptr);

	// The registered pose generator class with the highest priority, which new characters get. Null when none is registered.
	UClass* FindDefaultPoseGeneratorClass();

	// The frame grid of the generator over the section. Target keys live on these frames.
	struct FTargetGrid
	{
		TArray<FFrameNumber> FrameNumbers;
		FFrameRate TickResolution;
		FFrameRate ModelFrameRate;

		// The grid frame a tick snaps to, or INDEX_NONE outside the section. The exclusive end snaps to the last frame.
		int32 FindFrameIndex(FFrameNumber Tick) const
		{
			if (FrameNumbers.IsEmpty())
			{
				return INDEX_NONE;
			}
			const FFrameTime RelativeTime = FFrameTime(Tick) - FFrameTime(FrameNumbers[0]);
			int32 FrameIndex = FFrameRate::TransformTime(RelativeTime, TickResolution, ModelFrameRate).RoundToFrame().Value;
			if (FrameIndex == FrameNumbers.Num())
			{
				FrameIndex = FrameNumbers.Num() - 1;
			}
			return FrameNumbers.IsValidIndex(FrameIndex) ? FrameIndex : INDEX_NONE;
		}
	};

	FString JoinNames(TConstArrayView<FName> Names);

	// World yaw in degrees of a horizontal direction, where 0 is world X and 90 is world Y.
	double GetYawDegrees(const FVector& Direction);

	// Whether every component is a number that lies within MaxWorldCoordinate of zero.
	bool IsUsableLocation(const FVector& Location);

	// Whether a transform holds numbers only and a location that is usable.
	bool IsUsableTransform(const FTransform& Transform);

	// Opens the sequence of the section in Sequencer. bForEdit also rejects a read only sequence. A section without a start
	// or an end frame is rejected unless bRequireClosedRange is false, because most helpers assert on an open range.
	bool OpenSection(const UAnimGenOfflineGeneratorSection* Section, bool bForEdit, FSectionContext& OutContext, FString& OutError,
		bool bRequireClosedRange = true);

	FString MakeNoGeneratorError();

	// Marks the animation as outdated after a generation input changed and refreshes an open Sequencer.
	void NotifySectionEdited(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, bool bStructureChanged = false);

	bool BuildTargetGrid(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene, const UAnimGenOfflinePoseGenerator& Generator,
		FTargetGrid& OutGrid, FString& OutError);

	// The frame grid the generator would have over another range of the section.
	void BuildTargetGridForRange(const UMovieScene& MovieScene, const UAnimGenOfflinePoseGenerator& Generator, const TRange<FFrameNumber>& Range,
		FTargetGrid& OutGrid);

	FString JoinFrames(TConstArrayView<int32> Frames);

	// The display frames of the target keys that lie outside Grid once every key moved by TickOffset, as it does with its section.
	void FindTargetKeysOutsideGrid(UAnimGenOfflinePoseGenerator& Generator, const UMovieScene& MovieScene, const FTargetGrid& Grid,
		FFrameNumber TickOffset, TArray<int32>& OutPoseFrames, TArray<int32>& OutTransformFrames);

	// Deletes the target keys that lie outside the section and reports their display frames. Returns how many keys it deleted.
	int32 RemoveTargetKeysOutsideGrid(UAnimGenOfflinePoseGenerator& Generator, const UMovieScene& MovieScene, const FTargetGrid& Grid,
		TArray<int32>& OutPoseFrames, TArray<int32>& OutTransformFrames);

	// Brings the stored targets in line with the channel keys right now, capturing the targets of new keys.
	bool ReconcileStoredTargets(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, UAnimGenOfflinePoseGenerator& Generator,
		bool bPoses, bool bTransforms, bool bCaptureGeneratedPose, FString& OutError);

	// The channels whose keys share the stored target poses: full body first, then every effector the generator authors.
	void GatherPoseTargetChannels(UAnimGenOfflinePoseGenerator& Generator, TArray<FMovieSceneAudioTriggerChannel*>& OutChannels);

	const TCHAR* GetMovementSourceName(const UAnimGenOfflinePoseGenerator* Generator);

	// The warnings of a section for scripts: those of its generator, each with a code, then advice about inputs the next generation ignores.
	void GatherStatusWarnings(UAnimGenOfflineGeneratorSection& Section, TArray<FStatusWarning>& OutWarnings);

	// The warnings as the JSON array a status result holds: code, message, blocks_generation, channel and num_keys.
	TArray<TSharedPtr<FJsonValue>> MakeStatusWarningsJson(TConstArrayView<FStatusWarning> Warnings);

	// Writes the status warnings of the section as the warnings field of an edit result, so a script needs no status call after the edit.
	void SetStatusWarningsField(FJsonObject& Json, UAnimGenOfflineGeneratorSection& Section);

	// Whether the next generation follows the Sequencer transform of the character.
	bool FollowsSequencerMovement(const UAnimGenOfflinePoseGenerator& Generator);

	// Whether the character moves through Sequencer over the section, by a spline path, another attachment or transform keys. True when
	// it cannot tell. bOnlyAuthoredPath leaves out transform keys the section says a generation wrote.
	bool HasSequencerPath(const UAnimGenOfflineGeneratorSection& Section, const UMovieScene& MovieScene, bool bOnlyAuthoredPath = false);

	// The full path of a guide file a generator plugin registered, looked for below each of the plugin directories in order.
	// Empty when no directory holds it. A path that is not relative or that leaves the directory names no guide.
	FString FindAgentGuideFile(const FString& GuidePath, TConstArrayView<FString> PluginDirectories);

	// Writes agent_skill and agent_guide as the plugin of the generator class registered them, whether each one exists,
	// and agent_guide_file, the guide below a plugins directory of the engine or the project, restricted ones included.
	void SetAgentInfoFields(FJsonObject& Json, const UClass& GeneratorClass);

	// Writes variation_count_property, the property the plugin of the generator registered, and variation_count, its value on Generator.
	void SetVariationCountFields(FJsonObject& Json, const UAnimGenOfflinePoseGenerator& Generator);

	// Writes seed_property, the seed property the plugin of the generator registered, and seed, its value on Generator, or null without one.
	void SetSeedFields(FJsonObject& Json, const UAnimGenOfflinePoseGenerator& Generator);

	// Writes what the plugin of the generator class registered for choosing a generator: strengths, recommended_max_duration_seconds,
	// follows_path and can_strafe. Each one is empty or null when the plugin says nothing.
	void SetGeneratorChoiceFields(FJsonObject& Json, const UClass& GeneratorClass);

	// The anim description a section with no pose generator holds for the next one, as {text, num_keys}, or null when it holds none.
	TSharedRef<FJsonValue> MakeHeldAnimDescriptionJson(const UAnimGenOfflineGeneratorSection& Section);

	// What tells sections of one sequence apart for a script: the display name and guid of the binding the section is on, and its track.
	struct FSectionIdentity
	{
		FString Character;
		FString BindingGuid;
		FString Track;
	};

	FSectionIdentity MakeSectionIdentity(const UAnimGenOfflineGeneratorSection& Section);

	// Writes character, binding_guid and track.
	void SetSectionIdentityFields(FJsonObject& Json, const FSectionIdentity& Identity);
}
