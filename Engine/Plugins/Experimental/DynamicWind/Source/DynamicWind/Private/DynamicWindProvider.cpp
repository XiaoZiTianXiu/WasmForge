// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindProvider.h"
#include "DynamicWindLog.h"
#include "DynamicWindDebugView.h"
#include "DynamicWindTracksHUD.h"
#include "DynamicWindData.h"
#include "DynamicWindSkeletalData.h"
#include "Animation/Skeleton.h"
#include "Components/InstancedSkinnedMeshComponent.h"
#include "UObject/UObjectIterator.h"
#include "Engine/Texture.h"
#include "ComponentRecreateRenderStateContext.h"
#include "GlobalRenderResources.h"
#include "GlobalShader.h"
#include "SkinningSceneExtensionProxy.h"
#include "SkinningSceneExtensionInterface.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphResources.h"
#include "RenderGraphUtils.h"
#include "Engine/SkinnedAsset.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "RenderingThread.h"
#include "RenderUtils.h"
#include "ScenePrivate.h"
#include "SceneCulling/SceneCullingRenderer.h"
#include "SceneRendering.h"
#include "SceneUniformBuffer.h"
#include "RendererPrivateUtils.h"
#include "SkeletalMeshTypes.h"
#include "SkeletalRenderPublic.h"
#include "SkinningDefinitions.h"
#include "TextureResource.h"
#include "SystemTextures.h"

#if !UE_BUILD_SHIPPING
#include "Dom/JsonObject.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace
{
	// Debug telemetry: per-bone JSON dump emitted by WriteBoneDataForSkeleton when
	// `DynamicWind.LogBoneDerivation` is non-zero. Files land in <ProjectSavedDir>/DynamicWind/<AssetName>.json.
	// Useful for inspecting derived physics values (mass, inertia, frequency, damping ratio,
	// shedding scale) and sanity-checking the analyzer's mesh integration.
	namespace BoneJsonDump
	{
		inline TArray<TSharedPtr<FJsonValue>> Vec3Array(const FVector3f& V)
		{
			return {
				MakeShared<FJsonValueNumber>(V.X),
				MakeShared<FJsonValueNumber>(V.Y),
				MakeShared<FJsonValueNumber>(V.Z)
			};
		}

		const TCHAR* BoneJsonModalStatusToString(const EDynamicWindModalStatus Status)
		{
			switch (Status)
			{
			case EDynamicWindModalStatus::Valid:
				return TEXT("valid");
			case EDynamicWindModalStatus::SkeletonRoot:
				return TEXT("skeleton_root");
			case EDynamicWindModalStatus::NoAuthoredData:
				return TEXT("no_authored_data");
			case EDynamicWindModalStatus::NoAuthoredSection:
				return TEXT("no_authored_section");
			case EDynamicWindModalStatus::RadiusOutOfRange:
				return TEXT("radius_out_of_range");
			case EDynamicWindModalStatus::NoJointInertia:
				return TEXT("no_joint_inertia");
			case EDynamicWindModalStatus::FrequencyOutOfRange:
				return TEXT("frequency_out_of_range");
			case EDynamicWindModalStatus::Unavailable:
			default:
				return TEXT("unavailable");
			}
		}

		struct FBoneRecord
		{
			int32 BoneIndex = INDEX_NONE;
			FName BoneName;
			int32 ParentIndex = INDEX_NONE;
			bool bIsTrunkBone = false;
			FVector3f BindPosePosition = FVector3f::ZeroVector;
			FVector4f BindPoseRotation = FVector4f(0, 0, 0, 1);
			float MassKg = 0.0f;
			float InertiaKgM2 = 0.0f;
			float DragArea = 0.0f;
			float DragCoeff = 0.0f;
			float RotationalStiffness = 0.0f;
			float InverseEquilibriumRigidity = 0.0f;
			float Damping = 0.0f;
			float FrequencyHz = 0.0f;
			float ModalFrequencyHz = 0.0f;
			float RequestedSettlingTime = 0.0f;
			float SimulatedSettlingTime = 0.0f;
			float CurvatureGain = 1.0f;
			float EffectiveRadiusM = 0.0f;
			float ModalLengthM = 0.0f;
			float ModalJointInertiaKgM2 = 0.0f;
			float DampingRatio = 0.0f;
			EDynamicWindModalStatus ModalStatus = EDynamicWindModalStatus::Unavailable;
			bool bAuthoredChain = false;
			int32 ModalChainOrigin = INDEX_NONE;
			float MaxBendRad = 0.0f;
			float AuthoredMaxBend = 0.0f;
			float SheddingCoefficient = 0.0f;
			float FlutterFrequency = 0.0f;
			const FDynamicWindMeshBoneData* MeshBone = nullptr;
			bool bIncludeDirectionalData = false;
		};

		TSharedRef<FJsonObject> BuildBoneObject(const FBoneRecord& R)
		{
			const TArray<TSharedPtr<FJsonValue>> Rot = {
				MakeShared<FJsonValueNumber>(R.BindPoseRotation.X),
				MakeShared<FJsonValueNumber>(R.BindPoseRotation.Y),
				MakeShared<FJsonValueNumber>(R.BindPoseRotation.Z),
				MakeShared<FJsonValueNumber>(R.BindPoseRotation.W) };

			TSharedRef<FJsonObject> BoneObj = MakeShared<FJsonObject>();
			BoneObj->SetNumberField(TEXT("index"),                    R.BoneIndex);
			BoneObj->SetStringField(TEXT("name"),                     R.BoneName.ToString());
			BoneObj->SetNumberField(TEXT("parent"),                   R.ParentIndex);
			BoneObj->SetBoolField  (TEXT("is_trunk"),                 R.bIsTrunkBone);
			BoneObj->SetArrayField (TEXT("bind_pos_cm"),              Vec3Array(R.BindPosePosition));
			BoneObj->SetArrayField(TEXT("bind_rot_quat"),             Rot);
			BoneObj->SetNumberField(TEXT("mass_kg"),                  R.MassKg);
			BoneObj->SetNumberField(TEXT("inertia_kgm2"),             R.InertiaKgM2);
			BoneObj->SetNumberField(TEXT("drag_area_m2"),             R.DragArea);
			BoneObj->SetNumberField(TEXT("drag_coeff"),               R.DragCoeff);
			BoneObj->SetNumberField(TEXT("rotational_stiffness"),     R.RotationalStiffness);
			BoneObj->SetNumberField(TEXT("inverse_equilibrium_rigidity"), R.InverseEquilibriumRigidity);
			BoneObj->SetNumberField(TEXT("damping"),                  R.Damping);
			BoneObj->SetNumberField(TEXT("frequency_hz"),             R.FrequencyHz);
			BoneObj->SetNumberField(TEXT("modal_frequency_hz"),       R.ModalFrequencyHz);
			BoneObj->SetNumberField(TEXT("effective_radius_m"),       R.EffectiveRadiusM);
			BoneObj->SetNumberField(TEXT("modal_length_m"),           R.ModalLengthM);
			BoneObj->SetNumberField(TEXT("modal_joint_inertia_kgm2"), R.ModalJointInertiaKgM2);
			BoneObj->SetStringField(TEXT("modal_status"),             BoneJsonModalStatusToString(R.ModalStatus));
			BoneObj->SetBoolField(TEXT("modal_authored_chain"),       R.bAuthoredChain);
			BoneObj->SetNumberField(TEXT("modal_chain_origin"),       R.ModalChainOrigin);
			BoneObj->SetNumberField(TEXT("requested_settling_s"),     R.RequestedSettlingTime);
			BoneObj->SetNumberField(TEXT("simulated_settling_s"),     R.SimulatedSettlingTime);
			BoneObj->SetNumberField(TEXT("curvature_gain"),           R.CurvatureGain);
			BoneObj->SetNumberField(TEXT("damping_ratio"),            R.DampingRatio);
			BoneObj->SetNumberField(TEXT("max_bend_rad"),             R.MaxBendRad);
			BoneObj->SetNumberField(TEXT("authored_max_bend"),        R.AuthoredMaxBend);
			BoneObj->SetNumberField(TEXT("shedding_coefficient"),     R.SheddingCoefficient);
			BoneObj->SetNumberField(TEXT("flutter_frequency_mult"),   R.FlutterFrequency);

			if (R.MeshBone != nullptr)
			{
				const FDynamicWindMeshBoneData& M = *R.MeshBone;
				BoneObj->SetNumberField(TEXT("longest_path_arc_length_m"), M.LongestPathArcLength);
				BoneObj->SetNumberField(TEXT("cross_section_radius_m"),    M.CrossSectionRadius);
				BoneObj->SetNumberField(TEXT("assembly_wood_volume_m3"),   M.AssemblyWoodVolumeM3);
				BoneObj->SetArrayField(TEXT("assembly_wood_centroid_cm"),  Vec3Array(M.AssemblyWoodCentroidOffset));
				BoneObj->SetNumberField(TEXT("authored_radius_start_m"),   M.AuthoredRadiusStartM);
				BoneObj->SetNumberField(TEXT("authored_radius_end_m"),     M.AuthoredRadiusEndM);
				BoneObj->SetNumberField(TEXT("authored_segment_length_m"), M.AuthoredSegmentLengthM);
				BoneObj->SetNumberField(TEXT("authored_section_radius_m"), M.AuthoredSectionRadiusM);
				BoneObj->SetNumberField(TEXT("authored_profile_span_m"),   M.AuthoredProfileSpanM);
				BoneObj->SetNumberField(TEXT("authored_sample_count"),     M.AuthoredSampleCount);
				BoneObj->SetBoolField(TEXT("used_authored_radius"),        M.bUsedAuthoredRadius != 0);
				BoneObj->SetNumberField(TEXT("structural_radius_m"),       M.EffectiveStructuralRadiusM);
				BoneObj->SetNumberField(TEXT("structural_joint_inertia_kgm2"), M.StructuralJointInertiaKgM2);
				BoneObj->SetNumberField(TEXT("modal_participation_inertia_kgm2"), M.ModalParticipationInertiaKgM2);
				BoneObj->SetNumberField(TEXT("frequency_inertia_kgm2"), M.StructuralJointInertiaKgM2);
	
				TSharedRef<FJsonObject> SubtreeObj = MakeShared<FJsonObject>();
				SubtreeObj->SetNumberField(TEXT("mass_kg"),                M.SubtreeMass);
				SubtreeObj->SetNumberField(TEXT("drag_area_m2"),           M.SubtreeDragArea);
				SubtreeObj->SetNumberField(TEXT("leaf_fraction"),         M.SubtreeLeafFraction);
				SubtreeObj->SetNumberField(TEXT("inertia_about_com_kgm2"), M.SubtreeInertiaAboutCOM);
				SubtreeObj->SetArrayField (TEXT("com_offset_cm"),          Vec3Array(M.SubtreeCenterOfMassOffset));
				SubtreeObj->SetArrayField (TEXT("cop_offset_cm"),          Vec3Array(M.SubtreeCenterOfPressureOffset));
				BoneObj->SetObjectField(TEXT("subtree"), SubtreeObj);

				TSharedRef<FJsonObject> SelfObj = MakeShared<FJsonObject>();
				SelfObj->SetNumberField(TEXT("length_m"),                M.LengthInMeters);
				SelfObj->SetNumberField(TEXT("rod_inertia_about_midpoint_kgm2"), M.GetRodInertiaAboutCenterOfMass());
				SelfObj->SetArrayField (TEXT("com_offset_cm"),           Vec3Array(M.CenterOfMassOffset));
				SelfObj->SetArrayField (TEXT("cop_offset_cm"),           Vec3Array(M.CenterOfPressureOffset));
				BoneObj->SetObjectField(TEXT("self"), SelfObj);

				if (!R.bIncludeDirectionalData)
				{
					return BoneObj;
				}

				const FDynamicWindDirectionalArea& Aero = M.SubtreeDirectionalArea;
				TSharedRef<FJsonObject> DirectionalObj = MakeShared<FJsonObject>();
				DirectionalObj->SetArrayField (TEXT("tensor_diagonal_cm2"),     Vec3Array(Aero.TensorDiagonal));
				DirectionalObj->SetArrayField (TEXT("tensor_off_diagonal_cm2"), Vec3Array(Aero.TensorOffDiagonal));
				DirectionalObj->SetNumberField(TEXT("tensor_trace_cm2"),        Aero.GetTrace());
				DirectionalObj->SetArrayField (TEXT("axis_cop_x_cm"),           Vec3Array(Aero.AxisCenterOfPressureX));
				DirectionalObj->SetArrayField (TEXT("axis_cop_y_cm"),           Vec3Array(Aero.AxisCenterOfPressureY));
				DirectionalObj->SetArrayField (TEXT("axis_cop_z_cm"),           Vec3Array(Aero.AxisCenterOfPressureZ));
				DirectionalObj->SetNumberField(TEXT("physical_area_ratio"),     M.DirectionalPhysicalAreaRatio);
				const FDynamicWindProjectedAreaFit& Fit = M.SubtreeProjectedAreaFit;
				DirectionalObj->SetBoolField(TEXT("projected_area_fit_valid"), Fit.bIsValid);
				DirectionalObj->SetBoolField(TEXT("projected_area_fit_ray_samples"), Fit.bUsedRaySamples);
				DirectionalObj->SetNumberField(TEXT("projected_area_fit_scale_m2"), Fit.AreaScaleM2);
				DirectionalObj->SetNumberField(TEXT("projected_area_fit_relative_rms"), Fit.RelativeRmsError);
				DirectionalObj->SetNumberField(TEXT("projected_area_fit_max_relative_error"), Fit.MaxRelativeError);
				DirectionalObj->SetArrayField(TEXT("projected_area_fit_diagonal"), Vec3Array(Fit.TensorDiagonal));
				DirectionalObj->SetArrayField(TEXT("projected_area_fit_off_diagonal"), Vec3Array(Fit.TensorOffDiagonal));

				TArray<TSharedPtr<FJsonValue>> OcclusionShArray;
				OcclusionShArray.Reserve(9);
				for (int32 Coeff = 0; Coeff < 9; ++Coeff)
				{
					OcclusionShArray.Add(MakeShared<FJsonValueNumber>(M.DirectionalOcclusionSH[Coeff]));
				}
				DirectionalObj->SetArrayField(TEXT("occlusion_sh_l2"), OcclusionShArray);

				BoneObj->SetObjectField(TEXT("directional"), DirectionalObj);
			}

			return BoneObj;
		}

		void WriteToFile(
			const FString& MeshName,
			uint32 NumBones,
			float SkeletonHeightCm,
			const TArray<TSharedPtr<FJsonValue>>& BoneJsonArray)
		{
			TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
			Root->SetNumberField(TEXT("num_bones"), int32(NumBones));
			Root->SetNumberField(TEXT("skeleton_height_cm"), SkeletonHeightCm);
			Root->SetArrayField (TEXT("bones"), BoneJsonArray);

			FString OutString;
			TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutString);
			FJsonSerializer::Serialize(Root, Writer);

			const FString OutDir  = FPaths::ProjectSavedDir() / TEXT("DynamicWind");
			IFileManager::Get().MakeDirectory(*OutDir, /*Tree=*/true);
			const FString OutPath = OutDir / (MeshName + TEXT(".json"));

			if (FFileHelper::SaveStringToFile(OutString, *OutPath))
			{
				UE_LOGF(LogDynamicWind, Display, "DynamicWind: dumped %d bones to %ls", BoneJsonArray.Num(), *OutPath);
			}
			else
			{
				UE_LOGF(LogDynamicWind, Warning, "DynamicWind: failed to write %ls", *OutPath);
			}
		}
	} // namespace BoneJsonDump
} // anonymous namespace
#endif // !UE_BUILD_SHIPPING

static const FGuid DynamicWindTransformProviderId(DYNAMIC_WIND_TRANSFORM_PROVIDER_GUID);

DECLARE_GPU_STAT(DynamicWind);

#include "DynamicWindStats.h"

DEFINE_STAT(STAT_DynamicWind_ActiveForces);
DEFINE_STAT(STAT_DynamicWind_ActivePushCapsules);
DEFINE_STAT(STAT_DynamicWind_RegisteredAssets);
DEFINE_STAT(STAT_DynamicWind_ActiveBatches);
DEFINE_STAT(STAT_DynamicWind_VisibleInstances);
DEFINE_STAT(STAT_DynamicWind_AliveSlots);
DEFINE_STAT(STAT_DynamicWind_PerSlotForceMatches);
DEFINE_STAT(STAT_DynamicWind_PerSlotCapsuleMatches);
DEFINE_STAT(STAT_DynamicWind_BoneStateBufferMem);
DEFINE_STAT(STAT_DynamicWind_BoneDataBufferMem);
DEFINE_STAT(STAT_DynamicWind_LeafPathBufferMem);
DEFINE_STAT(STAT_DynamicWind_CardinalsEmitted);

