// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "Channels/MovieSceneAudioTriggerChannel.h"
#include "Channels/MovieSceneStringChannel.h"
#include "KimodoPoseGenerator.generated.h"

#define UE_API KIMODO_API

class UAnimGenOfflineTrajectoryGenerator;
class UAnimGenOfflineGeneratorSection;
class UMovieScene;


// The Kimodo model that acts as generator inside the AnimGenOffline system.
UCLASS(MinimalAPI, BlueprintType, DisplayName="Kimodo")
class UKimodoPoseGenerator final : public UAnimGenOfflinePoseGenerator
{
	GENERATED_BODY()

public:
	//~ Begin UObject overrides.
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject overrides.

	//~ Begin UAnimGenOfflinePoseGenerator overrides.
	virtual void AnalyzeWarnings(const UAnimGenOfflineGeneratorSection& Section, TArray<FAnimGenOfflineGenerationWarning>& OutWarnings) const override;
	virtual void RegisterChannels(FMovieSceneChannelProxyData& Channels) override;
	virtual int32 GetPriority() const override;
	virtual bool GetSupportsTargetPoses() const override;
	virtual FMovieSceneAudioTriggerChannel* GetTargetPoseChannel() override;
	virtual FMovieSceneAudioTriggerChannel* GetTargetTransformChannel() override;
	virtual bool GetUsesTargetTransforms() const override;
	virtual bool GetSupportsMovementSource() const override;
	virtual bool GetSupportsTrajectoryDrivenActor() const override;
	virtual bool GetSupportsEndEffectorTargets() const override;
	virtual FMovieSceneAudioTriggerChannel* GetEffectorTargetChannel(EAnimGenOfflineEffector Effector) override;
	virtual FName GetEffectorBoneName(EAnimGenOfflineEffector Effector) const override;
	virtual TConstArrayView<FAnimGenOfflineRetargetChainPatch> GetRetargetChainPatches() const override;
	virtual FFrameRate GetModelFrameRate() const override;
	virtual FVector GetModelFacingAxis() const override;
	virtual bool GetSupportsQualityLevels() const override;
	virtual FSoftObjectPath GetControlRigAssetPath() const override;
	virtual FSoftObjectPath GetGenerationSkeletalMeshPath() const override;
	virtual FString* GetAnimDescriptionText() override;
	virtual FMovieSceneStringChannel* GetAnimDescriptionKeys() override;
	virtual const TCHAR* GetDefaultAnimDescription() const override;
	virtual int32 GetMaxAnimDescriptionSegmentFrames() const override;
	//~ End UAnimGenOfflinePoseGenerator overrides.

	// The most keys of the full body target channel or of one end effector channel that may lie in one prompt segment before the
	// generated animation degrades. Each channel and segment counts on its own, and one above it gets a warning.
	static constexpr int32 MaxTargetKeysPerChannel = 20;

	// The most model frames one prompt segment should span, because the quality degrades heavily beyond it. Longer segments are split.
	static constexpr int32 MaxPromptSegmentFrames = 300;

	// Reflection name of the property that holds how many variations one generation makes.
	UE_API static FName GetNumVariationsPropertyName();

	// Reflection name of the property that holds the random seed.
	UE_API static FName GetRandomSeedPropertyName();

	void SetQualityMode(EAnimGenOfflineQualityMode NewQualityMode);
	void SetQualityLevel(EAnimGenOfflineQualityLevel NewQualityLevel);
	void SetRandomSeed(int32 Seed);
	void SetNumVariations(int32 InNumVariations);
	void SetPostProcessing(bool bApply);
	void SetRootMargin(float Margin);
	void SetFootContactThreshold(float Threshold);
	void SetDiffusionSteps(int32 NumSteps);
	void SetEnableCfg(bool bEnable);
	void SetCfgTextWeight(float Weight);
	void SetCfgConstraintWeight(float Weight);
	void SetTransitionFrames(int32 NumFrames);
	void SetTransitionOverlapFraction(float Fraction);

