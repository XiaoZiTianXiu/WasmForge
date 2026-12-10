// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "MLDeformerGeomCacheEditorModel.h"
#include "MLDeformerGeomCacheSampler.h"
#include "MLDeformerEditorActor.h"
#include "MLDeformerMasking.h"
#include "Rendering/ColorVertexBuffer.h"

#define UE_API MLDEFORMERFRAMEWORKEDITOR_API

class UMLDeformerMorphModel;
class UMLDeformerMorphModelVizSettings;

namespace UE::MLDeformer
{
	/** A game thread snapshot of the tracked preview instance's own morph set. */
	struct FMorphActivityStats
	{
		int32 ActiveCount = 0;
		int32 TotalCount = 0;
		int32 EffectiveLOD = INDEX_NONE;
		float ActivityThreshold = 0.0f;
		double Percentage = 100.0;
		FString ComponentPath;
		FString AnimationPath;
		float AnimationTime = 0.0f;
		bool bIsPlaying = false;
		FString ErrorCode;
		FString Error;
	};

	/** A LOD0 render vertex with its stored imported delta and current debug interpretation. */
	struct FMorphTargetDeltaSample
	{
		int32 ImportedVertexIndex = INDEX_NONE;
		FVector3f PositionDelta = FVector3f::ZeroVector;
		FVector3f DebugPositionDelta = FVector3f::ZeroVector;
		float InputMaskWeight = 0.0f;
		bool bDebugIncluded = false;
	};

	/** Bounded readback of stored LOD0 deltas, before compression or skinning. */
	struct FMorphTargetDeltaPage
	{
		TArray<FMorphTargetDeltaSample> Vertices;
		int32 NumRenderVertices = 0;
		int32 NumImportedVertices = 0;
		int32 NumStoredTargets = 0;
		float DeltaZeroThreshold = 0.0f;
	};

