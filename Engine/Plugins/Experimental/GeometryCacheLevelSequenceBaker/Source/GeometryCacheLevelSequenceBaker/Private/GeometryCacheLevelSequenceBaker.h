// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GeometryCacheConstantTopologyWriter.h"
#include "ISequencer.h"
#include "SequencerSettings.h"
#include "Widgets/SCompoundWidget.h"
#include "TickableEditorObject.h"
#include "Misc/ScopedSlowTask.h"
#include "Engine/SkeletalMesh.h"

#include "GeometryCacheLevelSequenceBaker.generated.h"

class UGeometryCache;
class UMovieScene;
class UMaterialInterface;

UCLASS()
class ULevelSequenceGeometryCacheBakerOption : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = Options, meta = (ClampMin = 1, ClampMax = 100))
	int32 NumSamplesPerFrame = 1;
	
	UPROPERTY()
	bool bShouldBake = false;
};

class USkeletalMeshComponent;

class GEOMETRYCACHELEVELSEQUENCEBAKER_API FGeometryCacheLevelSequenceBaker : public FTickableEditorObject
{
public:

	/** Called once when a bake ends: with the new asset on success, or with null and the reason when it fails or is canceled. */
	using FOnBakeComplete = TUniqueFunction<void(UGeometryCache* GeometryCache, const FString& Error)>;

	/** Matches the ClampMax of ULevelSequenceGeometryCacheBakerOption::NumSamplesPerFrame. */
	static constexpr int32 MaxSamplesPerFrame = 100;

	/** Bakes the focused sequence of InSequencer, asking the user for the asset path and options. */
	static void Bake(TSharedRef<ISequencer> InSequencer );

	/**
	 * Starts baking Bindings of the sequence focused in InSequencer over its playback range into a new Geometry Cache
	 * at PackageName, without dialogs. Nothing may already exist at PackageName. The bake runs over the next editor
	 * ticks while Sequencer plays the range twice; it fails if the focused sequence changes, playback stops early, or
	 * something is created at PackageName before the asset is written. ShouldCancel, if set, is polled every tick to
	 * stop the bake early.
	 *
	 * @return false with OutError set if the bake could not start; otherwise OnComplete is called exactly once.
	 */
	static bool StartBake(
		TSharedRef<ISequencer> InSequencer,
		const TArray<FGuid>& Bindings,
		const FString& PackageName,
		int32 NumSamplesPerFrame,
		FOnBakeComplete&& OnComplete,
		TFunction<bool()>&& ShouldCancel,
		FString& OutError);

	/** Whether a bake is in progress. Only one bake can run at a time. */
	static bool IsBaking();
	/** Ends the bake in progress, if any, at once, failing it with Reason. Script calls use RequestCancel so that teardown runs from the bake's own tick. */
	/** Ends the bake in progress, if any, failing it with Reason. Use RequestCancel instead from code a bake's tick could be under. */
	static void CancelBake(const FString& Reason);

	/** Asks the bake in progress, if any, to stop on its next tick. Returns whether a bake was in progress. */
	static bool RequestCancel();

	/** Fails with OutError set if a package is loaded or saved at PackageName. */
	static bool IsAssetPathFree(const FString& PackageName, FString& OutError);

	/** The bindings the Bake menu bakes: the selected bindings if there are any, otherwise every binding. */
	static TArray<FGuid> GetBindingsToBake(TSharedRef<ISequencer> InSequencer);

	/** Drops bindings whose parent binding is also in CandidateBindings, since baking the parent already bakes them. */
	static TArray<FGuid> RemoveChildBindings(UMovieScene* MovieScene, const TArray<FGuid>& CandidateBindings);

	static bool GetGeometryCacheAssetPathFromUser(FString& OutPackageName, FString& OutAssetName);

	void Tick(float DeltaTime) override;
	void OnWorldTickEnd(UWorld*, ELevelTick, float);
	bool IsTickable() const override;
	TStatId GetStatId() const override {RETURN_QUICK_DECLARE_CYCLE_STAT(FBlueprintActionDatabase, STATGROUP_Tickables);}
	
private:
	FGeometryCacheLevelSequenceBaker() = default;
	static FGeometryCacheLevelSequenceBaker& Get();

	void SetupComponentBakeTasks();
	/** Returns false if the bake was aborted. */
	bool Gather();
	void RequestReadback();
	/** Returns null with OutError set if nothing was baked or the asset cannot be written. */
	UGeometryCache* WriteToAsset(FString& OutError);


	static void ShowErrorToast(const FText& Message);


	static const int32 LODIndexToBake;
	static const float TotalAmountOfWork;
	static const float AmountOfWorkGatherStage;
	static const float AmountOfWorkBakeStage;
	
	struct FSkeletalMeshComponentSettingScope
	{
		TWeakObjectPtr<USkeletalMeshComponent> Component;
		
		bool bPreviousAlwaysUseMeshDeformer = false;
		bool bPreviousUpdateAnimationInEditor = false;
		int32 PreviousForcedLOD = 0;
		
		FSkeletalMeshComponentSettingScope(USkeletalMeshComponent* InComponent);
		~FSkeletalMeshComponentSettingScope();
	};

	using FFrameData = UE::GeometryCacheHelpers::FGeometryCacheConstantTopologyWriter::FFrameData;
	using FVisibilitySample = UE::GeometryCacheHelpers::FGeometryCacheConstantTopologyWriter::FVisibilitySample;

