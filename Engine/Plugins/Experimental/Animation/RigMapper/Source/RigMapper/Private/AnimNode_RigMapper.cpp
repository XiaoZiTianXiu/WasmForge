// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode_RigMapper.h"

#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "RigMapperDefinition.h"
#include "Animation/AnimCurveUtils.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/PlatformTime.h"
#include "Animation/AnimInstanceProxy.h"
#include "RigMapperLog.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNode_RigMapper)

DEFINE_STAT(STAT_RigMapperEvaluateNode);
DEFINE_STAT(STAT_RigMapperEvaluateRigs);
DEFINE_STAT(STAT_RigMapperInitialize);
DEFINE_STAT(STAT_RigMapperSetCurves);

FAnimNode_RigMapper::FAnimNode_RigMapper()
{
}

FAnimNode_RigMapper::~FAnimNode_RigMapper()
{
	
}

void FAnimNode_RigMapper::OnInitializeAnimInstance(const FAnimInstanceProxy* InProxy,
                                                   const UAnimInstance* InAnimInstance)
{
	FAnimNode_Base::OnInitializeAnimInstance(InProxy, InAnimInstance);
}

void FAnimNode_RigMapper::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_ANIMNODE(Initialize_AnyThread)
	FAnimNode_Base::Initialize_AnyThread(Context);

	//GetEvaluateGraphExposedInputs().Execute(Context);
	
	SourcePose.Initialize(Context);
}

void FAnimNode_RigMapper::GatherDebugData(FNodeDebugData& DebugData)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_ANIMNODE(GatherDebugData)
	FString DebugLine = DebugData.GetNodeName(this);
	
	DebugLine += FString::Printf(TEXT("(Alpha: %f, Definitions: "), Alpha);
	for (int32 DefinitionIndex = 0; DefinitionIndex < Definitions.Num(); DefinitionIndex++)
	{
		DebugLine += FString::Printf(TEXT("%d: %s"), DefinitionIndex, Definitions[DefinitionIndex] ? *Definitions[DefinitionIndex]->GetName() : TEXT("NULL"));
	}
	DebugLine += ")";
	
	DebugData.AddDebugItem(DebugLine);
}

void FAnimNode_RigMapper::PreUpdate(const UAnimInstance* InAnimInstance)
{
	FAnimNode_Base::PreUpdate(InAnimInstance);
	
	// Need reinit if the definitions in use have changed.
	// todo: check against definition property changes? 
	bool bReInit = false;

	// The mesh can be replaced, or its user data changed, without reinitializing the anim instance, so the user data
	// is read from the current mesh rather than trusted from the last initialization.
	const USkeletalMeshComponent* MeshComponent = InAnimInstance ? InAnimInstance->GetSkelMeshComponent() : nullptr;
	USkeletalMesh* TargetMesh = MeshComponent ? MeshComponent->GetSkeletalMeshAsset() : nullptr;
	URigMapperDefinitionUserData* CurrentUserData = TargetMesh
		? Cast<URigMapperDefinitionUserData>(TargetMesh->GetAssetUserDataOfClass(URigMapperDefinitionUserData::StaticClass()))
		: nullptr;
	if (CurrentUserData != LoadedUserData)
	{
		bReInit = true;
	}

	// If definitions were loaded from the SKM asset user data, they take priority and are the ones we will check against
	TArray<TObjectPtr<URigMapperDefinition>>* DefinitionsToCheck = &Definitions;
	// Empty user data falls back to the node's definitions, as in InitializeRigMapping.
	if (CurrentUserData && !CurrentUserData->Definitions.IsEmpty())
	{
		DefinitionsToCheck = &CurrentUserData->Definitions;
	}

	check(DefinitionsToCheck);

	// Script can repair a rejected definition's properties without advancing its revision, so its content is compared.
	// Hashing serializes the definition: at most once a second, rather than rebuilding and logging every update.
	constexpr double FailedContentCheckInterval = 1.0;
	const double Now = FPlatformTime::Seconds();
	const bool bCheckFailedContent = !FailedDefinitionContentHashes.IsEmpty() && Now - LastFailedContentCheckTime >= FailedContentCheckInterval;
	if (bCheckFailedContent)
	{
		LastFailedContentCheckTime = Now;
	}

	// Otherwise, reinit if the definitions are not the same
	if (!bReInit && DefinitionsToCheck->Num() != LoadedDefinitions.Num())
	{
		bReInit = true;
	}
	else if (!bReInit)
	{
		for (int32 DefinitionIndex = 0; DefinitionIndex < DefinitionsToCheck->Num(); DefinitionIndex++)
		{
			const URigMapperDefinition* Definition = (*DefinitionsToCheck)[DefinitionIndex];
			if (Definition != LoadedDefinitions[DefinitionIndex])
			{
				bReInit = true;
				break;
			}
			// Every content edit advances the revision, so an edited definition is rebuilt even if it was validated
			// again before this update.
			if (!LoadedDefinitionRevisions.IsValidIndex(DefinitionIndex)
				|| LoadedDefinitionRevisions[DefinitionIndex] != (Definition ? Definition->GetCacheRevision() : 0))
			{
				bReInit = true;
				break;
			}
			if (bCheckFailedContent && FailedDefinitionContentHashes.IsValidIndex(DefinitionIndex)
				&& FailedDefinitionContentHashes[DefinitionIndex] != (Definition ? Definition->ComputeContentHash() : 0))
			{
				bReInit = true;
				break;
			}
		}	
	}
	if (bReInit)
	{
		InitializeRigMapping(TargetMesh);		
	}
	// todo: Allow override of user data (from BP etc...)
}