namespace
{

TAutoConsoleVariable<int32> CVarDynamicWindDirectionalTorsion(
	TEXT("DynamicWind.DirectionalTorsion"), 1,
	TEXT("Global switch for the directional-area, occlusion, and torsion permutation."),
	ECVF_RenderThreadSafe);

TAutoConsoleVariable<float> CVarDynamicWindOverrideSpeed(
	TEXT("DynamicWind.OverrideSpeed"),
	-1.0f,
	TEXT("Overrides the wind speed. If this value is below 0.0f, then use the default wind speed set on the dynamic wind actor."),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindOverrideAmplitude(
	TEXT("DynamicWind.OverrideAmplitude"),
	-1.0f,
	TEXT("Overrides the wind amplitude. If this value is below 0.0f, then use the default wind amplitude set on the dynamic wind actor."),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindOverrideFlutterFrequencyScaleStart(
	TEXT("DynamicWind.OverrideFlutterFrequencyScaleStart"),
	-1.0f,
	TEXT("Overrides the flutter frequency scale at the low end of the wind ramp. Below 0.0f, uses the value ")
	TEXT("set on the dynamic wind actor. Applied immediately, without the slew that speed and amplitude use."),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindOverrideFlutterFrequencyScaleEnd(
	TEXT("DynamicWind.OverrideFlutterFrequencyScaleEnd"),
	-1.0f,
	TEXT("Overrides the flutter frequency scale at the high end of the wind ramp. Below 0.0f, uses the value ")
	TEXT("set on the dynamic wind actor. Applied immediately, without the slew that speed and amplitude use."),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindOverrideFlutterAmplitudeScaleStart(
	TEXT("DynamicWind.OverrideFlutterAmplitudeScaleStart"),
	-1.0f,
	TEXT("Overrides the flutter amplitude scale at the low end of the wind ramp. Below 0.0f, uses the value ")
	TEXT("set on the dynamic wind actor. Applied immediately, without the slew that speed and amplitude use."),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindOverrideFlutterAmplitudeScaleEnd(
	TEXT("DynamicWind.OverrideFlutterAmplitudeScaleEnd"),
	-1.0f,
	TEXT("Overrides the flutter amplitude scale at the high end of the wind ramp. Below 0.0f, uses the value ")
	TEXT("set on the dynamic wind actor. Applied immediately, without the slew that speed and amplitude use."),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindSpeedRateOfChange(
	TEXT("DynamicWind.SpeedRateOfChange"),
	10.0f,
	TEXT("Slew rate (m/s per second) on wind speed changes. Applies to DynamicWind.OverrideSpeed and to speed ")
	TEXT("fed through FDynamicWindParameters."),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindAmplitudeRateOfChange(
	TEXT("DynamicWind.AmplitudeRateOfChange"),
	0.5f,
	TEXT("Slew rate (per second) on wind amplitude changes. Same coverage as DynamicWind.SpeedRateOfChange; ")
	TEXT("amplitude spans roughly 0-1."),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<bool> CVarDynamicWindPreferAsyncCompute(
	TEXT("DynamicWind.PreferAsyncCompute"),
	false,
	TEXT("Run dynamic wind on async compute, if supported."),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<int32> CVarDynamicWindMode(
	TEXT("DynamicWind.Mode"),
	1,
	TEXT("0 = parametric (stateless stylized cardinal animation; no bone state, per-instance tracks or forces)\n")
	TEXT("1 = force-based wind (drag + integrator, supports per-instance forces)\n")
	TEXT("Changes recreate render state, since the modes allocate different simulation state."),
	FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*)
	{
		FGlobalComponentRecreateRenderStateContext Context;
	}),
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindExternalVolumeSpeedThreshold(
	TEXT("DynamicWind.ExternalVolume.SpeedThreshold"),
	3.0f,
	TEXT("Speed in m/s at or above which an external volume cell counts as windy for promotion culling. ")
	TEXT("Raise to ignore faint residual wind and promote fewer instances."),
	ECVF_RenderThreadSafe | ECVF_Default
);

TAutoConsoleVariable<float> CVarDynamicWindExternalVolumeRefineCellSize(
	TEXT("DynamicWind.ExternalVolume.RefineCellSize"),
	1.0f,
	TEXT("Occupancy cell size in meters to refine promotion culling down to. The level is derived per volume ")
	TEXT("from its own transform and resolution, so this is independent of how a volume is authored. ")
	TEXT("0 refines as far as the pyramid allows; a value above the volume's extent reproduces the old ")
	TEXT("single-level test."),
	ECVF_RenderThreadSafe | ECVF_Default
);

TAutoConsoleVariable<int32> CVarDynamicWindExternalVolumeMaxBlocksToWalk(
	TEXT("DynamicWind.ExternalVolume.MaxBlocksToWalk"),
	64,
	TEXT("Maximum occupancy blocks tested at one level. Exceeding this limit keeps the cull conservative."),
	ECVF_RenderThreadSafe | ECVF_Default
);

TAutoConsoleVariable<int32> CVarDynamicWindCullUseDeformingHint(
	TEXT("DynamicWind.Cull.UseDeformingHint"),
	1,
	TEXT("If non-zero, skip culling/simulating Nanite instances no view is animating this frame "
	     "(demotes their slot to the shared cardinal slice). Nanite-only."),
	ECVF_RenderThreadSafe
);

///////////////////////////////////////////////////////////////////////////////

static const FConsoleVariableDelegate GDynamicWindPhysicsCVarChanged =
	FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*)
	{
		FGlobalComponentRecreateRenderStateContext Context;
	});

#if UE_ENABLE_DEBUG_DRAWING
TAutoConsoleVariable<bool> CVarDynamicWindDebugBodyUseAggregate(
	TEXT("DynamicWind.Debug.Body.UseAggregate"),
	false,
	TEXT("Which body the Debug.Body gizmos describe. 0 (default) = the bone's own geometry, which is what ")
	TEXT("you can check against the mesh at that joint. 1 = the whole outboard subtree, which is what the ")
	TEXT("solver actually integrates -- use it to see why a bone bends as it does. Rebuilds bone data."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe);
#endif

TAutoConsoleVariable<float> CVarDynamicWindTrunkMaxSettlingTime(
	TEXT("DynamicWind.Trunk.MaxSettlingTime"),
	6.0f,
	TEXT("Ceiling (s) on the settling time the solver will use for trunk bones. Bounds both unclamped ")
	TEXT("Default.Trunk.*SettlingTime cvars and the inflation SettlingTimeRampExponent applies to long ")
	TEXT("chains, whose ramp multiplier is below 1. Applied by scaling the whole base-to-tip ramp, so a ")
	TEXT("ceiling below the authored settle shortens every bone in the group proportionally."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe);

TAutoConsoleVariable<float> CVarDynamicWindBranchMaxSettlingTime(
	TEXT("DynamicWind.Branch.MaxSettlingTime"),
	6.0f,
	TEXT("Ceiling (s) on the settling time the solver will use for branch bones. Lower than the trunk ")
	TEXT("ceiling because a branch that rings for seconds reads as springy. Note that visible bounce count ")
	TEXT("is frequency times settling time, so this bounds duration, not the number of oscillations; ")
	TEXT("SettlingTimeRampExponent is what couples the settle to frequency."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe);

TAutoConsoleVariable<float> CVarDynamicWindSettlingTimeRampExponent(
	TEXT("DynamicWind.SettlingTimeRampExponent"),
	1.7f,
	TEXT("Exponent on the length frequency multiplier before it divides settling time. Damping ratio is ")
	TEXT("3/(2*pi*f*SettlingTime), so raising f alone leaves more visible oscillations (f*SettlingTime of ")
	TEXT("them). Settle scales as Length^(Variation*Exponent) and the damping ratio as ")
	TEXT("Length^(Variation*(1-Exponent)): 0 leaves settling time untouched, 1 holds the oscillation count ")
	TEXT("so long branches take longer only because they are slower, and above 1 the ratio falls with ")
	TEXT("length so long branches genuinely ring more. Measured foliage sits near 1.7."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe);

TAutoConsoleVariable<float> CVarDynamicWindBranchLengthReference(
	TEXT("DynamicWind.Branch.LengthReference"),
	1.0f,
	TEXT("Chain length (m) at which a branch keeps its authored frequency. Shorter chains scale up, ")
	TEXT("longer scale down, by (Reference / ChainLength) ^ LengthFrequencyVariation. At 1 m the term ")
	TEXT("is a plain reciprocal of arc length; raise it to bias a whole library slower."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<int32> CVarDynamicWindModalUsePhysicalFrequency(
	TEXT("DynamicWind.Modal.UsePhysicalFrequency"),
	1,
	TEXT("Frequency model: 0 = authored frequency/length ramp, 1 = physically based modal frequency when valid. " )
	TEXT("Assets without authored structural data remain entirely on the authored ramp."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalCompressSourceMin(
	TEXT("DynamicWind.Modal.CompressSourceMin"),
	0.5f,
	TEXT("Lower edge (Hz) of the raw geometry-derived frequency range that physical modal frequency compresses from. " )
	TEXT("Set the source range equal to the target range for an uncompressed passthrough."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalCompressSourceMax(
	TEXT("DynamicWind.Modal.CompressSourceMax"),
	128.0f,
	TEXT("Upper edge (Hz) of the raw geometry-derived frequency range that physical modal frequency compresses from. " )
	TEXT("Bones past this edge are not saturated, they keep extrapolating, so an edge set below the frequencies the " )
	TEXT("content actually produces lets that tail overshoot the target band entirely."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalCompressTargetMin(
	TEXT("DynamicWind.Modal.CompressTargetMin"),
	0.8f,
	TEXT("Lower edge (Hz) of the band physical modal frequency compresses the source range onto. Together with " )
	TEXT("Modal.CompressTargetMax this is the whole visible frequency spread: too narrow a band and a tall tree " )
	TEXT("and a small shrub resolve to visually identical motion regardless of how different their geometry is."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalCompressTargetMax(
	TEXT("DynamicWind.Modal.CompressTargetMax"),
	10.0f,
	TEXT("Upper edge (Hz) of the band physical modal frequency compresses the source range onto. Equal target edges " )
	TEXT("collapse every bone onto one frequency."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalCompressGamma(
	TEXT("DynamicWind.Modal.CompressGamma"),
	0.7f,
	TEXT("Shapes where in the target band the source range concentrates, anchored at Modal.CompressSourceMin so " )
	TEXT("that edge always maps to Modal.CompressTargetMin regardless of this value. 1.0 is a plain log-linear remap. " )
	TEXT("Below 1 spreads slow, heavily-loaded bones further apart and bunches fast ones together; above 1 does the " )
	TEXT("reverse. Foliage without individually simulated leaf flutter often wants faster branch motion than the " )
	TEXT("beam model alone provides, which an asymmetric curve here can compensate for deliberately, not just noise " )
	TEXT("suppression. Unlike the range edges, values outside the source range are not saturated -- they continue " )
	TEXT("to extrapolate monotonically past the target edges."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalFrequencyMin(
	TEXT("DynamicWind.Modal.FrequencyMin"),
	0.05f,
	TEXT("Absolute lower frequency bound (Hz) for physical modal frequency. Kept below the authored length-ramp floor " )
	TEXT("so physically slow, crown-loaded branches are not lifted to the authored minimum."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalFrequencyMax(
	TEXT("DynamicWind.Modal.FrequencyMax"),
	30.0f,
	TEXT("Absolute upper frequency bound (Hz) for physical modal frequency. Keep below roughly half the simulation rate " )
	TEXT("to avoid temporal aliasing."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalFrequencyCalibration(
	TEXT("DynamicWind.Modal.FrequencyCalibration"),
	1.0f,
	TEXT("Calibration multiplier applied to physical modal frequency."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalWoodLossFactor(
	TEXT("DynamicWind.Modal.Damping.WoodLossFactor"),
	0.04f,
	TEXT("Material loss factor of green wood used by physical damping. The damping ratio it contributes is half " )
	TEXT("this, so 0.04 gives a material damping ratio of 0.02. Measured green wood spans roughly 0.02 to 0.10."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindModalFoliageDampingRatio(
	TEXT("DynamicWind.Modal.Damping.FoliageDampingRatio"),
	0.10f,
	TEXT("Damping ratio physical damping attributes to leaf and branch contact at full foliage density. This term " )
	TEXT("is empirical -- canopy rubbing is not analytically derivable -- and it dominates the material term."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindTrunkStiffnessCompensation(
	TEXT("DynamicWind.Trunk.StiffnessCompensation"),
	0.5f,
	TEXT("Fraction of the stiffening from the trunk frequency gradient to cancel. Stiffness is k = w^2*I, so a ")
	TEXT("frequency multiplier M cuts curvature by M^2. 0 = keep the full stiffening, 1 = the gradient changes ")
	TEXT("sway rate only and bend amplitude is unchanged."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindBranchStiffnessCompensation(
	TEXT("DynamicWind.Branch.StiffnessCompensation"),
	0.5f,
	TEXT("Fraction of the stiffening from the branch frequency gradient to cancel. Stiffness is k = w^2*I, so a ")
	TEXT("frequency multiplier M cuts curvature by M^2 and short branches go dead. 0 = keep the full stiffening, ")
	TEXT("1 = the gradient changes sway rate only and bend amplitude is unchanged."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindBranchLengthFrequencyMin(
	TEXT("DynamicWind.Branch.LengthFrequencyMin"),
	1.5f,
	TEXT("Lower frequency (Hz) the length gradient may taper a branch to, converted to a multiplier ")
	TEXT("against the group's own taper, so it restrains the gradient rather than each bone."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindBranchLengthFrequencyMax(
	TEXT("DynamicWind.Branch.LengthFrequencyMax"),
	6.0f,
	TEXT("Upper frequency (Hz) the length gradient may taper a branch to, converted to a multiplier ")
	TEXT("against the group's own taper, so it restrains the gradient rather than each bone."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindTrunkLengthReference(
	TEXT("DynamicWind.Trunk.LengthReference"),
	1.0f,
	TEXT("Trunk chain length (m) at which both trunk length gradients are neutral. Sets overall gain; ")
	TEXT("the exponents set the spread between tall and short assets."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindTrunkLengthFrequencyKneeStart(
	TEXT("DynamicWind.Trunk.LengthFrequencyKneeStart"),
	6.0f,
	TEXT("Trunk chain length (m) below which the length gradient uses KneeVariation instead of the group's ")
	TEXT("own exponent, holding short and mid trunks nearer the reference frequency. Disabled while ")
	TEXT("KneeEnd is not greater than KneeStart. Intended to sit at or above Trunk.LengthReference."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindTrunkLengthFrequencyKneeEnd(
	TEXT("DynamicWind.Trunk.LengthFrequencyKneeEnd"),
	14.0f,
	TEXT("Trunk chain length (m) by which the length gradient has returned to the group's own exponent, so ")
	TEXT("trunks taller than this fall away at the full rate and match the ungraded result."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindTrunkLengthFrequencyKneeVariation(
	TEXT("DynamicWind.Trunk.LengthFrequencyKneeVariation"),
	0.2f,
	TEXT("Length exponent applied below KneeStart. Well under the group's own exponent, so short and mid ")
	TEXT("trunks keep their ordering but compress towards the authored frequency instead of spreading ")
	TEXT("across the band. 0 would make the gradient perfectly flat there."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindTrunkLengthFrequencyMin(
	TEXT("DynamicWind.Trunk.LengthFrequencyMin"),
	0.5f,
	TEXT("Lower frequency (Hz) the length gradient may taper a trunk to, converted to a multiplier ")
	TEXT("against the group's own taper, so it restrains the gradient rather than each bone."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindTrunkLengthFrequencyMax(
	TEXT("DynamicWind.Trunk.LengthFrequencyMax"),
	6.0f,
	TEXT("Upper frequency (Hz) the length gradient may taper a trunk to, converted to a multiplier ")
	TEXT("against the group's own taper, so it restrains the gradient rather than each bone."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindTrunkDragCoefficient(
	TEXT("DynamicWind.Trunk.DragCoefficient"),
	0.9f,
	TEXT("Aerodynamic drag coefficient for trunk bones (dimensionless). ")
	TEXT("Higher = trunk catches wind more efficiently."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindBranchDragCoefficient(
	TEXT("DynamicWind.Branch.DragCoefficient"),
	1.2f,
	TEXT("Aerodynamic drag coefficient for branch bones (dimensionless). ")
	TEXT("Higher = branch catches wind more efficiently (broader leaves, denser foliage)."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe
);

TAutoConsoleVariable<float> CVarDynamicWindDemoteGracePeriod(
	TEXT("DynamicWind.DemoteGracePeriod"),
	3.0f,
	TEXT("How many seconds a per-instance track survives after the last frame it was touched ")
	TEXT("by a wind force before being demoted to the shared cardinal slice. Tune to balance ")
	TEXT("pop-on-demote (low values) vs slot pool pressure (high values)."),
	ECVF_RenderThreadSafe);

TAutoConsoleVariable<float> CVarDynamicWindDemoteFadeDuration(
	TEXT("DynamicWind.DemoteFadeDuration"),
	1.0f,
	TEXT("How many seconds a per-instance slot spends blending toward the cardinal slice ")
	TEXT("before being fully demoted. Higher values reduce pop-at-demote at the cost of ")
	TEXT("keeping the per-instance slot alive for longer, increasing pool pressure. ")
	TEXT("Set to 0 for instant demotion (previous behavior)."),
	ECVF_RenderThreadSafe);

TAutoConsoleVariable<float> CVarDynamicWindTorsionRigidityScale(
	TEXT("DynamicWind.Torsion.RigidityScale"),
	1.0f / 15.0f,
	TEXT("Torsional-to-flexural rigidity ratio GJ/EI used by the DynamicWind torsion prototype."),
	ECVF_RenderThreadSafe);

TAutoConsoleVariable<int32> CVarDynamicWindFlutterDebugIsolate(
	TEXT("DynamicWind.Flutter.DebugIsolate"),
	0,
	TEXT("Debug visualization: 0 = normal (sway + flutter composed), 1 = flutter mode only ")
	TEXT("(suppress sway), 2 = sway mode only (suppress flutter). Use 1 to isolate and verify ")
	TEXT("the flutter oscillator in isolation."),
	ECVF_RenderThreadSafe);

TAutoConsoleVariable<float> CVarDynamicWindDemoteFadeStagger(
	TEXT("DynamicWind.DemoteFadeStagger"),
	2.0f / 3.0f,
	TEXT("Binary trunk/branch fade duration split: 0 = all bones use the full window. ")
	TEXT("Higher values make branch bones converge faster than trunk bones. ")
	TEXT("s=2/3 means branches converge in 1/3 of the fade window; trunk uses the full window."),
	ECVF_RenderThreadSafe);

template <typename TParams>
static void SetDynamicWindSheddingFlutterParams(TParams* PassParameters, const FDynamicWindParameters& WindParameters, FRDGBufferSRVRef ShedBandPhaseSRV, float ShedBandFmin, float ShedBandFmax)
{
	// A negative override falls back to the authored value. The floor matches the property ClampMin, which the
	// console path does not go through, and keeps the geometric ramp from collapsing onto one endpoint.
	auto ResolveScaleOverride = [](const TAutoConsoleVariable<float>& OverrideCVar, float Authored)
	{
		const float Override = OverrideCVar.GetValueOnRenderThread();
		return FMath::Max(Override < 0.0f ? Authored : Override, 0.01f);
	};

	const float FrequencyScaleStart = ResolveScaleOverride(
		CVarDynamicWindOverrideFlutterFrequencyScaleStart, WindParameters.FlutterFrequencyScaleStart);
	const float FrequencyScaleEnd = ResolveScaleOverride(
		CVarDynamicWindOverrideFlutterFrequencyScaleEnd, WindParameters.FlutterFrequencyScaleEnd);
	const float AmplitudeScaleStart = ResolveScaleOverride(
		CVarDynamicWindOverrideFlutterAmplitudeScaleStart, WindParameters.FlutterAmplitudeScaleStart);
	const float AmplitudeScaleEnd = ResolveScaleOverride(
		CVarDynamicWindOverrideFlutterAmplitudeScaleEnd, WindParameters.FlutterAmplitudeScaleEnd);

	PassParameters->FlutterWindRampStart        = WindParameters.FlutterWindRampStart;
	PassParameters->FlutterWindRampEnd          = WindParameters.FlutterWindRampEnd;
	PassParameters->FlutterFrequencyScaleStart  = FrequencyScaleStart;
	PassParameters->FlutterAmplitudeScaleStart  = AmplitudeScaleStart;

	// The shader walks both ramps in log space from Start, so each end reaches it only through the range.
	PassParameters->LogFlutterFrequencyRange = FMath::Log2(FMath::Max(FrequencyScaleEnd, 1e-4f) / FMath::Max(FrequencyScaleStart, 1e-4f));
	PassParameters->LogFlutterAmplitudeRange = FMath::Log2(FMath::Max(AmplitudeScaleEnd, 1e-4f) / FMath::Max(AmplitudeScaleStart, 1e-4f));
	PassParameters->FlutterDebugIsolate         = uint32(FMath::Clamp(CVarDynamicWindFlutterDebugIsolate.GetValueOnAnyThread(), 0, 2));
	PassParameters->TorsionRigiditySqrtScale    = FMath::Sqrt(FMath::Max(CVarDynamicWindTorsionRigidityScale.GetValueOnRenderThread(), 0.0f));
	PassParameters->ShedBandPhaseBuffer         = ShedBandPhaseSRV;
	PassParameters->ShedBandFmin                = ShedBandFmin;
	PassParameters->ShedBandFmax                = ShedBandFmax;
}

#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<int32> CVarDynamicWindLogBoneDerivation(
	TEXT("DynamicWind.LogBoneDerivation"),
	0,
	TEXT("Dump per-bone derived physics values to <ProjectSavedDir>/DynamicWind/<AssetName>.json at registration. ")
	TEXT("Set to 1 then re-trigger registration to dump base values; set to 2 to include directional area and L2 SH."),
	ECVF_Default);
#endif

///////////////////////////////////////////////////////////////////////////////

constexpr uint32 INVALID_BONE_OFFSET = ~uint32(0);

bool IsValidBoneOffset(const uint32 BoneOffset)
{
	return BoneOffset != INVALID_BONE_OFFSET;
}

uint32 DynamicWindBucketFromYaw(const float YawRadians)
{
	constexpr float TwoPi = 2.0f * UE_PI;
	constexpr float SliceAngle = TwoPi / float(DYNAMIC_WIND_DIRECTIONALITY_SLICES);
	const float Wrapped = FMath::Fmod(YawRadians + TwoPi, TwoPi);
	return uint32(Wrapped / SliceAngle + 0.5f) % DYNAMIC_WIND_DIRECTIONALITY_SLICES;
}

bool IsDynamicWindOnAsyncCompute()
{
	return GSupportsEfficientAsyncCompute && CVarDynamicWindPreferAsyncCompute.GetValueOnAnyThread();
}

}

bool IsDynamicWindParametricMode()
{
	return CVarDynamicWindMode.GetValueOnAnyThread() <= 0;
}

int32 GDynamicWindMaxActiveInstances = 256;
static FAutoConsoleVariableRef CVarDynamicWindMaxActiveInstances(
	TEXT("DynamicWind.MaxActiveInstances"),
	GDynamicWindMaxActiveInstances,
	TEXT("Default per-skeletal-mesh wind track budget when "
	     "UDynamicWindSkeletalData::MaxActiveInstances is 0 (unset).\n"
	     "Read at DataInstance creation time; changes recreate render state so "
	     "ISKMs pick up the new value immediately."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe);

int32 GDynamicWindMinActiveInstances = 0;
static FAutoConsoleVariableRef CVarDynamicWindMinActiveInstances(
	TEXT("DynamicWind.MinActiveInstances"),
	GDynamicWindMinActiveInstances,
	TEXT("Initial (floor) per-asset committed-slot count for the elastic instance pool.\n"
	     "Bone-state and transform buffers are sized to this floor at registration and grow on\n"
	     "demand. 0 (default) keeps nothing initially (grow entirely on demand); <0 disables\n"
	     "elasticity (floor = MaxActiveInstances, static). Changes recreate render state."),
	GDynamicWindPhysicsCVarChanged,
	ECVF_RenderThreadSafe);

float GDynamicWindTrimDecayTime = 0.0f;
static FAutoConsoleVariableRef CVarDynamicWindTrimDecayTime(
	TEXT("DynamicWind.TrimDecayTime"),
	GDynamicWindTrimDecayTime,
	TEXT("Seconds per-asset demand must stay below the committed pool before the pool shrinks toward\n"
	     "it. Grow is instant; trim is delayed by this to avoid oscillation. Never shrinks below\n"
	     "MinActiveInstances; inactive when the pool is static (Min not below Max)."),
	ECVF_RenderThreadSafe);

static bool DynamicWindShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
{
	return GetMaxSupportedFeatureLevel(Parameters.Platform) >= ERHIFeatureLevel::SM6;
}

static TAutoConsoleVariable<bool> CVarDynamicWindCompileDebugShaders(
	TEXT("DynamicWind.CompileDebugShaders"),
	true,
	TEXT("Compile the DynamicWind debug shaders: the pipeline permutations (stage counters, pool audit, instance-state\n")
	TEXT("overlay) and the debug view shaders (arrows, rings, occupancy, bone focus gizmos).\n")
	TEXT("Set to 0 in config for release cooks to keep them out of the cooked shader maps. Shipping executables\n")
	TEXT("never select them either way."),
	ECVF_ReadOnly);

// Adds the pipeline diagnostics writes to the cull, reconcile, sweep and high-water passes. Selected only in
// builds with debug drawing while a pipeline view is on, so shipping always runs the plain permutation.
class FDynamicWindDebugPipelineDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_DEBUG_PIPELINE");

bool ShouldCompileDynamicWindDebugShaders()
{
	return CVarDynamicWindCompileDebugShaders.GetValueOnAnyThread();
}

static bool DynamicWindShouldCompileDebugPipeline(bool bDebugPipeline)
{
	return !bDebugPipeline || ShouldCompileDynamicWindDebugShaders();
}

static void DynamicWindModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment, uint32 BonesPerGroup)
{
	OutEnvironment.CompilerFlags.Add(CFLAG_WarningsAsErrors);
	OutEnvironment.CompilerFlags.Add(CFLAG_HLSL2021);
	OutEnvironment.CompilerFlags.Add(CFLAG_AllowTypedUAVLoads);
	OutEnvironment.SetDefine(TEXT("BONES_PER_GROUP"), BonesPerGroup);
}

template <typename ElementType, typename UploaderType>
void StageStructuredBufferUpload(TConstArrayView<ElementType> Source, TUniquePtr<UploaderType>& OutUploader)
{
	OutUploader = MakeUnique<UploaderType>();
	if (!Source.IsEmpty())
	{
		TArrayView<ElementType> Destination = OutUploader->AddMultiple_GetRef(0, Source.Num());
		FMemory::Memcpy(Destination.GetData(), Source.GetData(), Source.Num() * sizeof(ElementType));
	}
}

template <typename BufferType, typename UploaderType>
FRDGBufferRef UploadOrResizeStructuredBuffer(FRDGBuilder& GraphBuilder, BufferType& Buffer, TUniquePtr<UploaderType>& Uploader, int32 NumElements)
{
	if (Uploader.IsValid())
	{
		FRDGBufferRef BufferRDG = Uploader->ResizeAndUploadTo(GraphBuilder, Buffer, FMath::Max(1, NumElements));
		Uploader = nullptr;
		return BufferRDG;
	}
	return Buffer.ResizeBufferIfNeeded(GraphBuilder, FMath::Max(1, NumElements));
}

class FDynamicWindConcatenateScatterCS : public FGlobalShader
{
public:
	static constexpr uint32 BonesPerGroup = 64u;

private:
	DECLARE_GLOBAL_SHADER(FDynamicWindConcatenateScatterCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindConcatenateScatterCS, FGlobalShader);

	class FForceModeDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_FORCE_MODE");
	using FPermutationDomain = TShaderPermutationDomain<FForceModeDim>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return DynamicWindShouldCompilePermutation(Parameters);
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		DynamicWindModifyCompilationEnvironment(Parameters, OutEnvironment, BonesPerGroup);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindSkeletonData>, SkeletonBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindLeafTrackHeader>, LeafHeaderBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, BoneDataBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, DirectionalBoneDataBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, LeafBonePathBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindIntegrateOutput>, LocalRotationBufferSRV)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindBendState>, BendStateBufferSRV)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float>, ShedBandPhaseBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<UE::HLSL::FDynamicWindWorldState>, WorldStateBufferUAV)
		SHADER_PARAMETER_RDG_COMPRESSED_BONE_TRANSFORM_UAV(TransformBuffer)
		SHADER_PARAMETER(float, FlutterWindRampStart)
		SHADER_PARAMETER(float, FlutterWindRampEnd)
		SHADER_PARAMETER(float, FlutterFrequencyScaleStart)
		SHADER_PARAMETER(float, LogFlutterFrequencyRange)
		SHADER_PARAMETER(float, FlutterAmplitudeScaleStart)
		SHADER_PARAMETER(float, LogFlutterAmplitudeRange)
		SHADER_PARAMETER(uint32, FlutterDebugIsolate)
		SHADER_PARAMETER(float, TorsionRigiditySqrtScale)
		SHADER_PARAMETER(float, ShedBandFmin)
		SHADER_PARAMETER(float, ShedBandFmax)
		SHADER_PARAMETER(float, DeltaTime)
		SHADER_PARAMETER(uint32, bIsFirstFrameAfterClear)
		SHADER_PARAMETER(uint32, TrackHeaderBaseIndex)
		SHADER_PARAMETER(uint32, NumBones)
		RDG_BUFFER_ACCESS(IndirectArgsBuffer, ERHIAccess::IndirectArgs)
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindConcatenateScatterCS, "/Plugin/DynamicWind/DynamicWindEval.usf", "ConcatenateScatterCS", SF_Compute);

class FDynamicWindIntegrateCS : public FGlobalShader
{
public:
	static constexpr uint32 BonesPerGroup = 64u;

private:
	DECLARE_GLOBAL_SHADER(FDynamicWindIntegrateCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindIntegrateCS, FGlobalShader);

	class FForceModeDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_FORCE_MODE");
	class FDirectionalTorsionDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_DIRECTIONAL_TORSION");
	class FExternalVolumesDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_EXTERNAL_VOLUMES");
	using FPermutationDomain = TShaderPermutationDomain<FForceModeDim, FDirectionalTorsionDim, FExternalVolumesDim>;

	static FPermutationDomain RemapPermutation(FPermutationDomain PermutationVector)
	{
		// Torsion and external volumes only feed the integrator, which parametric mode doesn't run.
		if (!PermutationVector.Get<FForceModeDim>())
		{
			PermutationVector.Set<FDirectionalTorsionDim>(false);
			PermutationVector.Set<FExternalVolumesDim>(false);
		}
		return PermutationVector;
	}

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		const FPermutationDomain PermutationVector(Parameters.PermutationId);
		return DynamicWindShouldCompilePermutation(Parameters)
			&& RemapPermutation(PermutationVector) == PermutationVector;
	}

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		DynamicWindModifyCompilationEnvironment(Parameters, OutEnvironment, BonesPerGroup);
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindSkeletonData>, SkeletonBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindIntegrateTrackHeader>, IntegrateHeaderBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, BoneDataBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(ByteAddressBuffer, DirectionalBoneDataBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindForce>, ForceBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindForceHistorySample>, ForceHistoryBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindForceTemporalEventData>, TemporalEventBuffer)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindPushCapsule>, PushCapsuleBuffer)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<UE::HLSL::FDynamicWindBendState>, BendStateBufferUAV)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<UE::HLSL::FDynamicWindWorldState>, WorldStateBufferSRV)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<UE::HLSL::FDynamicWindIntegrateOutput>, LocalRotationBufferUAV)
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture2D<float4>, WindTexture)
		SHADER_PARAMETER_RDG_TEXTURE_SRV_ARRAY(Texture3D<float4>, ExternalVolumeTextures, [DynamicWindMaxExternalVolumes])
		SHADER_PARAMETER_SAMPLER(SamplerState, ExternalVolumeSampler)
		SHADER_PARAMETER_ARRAY(FMatrix44f, ExternalWorldToVolumeUV, [DynamicWindMaxExternalVolumes])
		SHADER_PARAMETER_SCALAR_ARRAY(float, ExternalVelocityToMeters, [DynamicWindMaxExternalVolumes])
		SHADER_PARAMETER(uint32, NumExternalVolumes)
		SHADER_PARAMETER_SAMPLER(SamplerState, WindSampler)
		SHADER_PARAMETER(float, Time)
		SHADER_PARAMETER(float, DeltaTime)
		SHADER_PARAMETER(float, WindSpeed)
		SHADER_PARAMETER(float, WindAmplitude)
		SHADER_PARAMETER(float, FlutterWindRampStart)
		SHADER_PARAMETER(float, FlutterWindRampEnd)
		SHADER_PARAMETER(float, FlutterFrequencyScaleStart)
		SHADER_PARAMETER(float, LogFlutterFrequencyRange)
		SHADER_PARAMETER(float, FlutterAmplitudeScaleStart)
		SHADER_PARAMETER(float, LogFlutterAmplitudeRange)
		SHADER_PARAMETER(uint32, FlutterDebugIsolate)
		SHADER_PARAMETER(float, TorsionRigiditySqrtScale)
		SHADER_PARAMETER(float, FadeStagger)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<float>, ShedBandPhaseBuffer)
		SHADER_PARAMETER(float, ShedBandFmin)
		SHADER_PARAMETER(float, ShedBandFmax)
		SHADER_PARAMETER(FVector3f, WindDirection)
		SHADER_PARAMETER(FVector4f, Debug)
		SHADER_PARAMETER(uint32, bIsFirstFrameAfterClear)
		SHADER_PARAMETER(uint32, TrackHeaderBaseIndex)
		SHADER_PARAMETER(uint32, NumBones)
		RDG_BUFFER_ACCESS(IndirectArgsBuffer, ERHIAccess::IndirectArgs)
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindIntegrateCS, "/Plugin/DynamicWind/DynamicWindEval.usf", "IntegrateCS", SF_Compute);

TMap<const FScene*, FDynamicWindTransformProvider*> FDynamicWindTransformProvider::SceneProviderMap;

FDynamicWindTransformProvider* FDynamicWindTransformProvider::FindForScene(const FSceneInterface* InScene)
{
	if (const FScene* RenderScene = InScene ? InScene->GetRenderScene() : nullptr)
	{
		if (auto* Found = SceneProviderMap.Find(RenderScene))
		{
			return *Found;
		}
	}
	return nullptr;
}

FDynamicWindTransformProvider::FDynamicWindTransformProvider(FScene& InScene)
: Scene(InScene)
, BoneDataBuffer(1, TEXT("DynamicWind.BoneDataBuffer"))
, DirectionalBoneDataBuffer(1, TEXT("DynamicWind.DirectionalBoneDataBuffer"))
#if UE_ENABLE_DEBUG_DRAWING
, DebugBoneDataBuffer(1, TEXT("DynamicWind.DebugBoneDataBuffer"))
#endif
, LeafPathBuffer(1, TEXT("DynamicWind.LeafBonePathBuffer"))
{}

FDynamicWindTransformProvider::~FDynamicWindTransformProvider()
{	
	check(!bIsRegistered);
}

bool FDynamicWindTransformProvider::Register()
{
	check(!bIsRegistered);

	if (auto TransformProvider = Scene.GetExtensionPtr<FSkinningTransformProvider>())
	{
		TransformProvider->RegisterProvider(
			DynamicWindTransformProviderId,
			FSkinningTransformProvider::FOnProvideTransforms::CreateRaw(this, &FDynamicWindTransformProvider::ProvideTransforms),
			true /* Use skeleton batching */,
			ESkinningProviderPhase::Renderer /* Depends on per-view visibility/culling; must run post-visibility */
		);

		SceneProviderMap.Add(&Scene, this);

		bIsRegistered = true;
		return true;
	}

	return false;
}

bool FDynamicWindTransformProvider::Unregister()
{
	if (bIsRegistered)
	{
		if (auto TransformProvider = Scene.GetExtensionPtr<FSkinningTransformProvider>())
		{
			TransformProvider->UnregisterProvider(DynamicWindTransformProviderId);
		}

		DYNAMICWIND_STATS_RESET(StatsState);

		SceneProviderMap.Remove(&Scene);

		bIsRegistered = false;
		return true;
	}

	return false;
}

void FDynamicWindTransformProvider::BuildSkeletonDataAndIndex(
	TArrayView<UE::HLSL::FDynamicWindSkeletonData> OutSkeletonData,
	TMap<uint32, int32>& OutAssetIdToHeaderIndex) const
{
	OutAssetIdToHeaderIndex.Reset();
	OutAssetIdToHeaderIndex.Reserve(AssetLookup.Num());

	int32 SkeletonIndex = 0;
	for (const auto& [Key, Entry] : AssetLookup)
	{
		OutSkeletonData[SkeletonIndex] = Entry.Data;
		OutAssetIdToHeaderIndex.Add(Key.AssetUniqueId, SkeletonIndex);
		++SkeletonIndex;
	}
}

void FDynamicWindTransformProvider::FWindParameterResolver::Resolve(
	uint64 CurrentFrame,
	float DeltaSeconds,
	const FDynamicWindParameters& Parameters,
	float& OutWindSpeed,
	float& OutWindAmplitude)
{
	if (LastResolvedFrame == CurrentFrame)
	{
		// Already computed (and speed/amplitude smoothed) this frame; subsequent callers
		// receive the cached values so smoothing isn't applied multiple times.
		OutWindSpeed     = CachedSpeed;
		OutWindAmplitude = CachedAmplitude;
		return;
	}

	const float WindSpeedOverride = CVarDynamicWindOverrideSpeed.GetValueOnAnyThread();
	const float TargetSpeed = (WindSpeedOverride < 0.0f) ? Parameters.WindSpeed : WindSpeedOverride;

	const float WindAmplitudeOverride = CVarDynamicWindOverrideAmplitude.GetValueOnAnyThread();
	const float TargetAmplitude = (WindAmplitudeOverride < 0.0f) ? Parameters.WindAmplitude : WindAmplitudeOverride;

	const float MaxSpeedDelta     = CVarDynamicWindSpeedRateOfChange.GetValueOnAnyThread() * DeltaSeconds;
	const float MaxAmplitudeDelta = CVarDynamicWindAmplitudeRateOfChange.GetValueOnAnyThread() * DeltaSeconds;

	if (BlendedSpeed < 0.0f)
	{
		// First dispatch ever: snap to target so we don't ramp up from the sentinel value.
		BlendedSpeed = TargetSpeed;
	}
	else
	{
		BlendedSpeed += FMath::Clamp(TargetSpeed - BlendedSpeed, -MaxSpeedDelta, MaxSpeedDelta);
	}

	if (BlendedAmplitude < 0.0f)
	{
		BlendedAmplitude = TargetAmplitude;
	}
	else
	{
		BlendedAmplitude += FMath::Clamp(TargetAmplitude - BlendedAmplitude, -MaxAmplitudeDelta, MaxAmplitudeDelta);
	}

	OutWindSpeed     = BlendedSpeed;
	OutWindAmplitude = BlendedAmplitude;

	LastResolvedFrame = CurrentFrame;
	CachedSpeed       = OutWindSpeed;
	CachedAmplitude   = OutWindAmplitude;
}

FRDGTextureRef FDynamicWindTransformProvider::RegisterWindTexture(FRDGBuilder& GraphBuilder, FSamplerStateRHIRef& OutSampler) const
{
	FTextureRHIRef WindTextureRHI = nullptr;
	OutSampler = nullptr;
	if (WindParameters.WindTexture)
	{
		if (FTextureResource* WindTextureResource = WindParameters.WindTexture->GetResource())
		{
			WindTextureRHI = WindTextureResource->GetTextureRHI();
			OutSampler     = WindTextureResource->SamplerStateRHI;
		}
	}

	if (WindTextureRHI == nullptr)
	{
		WindTextureRHI = GWhiteTexture->TextureRHI.GetReference();
	}
	if (OutSampler == nullptr)
	{
		OutSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
	}
	return GraphBuilder.RegisterExternalTexture(CreateRenderTarget(WindTextureRHI, TEXT("DynamicWind.WindTexture")));
}

void FDynamicWindTransformProvider::BuildLeafBonePathData(
	const FReferenceSkeleton& RefSkeleton,
	const FSkeletalMeshUnifiedBoneIndices* UnifiedIndices,  // null = identity (skeleton index == unified index)
	TArray<uint32>& OutPackedData,
	uint32& OutNumLeafBones)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(BuildLeafBonePathData);
	const int32 NumSkeletonBones = RefSkeleton.GetNum();

	// Derive skeleton-parent and skeleton→unified arrays inline; no caller setup.
	TArray<uint32> SkeletonParentBoneIndices;
	SkeletonParentBoneIndices.SetNumUninitialized(NumSkeletonBones);
	TArray<int32> SkeletonToUnifiedIndex;
	SkeletonToUnifiedIndex.SetNumUninitialized(NumSkeletonBones);
	for (int32 BoneIdx = 0; BoneIdx < NumSkeletonBones; ++BoneIdx)
	{
		const int32 Parent = RefSkeleton.GetParentIndex(BoneIdx);
		SkeletonParentBoneIndices[BoneIdx] = (Parent == INDEX_NONE) ? DYNAMIC_WIND_INVALID_BONE_INDEX : uint32(Parent);
		SkeletonToUnifiedIndex[BoneIdx]    = UnifiedIndices ? UnifiedIndices->GetSkeletonToUnifiedIndex(BoneIdx) : BoneIdx;
	}

	struct FBoneInfo
	{
		uint16 bIsLeaf  : 1 = 1;
		uint16 bIsOwned : 1 = 0;
	};

	TArray<FBoneInfo> BoneInfos;
	BoneInfos.SetNum(NumSkeletonBones);
	uint32 NumLeafBones = uint32(NumSkeletonBones);

	// Mark non-leaf bones (those with at least one child).
	for (int32 i = 1; i < NumSkeletonBones; ++i)
	{
		const uint32 Parent = SkeletonParentBoneIndices[i];
		if (Parent != DYNAMIC_WIND_INVALID_BONE_INDEX && BoneInfos[Parent].bIsLeaf)
		{
			BoneInfos[Parent].bIsLeaf = 0;
			NumLeafBones--;
		}
	}

	OutNumLeafBones = NumLeafBones;

	// Layout: [OffsetTable: NumLeafBones × uint32][PathHeader + Nodes ... per leaf]
	// OffsetTable[i] is a uint32-index (into this same array) where leaf i's header begins.
	OutPackedData.Reserve(NumLeafBones + NumLeafBones + NumSkeletonBones);
	OutPackedData.SetNum(NumLeafBones); // pre-allocate offset table

	uint32 LeafIndex      = 0;
	uint32 PathWriteIndex = NumLeafBones;

	TArray<uint32, TInlineAllocator<64>> PathStack;

	auto LookupUnified = [&](uint32 SkeletonBoneIdx) -> uint32
	{
		const int32 U = SkeletonToUnifiedIndex[SkeletonBoneIdx];
		return (U == INDEX_NONE) ? DYNAMIC_WIND_INVALID_UNIFIED_BONE_INDEX : uint32(U);
	};

	auto PackNode = [](uint32 SkeletonBoneIdx, uint32 UnifiedBoneIdx, bool bIsLeaf, bool bIsOwned) -> uint32
	{
		UE::HLSL::FDynamicWindLeafPathNode Node{};
		Node.SkeletonBoneIndex = SkeletonBoneIdx & 0x7FFFu;
		Node.UnifiedBoneIndex  = UnifiedBoneIdx  & 0x7FFFu;
		Node.bIsLeaf           = bIsLeaf  ? 1u : 0u;
		Node.bIsOwned          = bIsOwned ? 1u : 0u;
		return *reinterpret_cast<const uint32*>(&Node);
	};

	auto PackHeader = [](uint32 PathDepth, uint32 RootUnifiedBoneIdx, bool bIsRootOwned) -> uint32
	{
		UE::HLSL::FDynamicWindLeafPathHeader Header{};
		Header.PathDepth            = PathDepth & 0xFFFFu;
		Header.RootUnifiedBoneIndex = RootUnifiedBoneIdx & 0x7FFFu;
		Header.bIsRootOwned         = bIsRootOwned ? 1u : 0u;
		return *reinterpret_cast<const uint32*>(&Header);
	};

	for (int32 BoneIndex = 0; BoneIndex < NumSkeletonBones; ++BoneIndex)
	{
		if (!BoneInfos[BoneIndex].bIsLeaf)
		{
			continue;
		}

		OutPackedData[LeafIndex] = PathWriteIndex;

		// Collect ancestor chain leaf → root (excluding root, which lives in the header).
		PathStack.Reset();
		{
			uint32 Cur = uint32(BoneIndex);
			while (Cur > 0u && Cur != DYNAMIC_WIND_INVALID_BONE_INDEX)
			{
				PathStack.Add(Cur);
				Cur = SkeletonParentBoneIndices[Cur];
			}
		}
		const uint32 Depth = uint32(PathStack.Num());

		// Root ownership: first leaf to visit it claims it.
		const bool bIsRootOwned = (BoneInfos[0].bIsOwned == 0);
		BoneInfos[0].bIsOwned   = 1;

		OutPackedData.Add(PackHeader(Depth, LookupUnified(0u), bIsRootOwned));
		PathWriteIndex++;

		// Write path nodes in root → leaf order (PathStack is leaf → root, iterate reversed).
		for (int32 NodeIdx = PathStack.Num() - 1; NodeIdx >= 0; --NodeIdx)
		{
			const uint32 Bone = PathStack[NodeIdx];
			FBoneInfo& Info   = BoneInfos[Bone];

			const bool bOwned = (Info.bIsOwned == 0);
			Info.bIsOwned     = 1;

			const bool bIsLeaf = (NodeIdx == 0);
			OutPackedData.Add(PackNode(Bone, LookupUnified(Bone), bIsLeaf, bOwned));
			PathWriteIndex++;
		}

		LeafIndex++;
	}

	check(LeafIndex == NumLeafBones);
}

// Max bone-state chunk size in slots; also the linear grow step at/above it. Power of two.
static constexpr uint32 GDynamicWindMaxChunkSlots = 32;

// Grow appends and trim frees on these boundaries, so chunks stay individually trimmable.
static uint32 DynamicWindNextChunkBoundary(uint32 Slot)
{
	return (Slot < GDynamicWindMaxChunkSlots)
		? FMath::RoundUpToPowerOfTwo(Slot + 1u)
		: uint32(Align(Slot + 1u, GDynamicWindMaxChunkSlots));
}

// Committed count needed to cover a demand of (Occupied + Unmet): doubles below the chunk size, then
// steps by it above (gentler than power-of-two at large counts), clamped to the ceiling.
static uint32 DynamicWindComputeTargetCommitted(uint32 Occupied, uint32 Unmet, uint32 Ceiling)
{
	const uint32 Wanted = Occupied + Unmet;
	const uint32 Target = (Wanted == 0u) ? 0u
		: (Wanted <= GDynamicWindMaxChunkSlots) ? FMath::RoundUpToPowerOfTwo(Wanted)
		: uint32(Align(Wanted, GDynamicWindMaxChunkSlots));
	return FMath::Min(Target, Ceiling);
}

void FDynamicWindTransformProvider::AllocCommittedChunks(FState::FAssetStateEntry& Entry, uint32 FromCommitted, uint32 ToCommitted, uint32 NumBones)
{
	for (uint32 Slot = FromCommitted; Slot < ToCommitted; )
	{
		const uint32 End       = FMath::Min(DynamicWindNextChunkBoundary(Slot), ToCommitted);
		const uint32 SlotCount = End - Slot;
		const uint32 NumElements = SlotCount * NumBones;
		const uint32 BoneStateOffset = uint32(BoneStateAllocator.Allocate(int32(NumElements)));
		Entry.BoneStateChunks.Add(FState::FBoneStateChunk{ Slot, BoneStateOffset, NumElements });
		Slot = End;
	}
}

void FDynamicWindTransformProvider::ProcessPendingOverrideRemovals()
{
	if (State.PendingOverrideRemoval.IsEmpty())
	{
		return;
	}

	ISkinningSceneExtension* SkinningSceneExtension = Scene.GetSkinningSceneExtension();
	if (!SkinningSceneExtension)
	{
		return;
	}

	constexpr uint64 OverrideRemovalGraceFrames = 3;
	const uint64 CurrentRenderFrame = GFrameNumberRenderThread;
	for (auto It = State.PendingOverrideRemoval.CreateIterator(); It; ++It)
	{
		if (State.AssetKeyToIndex.Contains(It.Key()))
		{
			It.RemoveCurrent();
			continue;
		}

		if (CurrentRenderFrame - It.Value().Key >= OverrideRemovalGraceFrames)
		{
			SkinningSceneExtension->UnregisterUniqueAnimationCountOverride(It.Value().Value);
			It.RemoveCurrent();
		}
	}
}

void FDynamicWindTransformProvider::PublishTracksSnapshot()
{
#if UE_ENABLE_DEBUG_DRAWING
	check(IsInRenderingThread());

	if (!DynamicWindTracksHUD::IsEnabled())
	{
		return;
	}

	FDynamicWindTracksSnapshot Snapshot;
	Snapshot.Capacity = uint32(State.SlotPoolAllocator.GetMaxSize());
	Snapshot.BoneStateUsed      = uint32(BoneStateAllocator.GetSparselyAllocatedSize());
	Snapshot.BoneStateWatermark = uint32(BoneStateAllocator.GetMaxSize());
	Snapshot.BoneStateBytesPerElement =
		uint32(sizeof(FDynamicWindBendState) + sizeof(FDynamicWindWorldState));

	for (const TPair<FAssetKey, FAssetEntry>& Pair : AssetLookup)
	{
		Snapshot.BoneStateCardinal += Pair.Value.CardinalStateCount;

		if (Pair.Value.CardinalStateBase != ~uint32(0) && Pair.Value.CardinalStateCount > 0u)
		{
			Snapshot.BoneStateSpans.Add({ Pair.Value.CardinalStateBase, Pair.Value.CardinalStateCount, true });
		}
	}

	Snapshot.Rows.Reserve(State.AssetStateEntries.Num());

	const ISkinningSceneExtension* SkinningSceneExtension = Scene.GetSkinningSceneExtension();
	const uint64 CurrentRenderFrame = GFrameNumberRenderThread;

	for (const FState::FAssetStateEntry& Entry : State.AssetStateEntries)
	{
		FDynamicWindTracksAssetRow& Row = Snapshot.Rows.AddDefaulted_GetRef();
		Row.AssetName    = Entry.Debug.AssetName;
		Row.AssetId      = Entry.AssetKey.AssetUniqueId;
		Row.Committed    = Entry.Info.NumCommittedSlots;
		Row.MinCommitted = Entry.MinCommittedSlots;
		Row.Peak         = Entry.HighWater;
		Row.Unmet        = Entry.DemandUnmet;

		Row.RequestedAnimationCount = Entry.Debug.RequestedAnimationCount;
		Row.AppliedAnimationCount   = SkinningSceneExtension ? SkinningSceneExtension->GetUniqueAnimationCount(Entry.BatchKey) : 0u;
		Row.OccupiedBits            = Entry.Debug.OccupiedBits;
		Row.LeakedBits              = Entry.Debug.LeakedBits;
		Row.DemandReadbackAgeFrames = Entry.Debug.LastDemandReadbackFrame != 0u
			? uint32(FMath::Min<uint64>(CurrentRenderFrame - Entry.Debug.LastDemandReadbackFrame, MAX_uint32 - 1u))
			: INDEX_NONE;
		Row.TimeBelowTrim           = Entry.TimeBelowTrim;

		constexpr uint64 BytesPerElement = sizeof(FDynamicWindBendState) + sizeof(FDynamicWindWorldState);
		uint64 Elements = 0;
		for (const FState::FBoneStateChunk& Chunk : Entry.BoneStateChunks)
		{
			Elements += Chunk.NumElements;
			if (Chunk.NumElements > 0u)
			{
				Snapshot.BoneStateSpans.Add({ Chunk.BoneStateOffset, Chunk.NumElements, false });
			}
		}
		Row.BoneStateBytes = Elements * BytesPerElement;

		Snapshot.TotalCommitted += Row.Committed;
		Snapshot.TotalUnmet     += Row.Unmet;
	}

	Snapshot.BoneStateSpans.Sort([](const FDynamicWindTracksSpan& A, const FDynamicWindTracksSpan& B)
		{ return A.Offset < B.Offset; });

	{
		uint32 Cursor = 0;
		auto AccountFreeRun = [&Snapshot](uint32 RunSize)
		{
			if (RunSize > 0u)
			{
				++Snapshot.BoneStateFreeRunCount;
				Snapshot.BoneStateLargestFreeRun = FMath::Max(Snapshot.BoneStateLargestFreeRun, RunSize);
			}
		};

		for (const FDynamicWindTracksSpan& Span : Snapshot.BoneStateSpans)
		{
			if (Span.Offset > Cursor)
			{
				AccountFreeRun(Span.Offset - Cursor);
			}
			Cursor = FMath::Max(Cursor, Span.Offset + Span.Size);
		}

		if (Snapshot.BoneStateWatermark > Cursor)
		{
			AccountFreeRun(Snapshot.BoneStateWatermark - Cursor);
		}
	}

	Snapshot.DemandReadbacksPending = uint32(PendingDemandReadbacks.Num());
	Snapshot.OldestDemandReadbackAgeFrames = PendingDemandReadbacks.IsEmpty()
		? 0u
		: uint32(FMath::Min<uint64>(CurrentRenderFrame - PendingDemandReadbacks[0].EnqueueFrame, MAX_uint32 - 1u));

	if (DynamicWindTracksHUD::WantsPipelineDiagnostics())
	{
		Snapshot.bPipelineDiagnosticsRequested = true;
		Snapshot.bPipelineShadersAvailable = IsDebugPipelineActive();
		if (Debug.PipelineCounters.Num() == DYNAMIC_WIND_DEBUG_NUM_COUNTERS)
		{
			Snapshot.PipelineCounters = Debug.PipelineCounters;
			Snapshot.PipelineCountersAgeFrames = uint32(FMath::Min<uint64>(CurrentRenderFrame - Debug.PipelineCountersFrame, MAX_uint32 - 1u));
		}
	}

	DynamicWindTracksHUD::Publish(MoveTemp(Snapshot));
#endif
}

#if UE_ENABLE_DEBUG_DRAWING
void FDynamicWindTransformProvider::EnqueueDebugPipelineReadback(FRDGBuilder& GraphBuilder, FRDGBufferRef DebugCountersRDG, bool bHasAssetAudit)
{
	// Diagnostics only; a bounded queue keeps a slow GPU from piling up staging buffers.
	constexpr int32 MaxPendingPipelineReadbacks = 8;
	if (Debug.PendingPipelineReadbacks.Num() >= MaxPendingPipelineReadbacks)
	{
		return;
	}

	FDynamicWindProviderDebugState::FPendingPipelineReadback& Pending = Debug.PendingPipelineReadbacks.AddDefaulted_GetRef();
	Pending.Readback = MakeUnique<FRHIGPUBufferReadback>(TEXT("DynamicWind.Debug.PipelineCounters"));
	Pending.NumBytes = int32(DebugCountersRDG->Desc.GetSize());
	Pending.EnqueueFrame = GFrameNumberRenderThread;
	Pending.bHasAssetAudit = bHasAssetAudit;
	Pending.Generations.SetNumUninitialized(State.AssetStateEntries.GetMaxIndex());
	for (int32 GenerationIndex = 0; GenerationIndex < Pending.Generations.Num(); ++GenerationIndex)
	{
		Pending.Generations[GenerationIndex] = State.AssetStateEntries.IsValidIndex(GenerationIndex) ? State.AssetStateEntries[GenerationIndex].Generation : 0u;
	}

	AddEnqueueCopyPass(GraphBuilder, Pending.Readback.Get(), DebugCountersRDG, uint32(Pending.NumBytes));
}

void FDynamicWindTransformProvider::DrainDebugPipelineReadbacks()
{
	while (!Debug.PendingPipelineReadbacks.IsEmpty() && Debug.PendingPipelineReadbacks[0].Readback->IsReady())
	{
		FDynamicWindProviderDebugState::FPendingPipelineReadback Done = MoveTemp(Debug.PendingPipelineReadbacks[0]);
		Debug.PendingPipelineReadbacks.RemoveAt(0, EAllowShrinking::No);

		const uint32* Data = static_cast<const uint32*>(Done.Readback->Lock(uint32(Done.NumBytes)));
		if (!Data)
		{
			continue;
		}

		const int32 NumValues = Done.NumBytes / int32(sizeof(uint32));
		if (NumValues >= DYNAMIC_WIND_DEBUG_NUM_COUNTERS)
		{
			Debug.PipelineCounters = TArray<uint32>(Data, DYNAMIC_WIND_DEBUG_NUM_COUNTERS);
			Debug.PipelineCountersFrame = Done.EnqueueFrame;
		}

		const int32 NumAssets = Done.bHasAssetAudit ? (NumValues - DYNAMIC_WIND_DEBUG_NUM_COUNTERS) / DYNAMIC_WIND_DEBUG_ASSET_STRIDE : 0;
		for (int32 AssetIndex = 0; AssetIndex < NumAssets; ++AssetIndex)
		{
			if (!State.AssetStateEntries.IsValidIndex(AssetIndex)
				|| !Done.Generations.IsValidIndex(AssetIndex)
				|| Done.Generations[AssetIndex] != State.AssetStateEntries[AssetIndex].Generation)
			{
				continue;
			}

			FState::FAssetStateEntry& Entry = State.AssetStateEntries[AssetIndex];
			const uint32* AssetData = Data + DYNAMIC_WIND_DEBUG_NUM_COUNTERS + AssetIndex * DYNAMIC_WIND_DEBUG_ASSET_STRIDE;
			Entry.Debug.OccupiedBits = AssetData[DYNAMIC_WIND_DEBUG_ASSET_OCCUPIED_BITS];
			Entry.Debug.LeakedBits   = AssetData[DYNAMIC_WIND_DEBUG_ASSET_LEAKED_BITS];
		}

		Done.Readback->Unlock();
	}
}
#endif

void FDynamicWindTransformProvider::PerAssetDemandDrainReadbacks()
{
	while (!PendingDemandReadbacks.IsEmpty() && PendingDemandReadbacks[0].Readback->IsReady())
	{
		FPendingDemandReadback Done = MoveTemp(PendingDemandReadbacks[0]);
		PendingDemandReadbacks.RemoveAt(0, EAllowShrinking::No);

		if (Done.Stride <= 0)
		{
			continue;
		}

		const uint32* Data = (const uint32*)Done.Readback->Lock(Done.Stride);
		if (!Data)
		{
			continue;
		}

		const int32 NumAssets = Done.Stride / (int32(sizeof(uint32)) * int32(DYNAMIC_WIND_PER_ASSET_DEMAND_STRIDE));
		for (int32 Idx = 0; Idx < NumAssets; ++Idx)
		{
			if (!State.AssetStateEntries.IsValidIndex(Idx))
			{
				continue;
			}

			// Drop data for an index recycled to a different asset since the readback was enqueued.
			FState::FAssetStateEntry& Entry = State.AssetStateEntries[Idx];
			if (Done.Generations.IsValidIndex(Idx) && Done.Generations[Idx] != Entry.Generation)
			{
				continue;
			}

			const uint32 Unmet     = Data[Idx * DYNAMIC_WIND_PER_ASSET_DEMAND_STRIDE + DYNAMIC_WIND_PER_ASSET_DEMAND_UNMET];
			const uint32 HighWater = Data[Idx * DYNAMIC_WIND_PER_ASSET_DEMAND_STRIDE + DYNAMIC_WIND_PER_ASSET_DEMAND_HIGHWATER];
			if (Unmet > 0)
			{
				Entry.DemandUnmet = FMath::Max(Entry.DemandUnmet, Unmet);
			}
			Entry.HighWater = HighWater;
#if UE_ENABLE_DEBUG_DRAWING
			Entry.Debug.LastDemandReadbackFrame = GFrameNumberRenderThread;
#endif
		}

		Done.Readback->Unlock();
	}
}

void FDynamicWindTransformProvider::ReconcileAssetState(float DeltaSeconds)
{
	ISkinningSceneExtension* SkinningSceneExtension = Scene.GetSkinningSceneExtension();
	if (!SkinningSceneExtension)
	{
		return;
	}

	for (auto It = State.AssetStateEntries.CreateIterator(); It; ++It)
	{
		FState::FAssetStateEntry& Entry = *It;
		const int32 Index = It.GetIndex();

		const uint32 UniqueAnimationCount = SkinningSceneExtension->GetUniqueAnimationCount(Entry.BatchKey);
		if (UniqueAnimationCount >= DYNAMIC_WIND_DIRECTIONALITY_SLICES)
		{
			const uint32 TargetSlots  = UniqueAnimationCount - DYNAMIC_WIND_DIRECTIONALITY_SLICES;
			const uint32 CurrentSlots = Entry.Info.NumCommittedSlots;
			if (TargetSlots != CurrentSlots)
			{
				if (TargetSlots > CurrentSlots)
				{
					AllocCommittedChunks(Entry, CurrentSlots, TargetSlots, UE::HLSL::GetBonesPerSlot(Entry.Info));
				}
				else
				{
					// Free chunks lying entirely at/above TargetSlots (boundary-aligned, ascending).
					while (Entry.BoneStateChunks.Num() > 0 && Entry.BoneStateChunks.Last().StartSlot >= TargetSlots)
					{
						const FState::FBoneStateChunk Chunk = Entry.BoneStateChunks.Pop();
						BoneStateAllocator.Free(int32(Chunk.BoneStateOffset), int32(Chunk.NumElements));
					}
				}

				Entry.Info.NumCommittedSlots = TargetSlots;
				State.PendingInfoUploads.Add(Index);
			}
		}

		const uint32 Committed = Entry.Info.NumCommittedSlots;
		const uint32 Ceiling   = UE::HLSL::GetMaxActiveInstances(Entry.Info);
		const uint32 Floor      = Entry.MinCommittedSlots;
		const uint32 Unmet      = Entry.DemandUnmet;

		// HighWater stays INDEX_NONE until a current-generation readback lands; treat that as 0 occupancy for
		// growth, and block the trim outright so a stale post-recreate sentinel can't shrink a live pool.
		const uint32 Occupancy  = (Entry.HighWater == INDEX_NONE) ? 0u : Entry.HighWater;
		const uint32 GrowTarget = FMath::Max(Floor, DynamicWindComputeTargetCommitted(Occupancy, Unmet, Ceiling));

		uint32 Desired = Committed;
		if (GrowTarget > Committed)
		{
			Desired = GrowTarget;
			Entry.TimeBelowTrim = 0.f;
		}
		else if (Entry.HighWater != INDEX_NONE && Unmet == 0u)
		{
			const uint32 TrimTarget = FMath::Max(Floor, (Occupancy == 0u) ? 0u : DynamicWindComputeTargetCommitted(Occupancy, 0u, Ceiling));
			if (TrimTarget < Committed)
			{
				Entry.TimeBelowTrim += DeltaSeconds;
				if (Entry.TimeBelowTrim >= GDynamicWindTrimDecayTime)
				{
					Desired = TrimTarget;
					Entry.TimeBelowTrim = 0.f;
				}
			}
			else
			{
				Entry.TimeBelowTrim = 0.f;
			}
		}
		else
		{
			Entry.TimeBelowTrim = 0.f;
		}

		// consume; a fresh readback re-sets it if still exhausted
		Entry.DemandUnmet = 0;

		if (Desired != Committed)
		{
			SkinningSceneExtension->RegisterUniqueAnimationCountOverride(Entry.BatchKey, DYNAMIC_WIND_DIRECTIONALITY_SLICES + Desired);
#if UE_ENABLE_DEBUG_DRAWING
			Entry.Debug.RequestedAnimationCount = DYNAMIC_WIND_DIRECTIONALITY_SLICES + Desired;
#endif
		}
	}

	BoneStateAllocator.Consolidate();

	for (int32 UploadIndex : State.PendingInfoUploads)
	{
		if (!State.AssetStateEntries.IsValidIndex(UploadIndex))
		{
			continue;
		}

		FState::FAssetStateEntry& UploadEntry = State.AssetStateEntries[UploadIndex];

		if (!State.AssetInfoUploader)
		{
			State.AssetInfoUploader = MakeUnique<FState::FAssetInfoUploader>();
		}

		TArrayView<FDynamicWindAssetInfo> InfoDst = State.AssetInfoUploader->AddMultiple_GetRef(UploadIndex, 1);
		InfoDst[0] = UploadEntry.Info;

		const uint32 UploadNumBones = UE::HLSL::GetBonesPerSlot(UploadEntry.Info);
		for (const FState::FBoneStateChunk& Chunk : UploadEntry.BoneStateChunks)
		{
			const uint32 SlotCount = (UploadNumBones > 0u) ? (Chunk.NumElements / UploadNumBones) : 0u;
			if (!State.BoneBlockMapUploader)
			{
				State.BoneBlockMapUploader = MakeUnique<FState::FBoneBlockMapUploader>();
			}

			TArrayView<uint32> MapDst = State.BoneBlockMapUploader->AddMultiple_GetRef(int32(UploadEntry.Info.BoneBlockMapBase + Chunk.StartSlot), int32(SlotCount));

			for (uint32 Index = 0; Index < SlotCount; ++Index)
			{
				MapDst[Index] = Chunk.BoneStateOffset + Index * UploadNumBones;
			}
		}
	}
	State.PendingInfoUploads.Reset();
}

void FDynamicWindTransformProvider::EnqueueDemandReadback(FRDGBuilder& GraphBuilder, FRDGBufferRef PerAssetDemandRDG)
{
	const uint32 QueueNumEntries = uint32(State.AssetStateEntries.GetMaxIndex());
	check(QueueNumEntries > 0);
	const int32 DemandStride = int32(QueueNumEntries) * int32(DYNAMIC_WIND_PER_ASSET_DEMAND_STRIDE) * int32(sizeof(uint32));

	auto DemandReadback = MakeUnique<FRHIGPUBufferReadback>(TEXT("DynamicWind.PerAssetDemand"));
	FRHIGPUBufferReadback* DemandReadbackRaw = DemandReadback.Get();
	FPendingDemandReadback& DemandPending = PendingDemandReadbacks.Emplace_GetRef(MoveTemp(DemandReadback), DemandStride);
#if UE_ENABLE_DEBUG_DRAWING
	DemandPending.EnqueueFrame = GFrameNumberRenderThread;
#endif
	DemandPending.Generations.SetNumUninitialized(State.AssetStateEntries.GetMaxIndex());

	for (int32 GenerationIndex = 0; GenerationIndex < DemandPending.Generations.Num(); ++GenerationIndex)
	{
		DemandPending.Generations[GenerationIndex] = State.AssetStateEntries.IsValidIndex(GenerationIndex) ? State.AssetStateEntries[GenerationIndex].Generation : 0u;
	}

	AddEnqueueCopyPass(GraphBuilder, DemandReadbackRaw, PerAssetDemandRDG, DemandStride);
}

void FDynamicWindTransformProvider::RegisterProxy(
	FInstancedSkinningSceneExtensionProxy* ExtensionProxy,
	const UDynamicWindSkeletalData* InSkeletalData,
	TInterval<uint32> ActiveInstances)
{
	// Pre-conditions enforced by UDynamicWindData::CreateRenderProxy:
	//   - DynamicWind.Enable is true, so the subsystem exists and Register() ran ⇒ bIsRegistered.
	//   - ExtensionProxy->GetSkinnedAsset() is a USkeletalMesh (Cast<>'d in CreateRenderProxy).
	//   - InSkeletalData is non-null (FDynamicWindDataProxy ctor check()s it).
	check(bIsRegistered);
	const USkeletalMesh* SkeletalMesh = CastChecked<USkeletalMesh>(ExtensionProxy->GetSkinnedAsset());
	check(InSkeletalData != nullptr);

	const USkeleton* Skeleton = SkeletalMesh->GetSkeleton();
	const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();

	const UDynamicWindSkeletalData* Data = InSkeletalData;
	const uint64 UserDataHash = Data->GetSkeletalDataHash();

	// Bone data and the simulation chain stay in skeleton space; the unified map is
	// consulted only when emitting writes. Nanite-only proxies may register without a
	// unified map — see CreateRenderProxy for the gating logic.
	const FSkeletalMeshRenderData* RenderData = SkeletalMesh->GetResourceForRendering();
	const TConstArrayView<FBoneIndexType> UnifiedToSkeleton = RenderData && RenderData->HasUnifiedBoneMap()
		? RenderData->GetUnifiedBoneMap()
		: TConstArrayView<FBoneIndexType>{};
	const FSkeletalMeshUnifiedBoneIndices UnifiedIndices(UnifiedToSkeleton);
	const FSkeletalMeshUnifiedBoneIndices* UnifiedIndicesPtr = UnifiedToSkeleton.IsEmpty() ? nullptr : &UnifiedIndices;
	const uint32 NumBonesInSkeleton = uint32(RefSkeleton.GetNum());

	const FAssetKey AssetKey{ SkeletalMesh->GetUniqueID() };
	FAssetEntry& SkeletonEntry = AssetLookup.FindOrAdd(AssetKey);

	++SkeletonEntry.ReferenceCount;
	if (SkeletonEntry.ReferenceCount == 1)
	{
		const FSkeletalMeshObject* MeshObject = ExtensionProxy->GetMeshObject();
		SkeletonEntry.Data.BoneDataOffset = BoneDataAllocator.Allocate(NumBonesInSkeleton);
		SkeletonEntry.NumBones = NumBonesInSkeleton;
		SkeletonEntry.bIsNanite = MeshObject->IsNaniteMesh();
	#if DYNAMIC_WIND_DEBUG_SKELETON_NAMES
		SkeletonEntry.SkeletonName = Skeleton->GetFName();
	#endif

		TArray<uint32> PackedPathData;
		BuildLeafBonePathData(RefSkeleton, UnifiedIndicesPtr, PackedPathData, SkeletonEntry.NumLeafBones);

		SkeletonEntry.PathBufferSize = uint32(PackedPathData.Num());
		SkeletonEntry.PathBufferSlot = LeafPathAllocator.Allocate(SkeletonEntry.PathBufferSize);

		SkeletonEntry.Data.LeafBonePathBufferOffset = SkeletonEntry.PathBufferSlot * sizeof(uint32);
		SkeletonEntry.Data.NumLeafBones             = SkeletonEntry.NumLeafBones;
		SkeletonEntry.Data.NumBones                  = NumBonesInSkeleton;

		// Allocate per-asset cardinal sim state: 8 directionality slices × NumBones.
		// Tracks promoted from cardinal seed their first-frame state from this region.
		if (!IsDynamicWindParametricMode())
		{
			SkeletonEntry.CardinalStateCount = DYNAMIC_WIND_DIRECTIONALITY_SLICES * NumBonesInSkeleton;
			SkeletonEntry.CardinalStateBase  = BoneStateAllocator.Allocate(SkeletonEntry.CardinalStateCount);
		}
		SkeletonEntry.Data.CardinalStateBase = SkeletonEntry.CardinalStateBase;
		SkeletonEntry.PendingLeafPathData = MoveTemp(PackedPathData);
	}
	else
	{
		check(SkeletonEntry.Data.BoneDataOffset != INDEX_NONE);
		check(SkeletonEntry.NumBones == NumBonesInSkeleton);
	}

	if (SkeletonEntry.ReferenceCount == 1 || SkeletonEntry.UserDataHash != UserDataHash)
	{
		const FBoxSphereBounds Bounds = SkeletalMesh->GetBounds();

		SkeletonEntry.UserDataHash = UserDataHash;
		SkeletonEntry.Data.PackedSimGroupAndGroundCover = 0;
		SetMaxSimulationGroupIndex(SkeletonEntry.Data, uint32(FMath::Max(Data->SimulationGroups.Num() - 1, 0)));
		SetIsGroundCover(SkeletonEntry.Data, Data->bIsGroundCover ? 1u : 0u);
		SkeletonEntry.Data.SkeletonHeight  = Bounds.BoxExtent.Z + Bounds.Origin.Z;
		SkeletonEntry.AssetSphereRadius    = float(Bounds.SphereRadius);
		SkeletonEntry.Data.GustAttenuation = Data->GustAttenuation;

		WriteBoneDataForSkeleton(SkeletonEntry, Data, RefSkeleton, NumBonesInSkeleton);
		DirtyAssets.Add(AssetKey);
	}

	FProxyUserData* UserData = new FProxyUserData();
	ExtensionProxy->SetUserData(UserData);

	State.Primitives.Add(ExtensionProxy);

	if (ActiveInstances.Max == 0)
	{
		return;
	}

	State.PendingOverrideRemoval.Remove(AssetKey);
	if (int32* Existing = State.AssetKeyToIndex.Find(AssetKey))
	{
		UserData->AssetEntryIndex = *Existing;
		++State.AssetStateEntries[UserData->AssetEntryIndex].RefCount;
	}
	else
	{
		FState::FAssetStateEntry Entry;
		Entry.AssetKey = AssetKey;

		const FAssetEntry* AssetEntryPtr = AssetLookup.Find(AssetKey);
		const uint32 NumLeafBones    = AssetEntryPtr ? AssetEntryPtr->NumLeafBones : 0u;
		const uint32 HashCapacity = FMath::RoundUpToPowerOfTwo(ActiveInstances.Max * 2u);

		Entry.Info.SlotPoolBaseOffset   = uint32(State.SlotPoolAllocator.Allocate(int32(ActiveInstances.Max)));
		Entry.Info.SlotBitmapBaseOffset = uint32(State.SlotBitmapAllocator.Allocate(int32(FMath::DivideAndRoundUp(ActiveInstances.Max, 32u))));
		Entry.Info.HashBaseOffset       = uint32(State.HashSpaceAllocator.Allocate(int32(HashCapacity)));
		Entry.Info.BoneBlockMapBase     = uint32(State.BoneBlockMapAllocator.Allocate(int32(ActiveInstances.Max)));
		Entry.Info.CardinalStateBase    = AssetEntryPtr ? AssetEntryPtr->CardinalStateBase : 0u;
		Entry.Info.NumCommittedSlots    = 0u;
		UE::HLSL::SetBonesPerSlotAndLeaf(Entry.Info, NumBonesInSkeleton, NumLeafBones);
		UE::HLSL::SetMaxActiveAndHashCap(Entry.Info, ActiveInstances.Max, HashCapacity);

		Entry.RefCount          = 1;
		Entry.Generation        = ++State.NextGeneration;
		Entry.MinCommittedSlots = ActiveInstances.Min;
		Entry.BatchKey          = ExtensionProxy->GetBatchKey();
#if UE_ENABLE_DEBUG_DRAWING
		if (const USkinnedAsset* NamedAsset = ExtensionProxy->GetSkinnedAsset())
		{
			Entry.Debug.AssetName = NamedAsset->GetFName();
		}
#endif

		UserData->AssetEntryIndex = State.AssetStateEntries.Add(Entry);
		State.AssetKeyToIndex.Add(AssetKey, UserData->AssetEntryIndex);
		State.PendingSeeds.Add(UserData->AssetEntryIndex);
		State.PendingSlotClears.Emplace(Entry.Info.SlotPoolBaseOffset, ActiveInstances.Max);
		State.PendingInfoUploads.Add(UserData->AssetEntryIndex);
	}
}

static constexpr float DynamicWindMinDampingRatio = 0.005f;

static float DynamicWindSettlingTimeForDampingRatio(const float FrequencyHz, const float DampingRatio)
{
	const float Omega = 2.0f * UE_PI * FrequencyHz;
	return (DampingRatio > 1.0e-4f && Omega > 1.0e-4f) ? 3.0f / (Omega * DampingRatio) : 0.0f;
}

static float DynamicWindDampingRatioForSettlingTime(const float FrequencyHz, const float SettlingTimeSeconds)
{
	const float Omega = 2.0f * UE_PI * FrequencyHz;
	return (SettlingTimeSeconds > 1.0e-4f && Omega > 1.0e-4f) ? 3.0f / (Omega * SettlingTimeSeconds) : 0.0f;
}

static float DynamicWindClampRampMultiplier(
	const float Multiplier,
	const float MinFreqHz,
	const float MaxFreqHz,
	const float EndpointFrequencyA,
	const float EndpointFrequencyB)
{
	const float FreqLo = FMath::Max(FMath::Min(EndpointFrequencyA, EndpointFrequencyB), 1.0e-4f);
	const float FreqHi = FMath::Max(FMath::Max(EndpointFrequencyA, EndpointFrequencyB), 1.0e-4f);

	const float MinMultiplier = FMath::Min(MinFreqHz, FreqLo) / FreqLo;
	const float MaxMultiplier = FMath::Max(MaxFreqHz, FreqHi) / FreqHi;

	return (MinMultiplier <= MaxMultiplier)
		? FMath::Clamp(Multiplier, MinMultiplier, MaxMultiplier)
		: Multiplier;
}

void DynamicWindBuildModalInputs(
	const UDynamicWindSkeletalData& Data,
	TArray<FDynamicWindModalInputs>& OutInputs)
{
	const int32 NumBones = Data.MeshBoneData.Num();
	OutInputs.SetNumZeroed(NumBones);
	if (NumBones == 0)
	{
		return;
	}

	bool bAssetHasAuthoredRadius = false;
	for (const FDynamicWindMeshBoneData& Bone : Data.MeshBoneData)
	{
		if (Bone.bUsedAuthoredRadius != 0 && Bone.CrossSectionRadius > 0.0f)
		{
			bAssetHasAuthoredRadius = true;
			break;
		}
	}

	if (!bAssetHasAuthoredRadius)
	{
		for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		{
			OutInputs[BoneIndex].Status = (BoneIndex == 0)
				? EDynamicWindModalStatus::SkeletonRoot
				: EDynamicWindModalStatus::NoAuthoredData;
		}

		return;
	}

	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		const FDynamicWindMeshBoneData& Bone = Data.MeshBoneData[BoneIndex];
		FDynamicWindModalInputs& Out = OutInputs[BoneIndex];
		Out.BoneModalFrequencyHz = Bone.ModalFrequencyHz;
		Out.EffectiveRadiusM = Bone.EffectiveStructuralRadiusM > 0.0f ? Bone.EffectiveStructuralRadiusM : Bone.CrossSectionRadius;
		Out.ModalLengthM = Bone.ModalLengthM;
		Out.JointInertiaKgM2 = Bone.StructuralJointInertiaKgM2;
		Out.bAuthoredChain = Bone.bUsedAuthoredRadius != 0;
		Out.ChainOriginBoneIndex = Data.GetBoneChainOriginBoneIndex(BoneIndex);
		Out.Status = BoneIndex == 0
			? EDynamicWindModalStatus::SkeletonRoot
			: static_cast<EDynamicWindModalStatus>(Bone.ModalStatus);
		Out.bUsesModalData = Out.Status == EDynamicWindModalStatus::Valid;
	}
}

static float DynamicWindLengthRampMultiplier(
	const FDynamicWindBonePhysicsParameters& Params,
	const FDynamicWindBonePhysicsParameters& ParamsAtBase,
	const FDynamicWindBonePhysicsParameters& ParamsAtTip,
	const float LongestPathArcLength,
	const bool  bIsTrunkBone)
{
	const float ReferenceLength = bIsTrunkBone
		? CVarDynamicWindTrunkLengthReference.GetValueOnAnyThread()
		: CVarDynamicWindBranchLengthReference.GetValueOnAnyThread();

	float LengthVariation = Params.LengthFrequencyVariation;

	if (bIsTrunkBone)
	{
		const float KneeStart = CVarDynamicWindTrunkLengthFrequencyKneeStart.GetValueOnAnyThread();
		const float KneeEnd   = CVarDynamicWindTrunkLengthFrequencyKneeEnd.GetValueOnAnyThread();
		if (KneeEnd > KneeStart)
		{
			const float Alpha = FMath::Clamp(
				(LongestPathArcLength - KneeStart) / (KneeEnd - KneeStart), 0.0f, 1.0f);
			const float SmoothAlpha = Alpha * Alpha * (3.0f - 2.0f * Alpha);

			LengthVariation = FMath::Lerp(
				CVarDynamicWindTrunkLengthFrequencyKneeVariation.GetValueOnAnyThread(),
				LengthVariation,
				SmoothAlpha);
		}
	}

	const float Multiplier = FMath::Pow(
		FMath::Max(ReferenceLength, 0.01f) / FMath::Max(LongestPathArcLength, 0.01f),
		LengthVariation);

	const float MinFreqHz = bIsTrunkBone
		? CVarDynamicWindTrunkLengthFrequencyMin.GetValueOnAnyThread()
		: CVarDynamicWindBranchLengthFrequencyMin.GetValueOnAnyThread();
	const float MaxFreqHz = bIsTrunkBone
		? CVarDynamicWindTrunkLengthFrequencyMax.GetValueOnAnyThread()
		: CVarDynamicWindBranchLengthFrequencyMax.GetValueOnAnyThread();

	return DynamicWindClampRampMultiplier(
		Multiplier, MinFreqHz, MaxFreqHz, ParamsAtBase.Frequency, ParamsAtTip.Frequency);
}

static float DynamicWindCompressModalFrequency(const float PhysicalFrequencyHz)
{
	const float SourceMinHz = FMath::Max(CVarDynamicWindModalCompressSourceMin.GetValueOnAnyThread(), 1.0e-4f);
	const float SourceMaxHz = FMath::Max(CVarDynamicWindModalCompressSourceMax.GetValueOnAnyThread(), SourceMinHz * 1.0001f);
	const float TargetMinHz = FMath::Max(CVarDynamicWindModalCompressTargetMin.GetValueOnAnyThread(), 1.0e-4f);
	const float TargetMaxHz = FMath::Max(CVarDynamicWindModalCompressTargetMax.GetValueOnAnyThread(), 1.0e-4f);
	const float Gamma       = FMath::Max(CVarDynamicWindModalCompressGamma.GetValueOnAnyThread(), 1.0e-3f);

	const float LogSourceRange = FMath::Max(FMath::Loge(SourceMaxHz / SourceMinHz), 1.0e-4f);
	const float LogTargetRange = FMath::Loge(TargetMaxHz / TargetMinHz);

	const float NormalizedLogPosition = FMath::Loge(PhysicalFrequencyHz / SourceMinHz) / LogSourceRange;
	const float ShapedLogPosition     = FMath::Sign(NormalizedLogPosition)
		* FMath::Pow(FMath::Abs(NormalizedLogPosition), Gamma);

	return TargetMinHz * FMath::Exp(ShapedLogPosition * LogTargetRange);
}

FDynamicWindResolvedBonePhysics DynamicWindResolveBonePhysics(
	const FDynamicWindBonePhysicsParameters& Params,
	const FDynamicWindBonePhysicsParameters& ParamsAtBase,
	const FDynamicWindBonePhysicsParameters& ParamsAtTip,
	const float LongestPathArcLength,
	const bool  bIsTrunkBone,
	const FDynamicWindModalInputs& ModalRamp,
	const FDynamicWindDampingInputs& DampingInputs)
{
	const bool bUsePhysicalModalFrequency = CVarDynamicWindModalUsePhysicalFrequency.GetValueOnAnyThread() != 0;
	const float ModalFrequencyHz = ModalRamp.BoneModalFrequencyHz;

	const bool bUseModalFrequency = bUsePhysicalModalFrequency
		&& ModalRamp.Status == EDynamicWindModalStatus::Valid;
	const bool bUseModalDamping   = bUseModalFrequency
		&& DampingInputs.SubtreeMass > 0.0f
		&& DampingInputs.SubtreeDragArea > 0.0f;

	float TargetFreqHz  = Params.Frequency;
	float SettlingScale = 1.0f;
	float CurvatureGain = 1.0f;

	const float AmplitudeReferenceHz = FMath::Max(Params.Frequency, 1.0e-4f);
	float FrequencyMultiplier = 1.0f;

	if (bUseModalFrequency)
	{
		const float Calibration = FMath::Max(CVarDynamicWindModalFrequencyCalibration.GetValueOnAnyThread(), 0.0f);
		const float ModalFrequencyScale = FMath::Max(Params.ModalFrequencyScale, 0.0f);
		const float PhysicalFrequencyHz = FMath::Max(ModalFrequencyHz * Calibration * ModalFrequencyScale, 1.0e-4f);
		const float RemappedFrequencyHz = bIsTrunkBone
			? PhysicalFrequencyHz
			: DynamicWindCompressModalFrequency(PhysicalFrequencyHz);

		const float AbsoluteMinFrequencyHz = FMath::Max(CVarDynamicWindModalFrequencyMin.GetValueOnAnyThread(), 1.0e-4f);
		const float AbsoluteMaxFrequencyHz = FMath::Max(
			CVarDynamicWindModalFrequencyMax.GetValueOnAnyThread(), AbsoluteMinFrequencyHz);
		TargetFreqHz = FMath::Clamp(RemappedFrequencyHz, AbsoluteMinFrequencyHz, AbsoluteMaxFrequencyHz);

		FrequencyMultiplier = DynamicWindClampRampMultiplier(
			RemappedFrequencyHz / AmplitudeReferenceHz,
			AbsoluteMinFrequencyHz,
			AbsoluteMaxFrequencyHz,
			ParamsAtBase.Frequency,
			ParamsAtTip.Frequency);
	}
	else
	{
		FrequencyMultiplier = DynamicWindLengthRampMultiplier(
			Params, ParamsAtBase, ParamsAtTip, LongestPathArcLength, bIsTrunkBone);
		TargetFreqHz = FMath::Max(Params.Frequency * FrequencyMultiplier, 1.0e-4f);
	}

	// Shortening the settle by the factor the frequency rose holds frequency * settling time, and so the
	// damping ratio, fixed along the ramp.
	const float RampExponent = FMath::Clamp( CVarDynamicWindSettlingTimeRampExponent.GetValueOnAnyThread(), 0.0f, 2.0f);
	SettlingScale = 1.0f / FMath::Max(FMath::Pow(FrequencyMultiplier, RampExponent), 1.0e-4f);

	// Frequency and damping stay physical; only the equilibrium is scaled, so this moves amplitude alone.
	// Full compensation cancels the multiplier-squared stiffening exactly.
	const float Compensation = FMath::Clamp(bIsTrunkBone
		? CVarDynamicWindTrunkStiffnessCompensation.GetValueOnAnyThread()
		: CVarDynamicWindBranchStiffnessCompensation.GetValueOnAnyThread(), 0.0f, 1.0f);
	CurvatureGain = FMath::Pow(FrequencyMultiplier, 2.0f * Compensation) * FMath::Max(Params.StiffnessCompensationScale, 0.0f);

	// Bound the scale by the endpoints, so the whole ramp shifts together and the resolved base-to-tip
	// ratio survives. Clamping each bone's seconds would pin an over-long ramp flat against the ceiling.
	{
		const float MinSettlingTime = 0.1f;
		const float MaxSettlingTime = FMath::Max(bIsTrunkBone
			? CVarDynamicWindTrunkMaxSettlingTime.GetValueOnAnyThread()
			: CVarDynamicWindBranchMaxSettlingTime.GetValueOnAnyThread(), MinSettlingTime);

		const float SettleLo = FMath::Max(FMath::Min(ParamsAtBase.SettlingTime, ParamsAtTip.SettlingTime), 1.0e-4f);
		const float SettleHi = FMath::Max(FMath::Max(ParamsAtBase.SettlingTime, ParamsAtTip.SettlingTime), 1.0e-4f);

		// Plain ratios. Taking the wider of bound and endpoint resolved a ceiling below the settle to a scale
		// of 1, so the bound could only ever widen the window and never bite.
		const float MaxScale = MaxSettlingTime / SettleHi;
		const float MinScale = MinSettlingTime / SettleLo;

		// The ceiling wins where the ramp's own spread cannot fit the window, being the safety property.
		SettlingScale = FMath::Min(SettlingScale, MaxScale);
		SettlingScale = FMath::Max(SettlingScale, FMath::Min(MinScale, MaxScale));
	}

	FDynamicWindResolvedBonePhysics Out;
	Out.ModalStatus                   = ModalRamp.Status;
	Out.ModalFrequencyHz              = ModalFrequencyHz;
	Out.EffectiveRadiusM              = ModalRamp.EffectiveRadiusM;
	Out.FrequencyHz                   = TargetFreqHz;
	Out.RequestedSettlingTimeSeconds  = Params.SettlingTime * SettlingScale;

	if (bUseModalDamping && TargetFreqHz > 1.0e-4f)
	{
		const float MaterialZeta = 0.5f * FMath::Max(CVarDynamicWindModalWoodLossFactor.GetValueOnAnyThread(), 0.0f);
		const float FoliageFraction = FMath::Clamp(DampingInputs.SubtreeLeafFraction, 0.0f, 1.0f);
		const float FoliageZeta = FMath::Max(CVarDynamicWindModalFoliageDampingRatio.GetValueOnAnyThread(), 0.0f);
		const float ContactZeta = FoliageZeta * FoliageFraction;
		const float PhysicalZeta = FMath::Clamp(MaterialZeta + ContactZeta, DynamicWindMinDampingRatio, 1.0f);

		const float MaxPhysicalSettlingTime = FMath::Max(
			bIsTrunkBone
				? CVarDynamicWindTrunkMaxSettlingTime.GetValueOnAnyThread()
				: CVarDynamicWindBranchMaxSettlingTime.GetValueOnAnyThread(),
			0.1f);

		Out.RequestedSettlingTimeSeconds = FMath::Clamp(DynamicWindSettlingTimeForDampingRatio(TargetFreqHz, PhysicalZeta), 0.1f, MaxPhysicalSettlingTime);

		// Re-derive the ratio from the capped settle so the two never disagree.
		Out.DampingRatio = FMath::Clamp(
			DynamicWindDampingRatioForSettlingTime(TargetFreqHz, Out.RequestedSettlingTimeSeconds),
			DynamicWindMinDampingRatio, 1.0f);
	}
	else
	{
		// Authored path: RequestedSettlingTimeSeconds was already set above from the authored settle and the
		// ramp scale, and is deliberately left untouched here.
		Out.DampingRatio = DynamicWindDampingRatioForSettlingTime(TargetFreqHz, Out.RequestedSettlingTimeSeconds);
	}

	Out.CurvatureGain = CurvatureGain;

	// The integrator saturates the damping ratio to [MinDampingRatio, 1]. Inverting those bounds gives the
	// settle the motion can actually reach, which is what a request outside the band collapses to.
	const float CriticalSettle = DynamicWindSettlingTimeForDampingRatio(TargetFreqHz, 1.0f);
	if (CriticalSettle > 0.0f)
	{
		Out.SimulatedSettlingTimeSeconds = FMath::Clamp(Out.RequestedSettlingTimeSeconds, CriticalSettle, CriticalSettle / DynamicWindMinDampingRatio);
	}
	else
	{
		Out.SimulatedSettlingTimeSeconds = Out.RequestedSettlingTimeSeconds;
	}

	return Out;
}

void FDynamicWindTransformProvider::WriteBoneDataForSkeleton(
	FAssetEntry& SkeletonEntry,
	const UDynamicWindSkeletalData* Data,
	const FReferenceSkeleton& RefSkeleton,
	uint32 NumBonesInSkeleton)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(WriteBoneDataForSkeleton);

#if !UE_BUILD_SHIPPING
	const bool bDumpJson = CVarDynamicWindLogBoneDerivation.GetValueOnAnyThread() != 0;
	const bool bIncludeDirectionalJson = CVarDynamicWindLogBoneDerivation.GetValueOnAnyThread() > 1;
	TArray<TSharedPtr<FJsonValue>> BoneJsonArray;
	if (bDumpJson)
	{
		BoneJsonArray.Reserve(NumBonesInSkeleton);
	}
#endif

	const float TrunkDragCoefficient   = CVarDynamicWindTrunkDragCoefficient.GetValueOnAnyThread();
	const float BranchDragCoefficient  = CVarDynamicWindBranchDragCoefficient.GetValueOnAnyThread();

	const float SkeletonHeight         = SkeletonEntry.Data.SkeletonHeight;

	SkeletonEntry.PendingBoneData.SetNumUninitialized(NumBonesInSkeleton);
	TArrayView<FDynamicWindBoneData> BoneData = SkeletonEntry.PendingBoneData;

	TArray<FDynamicWindModalInputs> ModalInputs;
	if (Data->MeshBoneData.Num() == int32(NumBonesInSkeleton))
	{
		DynamicWindBuildModalInputs(*Data, ModalInputs);
	}

	SkeletonEntry.PendingDirectionalBoneData.SetNumZeroed(NumBonesInSkeleton);
	TArrayView<FDynamicWindBoneDirectionalData> DirectionalBoneData = SkeletonEntry.PendingDirectionalBoneData;

#if UE_ENABLE_DEBUG_DRAWING
	SkeletonEntry.PendingDebugBoneData.SetNumZeroed(NumBonesInSkeleton);
	TArrayView<FDynamicWindDebugBoneData> DebugBoneData = SkeletonEntry.PendingDebugBoneData;
#endif

	for (uint32 BoneIndex = 0; BoneIndex < NumBonesInSkeleton; ++BoneIndex)
	{
		const int32 ParentBoneIndex = RefSkeleton.GetParentIndex(int32(BoneIndex));
		const uint32 PackedParent   = (ParentBoneIndex == INDEX_NONE) ? DYNAMIC_WIND_INVALID_BONE_INDEX : uint32(ParentBoneIndex);

		const FTransform AbsoluteTransform = RefSkeleton.GetBoneAbsoluteTransform(int32(BoneIndex));
		const FQuat AbsoluteRotation       = AbsoluteTransform.GetRotation();
		const FVector3f BindPosePosition   = FVector3f(AbsoluteTransform.GetLocation());
		const FVector4f BindPoseRotation   = FVector4f(
			AbsoluteRotation.X,
			AbsoluteRotation.Y,
			AbsoluteRotation.Z,
			AbsoluteRotation.W
		);

		const bool bIsTrunkBone = Data->IsTrunkBone(int32(BoneIndex));

		const FVector3f ParentBindPos = (ParentBoneIndex != INDEX_NONE)
			? FVector3f(RefSkeleton.GetBoneAbsoluteTransform(ParentBoneIndex).GetLocation())
			: FVector3f::ZeroVector;

		// Trunk uses tree height ratio (Z / SkeletonHeight); branches use chain ratio
		// (IndexInBoneChain / NumBones-1) so the Base/Tip taper goes from chain anchor to tip.
		const float TaperRatio = bIsTrunkBone
			? ((SkeletonHeight > 0.0f) ? FMath::Clamp(BindPosePosition.Z / SkeletonHeight, 0.0f, 1.0f) : 0.0f)
			: Data->GetBoneChainRatio(int32(BoneIndex));

		const FDynamicWindBonePhysicsParameters Params = Data->ResolveBonePhysicsParameters(int32(BoneIndex), TaperRatio);

		const float MaxBend   = Params.MaxBend;
		const float DragCoeff = bIsTrunkBone ? TrunkDragCoefficient : BranchDragCoefficient;

		// Baked mesh data is required. If missing, the asset's bake hasn't completed yet —
		// emit zero rotational-stiffness, zero-drag values so the bone holds its bind pose without forces.
		if (Data->MeshBoneData.Num() != int32(NumBonesInSkeleton))
		{
			FDynamicWindBoneData& Out = BoneData[BoneIndex];
			Out = FDynamicWindBoneData{};  // zero-init
			Out.BindPosePosition = BindPosePosition;
			SetBoneBindPoseRotation(Out, BindPoseRotation);
			SetBoneParentIndex(Out, PackedParent);
			SetBoneIsTrunkBone(Out, bIsTrunkBone ? 1u : 0u);
			SetBoneSimulationGroupIndex(Out, Data->GetBoneSimulationGroupIndex(int32(BoneIndex)));
			SetBoneUseHardBendClamp(Out, Params.bUseHardBendClamp ? 1u : 0u);
			SetBoneInfluence(Out, Data->GetBoneInfluence(int32(BoneIndex)));
			SetBoneChainLength(Out, Data->GetBoneChainLength(int32(BoneIndex)));
			continue;
		}

		const FDynamicWindMeshBoneData& MeshBone = Data->MeshBoneData[BoneIndex];

		const FDynamicWindBonePhysicsParameters ParamsAtBase =
			Data->ResolveBonePhysicsParameters(int32(BoneIndex), 0.0f);
		const FDynamicWindBonePhysicsParameters ParamsAtTip =
			Data->ResolveBonePhysicsParameters(int32(BoneIndex), 1.0f);

		FDynamicWindDampingInputs DampingInputs;
		DampingInputs.SubtreeDragArea = MeshBone.SubtreeDragArea;
		DampingInputs.SubtreeLeafFraction = MeshBone.SubtreeLeafFraction;
		DampingInputs.SubtreeMass = MeshBone.SubtreeMass;

		const FDynamicWindResolvedBonePhysics Resolved = DynamicWindResolveBonePhysics(
			Params, ParamsAtBase, ParamsAtTip, MeshBone.LongestPathArcLength, bIsTrunkBone,
			ModalInputs.IsValidIndex(int32(BoneIndex)) ? ModalInputs[BoneIndex] : FDynamicWindModalInputs{},
			DampingInputs);

		const float TargetFreqHz  = Resolved.FrequencyHz;
		const float SettlingTime  = Resolved.RequestedSettlingTimeSeconds;
		const float CurvatureGain = Resolved.CurvatureGain;
		
		float Damping = (SettlingTime > 1e-3f && TargetFreqHz > 1e-3f)
			? (3.0f / (2.0f * UE_PI * TargetFreqHz * SettlingTime))
			: 0.5f;

		Damping = FMath::Max(Damping, DynamicWindMinDampingRatio);

		// Drag, CoP and inertia are the whole outboard subtree, so each bone bends under everything above it.
		// The result is a per-length curvature; the shader applies it over the segment length.
		const FVector3f SubtreeCOM_cm    = BindPosePosition + MeshBone.SubtreeCenterOfMassOffset;
		const float SubtreeDistSqJoint_m = FVector3f::DistSquared(SubtreeCOM_cm, ParentBindPos) * 0.0001f;

		float     DragArea               = MeshBone.SubtreeDragArea;
		FVector3f CenterOfPressureOffset = MeshBone.SubtreeCenterOfPressureOffset;
		float     LocalInertia           = MeshBone.SubtreeInertiaAboutCOM + MeshBone.SubtreeMass * SubtreeDistSqJoint_m;

		const float Inertia    = FMath::Max(LocalInertia, 1.0e-8f);
		const float InvInertia = 1.0f / Inertia;
		const float Omega      = 2.0f * UE_PI * TargetFreqHz;
		const float RotationalStiffness = Omega * Omega * Inertia;

		// Dimensionless coefficient converting rotational stiffness into flexural rigidity for the curvature
		// state. 0.243 is the uniform-cantilever first-mode estimate -- a property of the mode shape itself.
		const float ModeShapeCoefficient = 0.243f;
		const float MinReferenceLength = 0.15f;
		const float RefLength = FMath::Max3(
			ModeShapeCoefficient * MeshBone.LongestPathArcLength,
			MeshBone.LengthInMeters,
			MinReferenceLength);
		const float EquilibriumRigidity = RotationalStiffness * RefLength;

		// Damping CVar is authored as damping ratio (ζ, dimensionless).
		// Convert to coefficient c = 2·ζ·√(k·I).
		Damping = 2.0f * Damping * FMath::Sqrt(FMath::Max(RotationalStiffness * Inertia, 1.0e-8f));

		// Per-group overall wind-response multiplier is artistic and applies after the physical drag resolve.
		DragArea *= Params.WindResponseScale;

		const float InverseEquilibriumRigidity = CurvatureGain / FMath::Max(EquilibriumRigidity, 1.0e-8f);
		const float EffectiveMaxBend = MaxBend / FMath::Max(MeshBone.LongestPathArcLength, 1.0e-3f);

		FDynamicWindBoneData& Out = BoneData[BoneIndex];
		Out = FDynamicWindBoneData{};
		Out.BindPosePosition = BindPosePosition;
		Out.InverseEquilibriumRigidity = InverseEquilibriumRigidity;
		Out.Damping    = Damping;
		Out.InvInertia = InvInertia;
		Out.DragArea   = DragArea;
		Out.NaturalFreqHz = FMath::Sqrt(FMath::Max(RotationalStiffness * InvInertia, 1.0e-8f)) / (2.0f * UE_PI);
#if UE_ENABLE_DEBUG_DRAWING
		FDynamicWindDebugBoneData& DebugOut = DebugBoneData[BoneIndex];
		DebugOut.CrossSectionRadius = MeshBone.CrossSectionRadius;
		const bool bDebugUseAggregate = CVarDynamicWindDebugBodyUseAggregate.GetValueOnAnyThread();
		DebugOut.Mass      = bDebugUseAggregate ? MeshBone.SubtreeMass : MeshBone.Mass;
		DebugOut.DragArea  = bDebugUseAggregate ? MeshBone.SubtreeDragArea : MeshBone.DragArea;
		SetBoneDebugCenterOfMassOffset(DebugOut, bDebugUseAggregate
			? MeshBone.SubtreeCenterOfMassOffset
			: MeshBone.CenterOfMassOffset);
		// Mass is not a length, so give the gizmo a real one: the radius of a sphere of that mass at the
		// density the bake used. Inverts Mass = Density * Volume, so it is exact for woody bones.
		const float BakeDensity = FMath::Max(Data->Density, 1.0f);
		DebugOut.MassRadius = FMath::Pow(
			(3.0f * (DebugOut.Mass / BakeDensity)) / (4.0f * UE_PI), 1.0f / 3.0f);
#endif
		SetBoneBindPoseRotation(Out, BindPoseRotation);
		SetBoneInfluence(Out, Data->GetBoneInfluence(int32(BoneIndex)));
		SetBoneDragCoeff(Out, DragCoeff);
		SetBoneMaxBendAngle(Out, EffectiveMaxBend);
		SetBoneSheddingCoefficient(Out, MeshBone.GetSheddingCoefficient(bIsTrunkBone));
		SetBoneChainLength(Out, Data->GetBoneChainLength(int32(BoneIndex)));
		SetBoneFlutterFrequency(Out, Params.FlutterFrequency);
		SetBoneCenterOfPressureOffset(Out, CenterOfPressureOffset);

		// Keep the fitted shape separate from geometric tensors used for mass-viewer and COP aggregation.
		// The existing area-ratio slot carries its magnitude without changing the shader layout.
		{
			const FDynamicWindDirectionalArea& SubtreeAero = MeshBone.SubtreeDirectionalArea;
			const float AeroTrace = SubtreeAero.GetTrace();
			const float AeroNormalization = (AeroTrace > UE_KINDA_SMALL_NUMBER) ? (3.0f / AeroTrace) : 0.0f;
			const bool bHasDirectionalArea = AeroTrace > UE_KINDA_SMALL_NUMBER;
			const FDynamicWindProjectedAreaFit& AreaFit = MeshBone.SubtreeProjectedAreaFit;
			const bool bUseAreaFit = AreaFit.bIsValid && FMath::IsFinite(AreaFit.AreaScaleM2)
				&& AreaFit.AreaScaleM2 >= 0.0f
				&& !AreaFit.TensorDiagonal.ContainsNaN() && !AreaFit.TensorOffDiagonal.ContainsNaN();
			const FVector3f ShapeDiagonal = bUseAreaFit ? AreaFit.TensorDiagonal
				: (bHasDirectionalArea ? SubtreeAero.TensorDiagonal * AeroNormalization : FVector3f(1.0f, 1.0f, 1.0f));
			const FVector3f ShapeOffDiagonal = bUseAreaFit ? AreaFit.TensorOffDiagonal
				: (bHasDirectionalArea ? SubtreeAero.TensorOffDiagonal * AeroNormalization : FVector3f::ZeroVector);
			const float ReferenceAreaM2 = bUseAreaFit ? AreaFit.AreaScaleM2 : MeshBone.SubtreePhysicalArea;
			// Divide by the same unscaled subtree area the shader receives; WindResponseScale applies once.
			const float UnpackedAreaRatio = MeshBone.SubtreeDragArea > 0.0f
				? ReferenceAreaM2 / MeshBone.SubtreeDragArea : 0.0f;
			const float ReferenceAreaRatio = FMath::IsFinite(UnpackedAreaRatio)
				? FMath::Clamp(UnpackedAreaRatio, 0.0f, FFloat16::MaxF16Float) : 0.0f;
			FDynamicWindBoneDirectionalData& DirOut = DirectionalBoneData[BoneIndex];
			// Preserve the axis-centroid representation. Its interpolation weights now follow the fitted shape.
			SetBoneDirectionalAerodynamics(
				DirOut,
				ShapeDiagonal,
				ShapeOffDiagonal,
				bHasDirectionalArea ? SubtreeAero.AxisCenterOfPressureX : CenterOfPressureOffset,
				bHasDirectionalArea ? SubtreeAero.AxisCenterOfPressureY : CenterOfPressureOffset,
				bHasDirectionalArea ? SubtreeAero.AxisCenterOfPressureZ : CenterOfPressureOffset);

			// Runtime prototype: polar inertia about the bone's own axis, without a bake schema change.
			//
			// Two terms, and the second is not optional. The parallel-axis term is the subtree centre of
			// mass swung off the axis. The radius-of-gyration term is the mass spread about that centre,
			// taken from the subtree's drag area as an equivalent disc. A point-mass estimate omitting
			// the second term collapses to zero for any axis-centred subtree -- a straight trunk, or a
			// symmetric crown, i.e. most of a tree -- and since twist frequency scales as 1/sqrt(I), a
			// vanishing inertia sends it far past the frame rate and the motion aliases into buzz.
			const FVector3f BoneAxis = (BindPosePosition - ParentBindPos).GetSafeNormal();
			const FVector3f SubtreeCOMFromJoint = SubtreeCOM_cm - ParentBindPos;
			const FVector3f COMPerpendicular = SubtreeCOMFromJoint - BoneAxis * FVector3f::DotProduct(SubtreeCOMFromJoint, BoneAxis);
			const float DragEquivalentRadiusM = FMath::Sqrt(FMath::Max(MeshBone.SubtreeDragArea, 0.0f) / UE_PI);
			// DragArea includes the aerodynamic attenuation factors, so its equivalent radius can be
			// roughly half the geometric extent for leafy subtrees. The chain's rod radius of gyration
			// supplies a conservative floor that is independent of that calibration.
			const float RodRadiusOfGyrationM = MeshBone.LongestPathArcLength / FMath::Sqrt(12.0f);
			const float RadiusOfGyrationM = FMath::Max(DragEquivalentRadiusM, RodRadiusOfGyrationM);
			const float RadiusOfGyrationSqM = 0.5f * RadiusOfGyrationM * RadiusOfGyrationM;
			const float PolarInertiaEstimate = MeshBone.SubtreeMass
				* (COMPerpendicular.SizeSquared() * 0.0001f + RadiusOfGyrationSqM);
			const float PolarToBendingInertia = PolarInertiaEstimate / FMath::Max(LocalInertia, 1.0e-8f);

			// Zero disables the twist oscillator for this bone. A subtree with no measurable spread and no
			// off-axis mass produces no axial torque worth simulating, so it loses nothing -- whereas
			// flooring it to a near-zero inertia would hand it an absurdly stiff, aliasing twist spring.
			// Prefer opting such bones out over clamping them in.
			float OcclusionSH9[9];
			MeshBone.DirectionalOcclusionSH.ToFloats(OcclusionSH9);
			SetBoneDirectionalOcclusionSH(DirOut, OcclusionSH9, ReferenceAreaRatio);

			SetBoneTorsionInertiaSqrtRatio(DirOut,
				(PolarToBendingInertia > 1.0e-3f)
					? FMath::Sqrt(FMath::Min(PolarToBendingInertia, 1024.0f))
					: 0.0f);
		}
		SetBoneParentIndex(Out, PackedParent);
		SetBoneIsTrunkBone(Out, bIsTrunkBone ? 1u : 0u);
		SetBoneSimulationGroupIndex(Out, Data->GetBoneSimulationGroupIndex(int32(BoneIndex)));
		SetBoneUseHardBendClamp(Out, Params.bUseHardBendClamp ? 1u : 0u);

#if !UE_BUILD_SHIPPING
		if (bDumpJson)
		{
			BoneJsonDump::FBoneRecord Record;
			Record.BoneIndex              = int32(BoneIndex);
			Record.BoneName               = RefSkeleton.IsValidIndex(int32(BoneIndex))
				? RefSkeleton.GetBoneName(int32(BoneIndex)) : NAME_None;
			Record.ParentIndex            = ParentBoneIndex;
			Record.bIsTrunkBone           = bIsTrunkBone;
			Record.BindPosePosition       = BindPosePosition;
			Record.BindPoseRotation       = BindPoseRotation;
			Record.MassKg                 = MeshBone.Mass;
			Record.InertiaKgM2            = (InvInertia > 0.0f) ? (1.0f / InvInertia) : 0.0f;
			Record.DragArea               = DragArea;
			Record.DragCoeff              = DragCoeff;
			Record.RotationalStiffness    = RotationalStiffness;
			Record.InverseEquilibriumRigidity = InverseEquilibriumRigidity;
			Record.Damping                = Damping;
			Record.FrequencyHz            = (Record.InertiaKgM2 > 0.0f)
				? (FMath::Sqrt(RotationalStiffness / Record.InertiaKgM2) / (2.0f * UE_PI)) : 0.0f;
			Record.ModalFrequencyHz       = Resolved.ModalFrequencyHz;
			Record.RequestedSettlingTime  = Resolved.RequestedSettlingTimeSeconds;
			Record.SimulatedSettlingTime  = Resolved.SimulatedSettlingTimeSeconds;
			Record.CurvatureGain          = Resolved.CurvatureGain;
			Record.EffectiveRadiusM       = Resolved.EffectiveRadiusM;
			Record.ModalStatus            = ModalInputs.IsValidIndex(BoneIndex)
				? ModalInputs[BoneIndex].Status : EDynamicWindModalStatus::Unavailable;
			Record.bAuthoredChain         = ModalInputs.IsValidIndex(BoneIndex)
				&& ModalInputs[BoneIndex].bAuthoredChain;
			Record.ModalLengthM           = ModalInputs.IsValidIndex(BoneIndex)
				? ModalInputs[BoneIndex].ModalLengthM : 0.0f;
			Record.ModalJointInertiaKgM2  = ModalInputs.IsValidIndex(BoneIndex)
				? ModalInputs[BoneIndex].JointInertiaKgM2 : 0.0f;
			Record.ModalChainOrigin       = ModalInputs.IsValidIndex(BoneIndex)
				? ModalInputs[BoneIndex].ChainOriginBoneIndex : INDEX_NONE;
			Record.DampingRatio           = (Record.InertiaKgM2 > 0.0f && RotationalStiffness > 0.0f)
				? (Damping / (2.0f * FMath::Sqrt(FMath::Max(RotationalStiffness * Record.InertiaKgM2, 1.0e-8f))))
				: 0.0f;
			Record.MaxBendRad             = EffectiveMaxBend;
			Record.AuthoredMaxBend        = MaxBend;
			Record.SheddingCoefficient    = MeshBone.GetSheddingCoefficient(bIsTrunkBone);
			Record.FlutterFrequency = Params.FlutterFrequency;
			Record.MeshBone               = &MeshBone;
			Record.bIncludeDirectionalData = bIncludeDirectionalJson;

			BoneJsonArray.Add(MakeShared<FJsonValueObject>(BoneJsonDump::BuildBoneObject(Record)));
		}
#endif
	}

#if !UE_BUILD_SHIPPING
	if (bDumpJson)
	{
		const USkeletalMesh* OuterMesh = Data ? Cast<USkeletalMesh>(Data->GetOuter()) : nullptr;
		const FString MeshName = OuterMesh ? OuterMesh->GetName() : TEXT("UnknownMesh");
		BoneJsonDump::WriteToFile(MeshName, NumBonesInSkeleton, SkeletonEntry.Data.SkeletonHeight, BoneJsonArray);
	}
#endif
}

void FDynamicWindTransformProvider::UnregisterProxy(FInstancedSkinningSceneExtensionProxy* ExtensionProxy)
{
	check(IsInRenderingThread());

	if (!bIsRegistered)
	{
		UE_LOGF(LogDynamicWind, Verbose, "Trying to unregister proxy (SkinnedAsset=%ls), when the provider is not registered.", *GetNameSafe(ExtensionProxy->GetSkinnedAsset()));
		return;
	}

	const USkeletalMesh* SkeletalMesh = Cast<USkeletalMesh>(ExtensionProxy->GetSkinnedAsset());
	if (SkeletalMesh == nullptr)
	{
		return;
	}

	const FAssetKey AssetKey{ SkeletalMesh->GetUniqueID() };
	FAssetEntry* SkeletonEntry = AssetLookup.Find(AssetKey);
	if (!SkeletonEntry)
	{
		return;
	}

	--SkeletonEntry->ReferenceCount;
	if (SkeletonEntry->ReferenceCount == 0)
	{
		// Last proxy out, remove the whole entry
		BoneDataAllocator.Free(SkeletonEntry->Data.BoneDataOffset, SkeletonEntry->NumBones);
		LeafPathAllocator.Free(SkeletonEntry->PathBufferSlot, SkeletonEntry->PathBufferSize);
		if (SkeletonEntry->CardinalStateBase != ~uint32(0) && SkeletonEntry->CardinalStateCount > 0)
		{
			BoneStateAllocator.Free(SkeletonEntry->CardinalStateBase, SkeletonEntry->CardinalStateCount);
		}
		DirtyAssets.Remove(AssetKey);
		AssetLookup.Remove(AssetKey);
	}

	FProxyUserData* UserData = static_cast<FProxyUserData*>(ExtensionProxy->GetUserData());
	State.Primitives.Remove(ExtensionProxy);

	if (!UserData)
	{
		return;
	}

	const int32 Index = UserData->AssetEntryIndex;

	ExtensionProxy->SetUserData(nullptr);
	delete UserData;

	if (Index == INDEX_NONE || !State.AssetStateEntries.IsValidIndex(Index))
	{
		return;
	}

	FState::FAssetStateEntry& Entry = State.AssetStateEntries[Index];
	check(Entry.RefCount > 0);
	if (--Entry.RefCount > 0)
	{
		return;
	}

	const uint32 MaxActiveInstances = UE::HLSL::GetMaxActiveInstances(Entry.Info);
	const uint32 HashCapacity       = UE::HLSL::GetHashCapacity(Entry.Info);
	const uint32 BonesPerSlot       = UE::HLSL::GetBonesPerSlot(Entry.Info);

	// Queue a GPU-side clear of the slot range BEFORE freeing it: TrackSlots outlives
	// the AssetStateEntry, so any ALIVE slots left over would carry a stale AssetId and
	// OOB-index AssetInfos / AssetToGroupMap next frame.
	State.PendingSlotClears.Emplace(Entry.Info.SlotPoolBaseOffset, MaxActiveInstances);

	State.SlotPoolAllocator.Free(int32(Entry.Info.SlotPoolBaseOffset), int32(MaxActiveInstances));
	State.SlotBitmapAllocator.Free(int32(Entry.Info.SlotBitmapBaseOffset), int32(FMath::DivideAndRoundUp(MaxActiveInstances, 32u)));
	State.HashSpaceAllocator.Free(int32(Entry.Info.HashBaseOffset), int32(HashCapacity));
	State.BoneBlockMapAllocator.Free(int32(Entry.Info.BoneBlockMapBase), int32(MaxActiveInstances));

	for (const FState::FBoneStateChunk& Chunk : Entry.BoneStateChunks)
	{
		BoneStateAllocator.Free(int32(Chunk.BoneStateOffset), int32(Chunk.NumElements));
	}
	Entry.BoneStateChunks.Reset();

	State.AssetKeyToIndex.Remove(Entry.AssetKey);
	State.PendingSeeds.RemoveSingleSwap(Index);
	State.PendingInfoUploads.Remove(Index);
	State.PendingOverrideRemoval.Add(Entry.AssetKey, TPair<uint64, FSkinningAssetBatchKey>(GFrameNumberRenderThread, Entry.BatchKey));
	State.AssetStateEntries.RemoveAt(Index);
}

void FDynamicWindTransformProvider::AddComponentId(uint32 AssetUniqueId, FPrimitiveComponentId ComponentId)
{
	check(IsInRenderingThread());
	State.ComponentIdsByAsset.FindOrAdd(FAssetKey{ AssetUniqueId }).Add(ComponentId);
}

void FDynamicWindTransformProvider::RemoveComponentId(uint32 AssetUniqueId, FPrimitiveComponentId ComponentId)
{
	check(IsInRenderingThread());
	const FAssetKey Key{ AssetUniqueId };
	if (TSet<FPrimitiveComponentId>* Ids = State.ComponentIdsByAsset.Find(Key))
	{
		Ids->Remove(ComponentId);
		if (Ids->IsEmpty())
		{
			State.ComponentIdsByAsset.Remove(Key);
		}
	}
}

int32 FDynamicWindTransformProvider::UpdateParameters(const FDynamicWindParameters& Parameters)
{
	WindParameters = Parameters;
	return INDEX_NONE;
}

void FDynamicWindTransformProvider::SetForces(TArray<FDynamicWindForceSourceDesc>&& InForces)
{
	check(IsInRenderingThread());
	ForceSources = MoveTemp(InForces);

	const double TimeSeconds = Scene.GetWorld()->GetTimeSeconds();
	TSet<uint64> ActiveSourceIds;
	ActiveSourceIds.Reserve(ForceSources.Num());

	for (const FDynamicWindForceSourceDesc& Source : ForceSources)
	{
		ActiveSourceIds.Add(Source.SourceId);
		ForceSourceStates.FindOrAdd(Source.SourceId).Synchronize(Source, TimeSeconds);
	}

	for (TMap<uint64, FDynamicWindForceSourceHistory>::TIterator It(ForceSourceStates); It; ++It)
	{
		if (!ActiveSourceIds.Contains(It.Key()))
		{
			It.RemoveCurrent();
		}
	}
}

void FDynamicWindTransformProvider::EmitTemporalEvent(uint64 SourceId, const FDynamicWindTemporalEventParameters& EventParameters)
{
	check(IsInRenderingThread());

	if (FDynamicWindForceSourceHistory* SourceHistory = ForceSourceStates.Find(SourceId))
	{
		SourceHistory->EmitTemporalEvent(EventParameters, Scene.GetWorld()->GetTimeSeconds());
	}
}

void FDynamicWindTransformProvider::RebuildForceHistory(double TimeSeconds)
{
	Forces.Reset(ForceSources.Num());
#if UE_ENABLE_DEBUG_DRAWING
	Debug.ForceSourceIds.Reset(ForceSources.Num());
#endif
	ForceHistory.Reset();
	TemporalEventData.Reset();

	for (const FDynamicWindForceSourceDesc& Source : ForceSources)
	{
		FDynamicWindForce Force;
		FDynamicWindForceSourceHistory& SourceHistory = ForceSourceStates.FindChecked(Source.SourceId);
		if (SourceHistory.Rebuild(TimeSeconds, ForceHistory, TemporalEventData, Force))
		{
			Forces.Add(Force);
#if UE_ENABLE_DEBUG_DRAWING
			Debug.ForceSourceIds.Add(Source.SourceId);
#endif
		}
	}

	StageStructuredBufferUpload(MakeConstArrayView(ForceHistory), ForceHistoryUploader);
	StageStructuredBufferUpload(MakeConstArrayView(TemporalEventData), TemporalEventUploader);
}

void FDynamicWindTransformProvider::SetPushCapsules(TArray<FDynamicWindPushCapsule>&& InCapsules)
{
	check(IsInRenderingThread());
	PushCapsules = MoveTemp(InCapsules);
}

void FDynamicWindTransformProvider::SetExternalVolumes(TArray<FDynamicWindExternalVolumeDesc>&& InVolumes)
{
	check(IsInRenderingThread());

	ExternalVolumes.Reset();
	ExternalOccupancyUints = 0u;

	for (const FDynamicWindExternalVolumeDesc& Desc : InVolumes)
	{
		if (ExternalVolumes.Num() >= DynamicWindMaxExternalVolumes)
		{
			break;
		}

		if (Desc.Resource == nullptr)
		{
			continue;
		}

		FTextureRHIRef Texture = Desc.Resource->GetTextureRHI();
		if (!Texture.IsValid())
		{
			continue;
		}

		FDynamicWindExternalVolume& Volume = ExternalVolumes.AddDefaulted_GetRef();
		Volume.Resolution = FIntVector(Texture->GetSizeX(), Texture->GetSizeY(), Texture->GetSizeZ());
		Volume.Texture = MoveTemp(Texture);
		Volume.VolumeUVToWorld = Desc.VolumeUVToWorld;
		Volume.WorldToVolumeUV = Desc.WorldToVolumeUV;
		Volume.VelocityToMeters = Desc.VelocityToMeters;

		FUintVector3 LevelResolution(uint32(Volume.Resolution.X), uint32(Volume.Resolution.Y), uint32(Volume.Resolution.Z));

		FUintVector4 CoarsestLevel = FUintVector4::ZeroValue;
		for (int32 Level = 0; Level < DynamicWindOccupancyMaxLevels; ++Level)
		{
			const FUintVector3 BlockDimensions(
				FMath::DivideAndRoundUp<uint32>(LevelResolution.X, DYNAMIC_WIND_OCCUPANCY_BLOCK_X),
				FMath::DivideAndRoundUp<uint32>(LevelResolution.Y, DYNAMIC_WIND_OCCUPANCY_BLOCK_Y),
				FMath::DivideAndRoundUp<uint32>(LevelResolution.Z, DYNAMIC_WIND_OCCUPANCY_BLOCK_Z));

			CoarsestLevel = FUintVector4(
				BlockDimensions.X, BlockDimensions.Y, BlockDimensions.Z, ExternalOccupancyUints);
			Volume.OccupancyLevelInfo[Level] = CoarsestLevel;
			ExternalOccupancyUints += BlockDimensions.X * BlockDimensions.Y * BlockDimensions.Z;
			++Volume.NumOccupancyLevels;

			if (BlockDimensions == FUintVector3(1u, 1u, 1u))
			{
				break;
			}

			// Rounded up, so an odd level's trailing cells still land in a child block the fold reads.
			// DynamicWindOccupancyTestBounds derives level sizes the same way.
			LevelResolution = FUintVector3(
				FMath::Max(FMath::DivideAndRoundUp(LevelResolution.X, 2u), 1u),
				FMath::Max(FMath::DivideAndRoundUp(LevelResolution.Y, 2u), 1u),
				FMath::Max(FMath::DivideAndRoundUp(LevelResolution.Z, 2u), 1u));
		}

		// Past this the query reports a hit for any bound too large for the coarsest level.
		ensureMsgf(CoarsestLevel == FUintVector4(1, 1, 1, CoarsestLevel.W),
			TEXT("DynamicWind external volume %dx%dx%d needs more than %d occupancy levels; promotion may miss large instances."),
			Volume.Resolution.X, Volume.Resolution.Y, Volume.Resolution.Z, DynamicWindOccupancyMaxLevels);

		// Padding repeats the coarsest level, so an index clamped past the chain reads this volume's own bits.
		// A zero offset here would resolve into the first volume's level-0 data instead.
		for (uint32 Level = Volume.NumOccupancyLevels; Level < uint32(DynamicWindOccupancyMaxLevels); ++Level)
		{
			Volume.OccupancyLevelInfo[Level] = CoarsestLevel;
		}
	}
}

float FDynamicWindTransformProvider::GetBlendedWindAmplitude() const
{
	return WindResolver.GetBlendedAmplitude();
}

void FDynamicWindTransformProvider::GetDebugAssets(TArray<FDebugAssetDesc>& OutAssets) const
{
	OutAssets.Reset();
	for (auto It = State.AssetStateEntries.CreateConstIterator(); It; ++It)
	{
		const FState::FAssetStateEntry& Entry = *It;
		const FAssetEntry* AssetEntry = AssetLookup.Find(Entry.AssetKey);
		if (AssetEntry == nullptr || AssetEntry->Data.NumBones == 0)
		{
			continue;
		}

		FDebugAssetDesc Desc;
		Desc.AssetInfoIndex = uint32(It.GetIndex());
		Desc.NumBones = AssetEntry->Data.NumBones;
		Desc.BoneDataOffset = AssetEntry->Data.BoneDataOffset;
		OutAssets.Add(Desc);
	}
}

void FDynamicWindTransformProvider::FlushPendingUploads(
	FRDGBuilder& GraphBuilder,
	FRDGBufferRef& OutBoneDataBufferRDG,
	FRDGBufferRef& OutDirectionalBoneDataBufferRDG,
	FRDGBufferRef& OutLeafPathBufferRDG)
{
	FBoneDataUploader BoneDataUploader;
	FDirectionalBoneDataUploader DirectionalBoneDataUploader;
	bool bAnyDirectionalBoneDataDirty = false;
#if UE_ENABLE_DEBUG_DRAWING
	FDebugBoneDataUploader DebugBoneDataUploader;
	bool bAnyDebugBoneDataDirty = false;
#endif
	FLeafPathUploader LeafPathUploader;
	bool bAnyBoneDataDirty = false;
	bool bAnyLeafPathDirty = false;

	for (const FAssetKey& Key : DirtyAssets)
	{
		FAssetEntry* Entry = AssetLookup.Find(Key);
		if (!Entry)
		{
			continue;
		}

		if (Entry->PendingLeafPathData.Num() > 0)
		{
			TArrayView<uint32> Dst = LeafPathUploader.AddMultiple_GetRef(Entry->PathBufferSlot, Entry->PathBufferSize);
			FMemory::Memcpy(Dst.GetData(), Entry->PendingLeafPathData.GetData(), Entry->PathBufferSize * sizeof(uint32));
			Entry->PendingLeafPathData.Empty();
			bAnyLeafPathDirty = true;
		}

		if (Entry->PendingBoneData.Num() > 0)
		{
			TArrayView<FDynamicWindBoneData> Dst = BoneDataUploader.AddMultiple_GetRef(Entry->Data.BoneDataOffset, Entry->NumBones);
			check(Dst.Num() == Entry->PendingBoneData.Num());
			FMemory::Memcpy(Dst.GetData(), Entry->PendingBoneData.GetData(), Entry->PendingBoneData.Num() * sizeof(FDynamicWindBoneData));
			Entry->PendingBoneData.Empty();
		}

		if (Entry->PendingDirectionalBoneData.Num() > 0)
		{
			TArrayView<FDynamicWindBoneDirectionalData> Dst = DirectionalBoneDataUploader.AddMultiple_GetRef(Entry->Data.BoneDataOffset, Entry->NumBones);
			check(Dst.Num() == Entry->PendingDirectionalBoneData.Num());
			FMemory::Memcpy(Dst.GetData(), Entry->PendingDirectionalBoneData.GetData(), Entry->PendingDirectionalBoneData.Num() * sizeof(FDynamicWindBoneDirectionalData));
			Entry->PendingDirectionalBoneData.Empty();
			bAnyDirectionalBoneDataDirty = true;
			bAnyBoneDataDirty = true;
		}

#if UE_ENABLE_DEBUG_DRAWING
		if (Entry->PendingDebugBoneData.Num() > 0)
		{
			TArrayView<FDynamicWindDebugBoneData> Dst = DebugBoneDataUploader.AddMultiple_GetRef(Entry->Data.BoneDataOffset, Entry->NumBones);
			check(Dst.Num() == Entry->PendingDebugBoneData.Num());
			FMemory::Memcpy(Dst.GetData(), Entry->PendingDebugBoneData.GetData(), Entry->PendingDebugBoneData.Num() * sizeof(FDynamicWindDebugBoneData));
			Entry->PendingDebugBoneData.Empty();
			bAnyDebugBoneDataDirty = true;
		}
#endif
	}
	DirtyAssets.Reset();

	OutBoneDataBufferRDG = bAnyBoneDataDirty
		? BoneDataUploader.ResizeAndUploadTo(GraphBuilder, BoneDataBuffer, BoneDataAllocator.GetMaxSize())
		: BoneDataBuffer.Register(GraphBuilder);

#if UE_ENABLE_DEBUG_DRAWING
	if (bAnyDebugBoneDataDirty)
	{
		DebugBoneDataUploader.ResizeAndUploadTo(GraphBuilder, DebugBoneDataBuffer, BoneDataAllocator.GetMaxSize());
	}
#endif

	OutDirectionalBoneDataBufferRDG = DirectionalBoneDataUploader.ResizeAndUploadTo(
		GraphBuilder, DirectionalBoneDataBuffer, BoneDataAllocator.GetMaxSize());

	OutLeafPathBufferRDG = bAnyLeafPathDirty
		? LeafPathUploader.ResizeAndUploadTo(GraphBuilder, LeafPathBuffer, LeafPathAllocator.GetMaxSize())
		: LeafPathBuffer.Register(GraphBuilder);
}

class FDynamicWindSlotBitmapClearCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindSlotBitmapClearCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindSlotBitmapClearCS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return DynamicWindShouldCompilePermutation(Parameters); }

	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, SlotBitmapBuffer)
		SHADER_PARAMETER(uint32, SlotBitmapBaseOffset)
		SHADER_PARAMETER(uint32, SlotBitmapNumWords)
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindSlotBitmapClearCS, "/Plugin/DynamicWind/DynamicWindInit.usf", "SlotBitmapClearMain", SF_Compute);

class FDynamicWindHighWaterCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindHighWaterCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindHighWaterCS, FGlobalShader);

	using FPermutationDomain = TShaderPermutationDomain<FDynamicWindDebugPipelineDim>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		const FPermutationDomain PermutationVector(Parameters.PermutationId);
		return DynamicWindShouldCompilePermutation(Parameters)
			&& DynamicWindShouldCompileDebugPipeline(PermutationVector.Get<FDynamicWindDebugPipelineDim>());
	}

	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindAssetInfo>, HighWaterAssetInfos)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, HighWaterBitmap)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, HighWaterOut)
		SHADER_PARAMETER(uint32, HighWaterNumAssets)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindTrackSlot>, HighWaterTrackSlots)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, DebugCounters)
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindHighWaterCS, "/Plugin/DynamicWind/DynamicWindInit.usf", "HighWaterMain", SF_Compute);

class FDynamicWindSlotClearInitCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindSlotClearInitCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindSlotClearInitCS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return DynamicWindShouldCompilePermutation(Parameters); }

	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindTrackSlot>, TrackSlotsBuffer)
		SHADER_PARAMETER(uint32, SlotClearStart)
		SHADER_PARAMETER(uint32, SlotClearCount)
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindSlotClearInitCS, "/Plugin/DynamicWind/DynamicWindInit.usf", "SlotClearInitMain", SF_Compute);

class FDynamicWindHashClearCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindHashClearCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindHashClearCS, FGlobalShader);

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return DynamicWindShouldCompilePermutation(Parameters); }

	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindHashEntry>, HashTableBuffer)
		SHADER_PARAMETER(uint32, NumHashEntries)
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindHashClearCS, "/Plugin/DynamicWind/DynamicWindInit.usf", "HashClearMain", SF_Compute);

class FDynamicWindChunkCullCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindChunkCullCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindChunkCullCS, FGlobalShader);

	class FExternalVolumeCullDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_EXTERNAL_VOLUME_CULL");
	using FPermutationDomain = TShaderPermutationDomain<FExternalVolumeCullDim, FDynamicWindDebugPipelineDim>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		const FPermutationDomain PermutationVector(Parameters.PermutationId);
		return DynamicWindShouldCompilePermutation(Parameters)
			&& DynamicWindShouldCompileDebugPipeline(PermutationVector.Get<FDynamicWindDebugPipelineDim>());
	}

	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FInstanceHierarchyParameters, InstanceHierarchyParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FGPUSceneResourceParameters, GPUScene)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindCullVolume>, CullVolumes)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, ChunkWorkQueue)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, ChunkIndirectArgs)
		SHADER_PARAMETER(uint32, NumCullVolumes)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, ExternalPackedOccupancy)
		SHADER_PARAMETER_ARRAY(FUintVector4, ExternalLevelInfo, [DynamicWindMaxExternalLevelInfo])
		SHADER_PARAMETER_ARRAY(FMatrix44f, ExternalWorldToVolumeUV, [DynamicWindMaxExternalVolumes])
		SHADER_PARAMETER_ARRAY(FUintVector4, ExternalResolution, [DynamicWindMaxExternalVolumes])
		SHADER_PARAMETER(uint32, NumExternalVolumes)
		SHADER_PARAMETER_ARRAY(FUintVector4, ExternalVolumeRefineInfo, [DynamicWindMaxExternalVolumes])
		SHADER_PARAMETER(uint32, ExternalVolumeMaxBlocksToWalk)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, DebugCounters)
	END_SHADER_PARAMETER_STRUCT()

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindChunkCullCS, "/Plugin/DynamicWind/DynamicWindCull.usf", "ChunkCullMain", SF_Compute);

class FDynamicWindInstanceCullCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindInstanceCullCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindInstanceCullCS, FGlobalShader);

	class FUseDeformingHintDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_USE_DEFORMING_HINT");
	class FExternalVolumeCullDim : SHADER_PERMUTATION_BOOL("DYNAMIC_WIND_EXTERNAL_VOLUME_CULL");
	using FPermutationDomain = TShaderPermutationDomain<FUseDeformingHintDim, FExternalVolumeCullDim, FDynamicWindDebugPipelineDim>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		const FPermutationDomain PermutationVector(Parameters.PermutationId);
		return DynamicWindShouldCompilePermutation(Parameters)
			&& DynamicWindShouldCompileDebugPipeline(PermutationVector.Get<FDynamicWindDebugPipelineDim>());
	}

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FInstanceHierarchyParameters, InstanceHierarchyParameters)
		SHADER_PARAMETER_STRUCT_INCLUDE(FGPUSceneResourceParameters, GPUScene)
		SHADER_PARAMETER_RDG_UNIFORM_BUFFER(FSceneUniformParameters, Scene)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, AssetIndexByPrimitive)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindCullVolume>, CullVolumes)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, ChunkWorkQueueSRV)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindVisibleInstance>, OutVisibleInstances)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, DispatchCounters)
		RDG_BUFFER_ACCESS(IndirectArgs, ERHIAccess::IndirectArgs)
		SHADER_PARAMETER(uint32, NumForces)
		SHADER_PARAMETER(uint32, NumCullVolumes)
		SHADER_PARAMETER(uint32, AssetIndexByPrimitiveSize)
		SHADER_PARAMETER(uint32, MaxVisibleInstances)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, ExternalPackedOccupancy)
		SHADER_PARAMETER_ARRAY(FUintVector4, ExternalLevelInfo, [DynamicWindMaxExternalLevelInfo])
		SHADER_PARAMETER_ARRAY(FMatrix44f, ExternalWorldToVolumeUV, [DynamicWindMaxExternalVolumes])
		SHADER_PARAMETER_ARRAY(FUintVector4, ExternalResolution, [DynamicWindMaxExternalVolumes])
		SHADER_PARAMETER(uint32, NumExternalVolumes)
		SHADER_PARAMETER_ARRAY(FUintVector4, ExternalVolumeRefineInfo, [DynamicWindMaxExternalVolumes])
		SHADER_PARAMETER(uint32, ExternalVolumeMaxBlocksToWalk)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, DebugCounters)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint2>, DebugInstanceStates)
		SHADER_PARAMETER(uint32, DebugInstanceStatesCapacity)
	END_SHADER_PARAMETER_STRUCT()

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("USE_GLOBAL_GPU_SCENE_DATA"), 1);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindInstanceCullCS, "/Plugin/DynamicWind/DynamicWindCull.usf", "InstanceCullMain", SF_Compute);

class FDynamicWindOccupancyPackCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindOccupancyPackCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindOccupancyPackCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_TEXTURE_SRV(Texture3D<float4>, VelocityTexture)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, PackedOccupancy)
		SHADER_PARAMETER(FUintVector3, Resolution)
		SHADER_PARAMETER_ARRAY(FUintVector4, LevelInfo, [DynamicWindOccupancyMaxLevels])
		SHADER_PARAMETER(uint32, NumLevels)
		SHADER_PARAMETER(float, SpeedThreshold)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM6);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDynamicWindOccupancyPackCS, "/Plugin/DynamicWind/DynamicWindOccupancy.usf", "PackMain", SF_Compute);

class FDynamicWindOccupancyFoldCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindOccupancyFoldCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindOccupancyFoldCS, FGlobalShader);

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, PackedOccupancy)
		SHADER_PARAMETER_ARRAY(FUintVector4, LevelInfo, [DynamicWindOccupancyMaxLevels])
		SHADER_PARAMETER(uint32, NumLevels)
	END_SHADER_PARAMETER_STRUCT()

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM6);
	}
};
IMPLEMENT_GLOBAL_SHADER(FDynamicWindOccupancyFoldCS, "/Plugin/DynamicWind/DynamicWindOccupancy.usf", "FoldMain", SF_Compute);

class FDynamicWindReconcileCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindReconcileCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindReconcileCS, FGlobalShader);

	using FPermutationDomain = TShaderPermutationDomain<FDynamicWindDebugPipelineDim>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		const FPermutationDomain PermutationVector(Parameters.PermutationId);
		return DynamicWindShouldCompilePermutation(Parameters)
			&& DynamicWindShouldCompileDebugPipeline(PermutationVector.Get<FDynamicWindDebugPipelineDim>());
	}

	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FGPUSceneWriterParameters, GPUSceneWriter)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindVisibleInstance>, VisibleInstances)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, AssetIndexByPrimitive)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindAssetInfo>, AssetInfos)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, BoneBlockOffsetMap)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindTrackSlot>, TrackSlots)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindHashEntry>, HashTable)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, SlotBitmap)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindCullVolume>, CullVolumes)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindForce>, Forces)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindPushCapsule>, PushCapsules)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindForce>, PerSlotForces)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindPushCapsule>, PerSlotPushCapsules)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, DispatchCounters)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, PerAssetDemand)
		SHADER_PARAMETER(uint32, CurrentFrame)
		SHADER_PARAMETER(uint32, MaxVisibleInstances)
		SHADER_PARAMETER(uint32, NumForces)
		SHADER_PARAMETER(uint32, NumCullVolumes)
		SHADER_PARAMETER(uint32, MaxPerSlotForces)
		SHADER_PARAMETER(uint32, MaxPerSlotCapsules)
		SHADER_PARAMETER(uint32, AssetIndexByPrimitiveSize)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, DebugCounters)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint2>, DebugInstanceStates)
		SHADER_PARAMETER(uint32, DebugInstanceStatesCapacity)
	END_SHADER_PARAMETER_STRUCT()

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindReconcileCS, "/Plugin/DynamicWind/DynamicWindReconcile.usf", "ReconcileMain", SF_Compute);

class FDynamicWindSweepCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindSweepCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindSweepCS, FGlobalShader);

	using FPermutationDomain = TShaderPermutationDomain<FDynamicWindDebugPipelineDim>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
	{
		const FPermutationDomain PermutationVector(Parameters.PermutationId);
		return DynamicWindShouldCompilePermutation(Parameters)
			&& DynamicWindShouldCompileDebugPipeline(PermutationVector.Get<FDynamicWindDebugPipelineDim>());
	}

	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_STRUCT_INCLUDE(FGPUSceneWriterParameters, GPUSceneWriter)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindAssetInfo>, AssetInfos)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindTrackSlot>, TrackSlots)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindHashEntry>, HashTable)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, SlotBitmap)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, DispatchCounters)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, AssetToGroupMap)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, CardinalDemandMask)
		SHADER_PARAMETER(uint32, NumTrackSlots)
		SHADER_PARAMETER(float,  DeltaSeconds)
		SHADER_PARAMETER(float,  GracePeriodSeconds)
		SHADER_PARAMETER(float,  FadeDurationSeconds)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, DebugCounters)
	END_SHADER_PARAMETER_STRUCT()

	static void ModifyCompilationEnvironment(const FGlobalShaderPermutationParameters& Parameters, FShaderCompilerEnvironment& OutEnvironment)
	{
		FGlobalShader::ModifyCompilationEnvironment(Parameters, OutEnvironment);
		OutEnvironment.SetDefine(TEXT("VF_SUPPORTS_PRIMITIVE_SCENE_DATA"), 1);
	}
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindSweepCS, "/Plugin/DynamicWind/DynamicWindSweep.usf", "SweepMain", SF_Compute);