	struct FComponentInfo
	{
		FName Name;
		USkeletalMesh* SkeletalMeshAsset;
		TArray<TObjectPtr<UMaterialInterface>> Materials;
	};
	
	struct FComponentTask
	{
		FGuid Binding;

		FComponentInfo ComponentInfo;

		int32 ActualLODIndexBaked = INDEX_NONE;
		TArray<FFrameData> GeometrySamples;
		std::atomic<uint32> NumSamplesPending = 0;
		TArray<FVisibilitySample> VisibilitySamples;

		TUniquePtr<FSkeletalMeshComponentSettingScope> ComponentSettingScope;
	};

	static void OnReadbackResultConfirmed(FComponentTask& Task, int32 SampleIndex, bool bMeshAvailable, uint32 BakeId);

	struct FEngineFixedDeltaTimeScope
	{
		bool bPreviousUseFixedDeltaTime = false;
		double PreviousFixedDeltaTime = 0;
		FEngineFixedDeltaTimeScope(double NewFixedDeltaTime);
		~FEngineFixedDeltaTimeScope();
	};

	struct FSequencerSettingScope
	{
		TWeakPtr<ISequencer> Sequencer;
		TWeakObjectPtr<UMovieScene> MovieScene;
		TWeakObjectPtr<USequencerSettings> Settings;
		TWeakObjectPtr<UMovieSceneSequence> RootSequence;
		// Root time, so it restores the same moment even if the focused sequence changed during the bake
		FQualifiedFrameTime PreviousGlobalTime;
		ESequencerLoopMode PreviousLoopMode;
		EUpdateClockSource PreviousClockSource;
		float PreviousPlaybackSpeed = 1.0f;

		FSequencerSettingScope(TSharedPtr<ISequencer> InSequencer);
		~FSequencerSettingScope();
	};

	struct FConsoleVariableOverrideScope
	{
		int32 PreviousForceLOD = 0;
		int32 PreviousSkeletalMeshLODBias = 0;
		FConsoleVariableOverrideScope();
		~FConsoleVariableOverrideScope();
	};
	
	struct FWorldTickEndDelegateScope
	{
		FDelegateHandle OnWorldTickEndDelegate;
		FWorldTickEndDelegateScope();
		~FWorldTickEndDelegateScope();
	};

	enum class EStage
	{
		Gather,
		RequestReadback,
		WriteToAsset,
		End
	};


	
	struct FBakeTask
	{
		/** Identifies this bake to readback callbacks, which can arrive after it has ended and another has started. */
		uint32 BakeId = 0;

		FString PackageName;
		FString AssetName;

		TWeakPtr<ISequencer> Sequencer;
		TWeakObjectPtr<UMovieSceneSequence> FocusedSequence;
		FMovieSceneSequenceID FocusedTemplateID;
		TWeakObjectPtr<UWorld> PlaybackWorld;
		/** Unwarped focused-sequence ticks between samples, and how far behind or ahead of its time a sample may be taken. */
		double SampleIntervalTicks = 0.0;
		double SampleWindowBehindTicks = 0.0;
		double SampleWindowAheadTicks = 0.0;
		/** How far behind the next sample the playhead was at the previous wait, and how many waits in a row it did not get closer. */
		double LastWaitOffsetTicks = TNumericLimits<double>::Lowest();
		uint32 NumStalledWaits = 0;
		TArray<FGuid> Bindings;
		TMap<FGuid, TMap<FName, FComponentInfo>> BindingToComponentInfoMap;
		FFrameTime StartFrame;
		FFrameTime EndFrame;
		
		EStage Stage = EStage::Gather;
		
		TArray<FComponentTask> ComponentTasks;
		std::atomic<uint32> NumComponentTasksPending = 0;
		
		uint32 NumSamples = 0;
		uint32 CurrentSampleIndex = 0;
		/** Whether Sequencer has been moved to the start of the range for the current pass's first sample. */
		bool bPassStarted = false;
		/** Why sampling cannot continue, set during the world tick for Tick to fail the bake with. */
		FString SamplingError;
		float SamplesPerSecond = 0;

		TUniquePtr<FScopedSlowTask> SlowTask;
		TUniquePtr<FEngineFixedDeltaTimeScope> FixedDeltaTimeScope;
		TUniquePtr<FSequencerSettingScope> SequencerStateScope;
		TUniquePtr<FConsoleVariableOverrideScope> ConsoleVariableOverrideScope;
		TUniquePtr<FWorldTickEndDelegateScope> WorldTickEndDelegateScope;

		FDelegateHandle OnEndFrameDelegateHandle;

		FOnBakeComplete OnComplete;
		TFunction<bool()> ShouldCancel;
		bool bCancelRequested = false;

		TMap<TWeakObjectPtr<USkeletalMeshComponent>, TUniquePtr<FSkeletalMeshComponentSettingScope>> GatherStageComponentSettingScopes;

		bool IsSequencerPlaying();
		void MoveSequencerToStart();
		void PlaySequencerForwards();
		
		void UpdateGatherProgress();
		void UpdateBakeProgress();
		void TickProgress();
	};

	/** Error is taken by value: callers may pass a string owned by the task this destroys. */
	void EndTask(UGeometryCache* GeometryCache, FString Error, bool bCanceled = false);

	FCriticalSection CurrentBakeTaskLifeTimeCriticalSection;
	TUniquePtr<FBakeTask> CurrentBakeTask;
	uint32 LastBakeId = 0;
};




