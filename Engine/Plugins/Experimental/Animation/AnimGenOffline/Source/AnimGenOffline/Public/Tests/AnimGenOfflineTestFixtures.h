// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "AnimGenOfflineEditorHelpers.h"
#include "Containers/ArrayView.h"
#include "Containers/StringView.h"
#include "Containers/UnrealString.h"
#include "Math/Vector.h"
#include "Misc/FrameNumber.h"
#include "Misc/Guid.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/SoftObjectPath.h"
#include "UObject/StrongObjectPtr.h"

#define UE_API ANIMGENOFFLINE_API

class ISequencer;
class UAnimGenOfflineGeneratorSection;
class UClass;
class UBlueprint;
class USkeletalMesh;
class UControlRigRuntimeAsset;
class ULevelSequence;
class UMovieScene;

namespace UE::AnimGenOffline::Tests
{
	// Creates a Blueprint with named skeletal mesh defaults for character selection and playback tests.
	UE_API UBlueprint* CreateDefaultMeshBlueprint(USkeletalMesh& Mesh, FName FirstName, FName SecondName = NAME_None);

	// Character assets the plugin ships, named once so a content move is a single edit rather than one per test.
	namespace TestAssetPaths
	{
		inline constexpr const TCHAR* MannyMesh = TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Meshes/SKM_Manny.SKM_Manny");
		inline constexpr const TCHAR* QuinnMesh = TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Meshes/SKM_Quinn.SKM_Quinn");
		inline constexpr const TCHAR* UEFNMannequinMesh = TEXT("/AnimGenOffline/Characters/UEFN_Mannequin/Meshes/SKM_UEFN_Mannequin.SKM_UEFN_Mannequin");
		inline constexpr const TCHAR* UE4MannequinMesh = TEXT("/AnimGenOffline/Characters/UE4_Mannequin/Meshes/SKM_UE4_Mannequin.SKM_UE4_Mannequin");
		inline constexpr const TCHAR* MannequinBodyControlRig = TEXT("/AnimGenOffline/Characters/UE5_Mannequins/Rigs/CR_Mannequin_Body.CR_Mannequin_Body");
		inline constexpr const TCHAR* BipedControlRig = TEXT("/AnimGenOffline/Rigs/CR_Biped.CR_Biped");
	}

	// Creates an isolated runtime rig with the mannequin hierarchy and forward and backward solve events.
	UE_API UControlRigRuntimeAsset* CreateRuntimeRigFixture(USkeletalMesh& Mesh, UObject* Outer);

	// Builds a latent command body that runs Predicate once per frame until it is true or DeadlineSeconds pass,
	// so a step waits only as long as it needs to. A timeout still ends the command, leaving the assertions to fail.
	UE_API TFunction<bool()> MakeReadinessPoll(TFunction<bool(int32 NumPolls)> Predicate, double DeadlineSeconds);

	// True when the editor was launched with -unattended. FApp::IsUnattended() is also true while any automation
	// test runs, so it cannot tell a headless test editor from an interactive one.
	UE_API bool IsUnattendedTestEditor();

	// Returns false if cleanup must wait. Unattended runs also release undo history.
	// Asset purges also stop inference workers at unattended test boundaries with no active fixture.
	UE_API bool ReleaseTestMemory(bool bReleaseAssets = false);

	// Resolves an automation path to its plugin namespace for cleanup and memory tracking.
	UE_API FStringView GetTestPluginNamespace(FStringView TestPath);

	// Releases unused assets at unattended plugin test boundaries, then records the starting memory for the next test.
	UE_API void BeginTestMemoryTracking();

	// A level sequence in a /Temp package, opened in the level editor Sequencer so the Add Character path finds
	// it as the current sequence. Close releases it for garbage collection, as does the destructor.
	class FAnimGenOfflineTestLevelSequence
	{
	public:
		UE_API explicit FAnimGenOfflineTestLevelSequence(const FString& SequenceName, const ULevelSequence* SourceSequence = nullptr);
		UE_API ~FAnimGenOfflineTestLevelSequence();