class FDynamicWindEmitTrackHeadersCS : public FGlobalShader
{
	DECLARE_GLOBAL_SHADER(FDynamicWindEmitTrackHeadersCS);
	SHADER_USE_PARAMETER_STRUCT(FDynamicWindEmitTrackHeadersCS, FGlobalShader);

	class FCardinalCullDim : SHADER_PERMUTATION_BOOL("DIM_CARDINAL_CULL");
	using FPermutationDomain = TShaderPermutationDomain<FCardinalCullDim>;

	static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters) { return DynamicWindShouldCompilePermutation(Parameters); }

	static constexpr uint32 ThreadGroupSize = 64;

	BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindTrackSlot>, TrackSlots)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, AssetToGroupMap)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindAssetInfo>, AssetInfos)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDynamicWindHeaderEmitDesc>, HeaderEmitDescs)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<uint>, HeaderCount)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindLeafTrackHeader>, OutLeafHeaders)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDynamicWindIntegrateTrackHeader>, OutIntegrateHeaders)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, IndirectArgs)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, BatchAnimSlotUsage)
		SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<uint>, CardinalDemandMask)
		SHADER_PARAMETER_RDG_BUFFER_UAV(RWBuffer<uint>, DispatchCounters)
		SHADER_PARAMETER(uint32, NumTracks)
		SHADER_PARAMETER(uint32, NumGroups)
		SHADER_PARAMETER(float,  GracePeriodSeconds)
		SHADER_PARAMETER(float,  FadeDurationSeconds)
	END_SHADER_PARAMETER_STRUCT()
};