	/**
	 * The editor model related to the runtime UMLDeformerMorphModel class, or models inherited from that.
	 */
	class FMLDeformerMorphModelEditorModel
		: public FMLDeformerGeomCacheEditorModel
	{
	public:
		// We need to implement this static MakeInstance method.
		static UE_API FMLDeformerEditorModel* MakeInstance();

		// FGCObject overrides.
		virtual FString GetReferencerName() const override { return TEXT("FMLDeformerMorphModelEditorModel"); }
		// ~END FGCObject overrides.

		// FMLDeformerEditorModel overrides.
		UE_API virtual void CopyBaseSettingsFromModel(const FMLDeformerEditorModel* SourceEditorModel) override;
		UE_API virtual void Render(const FSceneView* View, FViewport* Viewport, FPrimitiveDrawInterface* PDI) override;
		UE_API virtual void OnPropertyChanged(FPropertyChangedEvent& PropertyChangedEvent) override;
		UE_API virtual FString GetHeatMapDeformerGraphPath() const override;
		UE_API virtual FString GetHeatMapDeformerGraphDualQuatPath() const override;
		UE_API virtual void OnPreTraining() override;
		UE_API virtual void OnPostTraining(ETrainingResult TrainingResult, bool bUsePartiallyTrainedWhenAborted) override;
		UE_API virtual void OnMaxNumLODsChanged() override;
		UE_API virtual void OnObjectModified(UObject* Object) override;
		// ~END FMLDeformerEditorModel overrides.

		/**
		 * Returns whether this model supports morph output weight clamping or not.
		 * This is used to make sure the morph target weights are within valid ranges.
		 * Some models might choose not to do this, because they might already clamp input values.
		 * When this returns false, the "Clamp morph weights" option in the UI will also be hidden.
		 * @return Returns true when the model supports morph weight clamping, otherwise false is returned.
		 */
		virtual bool IsMorphWeightClampingSupported() const		{ return true; }

		/**
		 * Get the mask buffer for a given morph target.
		 * @param MorphTargetIndex The morph target index, excluding the first 'means' morph target that we always have, so 0 would mean the actual first real morph target.
		 */
		UE_API virtual const TArrayView<const float> GetMaskForMorphTarget(int32 MorphTargetIndex) const;

		/**
		 * Check if input masking is supported in this model.
		 * This allows bones and curves to specify a given mask. These masks can be used during training.
		 * On default this is disabled.
		 * @return Returns true if supported, or false otherwise.
		 */
		UE_API virtual bool IsInputMaskingSupported() const;

		/** Reads one current authoring mask in imported LOD0 vertex order. InputType is bone, curve, bone_group or curve_group. */
		UE_API virtual bool GetCurrentInputMaskWeights(FName InputType, FName InputName, TArray<float>& OutWeights, FString& OutError);

		/** Reads the current global mask in render LOD0 vertex order, including inversion, with the corresponding imported vertex indices. */
		UE_API bool GetCurrentGlobalMaskWeights(TArray<float>& OutWeights, TArray<int32>& OutVertexMap, FString& OutError) const;

		/** Reads the current preview without advancing playback. Missing resources return an explicit error in OutStats.
		 * bIncludeSamplingContext includes component and animation paths, playback time and playback state. */
		UE_API bool GetMorphActivityStats(FMorphActivityStats& OutStats, bool bIncludeSamplingContext = true) const;

		/** Validates a stored target and its debug mask before exposing read only imported vertex views. */
		UE_API bool GetMorphTargetDeltaData(
			int32 MorphTargetIndex,
			TConstArrayView<FVector3f>& OutDeltas,
			TConstArrayView<float>& OutMask,
			FString& OutError) const;

		/** Reads at most 4096 render vertices. Unmapped entries retain INDEX_NONE and zero values. */
		UE_API bool GetMorphTargetDeltaPage(
			int32 MorphTargetIndex,
			int32 StartVertex,
			int32 MaxVertices,
			FMorphTargetDeltaPage& OutPage,
			FString& OutError) const;

		/** Fills ItemMaskBuffer with Value. The buffer must contain Model->GetNumBaseMeshVerts() entries. */
		UE_API void FillMaskValues(TArrayView<float> ItemMaskBuffer, float Value) const;

		/**
		 * Add bone influences to the mask.
		 * Every vertex that is linked to the specified bone will write its skinning weight to the mask buffer.
		 * @param SkeletonBoneIndex The bone index inside our reference skeleton.
		 * @param MaskBuffer The mask buffer to write to.
		 */
		UE_API void ApplyBoneToMask(int32 SkeletonBoneIndex, TArrayView<float> MaskBuffer);

		/** Appends the bone and up to MaxHierarchyDepth ancestors to OutBonesAdded, without duplicate indices.
		 * CurHierarchyDepth tracks the distance from the starting bone. */
		UE_API void RecursiveAddBoneToMaskUpwards(const FReferenceSkeleton& RefSkel, int32 SkeletonBoneIndex, int32 MaxHierarchyDepth, TArray<int32>& OutBonesAdded, int32 CurHierarchyDepth = 0);

		/** Appends the bone and descendants within MaxHierarchyDepth to OutBonesAdded, without duplicate indices.
		 * CurHierarchyDepth tracks the distance from the starting bone. */
		UE_API void RecursiveAddBoneToMaskDownwards(const FReferenceSkeleton& RefSkel, int32 SkeletonBoneIndex, int32 MaxHierarchyDepth, TArray<int32>& OutBonesAdded, int32 CurHierarchyDepth = 0);

		/**
		 * Apply the mask info to the mask buffer of floats.
		 * @param SkeletalMesh The skeletal mesh that the mask relates to.
		 * @param MaskInfo The mask info object to apply to the float mask buffer.
		 * @param ItemMaskBuffer The mask buffer for this item. This should be an array view of size NumBaseMeshVerts.
		 */
		UE_API void ApplyMaskInfoToBuffer(const USkeletalMesh* SkeletalMesh, const FMLDeformerMaskInfo& MaskInfo, TArrayView<float> ItemMaskBuffer);

		/**
		 * Apply a generated mask to a specific vertex attribute.
		 * This copy the generated values one to one to the vertex attribute, but it applies some scaling to the attributes to give better results.
		 * If we don't do this scaling then the values often look too small and the vertex attribute visually looks very light, rather than clearly defining the area.
		 * This will also ensure the mask gets generated, even if the MaskInfo masking mode is set to something non-generated.
		 * @param SkeletalMesh The skeletal mesh that the vertex attribute is on.
		 * @param MaskInfo The mask info object that we generate the mask from.
		 * @param AttributeRef The output vertex attributes to write to.
		 */
		UE_API void ApplyGeneratedMaskToVertexAttributes(USkeletalMesh* SkeletalMesh, FMLDeformerMaskInfo& MaskInfo, TVertexAttributesRef<float> AttributeRef);

		// Helpers.
		UE_API UMLDeformerMorphModel* GetMorphModel() const;
		UE_API UMLDeformerMorphModelVizSettings* GetMorphModelVizSettings() const;

		/** Rebuild the engine morph targets from the stored morph target deltas using the current compression settings. */
		UE_API void RebuildEngineMorphTargets();

	protected:
		UE_API void TransferMorphTargets(TArray<UMorphTarget*> MorphTargetsLODZero);

		/** Creates and compresses morph targets from concatenated deltas.
		 * Each target contains Model->GetNumBaseMeshVerts() vectors in imported LOD0 vertex order. */
		UE_API virtual void InitEngineMorphTargets(const TArray<FVector3f>& Deltas);

		/**
		 * Clamp the current morph target number inside the visualization settings to a valid range.
		 * This won't let the number of the morph target that we are visualizing go above the total number of morph targets.
		 */
		UE_API void ClampMorphTargetNumber();

		/**
		 * Update the morph target error values. This assigns an error value for each morph target.
		 * Internally this calls SetMorphTargetsErrorOrder to set the actual order and errors.
		 * @param MorphTargets The morph targets to calculate the errors and order for.
		 */
		UE_API void UpdateMorphErrorValues(TArrayView<UMorphTarget*> MorphTargets);

		/** Calculates imported vertex delta normals for one target from base positions and normals.
		 * Uses input and supplied global mask weights and resizes OutDeltaNormals. */
		UE_API virtual void CalcMorphTargetNormals(
			int32 LOD,
			const USkeletalMesh* SkelMesh,
			int32 MorphTargetIndex,
			const TArrayView<const FVector3f> Deltas,
			const TArrayView<const FVector3f> BaseVertexPositions,
			const TArrayView<const FVector3f> BaseNormals,
			const TArrayView<const int32> ImportedVertexToRenderVertexMapping,
			const FColorVertexBuffer& ColorBuffer,
			EMLDeformerMaskChannel MaskChannel,
			bool bInvertGlobalMaskChannel,
			const TArray<float>& GlobalMaskWeights,
			TArray<FVector3f>& OutDeltaNormals);

		/** Draws stored target deltas with the same imported vertex mask and threshold interpretation used by numerical readback. */
		UE_API void DebugDrawMorphTarget(FPrimitiveDrawInterface* PDI, int32 MorphTargetIndex, const FVector& DrawOffset);

		/** Zero all deltas with a length equal to, or smaller than the threshold value. */
		UE_API void ZeroDeltasByLengthThreshold(TArray<FVector3f>& Deltas, float Threshold);

		/** Generates engine morph targets from concatenated imported vertex deltas and input and global masks.
		 * Resets OutMorphTargets and includes scaled position deltas with length at least DeltaThreshold. */
		UE_API void CreateMorphTargets(
			TArray<UMorphTarget*>& OutMorphTargets,
			const TArray<FVector3f>& Deltas,
			const FString& NamePrefix = TEXT("MorphTarget_"),
			int32 LOD = 0,
			float DeltaThreshold = 0.01f,
			bool bIncludeNormals=false,
			const EMLDeformerMaskChannel MaskChannel = EMLDeformerMaskChannel::Disabled,
			bool bInvertMaskChannel = false);

		/** 
		 * Compress morph targets into GPU based morph buffers.
		 * @param OutMorphBuffers The output compressed GPU based morph buffers. If this buffer is already initialized it will be released first.
		 * @param MorphTargets The morph targets to compress into GPU friendly buffers.
		 * @param LOD The LOD index to generate the morphs for.
		 * @param MorphErrorTolerance The error tolerance for the delta compression, in cm. Higher values compress better but can result in artifacts.
		 */
		UE_API void CompressMorphTargets(FMorphTargetVertexInfoBuffers& OutMorphBuffers, const TArray<UMorphTarget*>& MorphTargets, int32 LOD = 0, float MorphErrorTolerance = 0.01f);

		/**
		 * Calculate the normals for each vertex, given the triangle data and positions.
		 * It computes this by summing up the face normals for each vertex using that face, and normalizing them at the end.
		 * @param VertexPositions The buffer with vertex positions. This is the size of the number of imported vertices.
		 * @param IndexArray The index buffer, which contains NumTriangles * 3 number of integers.
		 * @param VertexMap For each render vertex, an imported vertex number. For example, for a cube these indices go from 0..7.
		 * @param OutNormals The array that will contain the normals. This will automatically be resized internally by this method.
		 */
		UE_API void CalcVertexNormals(TArrayView<const FVector3f> VertexPositions, TArrayView<const uint32> IndexArray, TArrayView<const int32> VertexMap, TArray<FVector3f>& OutNormals) const;

		/** Scales position by both masks and normal by the global mask.
		 * Returns true when the scaled position length is at least DeltaThreshold. */
		UE_API bool ProcessVertexDelta(FVector3f& OutScaledDelta, FVector3f& OutScaledDeltaNormal, const FVector3f RawDelta, const FVector3f RawDeltaNormal, float DeltaThreshold, float MorphMaskWeight, float GlobalMaskWeight) const;

		/**
		 * Calculate the global mask weight for a specific render vertex, using a color buffer and specified mask channel settings.
		 * @param VertexMap The render vertex to import vertex map.
		 * @param ColorBuffer The color buffer which we can grab color values from, which are used to calculate the mask weight.
		 * @param MaskChannel The channel to grab the weight value from. This specifieds whether the mask is enabled and if so, from what channel (r, g, b, a) we grab the weight value.
		 * @param bInvertMaskChannel Set to true when we should invert the weight value.
		 * @return An array with a weight per render vertex. A value of 1.0 is returned when the mask channel is set to disable the mask. The return value is always between 0 and 1.
		 */
		UE_API TArray<float> CalcGlobalMaskWeights(const TArray<int32>& VertexMap, const FColorVertexBuffer& ColorBuffer, EMLDeformerMaskChannel MaskChannel, bool bInvertMaskChannel) const;

		/**
		 * Tell the editor model that we should update the mask buffer on the next Tick call.
		 */
		void SetNeedsRebuildMaskBuffer() { bNeedsRebuildMaskInfo = true; }

	protected:
		/** Backup of concatenated morph targets, with one FVector3f delta per vertex. */
		TArray<FVector3f> MorphTargetDeltasBackup;

		/** The backup of the minimum and maximum weights for each morph target. */
		TArray<FFloatInterval> MorphTargetsMinMaxWeightsBackup;

		/** The backup of the input item mask buffer. This contains all the bone and bone group masks. */
		TArray<float> InputItemMaskBufferBackup;

		/** Indicates whether we need to rebuild the mask buffer next Tick or not. */
		bool bNeedsRebuildMaskInfo = false;
	};
}	// namespace UE::MLDeformer

#undef UE_API