		FAnimGenOfflineTestLevelSequence(const FAnimGenOfflineTestLevelSequence&) = delete;
		FAnimGenOfflineTestLevelSequence& operator=(const FAnimGenOfflineTestLevelSequence&) = delete;

		// Whether the sequence is the current level sequence of a live Sequencer.
		UE_API bool IsOpen() const;
		UE_API ULevelSequence* GetLevelSequence() const;
		UE_API UMovieScene* GetMovieScene() const;
		UE_API TSharedPtr<ISequencer> GetSequencer() const;

		// Closes the Sequencer and drops the asset flags, so the sequence goes with the next garbage collection.
		UE_API void Close();

	private:
		TStrongObjectPtr<ULevelSequence> LevelSequence;
	};

	// Checks on a character built by Add Character, shared by the AnimGenOffline tests and the generator plugin
	// tests. Each returns true when the check passes and otherwise describes the failure in OutError.
	class FAnimGenOfflineCharacterChecks
	{
	public:
		// The main actor exists, is bound, has a skeletal mesh component as root showing the expected mesh, and
		// that mesh loaded with a skeleton and bones. An empty ExpectedMeshPath accepts any mesh.
		UE_API static bool CheckMainActor(const FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& Creation,
		                                  const FSoftObjectPath& ExpectedMeshPath,
		                                  FString& OutError);

		// Checks track, section, folder, and generator ownership. A null expected class requires an unset generator.
		UE_API static bool CheckGeneratorSection(const FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& Creation,
		                                         const UClass* ExpectedGeneratorClass,
		                                         FString& OutError);

		// The section's channel proxy exposes a channel registered under each of the given names.
		UE_API static bool CheckSectionChannels(const UAnimGenOfflineGeneratorSection& Section,
		                                        TConstArrayView<FName> ExpectedChannelNames,
		                                        FString& OutError);

		// The main actor binding has one transform track with one infinite section when expected, none otherwise.
		UE_API static bool CheckTransformTrack(const UMovieScene& MovieScene,
		                                       const FGuid& MainActorBinding,
		                                       bool bExpected,
		                                       FString& OutError);

		// The spline actor with its control points, its binding, the attach track constraining the character to
		// it, and the keyed rail position track all exist when expected, and none of them otherwise.
		UE_API static bool CheckSpline(UMovieScene& MovieScene,
		                               const FAnimGenOfflineEditorHelpers::FAnimGenOfflineCreateCharacterOutput& Creation,
		                               bool bExpected,
		                               FString& OutError);

		// Checks the normal rig asset, binding, controls, and default muted state.
		// Without a requested rig, unrelated automatic animating rigs are allowed.
		UE_API static bool CheckControlRig(ISequencer& Sequencer,
		                                          const FGuid& MainActorBinding,
		                                          bool bExpected,
		                                          const FSoftObjectPath& ExpectedRigAssetPath,
		                                          FString& OutError);

		// Whether any concrete pose generator class is loaded, which is what Add Character defaults to when no
		// generator is selected.
		UE_API static bool HasAnyPoseGeneratorClass();
	};
	// Drives target and Control Rig keying through transactions, TAB actions, outliner buttons, and timeline notifications.
	// All ticks are in the focused sequence's tick resolution.
	class FAnimGenOfflineTargetPoseKeyingDriver
	{
	public:
		// The section's target frame grid in frame index order. False without a generator or a bounded section range.
		UE_API static bool GetTargetFrameGridTicks(ISequencer& Sequencer,
		                                           const UAnimGenOfflineGeneratorSection& Section,
		                                           TArray<FFrameNumber>& OutGridTicks);