IMPLEMENT_GLOBAL_SHADER(FDynamicWindEmitTrackHeadersCS, "/Plugin/DynamicWind/DynamicWindEmit.usf", "EmitTrackHeadersMain", SF_Compute);

#if UE_ENABLE_DEBUG_DRAWING
bool FDynamicWindTransformProvider::IsDebugPipelineActive() const
{
	if (!DynamicWindTracksHUD::WantsPipelineDiagnostics() && !IsDynamicWindDebugInstanceStateViewEnabled())
	{
		return false;
	}

	// A cook with DynamicWind.CompileDebugShaders=0 has no debug permutations. They are all gated by the same
	// CVar, so probing one is enough to fall back to the plain permutations instead of asserting on lookup.
	FDynamicWindReconcileCS::FPermutationDomain PermutationVector;
	PermutationVector.Set<FDynamicWindDebugPipelineDim>(true);
	return GetGlobalShaderMap(GMaxRHIShaderPlatform)->HasShader(&FDynamicWindReconcileCS::GetStaticType(), PermutationVector.ToDimensionValueId());
}
#endif

void FDynamicWindTransformProvider::ProvideTransforms(FSkinningTransformProvider::FProviderContext& Context)
{
	DYNAMICWIND_STATS_DRAIN(StatsState);

	PerAssetDemandDrainReadbacks();

#if UE_ENABLE_DEBUG_DRAWING
	const bool bDebugPipeline = IsDebugPipelineActive();
	const bool bDebugInstanceStates = bDebugPipeline && IsDynamicWindDebugInstanceStateViewEnabled();
	if (bDebugPipeline)
	{
		DrainDebugPipelineReadbacks();
	}
	else if (Debug.bPipelineWasActive)
	{
		// Drop the last session's captures and audit so re-enabling shows "waiting" rather than stale values.
		Debug.PendingPipelineReadbacks.Reset();
		Debug.PipelineCounters.Reset();
		for (FState::FAssetStateEntry& Entry : State.AssetStateEntries)
		{
			Entry.Debug.OccupiedBits = INDEX_NONE;
			Entry.Debug.LeakedBits = 0;
		}
	}
	Debug.bPipelineWasActive = bDebugPipeline;
#else
	constexpr bool bDebugPipeline = false;
	constexpr bool bDebugInstanceStates = false;
#endif
	PublishTracksSnapshot();
	ProcessPendingOverrideRemovals();

	// ============================================================
	// STAGE 1 — Early-out guards
	// ============================================================

	const uint64 CurrentFrame = Scene.GetFrameNumber();
	if (LastSimulatedFrameNumber == CurrentFrame)
	{
		return;
	}
	LastSimulatedFrameNumber = CurrentFrame;

	if (State.Primitives.Num() == 0)
	{
		return;
	}

	FRDGBuilder& GraphBuilder = Context.GraphBuilder;
	RDG_EVENT_SCOPE_STAT(GraphBuilder, DynamicWind, "DynamicWind");

	// ============================================================
	// STAGE 2 — Per-frame constants
	// ============================================================

	const float DeltaSeconds = Scene.GetWorld()->GetDeltaSeconds();
	const double TimeSeconds = Scene.GetWorld()->GetTimeSeconds();

	const float GracePeriodSeconds  = FMath::Max(CVarDynamicWindDemoteGracePeriod.GetValueOnAnyThread(), 0.0f);
	const float FadeDurationSeconds = FMath::Max(CVarDynamicWindDemoteFadeDuration.GetValueOnAnyThread(), 0.0f);

	RebuildForceHistory(TimeSeconds);

	const bool bForceMode = !IsDynamicWindParametricMode();

	float WindSpeed = 0.0f;
	float WindAmplitude = 0.0f;
	WindResolver.Resolve(CurrentFrame, DeltaSeconds, WindParameters, WindSpeed, WindAmplitude);

	const ERDGPassFlags ComputePassFlags = (GSupportsEfficientAsyncCompute && CVarDynamicWindPreferAsyncCompute.GetValueOnAnyThread())
		? ERDGPassFlags::AsyncCompute
		: ERDGPassFlags::Compute;

	FGPUSceneWriterParameters GPUSceneWriter;

	// ============================================================
	// STAGE 2b — External volume occupancy
	// ============================================================

	struct FExternalVolumeFrame
	{
		const FDynamicWindExternalVolume* Volume = nullptr;
		FRDGTextureRef Texture = nullptr;
	};
	TArray<FExternalVolumeFrame, TInlineAllocator<DynamicWindMaxExternalVolumes>> ExternalVolumeFrames;

	for (const FDynamicWindExternalVolume& Volume : ExternalVolumes)
	{
		ExternalVolumeFrames.Add({ &Volume, GraphBuilder.RegisterExternalTexture(CreateRenderTarget(Volume.Texture, TEXT("DynamicWind.ExternalVolume"))) });
	}

	// Occupancy only feeds promotion culling, which needs a track pool to promote into.
	const bool bHasExternalOccupancy = ExternalOccupancyUints > 0u && State.SlotPoolAllocator.GetMaxSize() > 0;

	FRDGBufferRef ExternalOccupancyRDG = nullptr;

#if UE_ENABLE_DEBUG_DRAWING
	const bool bKeepOccupancyForDebug = bHasExternalOccupancy && IsDynamicWindDebugOccupancyViewEnabled();
#endif

	if (bHasExternalOccupancy)
	{
		const FRDGBufferDesc ExternalOccupancyDesc = FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), ExternalOccupancyUints);
		ExternalOccupancyRDG = GraphBuilder.CreateBuffer(ExternalOccupancyDesc, TEXT("DynamicWind.ExternalOccupancy"));

#if UE_ENABLE_DEBUG_DRAWING
		if (bKeepOccupancyForDebug)
		{
			Debug.ExternalOccupancyBuffer = GraphBuilder.ConvertToExternalBuffer(ExternalOccupancyRDG);
			GraphBuilder.AddPostExecuteCallback([this]()
			{
				Debug.ExternalOccupancyBuffer.SafeRelease();
			});
		}
