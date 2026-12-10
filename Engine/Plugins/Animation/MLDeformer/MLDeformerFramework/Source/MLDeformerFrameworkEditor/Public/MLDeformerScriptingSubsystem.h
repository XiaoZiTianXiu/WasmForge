// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/Ticker.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "UObject/WeakObjectPtr.h"
#include "MLDeformerScriptingSubsystem.generated.h"

#define UE_API MLDEFORMERFRAMEWORKEDITOR_API

struct FMLDeformerTrainingControl;
class AActor;
class UMLDeformerAsset;
class UMLDeformerComponent;
class UMLDeformerModel;
class UMLDeformerTrainingDataProcessorSettings;
class UAsyncFunctionResultString;
class USkeletalMeshComponent;

namespace UE::MLDeformer
{
	struct FMLDeformerEvaluation;
	class FMLDeformerEditorModel;
	class FMLDeformerEditorToolkit;
}

/**
 * Authors, validates, trains, inspects and evaluates ML Deformer assets (UMLDeformerAsset) for Python and AI agents.
 *
 * Canonical workflow: CreateAsset (choose the model type by name, see ListModelTypes) -> ApplyConfiguration with a JSON object
 * of model and viz settings -> AddAnimatedBones -> Validate until "is_ready_for_training" is true -> Train or StartTraining
 * plus GetJobStatus -> GetMemoryStats, StartRuntimeProfile, EvaluateAgainstGroundTruth, ReadDeformedMesh for numerical evidence.
 *
 * Every function returns compact JSON text (or a bool/object) and raises a script error prefixed "[Code:Argument]" on invalid
 * input, so Python gets an exception and AI tools get an error result. Operations that need the asset editor (training,
 * validation, rebuilds, profiling, evaluation) open it internally when it is not open yet; no UI interaction is required.
 * Any function that needs the asset editor raises a NotSupported error in a commandlet or other headless run. Asset
 * creation, model access, configuration and deformer graph functions work without the editor UI.
 * Training is synchronous on the game thread; StartTraining defers it to the next tick and reports through GetJobStatus.
 *
 * Every function is both PythonCallable and an MCP tool (AICallable), registered with the toolset registry when it is loaded.
 */