		// Moves the playhead to Tick and evaluates the sequence there.
		UE_API static void SetPlayhead(ISequencer& Sequencer, FFrameNumber Tick);

		// Runs one tick of the generator edit mode, which reconciles pending target pose edits: it records the key
		// handles, captures the poses, and carries rig keys along with moved target keys. False while the mode is off.
		UE_API static bool TickGeneratorEditMode();

		// Offsets the first animatable transform control of the binding's Control Rig inside a transaction,
		// the way a viewport gizmo drag does, so the rig's control-modified listeners run. Failures land in OutError.
		UE_API static bool EditControlRigControl(ISequencer& Sequencer,
		                                                const FGuid& BindingGuid,
		                                                const FVector& TranslationOffset,
		                                                FString& OutError);

		// Adds a target pose key at the playhead through the actor TAB menu's Add Target Pose Key action.
		UE_API static bool AddTargetPoseKeyAtPlayhead(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section);

		// Executes the visible target transform action through the selected character's viewport TAB menu.
		UE_API static bool AddTargetTransformKeyThroughTabMenu();

		// Executes the Target Transform outliner key button, including the navigation column when the key column is hidden.
		UE_API static bool AddTargetTransformKeyThroughOutliner(
			ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, bool bNavigationColumn = false);

		// Executes a generator channel's outliner key button using its actual column widget.
		UE_API static bool AddChannelKeyThroughOutliner(
			ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			FName ChannelName, bool bNavigationColumn = false);

		// Navigates a generator channel through its outliner while the separate key column may be visible.
		UE_API static bool NavigateChannelThroughOutliner(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section,
			FName ChannelName, bool bNextKey, bool bKeyColumnVisible);

		// Moves every target pose channel key at FromTick to ToTick, or deletes the keys at Tick, and notifies the
		// Sequencer the way a key drag or delete in the timeline does. A drop deletes the keys already sitting at ToTick
		// like Sequencer does at drag end, bRemoveDuplicateKeys false leaves them stacked like a typed key time does.
		UE_API static bool MoveTargetPoseKeys(ISequencer& Sequencer,
		                                      UAnimGenOfflineGeneratorSection& Section,
		                                      FFrameNumber FromTick,
		                                      FFrameNumber ToTick,
		                                      bool bRemoveDuplicateKeys = true);
		UE_API static bool DeleteTargetPoseKeys(ISequencer& Sequencer, UAnimGenOfflineGeneratorSection& Section, FFrameNumber Tick);

		// The same for the animatable control channels of the binding's Control Rig sections, a drop again
		// deleting the keys already at ToTick. MaxChannels limits the move to the first channels keyed at FromTick, for
		// a partial move. Empty Ticks deletes every key.
		UE_API static bool MoveControlRigKeys(ISequencer& Sequencer,
		                                             const FGuid& BindingGuid,
		                                             FFrameNumber FromTick,
		                                             FFrameNumber ToTick,
		                                             int32 MaxChannels = INDEX_NONE);
		UE_API static bool DeleteControlRigKeys(ISequencer& Sequencer,
		                                               const FGuid& BindingGuid,
		                                               TConstArrayView<FFrameNumber> Ticks);

		// Key ticks of the section's target pose channel, sorted, one entry per key so stacked keys show up twice.
		UE_API static void GetTargetPoseKeyTicks(const UAnimGenOfflineGeneratorSection& Section, TArray<FFrameNumber>& OutTicks);

		// Distinct ticks keyed by any animatable control channel of the binding's Control Rig sections, sorted.
		UE_API static void GetControlRigKeyTicks(ISequencer& Sequencer, const FGuid& BindingGuid, TArray<FFrameNumber>& OutTicks);

		// Undoes the last editor transaction, like Ctrl+Z. False when there was nothing to undo.
		UE_API static bool Undo();
	};

} // namespace UE::AnimGenOffline::Tests

#undef UE_API

#endif // WITH_DEV_AUTOMATION_TESTS