void FAnimNode_RigMapper::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_ANIMNODE(Update_AnyThread)

	GetEvaluateGraphExposedInputs().Execute(Context);
	SourcePose.Update(Context);

	// todo: update cache if needed (config or skeleton curves changed)
}

void FAnimNode_RigMapper::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_ANIMNODE(CacheBones_AnyThread)

	FAnimNode_Base::CacheBones_AnyThread(Context);

	SourcePose.CacheBones(Context);

	FBoneContainer& RequiredBones = Context.AnimInstanceProxy->GetRequiredBones();
	if (RequiredBones.IsValid())
	{
		// todo: cache bones if required
		// const FCompactPoseBoneIndex CompactPoseBoneIndex = RequiredBones.MakeCompactPoseIndex();
	}
}

void FAnimNode_RigMapper::Evaluate_AnyThread(FPoseContext& Output)
{
	DECLARE_SCOPE_HIERARCHICAL_COUNTER_ANIMNODE(Evaluate_AnyThread)
	
	if (IsLODEnabled(Output.AnimInstanceProxy))
	{
		SCOPE_CYCLE_COUNTER(STAT_RigMapperEvaluateNode);
		
		SourcePose.Evaluate(Output);

		if (Alpha > 0.f)
		{
			EvaluateRigMapping(Output);
		}
	}
}

// todo: handle bones
void FAnimNode_RigMapper::EvaluateRigMapping(FPoseContext& Output)
{
	if (RigMapperProcessor.IsValid())
	{
		// Retrieve inputs
		CachedInputValues.Reset(InputCurveMappings.Num());
		CachedInputValues.AddDefaulted(InputCurveMappings.Num());
		UE::Anim::FCurveUtils::BulkGet(Output.Curve, InputCurveMappings, 
	[&Inputs=CachedInputValues](const FRigMapperCurveMapping& InBulkElement, const float InValue)
			{
				Inputs[InBulkElement.CurveIndex] = InValue;
			}
		);
		
		{
			// Evaluate frame
			SCOPE_CYCLE_COUNTER(STAT_RigMapperEvaluateRigs);
			RigMapperProcessor.EvaluateFrame(RigMapperProcessor.GetInputNames(), CachedInputValues, CachedOutputValues);
		}

		{
			SCOPE_CYCLE_COUNTER(STAT_RigMapperSetCurves);

			// Set all output curves for current pose from the given output values.
			UE::Anim::FCurveUtils::BulkSet(Output.Curve, OutputCurveMappings, 
						[&Inputs=CachedInputValues, &Outputs=CachedOutputValues, LerpAlpha=Alpha](const FRigMapperOutputCurveMapping& InBulkElement)
				{
					TOptional<float> Value = Outputs[InBulkElement.CurveIndex];

					// If we have a mapping for a matching input, lerp with the new output using specified alpha
					if (Inputs.IsValidIndex(InBulkElement.InputCurveIndex))
					{
						const TOptional<float> PrevValue = Inputs[InBulkElement.InputCurveIndex];

						if (PrevValue.IsSet())
						{
							if (Value.IsSet())
							{
								Value = FMath::Lerp(PrevValue.GetValue(), Value.GetValue(), LerpAlpha);
							}
							else
							{
								// The value was not set by the rig mapper, do not lerp and keep the previous input value 
								Value = Inputs[InBulkElement.InputCurveIndex];
							}
						}
					}
					// If the value was not set by the rig mapper, and we don't have a matching input, default to 0
					return Value.Get(0.f);
				}
			);
		}
	}
}