#endif

		const float SpeedThresholdMetersPerSecond = FMath::Max(CVarDynamicWindExternalVolumeSpeedThreshold.GetValueOnRenderThread(), 0.0f);

		FRDGBufferUAVRef PackUAV = GraphBuilder.CreateUAV(ExternalOccupancyRDG, ERDGUnorderedAccessViewFlags::SkipBarrier);
		FRDGBufferUAVRef FoldUAV = GraphBuilder.CreateUAV(ExternalOccupancyRDG, ERDGUnorderedAccessViewFlags::SkipBarrier);

		TShaderMapRef<FDynamicWindOccupancyPackCS> PackShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
		for (int32 VolumeIndex = 0; VolumeIndex < ExternalVolumeFrames.Num(); ++VolumeIndex)
		{
			const FDynamicWindExternalVolume& Volume = *ExternalVolumeFrames[VolumeIndex].Volume;

			// The mask is built from raw texel values, so convert the m/s threshold into the volume's units.
			const float SpeedThreshold = SpeedThresholdMetersPerSecond / FMath::Max(Volume.VelocityToMeters, UE_KINDA_SMALL_NUMBER);

			FDynamicWindOccupancyPackCS::FParameters* PackParameters = GraphBuilder.AllocParameters<FDynamicWindOccupancyPackCS::FParameters>();
			PackParameters->VelocityTexture = GraphBuilder.CreateSRV(ExternalVolumeFrames[VolumeIndex].Texture);
			PackParameters->PackedOccupancy = PackUAV;
			PackParameters->Resolution      = FUintVector3(uint32(Volume.Resolution.X), uint32(Volume.Resolution.Y), uint32(Volume.Resolution.Z));
			PackParameters->NumLevels       = Volume.NumOccupancyLevels;
			PackParameters->SpeedThreshold  = SpeedThreshold;
			for (int32 Level = 0; Level < DynamicWindOccupancyMaxLevels; ++Level)
			{
				PackParameters->LevelInfo[Level] = Volume.OccupancyLevelInfo[Level];
			}

			FComputeShaderUtils::AddPass(GraphBuilder,
				RDG_EVENT_NAME("DynamicWind.ExternalOccupancyPack [Volume: %d]", VolumeIndex),
				ComputePassFlags,
				PackShader, PackParameters,
				FComputeShaderUtils::GetGroupCount(Volume.Resolution, FIntVector(8, 8, 4)));
		}

		TShaderMapRef<FDynamicWindOccupancyFoldCS> FoldShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
		for (int32 VolumeIndex = 0; VolumeIndex < ExternalVolumeFrames.Num(); ++VolumeIndex)
		{
			const FDynamicWindExternalVolume& Volume = *ExternalVolumeFrames[VolumeIndex].Volume;
			const uint32 NumLevels = Volume.NumOccupancyLevels;
			if (NumLevels <= 1u)
			{
				continue;
			}

			FDynamicWindOccupancyFoldCS::FParameters* FoldParameters = GraphBuilder.AllocParameters<FDynamicWindOccupancyFoldCS::FParameters>();
			FoldParameters->PackedOccupancy = FoldUAV;
			FoldParameters->NumLevels       = NumLevels;
			for (int32 Level = 0; Level < DynamicWindOccupancyMaxLevels; ++Level)
			{
				FoldParameters->LevelInfo[Level] = Volume.OccupancyLevelInfo[Level];
			}

			FComputeShaderUtils::AddPass(GraphBuilder,
				RDG_EVENT_NAME("DynamicWind.ExternalOccupancyFold [Volume: %d, Levels: %u]", VolumeIndex, NumLevels),
				ComputePassFlags,
				FoldShader, FoldParameters,
				FIntVector(1, 1, 1));
		}
	}
	else
	{
		ExternalOccupancyRDG = GSystemTextures.GetDefaultStructuredBuffer(GraphBuilder, sizeof(uint32));
	}

	// ============================================================
	// STAGE 3 — Reconcile asset allocation state (grow/trim decisions, chunk alloc/free, queue uploads)
	// ============================================================

	ReconcileAssetState(DeltaSeconds);

	// ============================================================
	// STAGE 4 — Size persistent GPU buffers to the reconciled allocator state
	// ============================================================

	const uint32 NumTracks = uint32(State.SlotPoolAllocator.GetMaxSize());

	auto ResizeAndClearTail = [&GraphBuilder](TRefCountPtr<FRDGPooledBuffer>& Buffer, const FRDGBufferDesc& Desc, const TCHAR* Name) -> FRDGBufferRef
	{
		const uint32 PrevNumElements = Buffer ? Buffer->Desc.NumElements : 0u;
		FRDGBufferRef NewBuffer = ResizeBufferIfNeeded(GraphBuilder, Buffer, Desc, Name);
		if (Desc.NumElements > PrevNumElements)
		{
			MemsetResource(GraphBuilder, NewBuffer, FMemsetResourceParams { 0u, Desc.NumElements - PrevNumElements, PrevNumElements });
		}
		return NewBuffer;
	};

	FRDGBufferRef TrackSlotsRDG = ResizeAndClearTail(State.TrackSlotsBuffer,
		FRDGBufferDesc::CreateStructuredDesc(sizeof(UE::HLSL::FDynamicWindTrackSlot), FMath::Max(1u, NumTracks)),
		TEXT("DynamicWind.TrackSlots"));

	FRDGBufferRef HashTableRDG  = ResizeAndClearTail(State.HashTableBuffer,
		FRDGBufferDesc::CreateStructuredDesc(sizeof(UE::HLSL::FDynamicWindHashEntry), FMath::Max(1u, uint32(State.HashSpaceAllocator.GetMaxSize()))),
		TEXT("DynamicWind.HashTable"));

	FRDGBufferRef SlotBitmapRDG = ResizeAndClearTail(State.SlotBitmapBuffer,
		FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FMath::Max(1u, uint32(State.SlotBitmapAllocator.GetMaxSize()))),
		TEXT("DynamicWind.SlotBitmap"));

	FRDGBufferRef BendStateBufferRDG  = ResizeBufferIfNeeded(GraphBuilder, BendStateBuffer,
		FRDGBufferDesc::CreateStructuredDesc(sizeof(UE::HLSL::FDynamicWindBendState),  FMath::Max(1u, uint32(BoneStateAllocator.GetMaxSize()))),
		TEXT("DynamicWind.BendState"));

	FRDGBufferRef WorldStateBufferRDG = ResizeBufferIfNeeded(GraphBuilder, WorldStateBuffer,
		FRDGBufferDesc::CreateStructuredDesc(sizeof(UE::HLSL::FDynamicWindWorldState), FMath::Max(1u, uint32(BoneStateAllocator.GetMaxSize()))),
		TEXT("DynamicWind.WorldState"));

	FRDGBufferRef BoneDataBufferRDG = nullptr;
	FRDGBufferRef DirectionalBoneDataBufferRDG = nullptr;
	FRDGBufferRef LeafPathBufferRDG = nullptr;
	FlushPendingUploads(GraphBuilder, BoneDataBufferRDG, DirectionalBoneDataBufferRDG, LeafPathBufferRDG);

	FRDGBufferRef AssetInfosRDG = nullptr;

	if (State.AssetInfoUploader.IsValid())
	{
		AssetInfosRDG = State.AssetInfoUploader->ResizeAndUploadTo(GraphBuilder, State.AssetInfosBuffer, FMath::Max(1, State.AssetStateEntries.GetMaxIndex()));
		State.AssetInfoUploader = nullptr;
	}
	else
	{
		AssetInfosRDG = State.AssetInfosBuffer.ResizeBufferIfNeeded(GraphBuilder, FMath::Max(1, State.AssetStateEntries.GetMaxIndex()));
	}

	FRDGBufferRef BoneBlockMapRDG = nullptr;

	if (State.BoneBlockMapUploader.IsValid())
	{
		BoneBlockMapRDG = State.BoneBlockMapUploader->ResizeAndUploadTo(GraphBuilder, State.BoneBlockMapBuffer, FMath::Max(1, State.BoneBlockMapAllocator.GetMaxSize()));
		State.BoneBlockMapUploader = nullptr;
	}
	else
	{
		BoneBlockMapRDG = State.BoneBlockMapBuffer.ResizeBufferIfNeeded(GraphBuilder, FMath::Max(1, State.BoneBlockMapAllocator.GetMaxSize()));
	}

	FSamplerStateRHIRef WindSampler = nullptr;
	FRDGTextureRef WindTextureRef = RegisterWindTexture(GraphBuilder, WindSampler);

	// ============================================================
	// STAGE 5 — One-shot init dispatches (per asset, on registration)
	// ============================================================

	{
		FRDGBufferUAVRef SlotBitmapUAV = GraphBuilder.CreateUAV(SlotBitmapRDG, ERDGUnorderedAccessViewFlags::SkipBarrier);
		TShaderMapRef<FDynamicWindSlotBitmapClearCS> ComputeShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));

		for (int32 AssetIndex : State.PendingSeeds)
		{
			if (!State.AssetStateEntries.IsValidIndex(AssetIndex))
			{
				continue;
			}
			const FState::FAssetStateEntry& Entry = State.AssetStateEntries[AssetIndex];
			const uint32 NumBitmapWords = FMath::DivideAndRoundUp(UE::HLSL::GetMaxActiveInstances(Entry.Info), 32u);

			if (NumBitmapWords == 0)
			{
				continue;
			}

			FDynamicWindSlotBitmapClearCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindSlotBitmapClearCS::FParameters>();
			PassParameters->SlotBitmapBuffer     = SlotBitmapUAV;
			PassParameters->SlotBitmapBaseOffset = Entry.Info.SlotBitmapBaseOffset;
			PassParameters->SlotBitmapNumWords   = NumBitmapWords;

			FComputeShaderUtils::AddPass(GraphBuilder,
				RDG_EVENT_NAME("DynamicWind.SlotBitmapClear"),
				ComputePassFlags,
				ComputeShader, PassParameters,
				FComputeShaderUtils::GetGroupCountWrapped(NumBitmapWords, FDynamicWindSlotBitmapClearCS::ThreadGroupSize));
		}
		State.PendingSeeds.Reset();
	}

	{
		FRDGBufferUAVRef TrackSlotsClearUAV = GraphBuilder.CreateUAV(TrackSlotsRDG, ERDGUnorderedAccessViewFlags::SkipBarrier);
		TShaderMapRef<FDynamicWindSlotClearInitCS> ComputeShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));

		for (const TPair<uint32, uint32>& Range : State.PendingSlotClears)
		{
			FDynamicWindSlotClearInitCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindSlotClearInitCS::FParameters>();
			PassParameters->TrackSlotsBuffer = TrackSlotsClearUAV;
			PassParameters->SlotClearStart   = Range.Key;
			PassParameters->SlotClearCount   = Range.Value;

			FComputeShaderUtils::AddPass(GraphBuilder,
				RDG_EVENT_NAME("DynamicWind.SlotClearInit"),
				ComputePassFlags,
				ComputeShader, PassParameters,
				FComputeShaderUtils::GetGroupCountWrapped(Range.Value, FDynamicWindSlotClearInitCS::ThreadGroupSize));
		}
		State.PendingSlotClears.Reset();
	}

	// ============================================================
	// STAGE 6 — CPU data prep
	// ============================================================

	// Reconcile relies on this ordering (Forces in [0..NumForces), capsules after).
	const uint32 NumCullVolumes = uint32(Forces.Num() + PushCapsules.Num());

	TArrayView<FDynamicWindCullVolume> CullVolumes = GraphBuilder.AllocPODArrayView<FDynamicWindCullVolume>(
		FMath::Max(NumCullVolumes, 1u));
	{
		CullVolumes[0].PairingStart = FVector4f::Zero();
		CullVolumes[0].PairingEnd = FVector4f(0.0f, 0.0f, 0.0f, -1.0f);
		CullVolumes[0].PromotionStart = FVector4f(0.0f, 0.0f, 0.0f, -1.0f);
		CullVolumes[0].PromotionEnd = FVector4f(0.0f, 0.0f, 0.0f, -1.0f);

		uint32 WriteIdx = 0;
		for (const FDynamicWindForce& Force : Forces)
		{
			const uint32 HistoryCount = GetForceHistoryCount(Force);
			const uint32 HistoryOffset = GetForceHistoryOffset(Force);
			const TConstArrayView<FDynamicWindForceHistorySample> History = HistoryCount >= 2u
				? MakeArrayView(ForceHistory).Slice(HistoryOffset, HistoryCount)
				: TConstArrayView<FDynamicWindForceHistorySample>();
			const TConstArrayView<FDynamicWindForceTemporalEventData> Events = Force.TemporalEventCount > 0u
				? MakeArrayView(TemporalEventData).Slice(Force.TemporalEventOffset, Force.TemporalEventCount)
				: TConstArrayView<FDynamicWindForceTemporalEventData>();
			CullVolumes[WriteIdx++] = UE::DynamicWind::BuildForceCullVolume(Force, History, Events);
		}

		for (const FDynamicWindPushCapsule& Capsule : PushCapsules)
		{
			CullVolumes[WriteIdx].PairingStart = FVector4f(Capsule.A.X, Capsule.A.Y, Capsule.A.Z, Capsule.Radius);
			CullVolumes[WriteIdx].PairingEnd = FVector4f(Capsule.B.X, Capsule.B.Y, Capsule.B.Z, -1.0f);
			CullVolumes[WriteIdx].PromotionStart = CullVolumes[WriteIdx].PairingStart;
			CullVolumes[WriteIdx].PromotionEnd = CullVolumes[WriteIdx].PairingEnd;
			++WriteIdx;
		}

#if UE_ENABLE_DEBUG_DRAWING
		Debug.CullVolumes.Reset(int32(NumCullVolumes));
		Debug.CullVolumes.Append(CullVolumes.GetData(), int32(NumCullVolumes));
#endif
	}

	uint32 NumPrimitivesMax = 0;
	for (const auto& Pair : State.ComponentIdsByAsset)
	{
		NumPrimitivesMax += uint32(Pair.Value.Num());
	}

	// Gather (PrimitiveId, AssetId) pairs across all assets' registered components.
	struct FPrimitiveAssetEntry { uint32 PrimitiveId; uint32 AssetId; };
	TArray<FPrimitiveAssetEntry, SceneRenderingAllocator> PrimitiveAssetEntries;
	PrimitiveAssetEntries.Reserve(NumPrimitivesMax);

	uint32 TotalInstances = 0;
	uint32 MaxPrimitiveId = 0;
	for (const TPair<FAssetKey, TSet<FPrimitiveComponentId>>& Pair : State.ComponentIdsByAsset)
	{
		const int32* EntryIndex = State.AssetKeyToIndex.Find(Pair.Key);
		if (!EntryIndex)
		{
			continue;
		}

		const uint32 AssetId = uint32(*EntryIndex);
		checkf(AssetId < 0xFFFFu, TEXT("DynamicWind: AssetId %u exceeds uint16 lookup cap (65535)."), AssetId);

		for (FPrimitiveComponentId ComponentId : Pair.Value)
		{
			FPrimitiveSceneInfo* PrimitiveSceneInfo = Scene.GetPrimitiveSceneInfo(ComponentId);
			if (!PrimitiveSceneInfo)
			{
				continue;
			}

			const uint32 PrimitiveId = uint32(PrimitiveSceneInfo->GetPersistentIndex().Index);
			PrimitiveAssetEntries.Emplace(FPrimitiveAssetEntry{ PrimitiveId, AssetId });
			TotalInstances += PrimitiveSceneInfo->GetNumInstanceSceneDataEntries();
			MaxPrimitiveId  = FMath::Max(MaxPrimitiveId, PrimitiveId);
		}
	}
	const uint32 NumPrimitives = uint32(PrimitiveAssetEntries.Num());

	// PrimitiveId → AssetIndex lookup (uint16, packed 2 per uint32). Sentinel 0xFFFF
	// means "not a DynamicWind primitive". Sized to MaxPrimitiveId+1; shaders bounds-check.
	const uint32 AssetIndexByPrimitiveSize   = NumPrimitives > 0 ? (MaxPrimitiveId + 1u) : 0u;
	const uint32 AssetIndexByPrimitiveWords  = FMath::DivideAndRoundUp(AssetIndexByPrimitiveSize, 2u);
	TArrayView<uint32> AssetIndexByPrimitive = GraphBuilder.AllocPODArrayView<uint32>(FMath::Max(AssetIndexByPrimitiveWords, 1u));
	FMemory::Memset(AssetIndexByPrimitive.GetData(), 0xFF, AssetIndexByPrimitive.Num() * sizeof(uint32));
	{
		uint16* AsU16 = reinterpret_cast<uint16*>(AssetIndexByPrimitive.GetData());
		for (const FPrimitiveAssetEntry& Entry : PrimitiveAssetEntries)
		{
			AsU16[Entry.PrimitiveId] = uint16(Entry.AssetId);
		}
	}

	struct FDispatchGroup
	{
		const FAssetEntry* Entry = nullptr;
		uint32 NumBones = 0;
		uint32 NumLeafBones = 0;
		uint32 TrackHeaderBaseIndex = 0;
		uint32 NumCommittedSlots = 0;
		uint32 BatchIndex = INDEX_NONE;
		uint32 PerSlotHeaderBaseIndex = 0;
		uint32 LocalRotationBaseIndex = 0;
		uint32 PerSlotLocalRotationBase = 0;
		uint32 CurrentTransformOffset = 0;
		uint32 PreviousTransformOffset = 0;
		uint32 AssetUniqueId = 0;
		uint32 MaxBoneTransforms = 0;
		int32  AssetEntryIndex = INDEX_NONE;
		bool bFirstFrameAfterClear = false;
		bool bWritePrevious = false;
	};

	TArray<FDispatchGroup, SceneRenderingAllocator>&                       DispatchGroups  = *GraphBuilder.AllocObject<TArray<FDispatchGroup, SceneRenderingAllocator>>();
	TArray<UE::HLSL::FDynamicWindHeaderEmitDesc, SceneRenderingAllocator>& HeaderEmitDescs = *GraphBuilder.AllocObject<TArray<UE::HLSL::FDynamicWindHeaderEmitDesc, SceneRenderingAllocator>>();
	DispatchGroups.Reserve(Context.Indirections.Num());
	HeaderEmitDescs.Reserve(Context.Indirections.Num());

	uint32 TotalSlotCount = 0;
	uint32 LocalRotationCount = 0;
	for (const FSkinningTransformProvider::FProviderIndirection& Indirection : Context.Indirections)
	{
		const FSkeletonBatch& Batch = Context.SkeletonBatches[Indirection.Index];
		const FAssetKey AssetKey{ Batch.BatchKey.GetAssetUniqueId() };
		FAssetEntry* Entry = AssetLookup.Find(AssetKey);
		if (!Entry || Entry->NumLeafBones == 0)
		{
			continue;
		}

		const int32* FoundEntryIndex = State.AssetKeyToIndex.Find(AssetKey);
		const uint32 NumCommittedSlots = FoundEntryIndex ? State.AssetStateEntries[*FoundEntryIndex].Info.NumCommittedSlots : 0u;


		FDispatchGroup& Group        = DispatchGroups.AddDefaulted_GetRef();
		Group.Entry                     = Entry;
		Group.NumBones                  = Entry->NumBones;
		Group.NumLeafBones              = Entry->NumLeafBones;
		Group.TrackHeaderBaseIndex      = TotalSlotCount;
		Group.NumCommittedSlots         = NumCommittedSlots;
		Group.PerSlotHeaderBaseIndex    = TotalSlotCount + DYNAMIC_WIND_DIRECTIONALITY_SLICES;
		Group.LocalRotationBaseIndex    = LocalRotationCount;
		Group.PerSlotLocalRotationBase  = LocalRotationCount + DYNAMIC_WIND_DIRECTIONALITY_SLICES * Entry->NumBones;
		Group.CurrentTransformOffset    = Indirection.CurrentTransformOffset;
		Group.PreviousTransformOffset   = Indirection.PreviousTransformOffset;
		Group.MaxBoneTransforms         = Batch.MaxBoneTransforms;
		Group.AssetUniqueId             = AssetKey.AssetUniqueId;
		Group.AssetEntryIndex           = FoundEntryIndex ? *FoundEntryIndex : INDEX_NONE;
		Group.BatchIndex                = Batch.BatchIndex;
		Group.bFirstFrameAfterClear     = Entry->bCardinalStateFresh;
		Group.bWritePrevious            = EnumHasAnyFlags(Indirection.DirtyBoneTransforms, EDirtyBoneTransforms::Previous);

		UE::HLSL::FDynamicWindHeaderEmitDesc& Desc = HeaderEmitDescs.AddZeroed_GetRef();
		Desc.SkeletonDataIndex            = 0; // patched in setup task
		Desc.CardinalCurrentOffset        = Indirection.CurrentTransformOffset;
		Desc.CardinalPreviousOffset       = Indirection.PreviousTransformOffset;
		Desc.SlotStrideBytes              = uint32(sizeof(FCompressedBoneTransform)) * Batch.MaxBoneTransforms * 2u;
		Desc.NumBones                     = Entry->NumBones;
		Desc.TotalTransformCount          = Batch.MaxBoneTransforms;
		Desc.CardinalHeaderBaseIndex      = TotalSlotCount;
		Desc.PerSlotHeaderBaseIndex       = TotalSlotCount + DYNAMIC_WIND_DIRECTIONALITY_SLICES;
		Desc.CardinalStateBase            = Entry->CardinalStateBase;
		Desc.CardinalLocalRotationBase    = LocalRotationCount;
		Desc.PerSlotLocalRotationBase     = LocalRotationCount + DYNAMIC_WIND_DIRECTIONALITY_SLICES * Entry->NumBones;
		Desc.BatchIndex                   = Group.BatchIndex;
		Desc.AssetEntryIndex              = FoundEntryIndex ? uint32(*FoundEntryIndex) : 0xFFFFFFFFu;
		Desc.PackedFlags                  = (Group.bFirstFrameAfterClear ? DYNAMIC_WIND_PACKED_FLAG_FIRST_FRAME    : 0u)
		                                  | (Group.bWritePrevious        ? DYNAMIC_WIND_PACKED_FLAG_WRITE_PREVIOUS : 0u)
		                                  | (Entry && Entry->bIsNanite   ? DYNAMIC_WIND_PACKED_FLAG_IS_NANITE      : 0u);

		const uint32 GroupSlotCapacity = DYNAMIC_WIND_DIRECTIONALITY_SLICES + NumCommittedSlots;
		TotalSlotCount     += GroupSlotCapacity;
		LocalRotationCount += GroupSlotCapacity * Entry->NumBones;
	}


	const uint32 NumGroups = uint32(DispatchGroups.Num());
	const bool bExternalVolumeCull = bHasExternalOccupancy && ExternalVolumes.Num() > 0;
	const bool bRunCullAndReconcile = (NumTracks > 0 && NumPrimitives > 0 && (NumCullVolumes > 0 || bExternalVolumeCull));
	const bool bRunCardinalPipeline = (NumGroups > 0);
	const uint32 bCardinalCull = (bRunCardinalPipeline && Context.BatchAnimSlotUsageSRV) ? 1u : 0u;

	// Reverse map: FoundEntryIndex → GroupIndex, for EmitTrackHeaders. Sentinel 0xFFFFFFFF for unmapped.
	TArray<uint32, SceneRenderingAllocator>& AssetToGroupMap = *GraphBuilder.AllocObject<TArray<uint32, SceneRenderingAllocator>>();
	AssetToGroupMap.Init(0xFFFFFFFFu, FMath::Max(State.AssetStateEntries.GetMaxIndex(), 1));
	for (uint32 GroupIndex = 0; GroupIndex < NumGroups; ++GroupIndex)
	{
		if (DispatchGroups[GroupIndex].AssetEntryIndex != INDEX_NONE)
		{
			AssetToGroupMap[DispatchGroups[GroupIndex].AssetEntryIndex] = GroupIndex;
		}
	}

	// Baseline dispatch args: 8 cardinal slices per group. EmitTrackHeaders raises X via InterlockedMax.
	TArray<uint32, SceneRenderingAllocator>& InitialIndirectArgs = *GraphBuilder.AllocObject<TArray<uint32, SceneRenderingAllocator>>();
	InitialIndirectArgs.SetNumZeroed(FMath::Max(NumGroups * DYNAMIC_WIND_INDIRECT_ARGS_STRIDE_UINTS, DYNAMIC_WIND_INDIRECT_ARGS_STRIDE_UINTS));
	for (uint32 GroupIndex = 0; GroupIndex < NumGroups; ++GroupIndex)
	{
		const FDispatchGroup& Group = DispatchGroups[GroupIndex];
		const uint32 BoneChunks  = FMath::DivideAndRoundUp(Group.NumBones,     FDynamicWindIntegrateCS::BonesPerGroup);
		const uint32 LeafChunks  = FMath::DivideAndRoundUp(Group.NumLeafBones, FDynamicWindConcatenateScatterCS::BonesPerGroup);
		const uint32 GroupBase   = GroupIndex * DYNAMIC_WIND_INDIRECT_ARGS_STRIDE_UINTS;
		const uint32 ScatterBase = GroupBase + DYNAMIC_WIND_INDIRECT_ARGS_SCATTER_OFFSET_UINTS;
		InitialIndirectArgs[GroupBase   + 0] = 0u; // integrate.X
		InitialIndirectArgs[GroupBase   + 1] = BoneChunks;
		InitialIndirectArgs[GroupBase   + 2] = 1;
		InitialIndirectArgs[ScatterBase + 0] = 0u; // scatter.X
		InitialIndirectArgs[ScatterBase + 1] = LeafChunks;
		InitialIndirectArgs[ScatterBase + 2] = 1;
	}

	// ============================================================
	// STAGE 7 — Transient buffer creation
	// ============================================================

	FRDGBufferRef AssetIndexByPrimitiveRDG = CreateStructuredBuffer(GraphBuilder,
		TEXT("DynamicWind.AssetIndexByPrimitive"),
		MakeConstArrayView(AssetIndexByPrimitive),
		ERDGInitialDataFlags::NoCopy);

	FRDGBufferRef VisibleInstancesRDG      = nullptr;
	FRDGBufferRef DispatchCountersRDG      = nullptr;
	FRDGBufferUAVRef DispatchCountersUAV   = nullptr;
	FRDGBufferRef PerAssetDemandRDG        = nullptr;
	FRDGBufferUAVRef PerAssetDemandUAV     = nullptr;
	bool bDemandBufferValid                = false;

	FRDGBufferRef ChunkWorkQueueRDG        = nullptr;
	FRDGBufferRef ChunkIndirectArgsRDG     = nullptr;
	FRDGBufferRef ForceBufferRDG           = nullptr;
	FRDGBufferRef ForceHistoryBufferRDG    = nullptr;
	FRDGBufferRef TemporalEventBufferRDG   = nullptr;
	FRDGBufferRef PushCapsuleBufferRDG     = nullptr;
	FRDGBufferRef PerSlotForcesRDG         = nullptr;
	FRDGBufferRef PerSlotPushCapsulesRDG   = nullptr;
	uint32 MaxVisibleInstances             = 0;
	uint32 MaxPerSlotForcesTotal           = 0;
	uint32 MaxPerSlotCapsulesTotal         = 0;

	if (NumTracks > 0)
	{
		Scene.GPUScene.GetWriteParameters(GraphBuilder, &GPUSceneWriter);
	}

	if (NumTracks > 0 || bCardinalCull)
	{
		DispatchCountersRDG = GraphBuilder.CreateBuffer(
			FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), DYNAMIC_WIND_NUM_DISPATCH_COUNTERS),
			TEXT("DynamicWind.DispatchCounters"));
		DispatchCountersUAV = GraphBuilder.CreateUAV(DispatchCountersRDG, PF_R32_UINT);
		AddClearUAVPass(GraphBuilder, DispatchCountersUAV, 0u, ComputePassFlags);

		const uint32 NumAssetDemandEntries = uint32(State.AssetStateEntries.GetMaxIndex());
		const uint32 NumAssetDemandElements = FMath::Max(1u, NumAssetDemandEntries * DYNAMIC_WIND_PER_ASSET_DEMAND_STRIDE);

		PerAssetDemandRDG = GraphBuilder.CreateBuffer(
			FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumAssetDemandElements),
			TEXT("DynamicWind.PerAssetDemand"));
		PerAssetDemandUAV = GraphBuilder.CreateUAV(PerAssetDemandRDG, PF_R32_UINT);

		if (NumAssetDemandEntries > 0)
		{
			AddClearUAVPass(GraphBuilder, PerAssetDemandUAV, 0u, ComputePassFlags);
			bDemandBufferValid = true;
		}
	}

	// Pipeline diagnostics: global stage counters followed by the per-asset occupancy audit.
	FRDGBufferRef DebugCountersRDG              = nullptr;
	FRDGBufferUAVRef DebugCountersUAV           = nullptr;
	FRDGBufferUAVRef DebugInstanceStatesUAV     = nullptr;
	uint32 DebugInstanceStatesCapacity          = 0;
	if (bDebugPipeline)
	{
		const uint32 NumDebugCounters = DYNAMIC_WIND_DEBUG_NUM_COUNTERS
			+ uint32(State.AssetStateEntries.GetMaxIndex()) * DYNAMIC_WIND_DEBUG_ASSET_STRIDE;
		FRDGBufferDesc DebugCountersDesc = FRDGBufferDesc::CreateBufferDesc(sizeof(uint32), NumDebugCounters);
		DebugCountersDesc.Usage |= EBufferUsageFlags::SourceCopy;
		DebugCountersRDG = GraphBuilder.CreateBuffer(DebugCountersDesc, TEXT("DynamicWind.Debug.PipelineCounters"));
		DebugCountersUAV = GraphBuilder.CreateUAV(DebugCountersRDG, PF_R32_UINT);
		AddClearUAVPass(GraphBuilder, DebugCountersUAV, 0u, ComputePassFlags);
	}

	if (bRunCullAndReconcile)
	{
		MaxVisibleInstances     = TotalInstances;
		MaxPerSlotForcesTotal   = FMath::Max(NumTracks * DYNAMIC_WIND_MAX_RANGE_COUNT, 1u);
		MaxPerSlotCapsulesTotal = FMath::Max(NumTracks * DYNAMIC_WIND_MAX_RANGE_COUNT, 1u);

		VisibleInstancesRDG = GraphBuilder.CreateBuffer(
			FRDGBufferDesc::CreateStructuredDesc(sizeof(FDynamicWindVisibleInstance), FMath::Max(1u, MaxVisibleInstances)),
			TEXT("DynamicWind.VisibleInstances"));

		if (bDebugPipeline)
		{
			// Reconcile writes visible entries at their visible index in the first half; cull appends the
			// instances the deforming hint rejected into the second half. With only the counters requested
			// (tracks HUD), the debug permutations still bind the buffer but a zero capacity skips every write.
			DebugInstanceStatesCapacity = bDebugInstanceStates ? FMath::Max(1u, MaxVisibleInstances * 2u) : 0u;
			const uint32 NumDebugInstanceStates = FMath::Max(1u, DebugInstanceStatesCapacity);
			FRDGBufferRef DebugInstanceStatesRDG = GraphBuilder.CreateBuffer(
				FRDGBufferDesc::CreateStructuredDesc(sizeof(FUintVector2), NumDebugInstanceStates),
				TEXT("DynamicWind.Debug.InstanceStates"));
			DebugInstanceStatesUAV = GraphBuilder.CreateUAV(DebugInstanceStatesRDG);

#if UE_ENABLE_DEBUG_DRAWING
			if (bDebugInstanceStates)
			{
				AddClearUAVPass(GraphBuilder, DebugInstanceStatesUAV, 0u, ComputePassFlags);
				Debug.InstanceStatesBuffer = GraphBuilder.ConvertToExternalBuffer(DebugInstanceStatesRDG);
				Debug.InstanceStatesCapacity = NumDebugInstanceStates;
				GraphBuilder.AddPostExecuteCallback([this]()
				{
					Debug.InstanceStatesBuffer.SafeRelease();
				});
			}
#endif
		}

		ForceBufferRDG = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.Forces"), Forces, ERDGInitialDataFlags::NoCopy);
		ForceHistoryBufferRDG = UploadOrResizeStructuredBuffer(GraphBuilder, ForceHistoryBuffer, ForceHistoryUploader, ForceHistory.Num());
		TemporalEventBufferRDG = UploadOrResizeStructuredBuffer(GraphBuilder, TemporalEventBuffer, TemporalEventUploader, TemporalEventData.Num());

		PushCapsuleBufferRDG = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.PushCapsules"), PushCapsules, ERDGInitialDataFlags::NoCopy);

		PerSlotForcesRDG = GraphBuilder.CreateBuffer(
			FRDGBufferDesc::CreateStructuredDesc(sizeof(UE::HLSL::FDynamicWindForce), MaxPerSlotForcesTotal),
			TEXT("DynamicWind.PerSlotForces"));

		PerSlotPushCapsulesRDG = GraphBuilder.CreateBuffer(
			FRDGBufferDesc::CreateStructuredDesc(sizeof(UE::HLSL::FDynamicWindPushCapsule), MaxPerSlotCapsulesTotal),
			TEXT("DynamicWind.PerSlotPushCapsules"));
	}
	else
	{
		PerSlotForcesRDG       = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.EmptyForces"),       TArray<UE::HLSL::FDynamicWindForce>());
		ForceHistoryBufferRDG = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.EmptyForceHistory"), TArray<UE::HLSL::FDynamicWindForceHistorySample>());
		TemporalEventBufferRDG = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.EmptyTemporalEvents"), TArray<UE::HLSL::FDynamicWindForceTemporalEventData>());
		PerSlotPushCapsulesRDG = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.EmptyPushCapsules"), TArray<UE::HLSL::FDynamicWindPushCapsule>());
	}

	const int32 SkeletonCount = AssetLookup.Num();
	TArrayView<UE::HLSL::FDynamicWindSkeletonData>         SkeletonData     = GraphBuilder.AllocPODArrayView<UE::HLSL::FDynamicWindSkeletonData>(FMath::Max(SkeletonCount, 1));
	TArrayView<UE::HLSL::FDynamicWindLeafTrackHeader>      LeafHeaders      = GraphBuilder.AllocPODArrayView<UE::HLSL::FDynamicWindLeafTrackHeader>(FMath::Max(TotalSlotCount, 1u));
	TArrayView<UE::HLSL::FDynamicWindIntegrateTrackHeader> IntegrateHeaders = GraphBuilder.AllocPODArrayView<UE::HLSL::FDynamicWindIntegrateTrackHeader>(FMath::Max(TotalSlotCount, 1u));

	FRDGBufferRef SkeletonBufferRDG = CreateStructuredBuffer(GraphBuilder,
		TEXT("DynamicWind.SkeletonData"),
		MakeConstArrayView(SkeletonData),
		ERDGInitialDataFlags::NoCopy);

	FRDGBufferRef LeafHeaderBufferRDG = CreateStructuredBuffer(GraphBuilder,
		TEXT("DynamicWind.LeafHeaders"),
		MakeConstArrayView(LeafHeaders),
		ERDGInitialDataFlags::NoCopy);

	FRDGBufferRef IntegrateHeaderBufferRDG = CreateStructuredBuffer(GraphBuilder,
		TEXT("DynamicWind.IntegrateHeaders"),
		MakeConstArrayView(IntegrateHeaders),
		ERDGInitialDataFlags::NoCopy);

	FRDGBufferRef HeaderEmitDescsRDG = CreateStructuredBuffer(GraphBuilder,
		TEXT("DynamicWind.HeaderEmitDescs"),
		MakeConstArrayView(HeaderEmitDescs.GetData(), HeaderEmitDescs.Num()),
		ERDGInitialDataFlags::NoCopy);

	FRDGBufferRef AssetToGroupMapRDG = CreateStructuredBuffer(GraphBuilder,
		TEXT("DynamicWind.AssetToGroupMap"),
		MakeConstArrayView(AssetToGroupMap.GetData(), AssetToGroupMap.Num()),
		ERDGInitialDataFlags::NoCopy);

	FRDGBufferRef LiveSlotCountsRDG = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FMath::Max(NumGroups, 1u)),
		TEXT("DynamicWind.LiveSlotCounts"));

	FRDGBufferUAVRef LiveSlotCountsUAV = GraphBuilder.CreateUAV(LiveSlotCountsRDG);
	AddClearUAVPass(GraphBuilder, LiveSlotCountsUAV, 0u, ComputePassFlags);

	FRDGBufferRef CardinalDemandMaskRDG = GraphBuilder.CreateBuffer(
		FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FMath::Max(NumGroups, 1u)),
		TEXT("DynamicWind.CardinalDemandMask"));
	FRDGBufferUAVRef CardinalDemandMaskUAV = GraphBuilder.CreateUAV(CardinalDemandMaskRDG);
	AddClearUAVPass(GraphBuilder, CardinalDemandMaskUAV, 0u, ComputePassFlags);

	FRDGBufferRef IndirectArgsRDG = GraphBuilder.CreateBuffer(FRDGBufferDesc::CreateIndirectDesc(4u, FMath::Max(NumGroups * DYNAMIC_WIND_INDIRECT_ARGS_STRIDE_UINTS, DYNAMIC_WIND_INDIRECT_ARGS_STRIDE_UINTS)), TEXT("DynamicWind.IndirectArgs"));
	GraphBuilder.QueueBufferUpload(IndirectArgsRDG, InitialIndirectArgs.GetData(), InitialIndirectArgs.Num() * sizeof(uint32), ERDGInitialDataFlags::NoCopy);

	const FRDGBufferDesc LocalRotationDesc = FRDGBufferDesc::CreateStructuredDesc(sizeof(UE::HLSL::FDynamicWindIntegrateOutput), FMath::Max(LocalRotationCount, 1u));
	FRDGBufferRef LocalRotationBufferRDG = GraphBuilder.CreateBuffer(LocalRotationDesc, TEXT("DynamicWind.LocalRotation"));

	// ============================================================
	// STAGE 8 — Setup task: fill SkeletonData, write the 8 cardinal headers per group,
	// and patch per-group descriptors with SkeletonDataIndex (only field not known yet).
	// Runs async on a CPU task; results land in transient buffers before GPU dispatch.
	// ============================================================

	if (bRunCardinalPipeline)
	{
		GraphBuilder.AddSetupTask(
			[
				this,
				SkeletonData,
				LeafHeaders,
				IntegrateHeaders,
				&DispatchGroups,
				&HeaderEmitDescs
			]() mutable
			{
				TRACE_CPUPROFILER_EVENT_SCOPE(FDynamicWindTransformProvider::ProvideTransforms_Cardinal);

				TMap<uint32, int32> AssetIdToHeaderIndex;
				BuildSkeletonDataAndIndex(SkeletonData, AssetIdToHeaderIndex);

				for (int32 GroupIndex = 0; GroupIndex < DispatchGroups.Num(); ++GroupIndex)
				{
					FDispatchGroup& Group = DispatchGroups[GroupIndex];
					FAssetEntry* Entry = const_cast<FAssetEntry*>(Group.Entry);

					const int32* SkeletonIndexPtr  = AssetIdToHeaderIndex.Find(Group.AssetUniqueId);
					const uint32 SkeletonDataIndex = SkeletonIndexPtr ? uint32(*SkeletonIndexPtr) : 0u;

					// Patch descriptor with SkeletonDataIndex (only field unknown at CPU build time).
					HeaderEmitDescs[GroupIndex].SkeletonDataIndex = SkeletonDataIndex;

					// Consume the one-shot only when this group advertised FIRST_FRAME. The emit shader
					// uses that flag to force all cardinal slices past culling for their seed frame.
					if (Group.bFirstFrameAfterClear)
					{
						Entry->bCardinalStateFresh = false;
					}
				}
			},
			UE::Tasks::ETaskPriority::High
		);
	}

	// ============================================================
	// STAGE 9 — Pipeline dispatches
	// ============================================================

	if (NumTracks > 0 || bRunCullAndReconcile)
	{
		const uint32 NumHashEntries = uint32(HashTableRDG->Desc.NumElements);

		FDynamicWindHashClearCS::FParameters* HashClearParams = GraphBuilder.AllocParameters<FDynamicWindHashClearCS::FParameters>();
		HashClearParams->HashTableBuffer = GraphBuilder.CreateUAV(HashTableRDG);
		HashClearParams->NumHashEntries  = NumHashEntries;

		TShaderMapRef<FDynamicWindHashClearCS> HashClearShader(GetGlobalShaderMap(GMaxRHIShaderPlatform));
		FComputeShaderUtils::AddPass(GraphBuilder,
			RDG_EVENT_NAME("DynamicWind.HashClear"),
			ComputePassFlags,
			HashClearShader, HashClearParams,
			FComputeShaderUtils::GetGroupCountWrapped(NumHashEntries, FDynamicWindHashClearCS::ThreadGroupSize));
	}

	if (NumTracks > 0)
	{
		FDynamicWindSweepCS::FParameters* SweepPassParameters = GraphBuilder.AllocParameters<FDynamicWindSweepCS::FParameters>();
		SweepPassParameters->GPUSceneWriter = GPUSceneWriter;
		SweepPassParameters->AssetInfos         = GraphBuilder.CreateSRV(AssetInfosRDG);
		SweepPassParameters->TrackSlots         = GraphBuilder.CreateUAV(TrackSlotsRDG);
		SweepPassParameters->HashTable          = GraphBuilder.CreateUAV(HashTableRDG);
		SweepPassParameters->SlotBitmap         = GraphBuilder.CreateUAV(SlotBitmapRDG);
		SweepPassParameters->DispatchCounters   = DispatchCountersUAV;
		SweepPassParameters->AssetToGroupMap    = GraphBuilder.CreateSRV(AssetToGroupMapRDG);
		SweepPassParameters->CardinalDemandMask = CardinalDemandMaskUAV;
		SweepPassParameters->NumTrackSlots      = NumTracks;
		SweepPassParameters->DeltaSeconds       = DeltaSeconds;
		SweepPassParameters->GracePeriodSeconds  = GracePeriodSeconds;
		SweepPassParameters->FadeDurationSeconds = FadeDurationSeconds;
		SweepPassParameters->DebugCounters       = DebugCountersUAV;

		FDynamicWindSweepCS::FPermutationDomain SweepPermutation;
		SweepPermutation.Set<FDynamicWindDebugPipelineDim>(bDebugPipeline);
		TShaderMapRef<FDynamicWindSweepCS> SweepShader(GetGlobalShaderMap(GMaxRHIShaderPlatform), SweepPermutation);
		FComputeShaderUtils::AddPass(GraphBuilder,
			RDG_EVENT_NAME("DynamicWind.Sweep"),
			ComputePassFlags,
			SweepShader, SweepPassParameters,
			FComputeShaderUtils::GetGroupCountWrapped(NumTracks, FDynamicWindSweepCS::ThreadGroupSize));
	}

	if (bRunCullAndReconcile)
	{
		// Cull rides on the engine's FSceneCulling hash grid. Two passes: chunk-level reject,
		// then per-instance OBB test indirect-dispatched over surviving chunks.
		FSceneRendererBase* SceneRenderer = FSceneRendererBase::GetActiveInstance(GraphBuilder);
		FSceneCullingRenderer* SceneCullingRenderer = SceneRenderer
			? SceneRenderer->GetSceneExtensionsRenderers().GetRendererPtr<FSceneCullingRenderer>()
			: nullptr;
		
		FRDGBufferRef CullVolumesRDG = CreateStructuredBuffer(GraphBuilder,
			TEXT("DynamicWind.CullVolumes"),
			MakeConstArrayView(CullVolumes),
			ERDGInitialDataFlags::NoCopy);

		if (SceneCullingRenderer && SceneCullingRenderer->IsEnabled())
		{
			FInstanceHierarchyParameters InstanceHierarchyParameters = SceneCullingRenderer->GetShaderParameters(GraphBuilder);
			const uint32 NumAllocatedChunks = uint32(InstanceHierarchyParameters.NumAllocatedChunks);
			const float RefineCellSizeMeters = FMath::Max(CVarDynamicWindExternalVolumeRefineCellSize.GetValueOnRenderThread(), 0.0f);
			const uint32 ExternalVolumeMaxBlocksToWalk = uint32(FMath::Max(CVarDynamicWindExternalVolumeMaxBlocksToWalk.GetValueOnRenderThread(), 1));

			ChunkWorkQueueRDG = GraphBuilder.CreateBuffer(
				FRDGBufferDesc::CreateStructuredDesc(sizeof(uint32), FMath::Max(NumAllocatedChunks, 1u)),
				TEXT("DynamicWind.ChunkWorkQueue"));

			ChunkIndirectArgsRDG = CreateAndClearIndirectDispatchArgs1D(
				GraphBuilder, Scene.GetFeatureLevel(), TEXT("DynamicWind.ChunkIndirectArgs"));

			if (NumAllocatedChunks > 0)
			{
				FDynamicWindChunkCullCS::FParameters* ChunkPassParameters = GraphBuilder.AllocParameters<FDynamicWindChunkCullCS::FParameters>();
				ChunkPassParameters->InstanceHierarchyParameters = InstanceHierarchyParameters;
				ChunkPassParameters->GPUScene          = Scene.GPUScene.GetShaderParameters(GraphBuilder);
				ChunkPassParameters->CullVolumes       = GraphBuilder.CreateSRV(CullVolumesRDG);
				ChunkPassParameters->ChunkWorkQueue    = GraphBuilder.CreateUAV(ChunkWorkQueueRDG);
				ChunkPassParameters->ChunkIndirectArgs = GraphBuilder.CreateUAV(ChunkIndirectArgsRDG, PF_R32_UINT);
				ChunkPassParameters->NumCullVolumes    = NumCullVolumes;
				ChunkPassParameters->ExternalPackedOccupancy = GraphBuilder.CreateSRV(ExternalOccupancyRDG);
				SetDynamicWindExternalOccupancyParameters(
					*ChunkPassParameters,
					bExternalVolumeCull,
					RefineCellSizeMeters,
					ExternalVolumeMaxBlocksToWalk);

				FDynamicWindChunkCullCS::FPermutationDomain ChunkCullPermutation;
				ChunkCullPermutation.Set<FDynamicWindChunkCullCS::FExternalVolumeCullDim>(bExternalVolumeCull);
				ChunkCullPermutation.Set<FDynamicWindDebugPipelineDim>(bDebugPipeline);
				ChunkPassParameters->DebugCounters = DebugCountersUAV;
				TShaderMapRef<FDynamicWindChunkCullCS> ChunkCullShader(GetGlobalShaderMap(GMaxRHIShaderPlatform), ChunkCullPermutation);
				FComputeShaderUtils::AddPass(GraphBuilder,
					RDG_EVENT_NAME("DynamicWind.ChunkCull [Chunks: %u]", NumAllocatedChunks),
					ComputePassFlags,
					ChunkCullShader, ChunkPassParameters,
					FComputeShaderUtils::GetGroupCountWrapped(NumAllocatedChunks, FDynamicWindChunkCullCS::ThreadGroupSize));
			}

			FDynamicWindInstanceCullCS::FParameters* InstancePassParameters = GraphBuilder.AllocParameters<FDynamicWindInstanceCullCS::FParameters>();
			InstancePassParameters->InstanceHierarchyParameters = InstanceHierarchyParameters;
			InstancePassParameters->GPUScene                  = Scene.GPUScene.GetShaderParameters(GraphBuilder);
			InstancePassParameters->Scene                     = SceneRenderer->GetSceneUniforms().GetBuffer(GraphBuilder);
			InstancePassParameters->AssetIndexByPrimitive     = GraphBuilder.CreateSRV(AssetIndexByPrimitiveRDG);
			InstancePassParameters->AssetIndexByPrimitiveSize = AssetIndexByPrimitiveSize;
			InstancePassParameters->CullVolumes               = GraphBuilder.CreateSRV(CullVolumesRDG);
			InstancePassParameters->ChunkWorkQueueSRV         = GraphBuilder.CreateSRV(ChunkWorkQueueRDG);
			InstancePassParameters->OutVisibleInstances       = GraphBuilder.CreateUAV(VisibleInstancesRDG);
			InstancePassParameters->DispatchCounters          = DispatchCountersUAV;
			InstancePassParameters->IndirectArgs              = ChunkIndirectArgsRDG;
			InstancePassParameters->NumForces                 = uint32(Forces.Num());
			InstancePassParameters->NumCullVolumes            = NumCullVolumes;
			InstancePassParameters->MaxVisibleInstances       = MaxVisibleInstances;
			InstancePassParameters->ExternalPackedOccupancy = GraphBuilder.CreateSRV(ExternalOccupancyRDG);
			SetDynamicWindExternalOccupancyParameters(
				*InstancePassParameters,
				bExternalVolumeCull,
				RefineCellSizeMeters,
				ExternalVolumeMaxBlocksToWalk);

			const bool bUseDeformingHint = CVarDynamicWindCullUseDeformingHint.GetValueOnRenderThread() != 0;

			FDynamicWindInstanceCullCS::FPermutationDomain InstanceCullPermutation;
			InstanceCullPermutation.Set<FDynamicWindInstanceCullCS::FUseDeformingHintDim>(bUseDeformingHint);
			InstanceCullPermutation.Set<FDynamicWindInstanceCullCS::FExternalVolumeCullDim>(bExternalVolumeCull);
			InstanceCullPermutation.Set<FDynamicWindDebugPipelineDim>(bDebugPipeline);
			InstancePassParameters->DebugCounters       = DebugCountersUAV;
			InstancePassParameters->DebugInstanceStates = DebugInstanceStatesUAV;
			InstancePassParameters->DebugInstanceStatesCapacity = DebugInstanceStatesCapacity;

			TShaderMapRef<FDynamicWindInstanceCullCS> InstanceCullShader(GetGlobalShaderMap(GMaxRHIShaderPlatform), InstanceCullPermutation);
			FComputeShaderUtils::AddPass(GraphBuilder,
				RDG_EVENT_NAME("DynamicWind.InstanceCull%s", bUseDeformingHint ? TEXT(" [DeformingHint]") : TEXT("")),
				ComputePassFlags,
				InstanceCullShader, InstancePassParameters,
				ChunkIndirectArgsRDG, 0);
		}

		FDynamicWindReconcileCS::FParameters* ReconcilePassParameters = GraphBuilder.AllocParameters<FDynamicWindReconcileCS::FParameters>();
		ReconcilePassParameters->GPUSceneWriter = GPUSceneWriter;
		ReconcilePassParameters->VisibleInstances        = GraphBuilder.CreateSRV(VisibleInstancesRDG);
		ReconcilePassParameters->DispatchCounters        = DispatchCountersUAV;
		ReconcilePassParameters->PerAssetDemand          = PerAssetDemandUAV;
		ReconcilePassParameters->AssetIndexByPrimitive   = GraphBuilder.CreateSRV(AssetIndexByPrimitiveRDG);
		ReconcilePassParameters->AssetIndexByPrimitiveSize = AssetIndexByPrimitiveSize;
		ReconcilePassParameters->AssetInfos              = GraphBuilder.CreateSRV(AssetInfosRDG);
		ReconcilePassParameters->BoneBlockOffsetMap      = GraphBuilder.CreateSRV(BoneBlockMapRDG);
		ReconcilePassParameters->TrackSlots           = GraphBuilder.CreateUAV(TrackSlotsRDG);
		ReconcilePassParameters->HashTable            = GraphBuilder.CreateUAV(HashTableRDG);
		ReconcilePassParameters->SlotBitmap           = GraphBuilder.CreateUAV(SlotBitmapRDG);
		ReconcilePassParameters->CurrentFrame         = uint32(CurrentFrame);
		ReconcilePassParameters->MaxVisibleInstances  = MaxVisibleInstances;
		ReconcilePassParameters->CullVolumes          = GraphBuilder.CreateSRV(CullVolumesRDG);
		ReconcilePassParameters->Forces               = GraphBuilder.CreateSRV(ForceBufferRDG);
		ReconcilePassParameters->PushCapsules         = GraphBuilder.CreateSRV(PushCapsuleBufferRDG);
		ReconcilePassParameters->PerSlotForces        = GraphBuilder.CreateUAV(PerSlotForcesRDG);
		ReconcilePassParameters->PerSlotPushCapsules  = GraphBuilder.CreateUAV(PerSlotPushCapsulesRDG);
		ReconcilePassParameters->NumForces            = uint32(Forces.Num());
		ReconcilePassParameters->NumCullVolumes       = NumCullVolumes;
		ReconcilePassParameters->MaxPerSlotForces     = MaxPerSlotForcesTotal;
		ReconcilePassParameters->MaxPerSlotCapsules   = MaxPerSlotCapsulesTotal;
		ReconcilePassParameters->DebugCounters        = DebugCountersUAV;
		ReconcilePassParameters->DebugInstanceStates  = DebugInstanceStatesUAV;
		ReconcilePassParameters->DebugInstanceStatesCapacity = DebugInstanceStatesCapacity;

		FDynamicWindReconcileCS::FPermutationDomain ReconcilePermutation;
		ReconcilePermutation.Set<FDynamicWindDebugPipelineDim>(bDebugPipeline);
		TShaderMapRef<FDynamicWindReconcileCS> ReconcileShader(GetGlobalShaderMap(GMaxRHIShaderPlatform), ReconcilePermutation);
		FComputeShaderUtils::AddPass(GraphBuilder,
			RDG_EVENT_NAME("DynamicWind.Reconcile"),
			ComputePassFlags,
			ReconcileShader, ReconcilePassParameters,
			FComputeShaderUtils::GetGroupCountWrapped(MaxVisibleInstances, FDynamicWindReconcileCS::ThreadGroupSize));

	}

