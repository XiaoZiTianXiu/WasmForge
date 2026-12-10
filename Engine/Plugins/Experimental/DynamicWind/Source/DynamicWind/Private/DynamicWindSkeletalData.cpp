// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DynamicWindSkeletalData.h"
#include "Serialization/MemoryHasher.h"
#include "Hash/xxhash.h"
#include "ComponentRecreateRenderStateContext.h"
#include "HAL/IConsoleManager.h"

#if WITH_EDITOR
#include "DynamicWindMeshBoneDataCompiler.h"
#include "DynamicWindMeshAnalyzer.h"
#include "Engine/SkeletalMesh.h"
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "Misc/App.h"

DEFINE_LOG_CATEGORY_STATIC(LogDynamicWindSkeletalData, Log, All);
#endif

// === Default authoring CVars ===
// These are global fallbacks for assets that do not override at the simulation-group level, and
// supersede those overrides when DynamicWind.UseGlobalDefaults is set.
//
// Each registers a recreate-render-state callback so editing the CVar at runtime invalidates
// every primitive's render state, forcing a re-registration that picks up the new defaults
// via WriteBoneDataForSkeleton.

static const FConsoleVariableDelegate GDefaultPhysicsCVarChanged =
	FConsoleVariableDelegate::CreateLambda([](IConsoleVariable*)
	{
		FGlobalComponentRecreateRenderStateContext Context;
	});