int32 FAnimNode_RigMapper::GetLODThreshold() const
{
	return LODThreshold;
}

bool FAnimNode_RigMapper::InitializeRigMapping(USkeletalMesh* TargetMesh)
{
	SCOPE_CYCLE_COUNTER(STAT_RigMapperInitialize);
	
	TArray<URigMapperDefinition*> DefinitionsToLoad;
	// Cleared without a mesh too, so PreUpdate, which compares it with the current mesh's, does not reinit every update.
	LoadedUserData = nullptr;

	// Retrieve the definitions to load and use (either the ones set on the node, or the ones overriden by the SKM asset user data)
	if (TargetMesh)
	{
		LoadedUserData = Cast<URigMapperDefinitionUserData>(TargetMesh->GetAssetUserDataOfClass(URigMapperDefinitionUserData::StaticClass()));
		if (LoadedUserData)
		{
			DefinitionsToLoad = LoadedUserData->Definitions;
		}
	}
	if (DefinitionsToLoad.IsEmpty())
	{
		DefinitionsToLoad = Definitions;
	}

	// The definitions and their revisions are recorded together, even for a rejected set, so both describe the last
	// attempt; recording only one could match a previous set this attempt replaced.
	RigMapperProcessor = FRigMapperProcessor(DefinitionsToLoad);
	LoadedDefinitions = DefinitionsToLoad;
	LoadedDefinitionRevisions.Reset(DefinitionsToLoad.Num());
	FailedDefinitionContentHashes.Reset();
	for (const URigMapperDefinition* Definition : DefinitionsToLoad)
	{
		LoadedDefinitionRevisions.Add(Definition ? Definition->GetCacheRevision() : 0);
	}
	if (!RigMapperProcessor.IsValid())
	{
		for (const URigMapperDefinition* Definition : DefinitionsToLoad)
		{
			FailedDefinitionContentHashes.Add(Definition ? Definition->ComputeContentHash() : 0);
		}
		return false;
	}
	
	// Cache a map of curve indices to bulk get current curve values for the current pose
	const TArray<FName>& InputNames = RigMapperProcessor.GetInputNames();
	InputCurveMappings.Empty();
	InputCurveMappings.Reserve(InputNames.Num());
	for (int32 InputIndex = 0; InputIndex < InputNames.Num(); InputIndex++)
	{
		InputCurveMappings.Add(InputNames[InputIndex], InputIndex);
	}

	// Cache a map of curve indices to bulk set the new curve values for the output pose
	const TArray<FName>& OutputNames = RigMapperProcessor.GetOutputNames();
	OutputCurveMappings.Empty();
	OutputCurveMappings.Reserve(OutputNames.Num());
	for (int32 OutputIndex = 0; OutputIndex < OutputNames.Num(); OutputIndex++)
	{
		const FName& CurveName = OutputNames[OutputIndex];

		// We need to cache the matching input curve index to allow lerping depending on the node's Alpha
		int32 InputIndex = InputNames.Find(CurveName);
		OutputCurveMappings.Add(OutputNames[OutputIndex], OutputIndex, InputIndex);
	}
	
	return true;
}