	EAnimGenOfflineQualityMode GetQualityMode() const;
	EAnimGenOfflineQualityLevel GetQualityLevel() const;
	int32 GetRandomSeed() const;
	int32 GetNumVariations() const;
	bool GetPostProcessing() const;
	float GetRootMargin() const;
	float GetFootContactThreshold() const;
	int32 GetDiffusionSteps() const;
	bool GetEnableCfg() const;
	float GetCfgTextWeight() const;
	float GetCfgConstraintWeight() const;
	int32 GetTransitionFrames() const;
	float GetTransitionOverlapFraction() const;

private:
	// The warnings about the length of the section, its variations, its prompt segments and post processing.
	void AnalyzeLengthWarnings(const UAnimGenOfflineGeneratorSection& Section, TArray<FAnimGenOfflineGenerationWarning>& OutWarnings) const;

	// One warning for each full body or end effector target channel with more keys in one prompt segment than MaxTargetKeysPerChannel.
	void AnalyzeTargetKeyWarnings(const UAnimGenOfflineGeneratorSection& Section, TArray<FAnimGenOfflineGenerationWarning>& OutWarnings) const;

	// Writes the values of the active preset quality level into the driven properties,
	// so their read only rows show what the generator will actually use.
	void ApplyQualityPreset();

	// The random seed to use. The same seed with the same settings reproduces the same batch of
	// animations, one per requested variation. Changing the seed produces a fresh batch.
	UPROPERTY(EditAnywhere, Category="")
	int32 RandomSeed = 777;

	// Hard cap on variations per batched diffusion call. UHT metadata cannot reference it, so the
	// ClampMax below, kimodo_generate.KIMODO_MAX_VARIATIONS, the worker transport's MaxVariations in
	// AnimGenOfflineWorkerProcess.cpp, and the details panel's MaxVariationButtons in
	// AnimGenOfflineGeneratorSectionDetails.cpp all carry the same value and must change together.
	static constexpr int32 MaxNumVariations = 8;

	// Number of variations generated per request in one batched diffusion call. More variations cost
	// more VRAM and time. A batch whose variations times section frames exceeds the worker's frame
	// budget is reduced at submit with a warning, generating fewer variations than requested.
	UPROPERTY(EditAnywhere, Category="", DisplayName="Variations", meta=(ClampMin="1", ClampMax="8"))
	int32 NumVariations = 1;

	// Controls whether a preset quality level configures the generation quality, or
	// whether properties such as the diffusion steps are set manually.
	UPROPERTY(EditAnywhere, Category="")
	EAnimGenOfflineQualityMode QualityMode = EAnimGenOfflineQualityMode::QualityLevel;

	// The preset generation quality level. Higher levels run more diffusion steps,
	// improving quality at the cost of longer generation times.
	UPROPERTY(EditAnywhere, Category="", meta=(SegmentedDisplay="true",
		EditCondition="QualityMode == EAnimGenOfflineQualityMode::QualityLevel", EditConditionHides))
	EAnimGenOfflineQualityLevel QualityLevel = EAnimGenOfflineQualityLevel::Medium;

	// Overrides the Anim Description channel with a single static prompt. Leave empty to use the
	// keyframed channel. If both this and the channel are empty, "Neutral Locomotion" is used.
	UPROPERTY(EditAnywhere, Category="", meta = (MultiLine = "true", NoResetToDefault))
	FString AnimDescriptionOverride;

	// Apply post processing at keyframes? Pins keyframe positions and rotations from target-pose
	// constraints and resolves foot contacts. When disabled, returns the diffusion's raw output.
	// Driven by the quality level preset unless the mode is set to Override.
	UPROPERTY(EditAnywhere, Category="Post Processing", meta=(EditCondition="QualityMode == EAnimGenOfflineQualityMode::Override"))
	bool bPostProcessing = true;

	// Horizontal margin (in meters) for root-position correction. Zero pins exactly, larger values
	// allow more sway. Target-pose keyframes always pin exactly regardless of this value.
	UPROPERTY(EditAnywhere, Category="Post Processing", meta=(ClampMin="0.0", ClampMax="0.5",
		EditCondition="bPostProcessing && QualityMode == EAnimGenOfflineQualityMode::Override"))
	float RootMargin = 0.04f;