#if UE_ENABLE_DEBUG_DRAWING
	const bool bDebugAssetAudit = bDebugPipeline && bDemandBufferValid && AssetInfosRDG && SlotBitmapRDG;
#endif
	if (bDemandBufferValid && AssetInfosRDG && SlotBitmapRDG)
	{
		const uint32 NumHighWaterAssets = uint32(State.AssetStateEntries.GetMaxIndex());
		FDynamicWindHighWaterCS::FParameters* HighWaterParams = GraphBuilder.AllocParameters<FDynamicWindHighWaterCS::FParameters>();
		HighWaterParams->HighWaterAssetInfos = GraphBuilder.CreateSRV(AssetInfosRDG);
		HighWaterParams->HighWaterBitmap     = GraphBuilder.CreateSRV(SlotBitmapRDG);
		HighWaterParams->HighWaterOut        = PerAssetDemandUAV;
		HighWaterParams->HighWaterNumAssets  = NumHighWaterAssets;
		HighWaterParams->HighWaterTrackSlots = bDebugPipeline ? GraphBuilder.CreateSRV(TrackSlotsRDG) : nullptr;
		HighWaterParams->DebugCounters       = DebugCountersUAV;

		FDynamicWindHighWaterCS::FPermutationDomain HighWaterPermutation;
		HighWaterPermutation.Set<FDynamicWindDebugPipelineDim>(bDebugPipeline);
		TShaderMapRef<FDynamicWindHighWaterCS> HighWaterShader(GetGlobalShaderMap(GMaxRHIShaderPlatform), HighWaterPermutation);
		FComputeShaderUtils::AddPass(GraphBuilder,
			RDG_EVENT_NAME("DynamicWind.HighWater"),
			ComputePassFlags,
			HighWaterShader, HighWaterParams,
			FComputeShaderUtils::GetGroupCountWrapped(NumHighWaterAssets, FDynamicWindHighWaterCS::ThreadGroupSize));
	}

	FDynamicWindEmitTrackHeadersCS::FPermutationDomain EmitPermutation;
	EmitPermutation.Set<FDynamicWindEmitTrackHeadersCS::FCardinalCullDim>(bCardinalCull != 0u);
	TShaderMapRef<FDynamicWindEmitTrackHeadersCS> EmitShader(GetGlobalShaderMap(GMaxRHIShaderPlatform), EmitPermutation);

	if (bRunCardinalPipeline)
	{
		FDynamicWindEmitTrackHeadersCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindEmitTrackHeadersCS::FParameters>();
		PassParameters->TrackSlots          = GraphBuilder.CreateUAV(TrackSlotsRDG);
		PassParameters->AssetToGroupMap     = GraphBuilder.CreateSRV(AssetToGroupMapRDG);
		PassParameters->AssetInfos          = GraphBuilder.CreateSRV(AssetInfosRDG);
		PassParameters->HeaderEmitDescs     = GraphBuilder.CreateSRV(HeaderEmitDescsRDG);
		PassParameters->HeaderCount         = LiveSlotCountsUAV;
		PassParameters->OutLeafHeaders      = GraphBuilder.CreateUAV(LeafHeaderBufferRDG);
		PassParameters->OutIntegrateHeaders = GraphBuilder.CreateUAV(IntegrateHeaderBufferRDG);
		PassParameters->IndirectArgs        = GraphBuilder.CreateUAV(IndirectArgsRDG, PF_R32_UINT);
		PassParameters->NumTracks           = NumTracks;
		PassParameters->NumGroups           = NumGroups;
		PassParameters->GracePeriodSeconds  = GracePeriodSeconds;
		PassParameters->FadeDurationSeconds = FadeDurationSeconds;
		PassParameters->BatchAnimSlotUsage  = Context.BatchAnimSlotUsageSRV;
		PassParameters->CardinalDemandMask  = GraphBuilder.CreateSRV(CardinalDemandMaskRDG);
		PassParameters->DispatchCounters = bCardinalCull ? DispatchCountersUAV : nullptr;

		TShaderMapRef<FDynamicWindEmitTrackHeadersCS> Shader(EmitShader);
		FComputeShaderUtils::AddPass(GraphBuilder,
			RDG_EVENT_NAME("DynamicWind.EmitTrackHeaders"),
			ComputePassFlags,
			Shader, PassParameters,
			FComputeShaderUtils::GetGroupCountWrapped(NumGroups * DYNAMIC_WIND_DIRECTIONALITY_SLICES + NumTracks, FDynamicWindEmitTrackHeadersCS::ThreadGroupSize));
	}

	if (bRunCardinalPipeline)
	{
		FRDGBufferSRVRef SkeletonBufferSRV = GraphBuilder.CreateSRV(SkeletonBufferRDG);
		FRDGBufferSRVRef BoneDataBufferSRV = GraphBuilder.CreateSRV(BoneDataBufferRDG);
		FRDGBufferSRVRef DirectionalBoneDataBufferSRV = GraphBuilder.CreateSRV(DirectionalBoneDataBufferRDG);
		FRDGBufferSRVRef LeafPathBufferSRV = GraphBuilder.CreateSRV(LeafPathBufferRDG);
		FRDGTextureSRVRef WindTextureSRV   = GraphBuilder.CreateSRV(WindTextureRef);

		const float ShedBandFmin = FMath::Max(WindParameters.MinFlutterFrequency, 0.01f);
		const float ShedBandFmax = FMath::Max(WindParameters.MaxFlutterFrequency, ShedBandFmin * 1.0001f);
		{
			const float ShedBandLogRatio = FMath::Loge(ShedBandFmax / ShedBandFmin);
			for (int32 BandIdx = 0; BandIdx < DYNAMIC_WIND_NUM_SHED_BANDS; ++BandIdx)
			{
				const float BandT  = float(BandIdx) / float(DYNAMIC_WIND_NUM_SHED_BANDS - 1);
				const float BandHz = ShedBandFmin * FMath::Exp(ShedBandLogRatio * BandT);
				State.ShedBandPhase[BandIdx] = FMath::Frac(State.ShedBandPhase[BandIdx] + BandHz * DeltaSeconds);
			}
		}

		FRDGBufferRef ShedBandPhaseRDG = CreateStructuredBuffer(GraphBuilder, TEXT("DynamicWind.ShedBandPhase"),
			MakeConstArrayView(State.ShedBandPhase), ERDGInitialDataFlags::NoCopy);

		const FRDGBufferSRVRef ShedBandPhaseSRV = GraphBuilder.CreateSRV(ShedBandPhaseRDG);

		RDG_EVENT_SCOPE(GraphBuilder, "DynamicWind.Cardinal");

		{
			FDynamicWindIntegrateCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindIntegrateCS::FParameters>();
			PassParameters->SkeletonBuffer         = SkeletonBufferSRV;
			PassParameters->IntegrateHeaderBuffer  = GraphBuilder.CreateSRV(IntegrateHeaderBufferRDG);
			PassParameters->BoneDataBuffer         = BoneDataBufferSRV;
			PassParameters->DirectionalBoneDataBuffer = DirectionalBoneDataBufferSRV;
			PassParameters->ForceBuffer            = GraphBuilder.CreateSRV(PerSlotForcesRDG);
			PassParameters->ForceHistoryBuffer     = GraphBuilder.CreateSRV(ForceHistoryBufferRDG);
			PassParameters->TemporalEventBuffer    = GraphBuilder.CreateSRV(TemporalEventBufferRDG);
			PassParameters->PushCapsuleBuffer      = GraphBuilder.CreateSRV(PerSlotPushCapsulesRDG);
			PassParameters->BendStateBufferUAV     = GraphBuilder.CreateUAV(BendStateBufferRDG);
			PassParameters->WorldStateBufferSRV    = GraphBuilder.CreateSRV(WorldStateBufferRDG);
			PassParameters->LocalRotationBufferUAV = GraphBuilder.CreateUAV(LocalRotationBufferRDG);
			PassParameters->WindTexture            = WindTextureSRV;
			PassParameters->WindSampler            = WindSampler;

			PassParameters->ExternalVolumeSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();

			const uint32 ExternalVolumeCount = uint32(ExternalVolumeFrames.Num());
			for (int32 ExternalIndex = 0; ExternalIndex < ExternalVolumeFrames.Num(); ++ExternalIndex)
			{
				const FDynamicWindExternalVolume& ExternalVolume = *ExternalVolumeFrames[ExternalIndex].Volume;
				PassParameters->ExternalVolumeTextures[ExternalIndex]   = GraphBuilder.CreateSRV(ExternalVolumeFrames[ExternalIndex].Texture);
				PassParameters->ExternalWorldToVolumeUV[ExternalIndex]  = ExternalVolume.WorldToVolumeUV;
				GET_SCALAR_ARRAY_ELEMENT(PassParameters->ExternalVelocityToMeters, ExternalIndex) = ExternalVolume.VelocityToMeters;
			}

			// The volume permutation declares every texture slot, so the ones past the count need a binding.
			if (ExternalVolumeCount > 0)
			{
				FRDGTextureSRVRef DummyVolumeSRV = GraphBuilder.CreateSRV(GSystemTextures.GetVolumetricBlackDummy(GraphBuilder));
				for (int32 ExternalIndex = int32(ExternalVolumeCount); ExternalIndex < DynamicWindMaxExternalVolumes; ++ExternalIndex)
				{
					PassParameters->ExternalVolumeTextures[ExternalIndex] = DummyVolumeSRV;
				}
			}
			PassParameters->NumExternalVolumes = ExternalVolumeCount;

			PassParameters->Time                   = float(TimeSeconds);
			PassParameters->DeltaTime              = DeltaSeconds;
			PassParameters->WindSpeed              = WindSpeed;
			PassParameters->WindAmplitude          = WindAmplitude;
			SetDynamicWindSheddingFlutterParams(PassParameters, WindParameters, ShedBandPhaseSRV, ShedBandFmin, ShedBandFmax);
			PassParameters->FadeStagger            = FMath::Clamp(CVarDynamicWindDemoteFadeStagger.GetValueOnAnyThread(), 0.0f, 0.999f);
			PassParameters->WindDirection          = FVector3f(WindParameters.WindDirection);
			PassParameters->Debug                  = WindParameters.DebugModulation;
			PassParameters->IndirectArgsBuffer     = IndirectArgsRDG;

			FDynamicWindIntegrateCS::FPermutationDomain Permutation;
			Permutation.Set<FDynamicWindIntegrateCS::FForceModeDim>(bForceMode);
			Permutation.Set<FDynamicWindIntegrateCS::FExternalVolumesDim>(ExternalVolumeCount > 0);
			Permutation.Set<FDynamicWindIntegrateCS::FDirectionalTorsionDim>(CVarDynamicWindDirectionalTorsion.GetValueOnAnyThread() != 0);
			Permutation = FDynamicWindIntegrateCS::RemapPermutation(Permutation);

			TShaderMapRef<FDynamicWindIntegrateCS> IntegrateShader(GetGlobalShaderMap(GMaxRHIShaderPlatform), Permutation);
			ClearUnusedGraphResources(IntegrateShader, PassParameters);

			GraphBuilder.AddPass(
				RDG_EVENT_NAME("DynamicWind.Integrate [Groups: %d]", DispatchGroups.Num()),
				PassParameters,
				ComputePassFlags,
				[PassParameters, &DispatchGroups, IntegrateShader, IndirectArgsRDG](FRHIComputeCommandList& RHICmdList)
				{
					IndirectArgsRDG->MarkResourceAsUsed();
					for (int32 GroupIndex = 0; GroupIndex < DispatchGroups.Num(); ++GroupIndex)
					{
						const FDispatchGroup& Group = DispatchGroups[GroupIndex];
						PassParameters->NumBones                = Group.NumBones;
						PassParameters->TrackHeaderBaseIndex    = Group.TrackHeaderBaseIndex;
						PassParameters->bIsFirstFrameAfterClear = Group.bFirstFrameAfterClear ? 1u : 0u;

						FComputeShaderUtils::DispatchIndirect(RHICmdList, IntegrateShader, *PassParameters,
							IndirectArgsRDG->GetIndirectRHICallBuffer(),
							uint32(GroupIndex) * DYNAMIC_WIND_INDIRECT_ARGS_STRIDE_UINTS * sizeof(uint32));
					}
				});
		}

		{
			FDynamicWindConcatenateScatterCS::FParameters* PassParameters = GraphBuilder.AllocParameters<FDynamicWindConcatenateScatterCS::FParameters>();
			PassParameters->SkeletonBuffer         = SkeletonBufferSRV;
			PassParameters->LeafHeaderBuffer       = GraphBuilder.CreateSRV(LeafHeaderBufferRDG);
			PassParameters->BoneDataBuffer         = BoneDataBufferSRV;
			PassParameters->DirectionalBoneDataBuffer = DirectionalBoneDataBufferSRV;
			PassParameters->LeafBonePathBuffer     = LeafPathBufferSRV;
			PassParameters->LocalRotationBufferSRV = GraphBuilder.CreateSRV(LocalRotationBufferRDG);
			PassParameters->BendStateBufferSRV     = GraphBuilder.CreateSRV(BendStateBufferRDG);
			PassParameters->WorldStateBufferUAV    = GraphBuilder.CreateUAV(WorldStateBufferRDG);
			PassParameters->TransformBuffer        = GetCompressedBoneTransformUAV(GraphBuilder, Context.TransformBuffer);
			SetDynamicWindSheddingFlutterParams(PassParameters, WindParameters, ShedBandPhaseSRV, ShedBandFmin, ShedBandFmax);
			PassParameters->DeltaTime              = DeltaSeconds;
			PassParameters->IndirectArgsBuffer     = IndirectArgsRDG;

			FDynamicWindConcatenateScatterCS::FPermutationDomain EvalPermutation;
			EvalPermutation.Set<FDynamicWindConcatenateScatterCS::FForceModeDim>(bForceMode);
			TShaderMapRef<FDynamicWindConcatenateScatterCS> EvalShader(GetGlobalShaderMap(GMaxRHIShaderPlatform), EvalPermutation);
			ClearUnusedGraphResources(EvalShader, PassParameters);

			GraphBuilder.AddPass(
				RDG_EVENT_NAME("DynamicWind.ConcatenateScatter [Groups: %d]", DispatchGroups.Num()),
				PassParameters,
				ComputePassFlags,
				[PassParameters, &DispatchGroups, EvalShader, IndirectArgsRDG](FRHIComputeCommandList& RHICmdList)
				{
					IndirectArgsRDG->MarkResourceAsUsed();
					for (int32 GroupIndex = 0; GroupIndex < DispatchGroups.Num(); ++GroupIndex)
					{
						const FDispatchGroup& Group = DispatchGroups[GroupIndex];
						PassParameters->NumBones                = Group.NumBones;
						PassParameters->TrackHeaderBaseIndex    = Group.TrackHeaderBaseIndex;
						PassParameters->bIsFirstFrameAfterClear = Group.bFirstFrameAfterClear ? 1u : 0u;

						FComputeShaderUtils::DispatchIndirect(RHICmdList, EvalShader, *PassParameters,
							IndirectArgsRDG->GetIndirectRHICallBuffer(),
							(uint32(GroupIndex) * DYNAMIC_WIND_INDIRECT_ARGS_STRIDE_UINTS + DYNAMIC_WIND_INDIRECT_ARGS_SCATTER_OFFSET_UINTS) * sizeof(uint32));
					}
				});
		}
	}

	// ============================================================
	// STAGE 10 — Debug + Stats
	// ============================================================

	DYNAMICWIND_STATS_QUEUE(StatsState, GraphBuilder, DispatchCountersRDG);

	if (bDemandBufferValid)
	{
		EnqueueDemandReadback(GraphBuilder, PerAssetDemandRDG);
	}

#if UE_ENABLE_DEBUG_DRAWING
	if (DebugCountersRDG)
	{
		EnqueueDebugPipelineReadback(GraphBuilder, DebugCountersRDG, bDebugAssetAudit);
	}
#endif

#if STATS
	SET_DWORD_STAT(STAT_DynamicWind_ActiveForces,        uint32(Forces.Num()));
	SET_DWORD_STAT(STAT_DynamicWind_ActivePushCapsules,  uint32(PushCapsules.Num()));
	SET_DWORD_STAT(STAT_DynamicWind_RegisteredAssets,    uint32(State.AssetStateEntries.Num()));
	SET_DWORD_STAT(STAT_DynamicWind_ActiveBatches,       uint32(Context.Indirections.Num()));

	SET_MEMORY_STAT(STAT_DynamicWind_BoneStateBufferMem, uint64(BoneStateAllocator.GetMaxSize()) * (sizeof(UE::HLSL::FDynamicWindBendState) + sizeof(UE::HLSL::FDynamicWindWorldState)));
	SET_MEMORY_STAT(STAT_DynamicWind_BoneDataBufferMem,  uint64(BoneDataAllocator.GetMaxSize()) * sizeof(UE::HLSL::FDynamicWindBoneData));
	SET_MEMORY_STAT(STAT_DynamicWind_LeafPathBufferMem,  uint64(LeafPathAllocator.GetMaxSize()) * sizeof(uint32));
#endif
}