static TAutoConsoleVariable<int32> CVarUseGlobalDefaults(
	TEXT("DynamicWind.UseGlobalDefaults"), 0,
	TEXT("When 1, the per-group physics overrides resolved here are ignored and the DynamicWind.Default.* ")
	TEXT("CVars are used instead, so a whole library can be tuned from the console without editing assets. ")
	TEXT("Group data read elsewhere is unaffected -- trunk vs branch classification, WindResponseScale and ")
	TEXT("per-bone influence still come from the asset."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultBranchBaseFrequency(
	TEXT("DynamicWind.Default.Branch.BaseFrequency"), 3.0f,
	TEXT("Default branch sway frequency at the chain anchor (Hz). Tapered to TipFrequency along the ")
	TEXT("chain. Flutter is separate -- see Default.FlutterFrequency."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultBranchTipFrequency(
	TEXT("DynamicWind.Default.Branch.TipFrequency"), 4.0f,
	TEXT("Default branch sway frequency at the chain tip (Hz). Set higher than BaseFrequency for ")
	TEXT("whippier tips. Flutter is separate -- see Default.FlutterFrequency."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultBranchTipFalloffPower(
	TEXT("DynamicWind.Default.Branch.TipFalloffPower"), 1.0f,
	TEXT("Default power curve on every Base to Tip lerp (Frequency, SettlingTime, MaxBend) for branch groups. ")
	TEXT("1 = linear base->tip. >1 reaches tip values earlier along the chain; <1 holds base values longer."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultBranchBaseSettlingTime(
	TEXT("DynamicWind.Default.Branch.BaseSettlingTime"), 1.2f,
	TEXT("Default seconds for branch chain anchor motion to decay to ~5% after impulse."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultBranchTipSettlingTime(
	TEXT("DynamicWind.Default.Branch.TipSettlingTime"), 0.8f,
	TEXT("Default seconds for branch chain tip motion to decay to ~5% after impulse."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultBranchBaseMaxBend(
	TEXT("DynamicWind.Default.Branch.BaseMaxBend"), 60.0f,
	TEXT("Total bend budget for a whole branch at the chain base, in degrees end to end (90 = 90 deg). ")
	TEXT("Divided per bone by the chain's arc length when runtime bone data is written, producing the ")
	TEXT("curvature the solver clamps, so it is independent of chain length and bone count. 0 = rigid."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultBranchTipMaxBend(
	TEXT("DynamicWind.Default.Branch.TipMaxBend"), 115.0f,
	TEXT("Same budget at the chain tip, in degrees end to end."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultBranchLengthFrequencyVariation(
	TEXT("DynamicWind.Default.Branch.LengthFrequencyVariation"), 0.3f,
	TEXT("Exponent on f = default * (Branch.LengthReference / branch path length) ^ this, so shorter ")
	TEXT("branches sway faster. 0 disables ")
	TEXT("it, which leaves the un-divided defaults in force and reads far too fast -- lower them to ")
	TEXT("match. 1.0 is near-physical but drives the shortest branches into the frequency clamp. ")
	TEXT("Path length is group-scoped, so it is independent of boning density."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultTrunkLengthFrequencyVariation(
	TEXT("DynamicWind.Default.Trunk.LengthFrequencyVariation"), 1.0f,
	TEXT("Exponent on f = default * (Trunk.LengthReference / tree height) ^ this, so taller trees sway ")
	TEXT("slower. 0 disables it. Unlike the ")
	TEXT("branch case, an unforked trunk's path length is near-constant along it, so this grades ")
	TEXT("mostly ACROSS assets rather than along a chain."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultBranchWindResponseScale(
	TEXT("DynamicWind.Default.Branch.WindResponseScale"), 1.0f,
	TEXT("Project-wide wind force multiplier for branch groups. Multiplies each group's WindResponseScale, ")
	TEXT("so it scales wind drag only; frequency, damping and interaction response are unchanged."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultTrunkBaseFrequency(
	TEXT("DynamicWind.Default.Trunk.BaseFrequency"), 4.5f,
	TEXT("Default sway frequency at trunk base in Hz."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultTrunkTipFrequency(
	TEXT("DynamicWind.Default.Trunk.TipFrequency"), 6.0f,
	TEXT("Default sway frequency at trunk tip in Hz."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultTrunkTipFalloffPower(
	TEXT("DynamicWind.Default.Trunk.TipFalloffPower"), 1.0f,
	TEXT("Default power curve on trunk taper from base to tip. 1 = linear. ")
	TEXT(">1 reaches tip values earlier along the chain; <1 holds base values longer."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultTrunkBaseSettlingTime(
	TEXT("DynamicWind.Default.Trunk.BaseSettlingTime"), 1.2f,
	TEXT("Default seconds for trunk base to decay to ~5% after impulse."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultTrunkTipSettlingTime(
	TEXT("DynamicWind.Default.Trunk.TipSettlingTime"), 0.6f,
	TEXT("Default seconds for trunk tip to decay to ~5% after impulse."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultTrunkBaseMaxBend(
	TEXT("DynamicWind.Default.Trunk.BaseMaxBend"), 0.0f,
	TEXT("Total bend budget for the trunk at its base, in degrees end to end. 0 = rigid root (base cannot bend)."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultTrunkTipMaxBend(
	TEXT("DynamicWind.Default.Trunk.TipMaxBend"), 90.0f,
	TEXT("Same budget at the trunk top, in degrees end to end."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultTrunkWindResponseScale(
	TEXT("DynamicWind.Default.Trunk.WindResponseScale"), 1.0f,
	TEXT("Project-wide wind force multiplier for trunk groups. Multiplies each group's WindResponseScale, ")
	TEXT("so it scales wind drag only; frequency, damping and interaction response are unchanged."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

static TAutoConsoleVariable<float> CVarDefaultFlutterFrequency(
	TEXT("DynamicWind.Default.Flutter.Frequency"), 1.0f,
	TEXT("Default flutter frequency as a MULTIPLE of each bone's natural frequency. A group's ")
	TEXT("FlutterFrequencyScale multiplies this, so it applies whether or not a group overrides. ")
	TEXT("The always-on flutter oscillator resonates ")
	TEXT("at natural × this (climbing further with the wind-frequency ramp); shedding drives it there. ")
	TEXT(">1 = fast shimmer above sway, <1 = slower, =1 = sway rate."),
	GDefaultPhysicsCVarChanged, ECVF_Default);

int32 UDynamicWindSkeletalData::GetBoneSimulationGroupIndex(const int32 BoneIndex) const
{
	for (const auto& [SimulationGroupIndex, BoneIndices] : SimulationGroupBones)
	{
		if (BoneIndices.Contains(BoneIndex))
		{
			return SimulationGroupIndex;
		}
	}

	// The skeleton root is rarely authored into a group, yet the trunk-base geometry usually skins to it, so
	// leaving it ungrouped discards the thickest section in the asset and drops it from group reporting. Adopt
	// it into the first group instead. This grants it that group's parameters only; with no parent it owns no
	// joint, so it still cannot be actuated -- the effect is that its geometry and reporting stop being lost.
	if (BoneIndex == 0 && SimulationGroups.Num() > 0)
	{
		return 0;
	}

	return INDEX_NONE;
}

float UDynamicWindSkeletalData::GetBoneInfluence(const int32 BoneIndex) const
{
	const FDynamicWindExtraBoneData* ExtraBoneData = ExtraBonesData.Find(BoneIndex);
	if (ExtraBoneData == nullptr)
	{
		return 0.0f;
	}
	
	const int32 SimulationGroupIndex = GetBoneSimulationGroupIndex(BoneIndex);
	if (!SimulationGroups.IsValidIndex(SimulationGroupIndex))
	{
		return 1.0f; // The user may have deleted this SimulationGroup
	}

	const FDynamicWindSimulationGroupData& SimulationGroup = SimulationGroups[SimulationGroupIndex];
	if (!SimulationGroup.bUseDualInfluence)
	{
		return SimulationGroup.Influence;
	}
	
	float InfluenceBlend = 0.0f;
	if (const FDynamicWindBoneChainData* BoneChain = BoneChains.Find(ExtraBoneData->BoneChainOriginBoneIndex))
	{		
		InfluenceBlend = BoneChain->NumBones > 1 ? ExtraBoneData->IndexInBoneChain / (BoneChain->NumBones - 1.0f) : 0.0f;

		// Formula for a bend toward zero: y = x ^ (1 / (1 - shift))
		// Shift is biased to prevent division by zero
		InfluenceBlend = FMath::Pow(InfluenceBlend, 1.0f / (1.0f - FMath::Min(SimulationGroup.ShiftTop, 0.99f)));
	}
	
	return FMath::Lerp(SimulationGroup.MinInfluence, SimulationGroup.MaxInfluence, InfluenceBlend);
}

bool UDynamicWindSkeletalData::IsTrunkBone(const int32 BoneIndex) const
{
	// The skeleton root can be adopted into group 0 even when it has no per-bone authoring record.
	// Group membership, not presence in ExtraBonesData, is the authoritative trunk classification.
	const int32 SimulationGroupIndex = GetBoneSimulationGroupIndex(BoneIndex);
	return SimulationGroups.IsValidIndex(SimulationGroupIndex) ? SimulationGroups[SimulationGroupIndex].bIsTrunkGroup : false;
}

int32 UDynamicWindSkeletalData::GetBoneChainOriginBoneIndex(const int32 BoneIndex) const
{
	const FDynamicWindExtraBoneData* ExtraBoneData = ExtraBonesData.Find(BoneIndex);
	return ExtraBoneData != nullptr ? ExtraBoneData->BoneChainOriginBoneIndex : INDEX_NONE;
}

float UDynamicWindSkeletalData::GetBoneChainLength(const int32 BoneIndex) const
{
	const FDynamicWindExtraBoneData* ExtraBoneData = ExtraBonesData.Find(BoneIndex);
	if (ExtraBoneData == nullptr)
	{
		return 0.0f;
	}

	if (const FDynamicWindBoneChainData* BoneChain = BoneChains.Find(ExtraBoneData->BoneChainOriginBoneIndex))
	{
		return BoneChain->ChainLength;
	}
	
	return 0.0f;
}

float UDynamicWindSkeletalData::GetBoneChainRatio(const int32 BoneIndex) const
{
	// Group-adopted root bones have no authored chain record; treat the root as the chain base.
	if (BoneIndex == 0 && GetBoneSimulationGroupIndex(BoneIndex) == 0)
	{
		return 0.0f;
	}

	const FDynamicWindExtraBoneData* ExtraBoneData = ExtraBonesData.Find(BoneIndex);
	if (ExtraBoneData == nullptr)
	{
		return 0.0f;
	}

	if (const FDynamicWindBoneChainData* BoneChain = BoneChains.Find(ExtraBoneData->BoneChainOriginBoneIndex))
	{
		if (BoneChain->NumBones > 1)
		{
			return FMath::Clamp(ExtraBoneData->IndexInBoneChain / (BoneChain->NumBones - 1.0f), 0.0f, 1.0f);
		}
	}
	return 0.0f;
}

FDynamicWindBonePhysicsParameters UDynamicWindSkeletalData::ResolveBonePhysicsParameters(const int32 BoneIndex, const float TaperRatio) const
{
	FDynamicWindBonePhysicsParameters Out;

	const int32 GroupIndex = GetBoneSimulationGroupIndex(BoneIndex);
	const FDynamicWindSimulationGroupData* Group =
		SimulationGroups.IsValidIndex(GroupIndex) ? &SimulationGroups[GroupIndex] : nullptr;
	const bool bIsTrunk = Group && Group->bIsTrunkGroup;

	// Null here reads as no override ticked anywhere. Group stays live for what are not overrides.
	const FDynamicWindSimulationGroupData* Overrides =
		(CVarUseGlobalDefaults.GetValueOnAnyThread() != 0) ? nullptr : Group;

	const float DefaultBaseFrequency        = bIsTrunk ? CVarDefaultTrunkBaseFrequency.GetValueOnAnyThread()        : CVarDefaultBranchBaseFrequency.GetValueOnAnyThread();
	const float DefaultTipFrequency         = bIsTrunk ? CVarDefaultTrunkTipFrequency.GetValueOnAnyThread()         : CVarDefaultBranchTipFrequency.GetValueOnAnyThread();
	const float DefaultTipFalloffPower      = bIsTrunk ? CVarDefaultTrunkTipFalloffPower.GetValueOnAnyThread()      : CVarDefaultBranchTipFalloffPower.GetValueOnAnyThread();
	const float DefaultBaseSettlingTime     = bIsTrunk ? CVarDefaultTrunkBaseSettlingTime.GetValueOnAnyThread()     : CVarDefaultBranchBaseSettlingTime.GetValueOnAnyThread();
	const float DefaultTipSettlingTime      = bIsTrunk ? CVarDefaultTrunkTipSettlingTime.GetValueOnAnyThread()      : CVarDefaultBranchTipSettlingTime.GetValueOnAnyThread();
	const float DefaultBaseMaxBendDegrees   = bIsTrunk ? CVarDefaultTrunkBaseMaxBend.GetValueOnAnyThread() : CVarDefaultBranchBaseMaxBend.GetValueOnAnyThread();
	const float DefaultTipMaxBendDegrees    = bIsTrunk ? CVarDefaultTrunkTipMaxBend.GetValueOnAnyThread()  : CVarDefaultBranchTipMaxBend.GetValueOnAnyThread();
	const float DefaultBaseMaxBend          = FMath::DegreesToRadians(DefaultBaseMaxBendDegrees);
	const float DefaultTipMaxBend           = FMath::DegreesToRadians(DefaultTipMaxBendDegrees);

	const float TipFalloffPower  = (Overrides && Overrides->bOverrideTipFalloffPower)  ? Overrides->TipFalloffPower  : DefaultTipFalloffPower;

	// Scales taper on the same curve as the values they scale, so a group can bias one end of the chain.
	const float BaseFrequencyScale = (Overrides && Overrides->bOverrideBaseFrequencyScale) ? Overrides->BaseFrequencyScale : 1.0f;
	const float TipFrequencyScale = (Overrides && Overrides->bOverrideTipFrequencyScale) ? Overrides->TipFrequencyScale : 1.0f;
	const float ModalFrequencyScale = (Overrides && Overrides->bOverrideModalFrequencyScale) ? Overrides->ModalFrequencyScale : 1.0f;
	const float BaseSettlingTimeScale = (Overrides && Overrides->bOverrideBaseSettlingTimeScale) ? Overrides->BaseSettlingTimeScale : 1.0f;
	const float TipSettlingTimeScale  = (Overrides && Overrides->bOverrideTipSettlingTimeScale)  ? Overrides->TipSettlingTimeScale  : 1.0f;
	const float BaseMaxBend      = (Overrides && Overrides->bOverrideBaseMaxBendAngle) ? FMath::DegreesToRadians(Overrides->BaseMaxBendAngle) : DefaultBaseMaxBend;
	const float TipMaxBend       = (Overrides && Overrides->bOverrideTipMaxBendAngle)  ? FMath::DegreesToRadians(Overrides->TipMaxBendAngle)  : DefaultTipMaxBend;

	const float ClampedRatio = FMath::Clamp(TaperRatio, 0.0f, 1.0f);
	const float CurveT = FMath::Pow(ClampedRatio, 1.0f / FMath::Max(TipFalloffPower, 0.0001f));

	Out.Frequency = FMath::Lerp(DefaultBaseFrequency, DefaultTipFrequency, CurveT)
		* FMath::Lerp(BaseFrequencyScale, TipFrequencyScale, CurveT);
	Out.ModalFrequencyScale = ModalFrequencyScale;
	Out.SettlingTime = FMath::Lerp(DefaultBaseSettlingTime, DefaultTipSettlingTime, CurveT)
					 * FMath::Lerp(BaseSettlingTimeScale,  TipSettlingTimeScale,  CurveT);
	Out.MaxBend      = FMath::Lerp(BaseMaxBend,             TipMaxBend,             CurveT);
	Out.LengthFrequencyVariation = (Overrides && Overrides->bOverrideLengthFrequencyVariation)
		? Overrides->LengthFrequencyVariation
		: (bIsTrunk ? CVarDefaultTrunkLengthFrequencyVariation.GetValueOnAnyThread()
					: CVarDefaultBranchLengthFrequencyVariation.GetValueOnAnyThread());

	const float DefaultFlutterFrequency = CVarDefaultFlutterFrequency.GetValueOnAnyThread();
	Out.FlutterFrequency = DefaultFlutterFrequency * ((Overrides && Overrides->bOverrideFlutterFrequencyScale)
		? Overrides->FlutterFrequencyScale
		: 1.0f);

	// Trunks use the soft clamp because it looks more natural. Branches use the hard clamp because the soft clamp bleeds energy.
	Out.bUseHardBendClamp = !bIsTrunk;

	const float DefaultWindResponseScale = bIsTrunk
		? CVarDefaultTrunkWindResponseScale.GetValueOnAnyThread()
		: CVarDefaultBranchWindResponseScale.GetValueOnAnyThread();
	Out.WindResponseScale = DefaultWindResponseScale * (Group ? Group->WindResponseScale : 1.0f);
	Out.StiffnessCompensationScale = (Overrides && Overrides->bOverrideStiffnessCompensationScale)
		? Overrides->StiffnessCompensationScale
		: 1.0f;

	return Out;
}

void UDynamicWindSkeletalData::Serialize(FArchive& Ar)
{
#if WITH_EDITOR
	if (const ITargetPlatform* CookTarget = (Ar.IsCooking() && Ar.IsSaving()) ? Ar.CookingTarget() : nullptr)
	{
		// MeshBoneData is the runtime-facing field, but during cook the authoritative per-platform baked
		// array lives in MeshBoneDataByPlatformKeyHash (cook bakes never alias the live field -- see the
		// bForCook path in BeginCacheDerivedData). Stage the target platform's array into the field so that
		// BOTH the reference-harvesting pass and the save pass serialize the identical, finalized data.
		const FIoHash KeyHash = CreateDerivedDataKeyHash(CookTarget);

		TArray<FDynamicWindMeshBoneData> PreviewMeshBoneData = MoveTemp(MeshBoneData);
		if (const TUniquePtr<TArray<FDynamicWindMeshBoneData>>* Found = MeshBoneDataByPlatformKeyHash.Find(KeyHash))
		{
			MeshBoneData = **Found;
		}
		else
		{
			ensureMsgf(KeyHash.IsZero(),
				TEXT("DynamicWind: no baked MeshBoneData cached for '%s' when cooking '%s'; cooking empty bone data."),
				*GetPathName(), *CookTarget->PlatformName());
			MeshBoneData.Reset();
		}

		Super::Serialize(Ar);

		MeshBoneData = MoveTemp(PreviewMeshBoneData);
		return;
	}
#endif

	Super::Serialize(Ar);
}

uint64 UDynamicWindSkeletalData::ComputeStateHash(const bool bIncludeBakedData)
{
	// Excluding the baked array by moving it aside -- rather than enumerating the authoring fields --
	// keeps authoring properties added later covered automatically. A field omitted from a hand-written
	// list would silently produce stale bakes, which is the worst failure mode for a DDC key.
	TArray<FDynamicWindMeshBoneData> BakedData;
	if (!bIncludeBakedData)
	{
		BakedData = MoveTemp(MeshBoneData);
	}

	TMemoryHasher<FXxHash64Builder, FXxHash64> Ar;
	Ar.SetIsPersistent(true);

	Serialize(Ar);

	const uint64 Hash = Ar.Finalize().Hash;

	if (!bIncludeBakedData)
	{
		MeshBoneData = MoveTemp(BakedData);
	}

	return Hash;
}

void UDynamicWindSkeletalData::RecalculateSkeletalDataHash()
{
#if WITH_EDITOR
	// ComputeStateHash(false) temporarily moves MeshBoneData aside. Do not perform that swap while a
	// preview worker may still be serializing into the same array. Cook tasks write their own
	// per-platform arrays and must not be canceled by an editor-property hash refresh.
	for (auto It = CacheTasksByKeyHash.CreateIterator(); It; ++It)
	{
		if (!It->Value->IsForCook())
		{
			It->Value->Cancel();
			It->Value->Wait();
			It.RemoveCurrent();
		}
	}
#endif

	SkeletalDataHash  = ComputeStateHash(/*bIncludeBakedData*/ true);
	AuthoringDataHash = ComputeStateHash(/*bIncludeBakedData*/ false);
}

void UDynamicWindSkeletalData::PostLoad()
{
	Super::PostLoad();
	RecalculateSkeletalDataHash();

#if WITH_EDITOR
	if (FApp::CanEverRender() && bIsEnabled)
	{
		RegenerateMeshBoneDataIfNeeded();
	}
#endif
}

float UDynamicWindSkeletalData::ResolveLeafOpticalDepth() const
{
	return FMath::IsFinite(LeafOpticalDepth)
		? FMath::Max(LeafOpticalDepth, 0.0f)
		: UE::DynamicWind::DefaultLeafOpticalDepth;
}

void UDynamicWindSkeletalData::BeginDestroy()
{
	Super::BeginDestroy();
}

#if WITH_EDITOR

void UDynamicWindSkeletalData::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	Super::PostEditChangeProperty(Event);

	// Interactive changes fire continuously -- one per mouse move while a slider is dragged. Baking on
	// each would queue a full AnalyzeSkeletalMesh per event, and every one of those re-enters
	// BeginCacheDerivedData while the previous bake is still in flight. Wait for the committing
	// ValueSet so a drag costs exactly one bake.
	if ((Event.ChangeType & EPropertyChangeType::Interactive) != 0)
	{
		return;
	}

	RecalculateSkeletalDataHash();
	RegenerateMeshBoneDataIfNeeded();
}

void UDynamicWindSkeletalData::RegenerateMeshBoneDataIfNeeded()
{
	if (!bIsEnabled)
	{
		// Drop any in-flight cache tasks; they were keyed against the previous-enabled state.
		TryCancelAsyncTasks();
		FinishCacheDerivedData();

		// Clear the deferred-preview flag too, otherwise a later TryFinishOrRetry tick
		// (the asset stays registered with the compiling manager) would see it still set
		// and re-bake data for an asset the user just disabled.
		bPreviewBakePending = false;

		MeshBoneData.Reset();
		MeshBoneDataKeyHash = FIoHash();
		MeshBoneDataByPlatformKeyHash.Empty();
		AssemblyGatherAttemptsByKey.Empty();
		bMeshBoneDataAssemblyIncomplete = false;
		return;
	}

	ITargetPlatformManagerModule* TPMModule = GetTargetPlatformManager();
	const ITargetPlatform* RunningPlatform = TPMModule ? TPMModule->GetRunningTargetPlatform() : nullptr;
	if (!RunningPlatform)
	{
		return;
	}

	BeginCacheDerivedData(RunningPlatform, /*bForCook*/ false);
}

void UDynamicWindSkeletalData::BeginCacheForCookedPlatformData(const ITargetPlatform* TargetPlatform)
{
	Super::BeginCacheForCookedPlatformData(TargetPlatform);

	// Drain any in-flight running-platform preview bake (the only writer of the live MeshBoneData field)
	// on the game thread, where the compiling manager also touches the task maps. This guarantees that by
	// the time the cook save's Serialize() swaps MeshBoneData, no worker thread is writing it -- and keeps
	// task-map mutation off the (potentially worker-thread) save path.
	EndCacheDerivedData(MeshBoneDataKeyHash);

	BeginCacheDerivedData(TargetPlatform, /*bForCook*/ true);
}

bool UDynamicWindSkeletalData::IsCachedCookedPlatformDataLoaded(const ITargetPlatform* TargetPlatform)
{
	const FIoHash KeyHash = CreateDerivedDataKeyHash(TargetPlatform);
	if (KeyHash.IsZero())
	{
		return true;
	}

	// If neither a finished bake nor an in-flight task exists for this platform, (re)start it. The initial
	// BeginCacheForCookedPlatformData may have bailed because the outer mesh's build wasn't ready yet (cook
	// requests get no compiling-manager deferral). The cooker polls this function until it returns true, so
	// we re-attempt the bake here. Reporting false until the bake actually lands also closes the previous premature-"loaded"
	// hole (no task => PollCacheDerivedData returns true) that let the save serialize empty MeshBoneData.
	if (!MeshBoneDataByPlatformKeyHash.Contains(KeyHash) && !CacheTasksByKeyHash.Contains(KeyHash))
	{
		BeginCacheDerivedData(TargetPlatform, /*bForCook*/ true);
		return false;
	}

	// If an in-flight task completed but was aborted because the outer mesh was
	// compiling when the worker ran, drop its empty entry and signal "not loaded"
	// so the cooker re-drives the bake on the next poll.
	if (const TPimplPtr<FDynamicWindMeshBoneDataAsyncCacheTask>* Task = CacheTasksByKeyHash.Find(KeyHash))
	{
		if ((*Task)->Poll() && (*Task)->WasAbortedWhileCompiling())
		{
			MeshBoneDataByPlatformKeyHash.Remove(KeyHash);
			EndCacheDerivedData(KeyHash);
			return false;
		}

		// Same treatment for a base-mesh-only result: the platform entry was created before gathering, so
		// leaving it would let the cook serialize incomplete data -- suppressing the DDC store alone does
		// not prevent that. Drop it and report not-loaded so the cooker re-drives the bake. Bounded, because
		// a deterministically bad assembly would otherwise never converge and would hang the cook; on
		// exhaustion fall through and accept the degraded bake, but say so at Error.
		if ((*Task)->Poll() && (*Task)->HasBaseMeshOnlyResult())
		{
			if (AssemblyGatherAttemptsByKey.FindRef(KeyHash).For(/*bForCook*/ true) < MaxAssemblyGatherAttempts)
			{
				MeshBoneDataByPlatformKeyHash.Remove(KeyHash);
				EndCacheDerivedData(KeyHash);
				return false;
			}

			UE_LOG(LogDynamicWindSkeletalData, Error,
				TEXT("Cooking %s with base-mesh-only wind data: Nanite assembly geometry could not be gathered ")
				TEXT("after %d attempts. Foliage driven by assembly geometry will under-respond to wind."),
				*GetName(), MaxAssemblyGatherAttempts);
		}
	}

	if (PollCacheDerivedData(KeyHash))
	{
		EndCacheDerivedData(KeyHash);
		return true;
	}

	return false;
}

void UDynamicWindSkeletalData::ClearAllCachedCookedPlatformData()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UDynamicWindSkeletalData::ClearAllCachedCookedPlatformData);

	if (!TryCancelAsyncTasks())
	{
		FinishCacheDerivedData();
	}

	// All tasks should be drained by this point. If any are still running, deleting them would crash.
	check(CacheTasksByKeyHash.IsEmpty());

	MeshBoneDataByPlatformKeyHash.Empty();
	AssemblyGatherAttemptsByKey.Empty();
	Super::ClearAllCachedCookedPlatformData();
}

static TAutoConsoleVariable<int32> CVarBakeIncludeAssemblyGeometry(
	TEXT("DynamicWind.Bake.IncludeAssemblyGeometry"), -1,
	TEXT("Global bake override for assembly-geometry inclusion: -1 = use each asset's ")
	TEXT("bIncludeAssemblyGeometry property; 0 = force exclude; 1 = force include. Mixed into the DDC key."),
	ECVF_Default);

bool UDynamicWindSkeletalData::ResolveIncludeAssemblyGeometry() const
{
	const int32 Override = CVarBakeIncludeAssemblyGeometry.GetValueOnAnyThread();
	return (Override < 0) ? bIncludeAssemblyGeometry : (Override != 0);
}

FIoHash UDynamicWindSkeletalData::CreateDerivedDataKeyHash(const ITargetPlatform* TargetPlatform) const
{
	const USkeletalMesh* OuterMesh = Cast<USkeletalMesh>(GetOuter());
	if (!OuterMesh)
	{
		return FIoHash();
	}

	FMemoryHasherBlake3 Writer;

	// Bump this GUID whenever the analyzer's logic or the FDynamicWindMeshBoneData layout changes.
	FGuid AnalyzerVersion(0x4E5B748C, 0x3D174266, 0xA95F03D1, 0xC82BA123);
	Writer << AnalyzerVersion;

	FString AssetHash = const_cast<USkeletalMesh*>(OuterMesh)->BuildDerivedDataKey(TargetPlatform);
	Writer << AssetHash;

	UE::DynamicWind::FMeshAnalyzerSettings DefaultSettings;
	float DensityCopy = Density;
	float MinDominantWeight = DefaultSettings.MinDominantWeight;
	float LeafDoubleSidedFactor = DefaultSettings.LeafDoubleSidedFactor;
	float SelfOcclusionScale = DefaultSettings.SelfOcclusionScale;
	bool  bResolvedIncludeAssembly = ResolveIncludeAssemblyGeometry();
	float LeafArealDensityCopy = LeafArealDensity;
	float MinBoneCrossSectionRadius = DefaultSettings.MinBoneCrossSectionRadius;
	float LeafOpticalDepthCopy = ResolveLeafOpticalDepth();
	float WoodOpticalDepth = DefaultSettings.WoodOpticalDepth;
	float MaxOpticalDepth = DefaultSettings.MaxOpticalDepth;
	int32 OcclusionDirectionCount = DefaultSettings.OcclusionDirectionCount;
	int32 OcclusionRaysPerAxis = DefaultSettings.OcclusionRaysPerAxis;
	IConsoleVariable* OcclusionEnableVariable = IConsoleManager::Get().FindConsoleVariable(TEXT("DynamicWind.Bake.OcclusionEnable"));
	bool bOcclusionEnabled = !OcclusionEnableVariable || OcclusionEnableVariable->GetInt() != 0;
	Writer << DensityCopy;
	Writer << MinDominantWeight;
	Writer << LeafDoubleSidedFactor;
	Writer << SelfOcclusionScale;
	Writer << bResolvedIncludeAssembly;
	Writer << LeafArealDensityCopy;
	Writer << MinBoneCrossSectionRadius;
	Writer << LeafOpticalDepthCopy;
	Writer << WoodOpticalDepth;
	Writer << MaxOpticalDepth;
	Writer << OcclusionDirectionCount;
	Writer << OcclusionRaysPerAxis;
	Writer << bOcclusionEnabled;
	bool   GroundCover     = bIsGroundCover;
	float  GustAttenCopy   = GustAttenuation;
	uint64 AuthoringHashCopy = AuthoringDataHash;
	Writer << GroundCover;
	Writer << GustAttenCopy;
	Writer << AuthoringHashCopy;

	return Writer.Finalize();
}

FIoHash UDynamicWindSkeletalData::BeginCacheDerivedData(const ITargetPlatform* TargetPlatform, bool bForCook)
{
	USkeletalMesh* OuterMesh = Cast<USkeletalMesh>(GetOuter());
	if (!OuterMesh)
	{
		return FIoHash();
	}

	// BuildDerivedDataKey requires the mesh's build to be complete (Nanite refs cached).
	// If not ready, bail with a zero hash; retry is driven by polling, not by any callback.
	if (!OuterMesh->HasCachedNaniteAssemblyReferences() || OuterMesh->IsCompiling() || OuterMesh->HasAnyDependenciesCompiling())
	{
		// Preview requests register with the compiling manager, which retries the
		// bake on every tick via TryFinishOrRetry until the mesh is done building.
		// Cook requests re-drive through IsCachedCookedPlatformDataLoaded polling.
		if (!bForCook && !bPreviewBakePending)
		{
			bPreviewBakePending = true;
			FDynamicWindMeshBoneDataCompilingManager::Get().AddSkeletalData(this);
		}
		return FIoHash();
	}

	if (!bForCook)
	{
		bPreviewBakePending = false;
	}

	const FIoHash KeyHash = CreateDerivedDataKeyHash(TargetPlatform);
	if (KeyHash.IsZero())
	{
		return KeyHash;
	}

	// Cook bakes always go into the per-platform map, even when cooking the running platform: the
	// MeshBoneData UPROPERTY is the editor/PIE preview field and must never be the async write target
	// during a cook save (that aliasing is what let reference-harvesting and save observe different data).
	// Serialize() installs the correct per-platform array from the map at cook time.
	const bool bUsePreviewField = TargetPlatform->IsRunningPlatform() && !bForCook;

	// Exactly one task may ever target the live MeshBoneData field. Any earlier preview task was keyed
	// against a now-stale hash yet still holds &MeshBoneData as its write target, so leaving it running
	// would race this bake for the same TArray -- and if it finished last it would repopulate the field
	// with data that no longer matches MeshBoneDataKeyHash. Cook tasks own their own per-platform
	// arrays and are left alone.
	if (bUsePreviewField)
	{
		for (auto It = CacheTasksByKeyHash.CreateIterator(); It; ++It)
		{
			if (It->Key != KeyHash && !It->Value->IsForCook())
			{
				It->Value->Cancel();
				It->Value->Wait();
				It.RemoveCurrent();
			}
		}
	}

	// bMeshBoneDataAssemblyIncomplete blocks the early-out for a base-mesh-only result, so the next request
	// re-gathers instead of latching it for the session. Bounded by MaxAssemblyGatherAttempts.
	if (bUsePreviewField && MeshBoneDataKeyHash == KeyHash && MeshBoneData.Num() > 0
		&& !(bMeshBoneDataAssemblyIncomplete && AssemblyGatherAttemptsByKey.FindRef(KeyHash).For(/*bForCook*/ false) < MaxAssemblyGatherAttempts))
	{
		return KeyHash;
	}

	if (!bUsePreviewField && MeshBoneDataByPlatformKeyHash.Contains(KeyHash))
	{
		return KeyHash;
	}

	// Preview and cook share a key on the running platform, but write DIFFERENT targets and the map holds
	// one task per key -- so a task from the other pipeline can neither satisfy this request nor coexist
	// with it. Handle the mismatch instead of early-outing, which previously skipped the bake silently.
	if (const TPimplPtr<FDynamicWindMeshBoneDataAsyncCacheTask>* Existing = CacheTasksByKeyHash.Find(KeyHash))
	{
		const bool bExistingIsForCook = (*Existing)->IsForCook();
		if (bExistingIsForCook == bForCook)
		{
			// Same pipeline already in flight -- nothing to do.
			return KeyHash;
		}

		if (bForCook)
		{
			// Drain the preview task so this cook can own the key. Wait (not Cancel) so it still finishes
			// writing MeshBoneData -- the same thing BeginCacheForCookedPlatformData does on its entry path.
			EndCacheDerivedData(KeyHash);
		}
		else
		{
			// A cook owns the key. Defer rather than skip: TryFinishOrRetry re-drives the preview once the
			// cook task drains. Without this the preview silently never baked and the editor kept bind pose.
			bPreviewBakePending = true;
			FDynamicWindMeshBoneDataCompilingManager::Get().AddSkeletalData(this);
			return KeyHash;
		}
	}

	TArray<FDynamicWindMeshBoneData>* TargetData = nullptr;
	if (bUsePreviewField)
	{
		MeshBoneDataKeyHash = KeyHash;
		MeshBoneData.Reset();
		TargetData = &MeshBoneData;
		bMeshBoneDataAssemblyIncomplete = false;
	}
	else
	{
		TargetData = MeshBoneDataByPlatformKeyHash.Emplace(KeyHash, MakeUnique<TArray<FDynamicWindMeshBoneData>>()).Get();
	}

	// Gather Nanite assembly geometry on the game thread (the worker bake must not touch UObjects).
	// The mesh-ready gate above guarantees the assembly reference meshes are cached and their async
	// build is complete. A gather failure leaves the snapshot empty and the base-mesh bake still proceeds,
	// but is flagged so it is never cached -- the key cannot distinguish it from a complete bake.
	TUniquePtr<UE::DynamicWind::FMeshAssemblySnapshot> AssemblySnapshot = MakeUnique<UE::DynamicWind::FMeshAssemblySnapshot>();
	bool bAssemblyGatherFailed = false;
	// Same flag the analyzer gates integration on, so we don't gather geometry the bake would discard.
	if (ResolveIncludeAssemblyGeometry())
	{
		FString GatherError;
		if (!UE::DynamicWind::GatherAssemblyGeometry(OuterMesh, *AssemblySnapshot, &GatherError))
		{
			const int32 Attempts = ++AssemblyGatherAttemptsByKey.FindOrAdd(KeyHash).For(bForCook);
			const bool bRetriesRemain = Attempts < MaxAssemblyGatherAttempts;
			UE_LOG(LogDynamicWindSkeletalData, Warning,
				TEXT("Failed to gather Nanite assembly geometry for %s (attempt %d/%d): %s. Baking base mesh only; ")
				TEXT("result will not be cached%s."),
				*OuterMesh->GetName(), Attempts, MaxAssemblyGatherAttempts, *GatherError,
				bRetriesRemain ? TEXT(" and will be retried") : TEXT("; retries exhausted"));
			*AssemblySnapshot = {};
			bAssemblyGatherFailed = true;
		}
		else
		{
			// Success clears this pipeline's history so a later unrelated transient failure gets the full
			// budget. Only our own slot -- the other pipeline's count is not ours to discard.
			if (FAssemblyGatherAttempts* Entry = AssemblyGatherAttemptsByKey.Find(KeyHash))
			{
				Entry->For(bForCook) = 0;
			}
		}
	}

	if (bUsePreviewField)
	{
		bMeshBoneDataAssemblyIncomplete = bAssemblyGatherFailed;
	}

	// Snapshot the trunk classification on the game thread. The compiler worker must not dereference the
	// live UObject while building baked modal inputs.
	TUniquePtr<UE::DynamicWind::FDynamicWindBakeSkeletonSnapshot> SkeletonSnapshot =
		MakeUnique<UE::DynamicWind::FDynamicWindBakeSkeletonSnapshot>();
	const FReferenceSkeleton& ReferenceSkeleton = OuterMesh->GetRefSkeleton();
	const int32 NumBones = ReferenceSkeleton.GetNum();
	SkeletonSnapshot->TrunkFlags.SetNumZeroed(NumBones);
	SkeletonSnapshot->ParentIndices.SetNumUninitialized(NumBones);
	SkeletonSnapshot->BindPosePositions.SetNumUninitialized(NumBones);
	SkeletonSnapshot->AuthoredBoneStructure = AuthoredBoneStructure;
	SkeletonSnapshot->bIncludeAssemblyGeometry = ResolveIncludeAssemblyGeometry();
	SkeletonSnapshot->Density = Density;
	SkeletonSnapshot->LeafArealDensity = LeafArealDensity;
	SkeletonSnapshot->LeafOpticalDepth = ResolveLeafOpticalDepth();
	for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
	{
		SkeletonSnapshot->TrunkFlags[BoneIndex] = IsTrunkBone(BoneIndex) ? 1u : 0u;
		SkeletonSnapshot->ParentIndices[BoneIndex] = ReferenceSkeleton.GetParentIndex(BoneIndex);
		SkeletonSnapshot->BindPosePositions[BoneIndex] = FVector3f(
			ReferenceSkeleton.GetBoneAbsoluteTransform(BoneIndex).GetLocation());
	}

	CacheTasksByKeyHash.Emplace(
		KeyHash,
		MakePimpl<FDynamicWindMeshBoneDataAsyncCacheTask>(KeyHash, TargetData, *this, TargetPlatform, bForCook, MoveTemp(AssemblySnapshot), MoveTemp(SkeletonSnapshot), bAssemblyGatherFailed));

	FDynamicWindMeshBoneDataCompilingManager::Get().AddSkeletalData(this);

	return KeyHash;
}

bool UDynamicWindSkeletalData::PollCacheDerivedData(const FIoHash& KeyHash) const
{
	if (KeyHash.IsZero())
	{
		return true;
	}

	if (const TPimplPtr<FDynamicWindMeshBoneDataAsyncCacheTask>* Task = CacheTasksByKeyHash.Find(KeyHash))
	{
		return (*Task)->Poll();
	}

	return true;
}

bool UDynamicWindSkeletalData::PollCacheDerivedData() const
{
	for (const TPair<FIoHash, TPimplPtr<FDynamicWindMeshBoneDataAsyncCacheTask>>& Pair : CacheTasksByKeyHash)
	{
		if (!Pair.Value->Poll())
		{
			return false;
		}
	}
	return true;
}

void UDynamicWindSkeletalData::EndCacheDerivedData(const FIoHash& KeyHash)
{
	if (KeyHash.IsZero())
	{
		return;
	}

	TPimplPtr<FDynamicWindMeshBoneDataAsyncCacheTask> Task;
	if (CacheTasksByKeyHash.RemoveAndCopyValue(KeyHash, Task))
	{
		Task->Wait();
	}
}

void UDynamicWindSkeletalData::DropTargetEntry(const FIoHash& KeyHash)
{
	if (KeyHash == MeshBoneDataKeyHash)
	{
		MeshBoneData.Reset();
		MeshBoneDataKeyHash = FIoHash();
		// The flag described the array we just dropped.
		bMeshBoneDataAssemblyIncomplete = false;
	}
	MeshBoneDataByPlatformKeyHash.Remove(KeyHash);
}

bool UDynamicWindSkeletalData::TryFinishOrRetry()
{
	if (!IsAsyncTaskComplete())
	{
		return false;
	}

	USkeletalMesh* Outer = Cast<USkeletalMesh>(GetOuter());
	const bool bMeshReady = Outer && !Outer->IsCompiling()
	                        && Outer->HasCachedNaniteAssemblyReferences();

	// Drain completed tasks.  Aborted ones are collected for retry.
	struct FRetry { const ITargetPlatform* Platform; bool bForCook; };
	TArray<FRetry> Retries;
	for (auto It = CacheTasksByKeyHash.CreateIterator(); It; ++It)
	{
		FDynamicWindMeshBoneDataAsyncCacheTask& Task = *It->Value;
		if (Task.WasAbortedWhileCompiling())
		{
			Retries.Add({ Task.GetTargetPlatform(), Task.IsForCook() });
			if (Task.GetKeyHash() == MeshBoneDataKeyHash)
			{
				bPreviewBakePending = true;
			}
			DropTargetEntry(Task.GetKeyHash());
		}
		else if (!Task.IsForCook() && Task.HasBaseMeshOnlyResult()
		         && AssemblyGatherAttemptsByKey.FindRef(Task.GetKeyHash()).For(/*bForCook*/ false) < MaxAssemblyGatherAttempts)
		{
			// Preview only -- the cook path re-drives through IsCachedCookedPlatformDataLoaded.
			// DropTargetEntry is skipped only to avoid clearing MeshBoneDataKeyHash; the retry's
			// BeginCacheDerivedData still calls MeshBoneData.Reset(), so the asset does fall back to bind pose
			// until the replacement task lands. That is accepted: the alternative is keeping a silently
			// incomplete bake installed for the whole session.
			// bMeshBoneDataAssemblyIncomplete is what lets BeginCacheDerivedData past its early-out.
			Retries.Add({ Task.GetTargetPlatform(), Task.IsForCook() });
		}
		Task.Wait();
		It.RemoveCurrent();
	}

	// Deferred preview: start the first bake now that the mesh may be ready.
	// BeginCacheDerivedData clears bPreviewBakePending internally in the
	// "mesh ready" path (or re-sets it if the mesh re-compiles).
	if (bPreviewBakePending && bMeshReady)
	{
		if (ITargetPlatformManagerModule* TPMModule = GetTargetPlatformManager())
		{
			if (const ITargetPlatform* RunningPlatform = TPMModule->GetRunningTargetPlatform())
			{
				BeginCacheDerivedData(RunningPlatform, /*bForCook*/ false);
			}
		}
	}

	// Re-drive aborted bakes now that the mesh may be ready.
	for (const FRetry& R : Retries)
	{
		if (bMeshReady)
		{
			BeginCacheDerivedData(R.Platform, R.bForCook);
		}
		else if (!R.bForCook)
		{
			// Preview: stay pending for the next manager tick.
			bPreviewBakePending = true;
		}
		// Cook + still compiling: the cooker's poll re-drives.
	}

	// Keep the asset registered if either a deferred preview needs baking
	// (bPreviewBakePending set above) or new tasks were spawned.
	return !bPreviewBakePending && CacheTasksByKeyHash.IsEmpty();
}

void UDynamicWindSkeletalData::FinishCacheDerivedData()
{
	for (auto It = CacheTasksByKeyHash.CreateIterator(); It; ++It)
	{
		It->Value->Wait();
		It.RemoveCurrent();
	}
}

bool UDynamicWindSkeletalData::IsAsyncTaskComplete() const
{
	for (const TPair<FIoHash, TPimplPtr<FDynamicWindMeshBoneDataAsyncCacheTask>>& Pair : CacheTasksByKeyHash)
	{
		if (!Pair.Value->Poll())
		{
			return false;
		}
	}
	return true;
}

bool UDynamicWindSkeletalData::TryCancelAsyncTasks()
{
	const bool bHadCachedTaskForRunningPlatform = CacheTasksByKeyHash.Contains(MeshBoneDataKeyHash);

	for (auto It = CacheTasksByKeyHash.CreateIterator(); It; ++It)
	{
		if (It->Value->Poll())
		{
			It.RemoveCurrent();
		}
		else
		{
			It->Value->Cancel();
			if (It->Value->Poll())
			{
				It.RemoveCurrent();
			}
		}
	}

	if (bHadCachedTaskForRunningPlatform && !CacheTasksByKeyHash.Contains(MeshBoneDataKeyHash))
	{
		MeshBoneDataKeyHash = FIoHash();
	}

	return CacheTasksByKeyHash.IsEmpty();
}

bool UDynamicWindSkeletalData::WaitForAsyncTasks(float TimeLimitSeconds)
{
	const double StartTimeSeconds = FPlatformTime::Seconds();
	for (TPair<FIoHash, TPimplPtr<FDynamicWindMeshBoneDataAsyncCacheTask>>& Pair : CacheTasksByKeyHash)
	{
		const float TimeLimit = FMath::Max(0.0f, TimeLimitSeconds - static_cast<float>(FPlatformTime::Seconds() - StartTimeSeconds));
		if (!Pair.Value->WaitWithTimeout(TimeLimit))
		{
			return false;
		}
	}
	return true;
}

#endif // WITH_EDITOR