	// Confidence above which a predicted foot contact counts as planted, driving the contact debug markers
	// and the foot pinning in post processing. Capped below one, at one no contact could ever plant.
	UPROPERTY(EditAnywhere, Category="Post Processing", meta=(ClampMin="0.0", ClampMax="0.99"))
	float FootContactThreshold = 0.5f;

	UPROPERTY()
	bool bFollowSequencerTrajectory_DEPRECATED = true;

	// Number of DDIM denoising steps used by the diffusion model. More steps yield higher quality
	// at the cost of generation time. Driven by the quality level preset unless the mode is set to Override.
	UPROPERTY(EditAnywhere, Category="", meta=(ClampMin="20", ClampMax="100",
		EditCondition="QualityMode == EAnimGenOfflineQualityMode::Override"))
	int32 DiffusionSteps = 50;

	// Enable Classifier-Free Guidance. Enabled uses "separated" mode (3 denoiser passes per step,
	// scales text and constraint guidance). Disabled uses "nocfg" (1 pass, faster but weaker).
	// Driven by the quality level preset unless the mode is set to Override.
	UPROPERTY(EditAnywhere, Category="Classifier-Free Guidance", meta=(DisplayName="Enabled",
		EditCondition="QualityMode == EAnimGenOfflineQualityMode::Override"))
	bool bEnableCfg = true;

	// CFG text guidance weight. Higher pushes the output closer to the text prompt, lower gives the
	// model more freedom.
	UPROPERTY(EditAnywhere, Category="Classifier-Free Guidance", meta=(ClampMin="0.0", ClampMax="5.0",
		EditCondition="bEnableCfg && QualityMode == EAnimGenOfflineQualityMode::Override"))
	float CfgTextWeight = 2.0f;

	// CFG constraint guidance weight. Higher pushes the output closer to the kinematic constraints
	// (trajectory, target poses), lower lets the model deviate.
	UPROPERTY(EditAnywhere, Category="Classifier-Free Guidance", meta=(ClampMin="0.0", ClampMax="5.0",
		EditCondition="bEnableCfg && QualityMode == EAnimGenOfflineQualityMode::Override"))
	float CfgConstraintWeight = 2.0f;

	// Number of frames blended between consecutive prompt segments. Only applies when the Anim
	// Description channel holds two or more keys and Anim Description Override is empty.
	UPROPERTY(EditAnywhere, Category="Multi-Prompt Transitions", meta=(ClampMin="0", ClampMax="30"))
	int32 TransitionFrames = 5;

	// Fraction of the previous segment additionally shared into the transition window. Only applies
	// when the Anim Description channel holds two or more keys and Anim Description Override is empty.
	UPROPERTY(EditAnywhere, Category="Multi-Prompt Transitions", AdvancedDisplay, meta=(ClampMin="0.0", ClampMax="0.5"))
	float TransitionOverlapFraction = 0.1f;

	// The animation description channel.
	UPROPERTY()
	FMovieSceneStringChannel AnimDescriptionChannel;

	// Each key on this channel marks a frame to sample as a pose constraint for the generator.
	UPROPERTY()
	FMovieSceneAudioTriggerChannel TargetPoseChannel;

	// Each key marks a frame to sample the actor's world transform as a 2D position + yaw
	// constraint. Only consulted when MovementSource is GeneratedAnimation.
	UPROPERTY()
	FMovieSceneAudioTriggerChannel TargetTransformChannel;

	// Each key marks a frame where only this effector is constrained, leaving the model free to resolve
	// the rest of the body. Keys on several of these channels at one frame constrain several effectors.
	UPROPERTY()
	FMovieSceneAudioTriggerChannel LeftHandTargetChannel;

	UPROPERTY()
	FMovieSceneAudioTriggerChannel RightHandTargetChannel;

	UPROPERTY()
	FMovieSceneAudioTriggerChannel LeftFootTargetChannel;

	UPROPERTY()
	FMovieSceneAudioTriggerChannel RightFootTargetChannel;

	// Constrains the pelvis position and rotation, a stronger pin than the 2D target transform.
	UPROPERTY()
	FMovieSceneAudioTriggerChannel HipsTargetChannel;
};

#undef UE_API