UCLASS(MinimalAPI)
class UMLDeformerScriptingSubsystem : public UEditorSubsystem, public IToolsetProvider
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

	/** Lists the registered ML Deformer model types as JSON: class name, class path and whether the type supports Global mode only. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString ListModelTypes();

	/** Versioned signatures, units, plugin availability and optional asset setting schemas and readiness diagnostics. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetCapabilities(UMLDeformerAsset* Asset = nullptr);

	/** Creates a new ML Deformer asset with the given model type (for example "NeuralMorphModel" or "DetailPoseModel") and returns it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "ML Deformer")
	UE_API UMLDeformerAsset* CreateAsset(const FString& PackagePath, const FString& AssetName, const FString& ModelTypeName);

	/** Replaces the asset's model with a new model of the given type, copying the common settings. Trained data is discarded. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "ML Deformer")
	UE_API bool SetModelType(UMLDeformerAsset* Asset, const FString& ModelTypeName);

	/** Returns the asset's model object, whose editable properties can be read and written like any other object. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API UMLDeformerModel* GetModel(UMLDeformerAsset* Asset);

	/** Returns every user-facing setting of the model and its visualization settings as JSON, generated data excluded. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetConfiguration(UMLDeformerAsset* Asset);

	/** Separates stored runtime input info from current configured and effective editor inputs, including ordered differences. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetTrainingInputInfo(UMLDeformerAsset* Asset);

	/** Refresh compatible live PIE sources with actor paths, world paths, instance IDs and network modes. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString ListDebugSources(UMLDeformerAsset* Asset);

	/** Select a compatible PIE actor through the native debug path. Pass nullptr to restore normal preview playback. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "ML Deformer")
	UE_API FString SetDebugSource(UMLDeformerAsset* Asset, AActor* Actor);

	/** Refresh stale source selection and read current component-space poses, visibility and offsets without advancing animation. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetDebugSourceState(UMLDeformerAsset* Asset);

	/** Applies a JSON object of model settings (property names as keys, optional "viz_settings" sub-object) in one edit and reports the result. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "ML Deformer")
	UE_API FString ApplyConfiguration(UMLDeformerAsset* Asset, const FString& JsonConfig);

	/** Adds the bones animated by the enabled training animations to the network input bone list and returns the resulting list as JSON. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "ML Deformer")
	UE_API FString AddAnimatedBones(UMLDeformerAsset* Asset);

	/** Returns training readiness and input, group and visualization diagnostics with stable codes and property paths as JSON.
	 * Visualization warnings do not affect training readiness. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString Validate(UMLDeformerAsset* Asset);

	/** Refreshes runtime compatibility and reports component setup, current execution gates and diagnostics without running inference. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString ValidateComponent(UMLDeformerComponent* Component);

	/** Reads registered external morph set IDs, resources and paged CPU weight snapshots. LOD -1 selects all stored LODs without advancing playback. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetExternalMorphSets(USkeletalMeshComponent* Component, int32 LOD = -1, int32 StartMorph = 0, int32 MaxMorphs = 64);

	/** Replaces authoring bone and group masks with generated defaults, using an explicit hierarchy depth. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "ML Deformer")
	UE_API FString RegenerateDefaultMasks(UMLDeformerAsset* Asset, int32 HierarchyDepth = 1);

	/** Trains the asset synchronously with dialogs suppressed, optionally saves it, and returns the explicit result as JSON. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString Train(UMLDeformerAsset* Asset, bool bSaveAfterTraining);

	/** Schedules training on the next editor tick and returns a job id for GetJobStatus. Training itself still blocks the game thread. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString StartTraining(UMLDeformerAsset* Asset, bool bSaveAfterTraining);
	/** Options: cancellation_policy (Discard or KeepUsable), save_after_training and optional cancel_after_iterations. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString StartTrainingWithOptions(UMLDeformerAsset* Asset, const FString& JsonOptions);

	/** Requests cancellation. A returned cancel_path also accepts an empty file from a host while the game thread is busy. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString CancelTraining(const FString& JobId);


	/** Await completion of the Training Data Processor without dialogs. Snapshots settings, overwrites the configured output, and optionally saves it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API UAsyncFunctionResultString* GenerateTrainingData(UMLDeformerAsset* Asset, bool bSaveOutput = false);

	/** Creates settings on first use. Edit the returned object's properties and save the owning asset to persist them. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "ML Deformer")
	UE_API UMLDeformerTrainingDataProcessorSettings* GetOrCreateTrainingDataSettings(UMLDeformerAsset* Asset);

	/** Reads current authoring masks in render LOD0 order with imported indices. InputType: global, bone, curve, bone_group or curve_group.
	 * Returns up to 4096 input, global and effective weights per call. Stored trained masks and model outputs are not read. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString ReadMaskWeights(
		UMLDeformerAsset* Asset,
		FName InputType,
		FName InputName,
		int32 StartVertex = 0,
		int32 MaxVertices = 256);

	/** Returns the state and result of a job started by StartTraining or StartRuntimeProfile as JSON. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetJobStatus(const FString& JobId);

	/** Refreshes and returns the editor's memory estimates in bytes: main, GPU, cooked, uncooked and compressed/uncompressed morph data. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetMemoryStats(UMLDeformerAsset* Asset);

	/** Reports logical RHI sizes for shared external morphs and the vertex map, plus optional component outputs. Excludes physical residency. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetGPUMemoryStats(UMLDeformerAsset* Asset, USkeletalMeshComponent* Component = nullptr);

	/** Returns the asset editor's live CPU tick counters of the test ML Deformer component in microseconds, with sample counts. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetRuntimeStats(UMLDeformerAsset* Asset);

	/** Returns the tracked preview's active count, total, percentage, effective LOD and actual magnitude threshold without advancing playback. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetMorphActivityStats(UMLDeformerAsset* Asset);

	/** Reads stored mesh local deltas in centimeters with paired render/imported indices and debug mask scaling. Only LOD0 is supported. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString ReadMorphTargetDeltas(
		UMLDeformerAsset* Asset,
		int32 MorphTargetIndex,
		int32 LOD = 0,
		int32 StartVertex = 0,
		int32 MaxVertices = 256);

	/** Profiles fixed animation steps with playback paused, excluding warmup. Returns a job id. At most 1000000 total steps are allowed. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString StartRuntimeProfile(UMLDeformerAsset* Asset, const FString& AnimSequencePath, int32 WarmupFrames, int32 SampleFrames);

	/** Rebuilds the engine morph targets from the stored deltas with the current compression settings, without retraining. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString RebuildMorphTargets(UMLDeformerAsset* Asset);

	/** Evaluates the trained model against a ground truth geometry cache over a frame range and returns error statistics as JSON. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString EvaluateAgainstGroundTruth(UMLDeformerAsset* Asset, const FString& AnimSequencePath, const FString& GeometryCachePath, int32 StartFrame, int32 EndFrame, int32 MaxOutliers);

	/** Returns the asset's preview deformer graph path, or an empty string when none is set. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "ML Deformer")
	UE_API FString GetDeformerGraph(UMLDeformerAsset* Asset);

	/** Sets the asset's preview deformer graph by asset path. An empty path clears it. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "ML Deformer")
	UE_API bool SetDeformerGraph(UMLDeformerAsset* Asset, const FString& DeformerGraphPath);

	/** Reads back the GPU deformed positions and normals of a skeletal mesh component and returns statistics; optionally writes raw floats to a file.
	 * The component must be drawn in a viewport for its skinning and deformer output to be current, which was_recently_rendered reports. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString ReadDeformedMesh(USkeletalMeshComponent* Component, const FString& OutputFilePath);
	/** Options: animation, frame, lod, weight, output_file, optional deformer_graph and animation_data (raw or compressed, default compressed). Owns an offscreen scene until fresh GPU output is read. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString StartEvaluation(UMLDeformerAsset* Asset, const FString& JsonOptions);

	/** Cancels an offscreen evaluation and releases its scene without writing output. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString CancelEvaluation(const FString& JobId);


	/** Waits for a new rendered frame before reading component output. Poll GetJobStatus. Fails after 10 seconds without rendering. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString StartDeformedMeshReadback(USkeletalMeshComponent* Component, const FString& OutputFilePath);

	/** Poses the asset editor's ML deformed preview actor at a frame of an animation and reads back its deformed positions and normals. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString ReadPreviewDeformedMesh(UMLDeformerAsset* Asset, const FString& AnimSequencePath, int32 Frame, const FString& OutputFilePath);

	/** Writes aligned ground truth in LOD0 render-vertex order for comparison with GPU output. Fails on incomplete mapping. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Execute"), Category = "ML Deformer")
	UE_API FString ReadGroundTruthPositions(
		UMLDeformerAsset* Asset,
		const FString& GeometryCachePath,
		int32 Frame,
		const FString& OutputFilePath);

private:
	struct FJob
	{
		TSharedPtr<UE::MLDeformer::FMLDeformerEvaluation> Evaluation;
		TSharedPtr<FMLDeformerTrainingControl> TrainingControl;
		FString Type;
		FString Status;
		double StartTime = 0.0;
		double EndTime = 0.0;
		FString ResultJson;
		TWeakObjectPtr<UMLDeformerAsset> Asset;
		bool bSaveAfterTraining = false;
		int32 WarmupFrames = 0;
		int32 SampleFrames = 0;
		int32 FramesSeen = 0;
		int32 Frame = 0;
		uint64 PoseFrameCounter = 0;
		float RenderStampBaseline = -1.0f;
		bool bRenderStampSettled = false;
		bool bPreviewPoseApplied = false;
		TArray<double> SamplesMicroseconds;
		FTSTicker::FDelegateHandle TickerHandle;
	};

	UE::MLDeformer::FMLDeformerEditorModel* GetOrOpenEditorModel(UMLDeformerAsset* Asset, UE::MLDeformer::FMLDeformerEditorToolkit** OutToolkit);
	FString RunTrainingNow(UMLDeformerAsset* Asset, bool bSaveAfterTraining, TSharedPtr<FMLDeformerTrainingControl> Control = nullptr);
	bool TickEvaluation(float DeltaTime, FString JobId);
	bool TickRuntimeProfile(float DeltaTime, FString JobId);
	FString NewJobId();
	void PushUnthrottledEditor();
	void PopUnthrottledEditor();

	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
	TMap<FString, FJob> Jobs;
	int32 NextJobNumber = 1;
	int32 UnthrottledEditorRequests = 0;
	bool bSavedThrottleCPUWhenNotForeground = true;
};

#undef UE_API
