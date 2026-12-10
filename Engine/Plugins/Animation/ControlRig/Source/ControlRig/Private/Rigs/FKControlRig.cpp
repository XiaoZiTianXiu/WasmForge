// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/FKControlRig.h"
#include "Animation/SmartName.h"
#include "AutoRTFM.h"
#include "Containers/StaticArray.h"
#include "Engine/SkeletalMesh.h"
#include "IControlRigObjectBinding.h"
#include "Components/SkeletalMeshComponent.h"
#include "Units/Execution/RigUnit_PrepareForExecution.h"
#include "Settings/ControlRigSettings.h"
#include "Units/Execution/RigUnit_BeginExecution.h"
#include "Units/Execution/RigUnit_InverseExecution.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Rigs/RigHierarchy.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(FKControlRig)

#define LOCTEXT_NAMESPACE "OverrideControlRig"

UFKControlRig::UFKControlRig(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, ApplyMode(EControlRigFKRigExecuteMode::Replace)
	, CachedToggleApplyMode(EControlRigFKRigExecuteMode::Replace)
{
	bCopyHierarchyBeforeConstruction = false;
	bResetInitialTransformsBeforeConstruction = false;
}

FName UFKControlRig::GetControlName(const FName& InName, const ERigElementType& InType)
{
	if (InName != NAME_None)
	{
		if((InType == ERigElementType::Bone || InType == ERigElementType::Curve))
		{
			using NameToControlMappingCache = TStaticArray<TMap<FName, FName>, 2>;
			UE_AUTORTFM_DECLARE_THREAD_LOCAL_VAR(NameToControlMappingCache, NameToControlMappings);
			TMap<FName, FName>& NameToControlMapping = NameToControlMappings[InType == ERigElementType::Bone ? 0 : 1];
			if (const FName* CachedName = NameToControlMapping.Find(InName))
			{
				return *CachedName;
			}
			else
			{
				UE_AUTORTFM_DECLARE_THREAD_LOCAL_VAR(FString, ScratchString);

				// ToString performs ScratchString.Reset() internally
				InName.ToString(ScratchString);
				// Force lower-case names
				ScratchString.ToLowerInline();

				if (InType == ERigElementType::Curve)
				{
					static const TCHAR* CurvePostFix = TEXT("_CURVE");
					ScratchString.Append(CurvePostFix);
				}

				static const TCHAR* ControlPostFix = TEXT("_CONTROL");
				ScratchString.Append(ControlPostFix);
				return NameToControlMapping.Add(InName, FName(*ScratchString));
			}
		}
		else if (InType == ERigElementType::Control)
		{
			checkSlow(InName.ToString().Contains(TEXT("_CONTROL")));
			return InName;
		}	
	}

	// if control name is coming as none, we don't append the postfix
	return NAME_None;
}

FName UFKControlRig::GetControlTargetName(const FName& InName, const ERigElementType& InType)
{
	if (InName != NAME_None)
	{
		check(InType == ERigElementType::Bone || InType == ERigElementType::Curve);

		using NameToTargetMappingCache = TStaticArray<TMap<FName, FName>, 2>;
		UE_AUTORTFM_DECLARE_THREAD_LOCAL_VAR(NameToTargetMappingCache, NameToTargetMappings);
		TMap<FName, FName>& NameToTargetMapping = NameToTargetMappings[InType == ERigElementType::Bone ? 0 : 1];
		if (const FName* CachedName = NameToTargetMapping.Find(InName))
		{
			return *CachedName;
		}
		else
		{
			UE_AUTORTFM_DECLARE_THREAD_LOCAL_VAR(FString, ScratchString);
			
			// ToString performs ScratchString.Reset() internally
			InName.ToString(ScratchString);

			int32 StartPostFix;
			if (InType == ERigElementType::Curve)
			{
				static const TCHAR* CurvePostFix = TEXT("_CURVE_CONTROL");
				StartPostFix = ScratchString.Find(CurvePostFix, ESearchCase::CaseSensitive);
			}
			else
			{
				static const TCHAR* ControlPostFix = TEXT("_CONTROL");
				StartPostFix = ScratchString.Find(ControlPostFix, ESearchCase::CaseSensitive);
			}

			FString ControlTargetString = FString::ConstructFromPtrSize(*ScratchString, StartPostFix != INDEX_NONE ? StartPostFix : ScratchString.Len());

			// Force lower-case names
			ControlTargetString.ToLowerInline();

			return NameToTargetMapping.Add(InName, FName(ControlTargetString));
		}
	}

	// If incoming name is NONE, or not correctly formatted according to expected post-fix return NAME_None
	return NAME_None;
}

FName UFKControlRig::ResolveControlName(const FName& InName) const
{
	const URigHierarchy* Hierarchy = GetHierarchy();
	if (InName.IsNone() || Hierarchy == nullptr)
	{
		return InName;
	}

	if (Hierarchy->Contains(FRigElementKey(InName, ERigElementType::Control)))
	{
		return InName;
	}

	static const ERigElementType TargetTypes[] = { ERigElementType::Bone, ERigElementType::Curve };
	for (const ERigElementType TargetType : TargetTypes)
	{
		const FName ControlName = GetControlName(InName, TargetType);
		if (Hierarchy->Contains(FRigElementKey(ControlName, ERigElementType::Control)))
		{
			return ControlName;
		}
	}

	return InName;
}

void UFKControlRig::SelectControl(const FName& InControlName, bool bSelect, bool bSetupUndo)
{
	Super::SelectControl(ResolveControlName(InControlName), bSelect, bSetupUndo);
}

bool UFKControlRig::IsControlSelected(const FName& InControlName) const
{
	return Super::IsControlSelected(ResolveControlName(InControlName));
}

bool UFKControlRig::Execute_Internal(const FName& InEventName)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::Execute_Internal);
#if WITH_EDITOR
	if(URigHierarchy* Hierarchy = GetHierarchy())
	{
		if(Hierarchy->IsTracingChanges())
		{
			Hierarchy->StorePoseForTrace(TEXT("UFKControlRig::BeginExecuteUnits"));
		}
		Hierarchy->bRecordInstructionsAtRuntime = false;
	}
#endif	

	if (InEventName == FRigUnit_BeginExecution::EventName)
	{
		GetHierarchy()->ForEach<FRigBoneElement>([&](FRigBoneElement* BoneElement) -> bool
        {
			const FName ControlName = GetControlName(BoneElement->GetFName(), BoneElement->GetType());
			const FRigElementKey ControlKey(ControlName, ERigElementType::Control);
			const int32 ControlIndex = GetHierarchy()->GetIndex(ControlKey);
			if (ControlIndex != INDEX_NONE && GetControlActive(ControlIndex))
			{
				FRigControlElement* Control = GetHierarchy()->Get<FRigControlElement>(ControlIndex);
				const FTransform LocalTransform = GetHierarchy()->GetLocalTransform(ControlIndex);
				switch (ApplyMode)
				{
					case EControlRigFKRigExecuteMode::Replace:
					{
						const FTransform OffsetTransform = GetHierarchy()->GetControlOffsetTransform(Control, ERigTransformType::InitialLocal);
						FTransform Transform = LocalTransform * OffsetTransform;
						Transform.NormalizeRotation();
						GetHierarchy()->SetTransform(BoneElement, Transform, ERigTransformType::CurrentLocal, true, false);
						break;
					}
					case EControlRigFKRigExecuteMode::Additive:
					{
						const FTransform PreviousTransform = GetHierarchy()->GetTransform(BoneElement, ERigTransformType::CurrentLocal);
						FTransform Transform = LocalTransform * PreviousTransform;
						Transform.NormalizeRotation();
						GetHierarchy()->SetTransform(BoneElement, Transform, ERigTransformType::CurrentLocal, true, false);
						break;
					}
					case EControlRigFKRigExecuteMode::Direct:
					{
						GetHierarchy()->SetTransform(BoneElement, LocalTransform, ERigTransformType::CurrentLocal, true, false);
						break;
					}
				}
			}
			return true;
		});

		GetHierarchy()->ForEach<FRigCurveElement>([&](FRigCurveElement* CurveElement) -> bool
        {
			const FName ControlName = GetControlName(CurveElement->GetFName(), CurveElement->GetType());
			const FRigElementKey ControlKey(ControlName, ERigElementType::Control);
			const int32 ControlIndex = GetHierarchy()->GetIndex(ControlKey);
			
			if (ControlIndex != INDEX_NONE && GetControlActive(ControlIndex))
			{
				const float CurveValue = GetHierarchy()->GetControlValue(ControlIndex).Get<float>();

				switch (ApplyMode)
				{
					case EControlRigFKRigExecuteMode::Replace:
					case EControlRigFKRigExecuteMode::Direct:
					{
						GetHierarchy()->SetCurveValue(CurveElement, CurveValue, false /*bSetupUndo*/);
						break;
					}
					case EControlRigFKRigExecuteMode::Additive:
					{
						const float PreviousValue = GetHierarchy()->GetCurveValue(CurveElement);
						GetHierarchy()->SetCurveValue(CurveElement, PreviousValue + CurveValue, false /*bSetupUndo*/);
						break;
					}
				}
			}
			return true;
		});
	}
	else if (InEventName == FRigUnit_InverseExecution::EventName)
	{
		const bool bNotify = true;
		const FRigControlModifiedContext Context = FRigControlModifiedContext();
		const bool bSetupUndo = false;

		GetHierarchy()->Traverse([&](FRigBaseElement* InElement, bool& bContinue)
		{
			if(!InElement->IsA<FRigBoneElement>())
			{
				bContinue = false;
				return;
			}

			FRigBoneElement* BoneElement = CastChecked<FRigBoneElement>(InElement);

			const FName ControlName = GetControlName(BoneElement->GetFName(), BoneElement->GetType());
			const FRigElementKey ControlKey(ControlName, ERigElementType::Control);
			const int32 ControlIndex = GetHierarchy()->GetIndex(ControlKey);
			
			if (ControlIndex != INDEX_NONE)
			{
				switch (ApplyMode)
				{
					case EControlRigFKRigExecuteMode::Replace:
					case EControlRigFKRigExecuteMode::Additive:
					{
						// during inversion we assume Replace Mode
						FRigControlElement* Control = GetHierarchy()->GetChecked<FRigControlElement>(ControlIndex);
						const FTransform Offset = GetHierarchy()->GetControlOffsetTransform(Control, ERigTransformType::InitialLocal);
						const FTransform Current = GetHierarchy()->GetTransform(BoneElement, ERigTransformType::CurrentLocal);
				
						FTransform Transform = Current.GetRelativeTransform(Offset);
						Transform.NormalizeRotation();

						SetControlValue(ControlName, FRigControlValue::Make(FEulerTransform(Transform)), bNotify, Context, bSetupUndo, false, true);
						break;
					}

					case EControlRigFKRigExecuteMode::Direct:
					{
						FTransform Transform = GetHierarchy()->GetTransform(BoneElement, ERigTransformType::CurrentLocal);
						Transform.NormalizeRotation();
						SetControlValue(ControlName, FRigControlValue::Make(FEulerTransform(Transform)), bNotify, Context, bSetupUndo, false, true);

						break;
					}
				}
			}

		}, true);

		GetHierarchy()->ForEach<FRigCurveElement>([&](FRigCurveElement* CurveElement) -> bool
        {
			const FName ControlName = GetControlName(CurveElement->GetFName(), CurveElement->GetType());
			const FRigElementKey ControlKey(ControlName, ERigElementType::Control);
			const int32 ControlIndex = GetHierarchy()->GetIndex(ControlKey);

			if (ControlIndex != INDEX_NONE)
			{
				const float CurveValue = GetHierarchy()->GetCurveValue(CurveElement);
				SetControlValue(ControlName, FRigControlValue::Make(CurveValue), bNotify, Context, bSetupUndo);
			}
			return true;
		});
	}

#if WITH_EDITOR
	if(URigHierarchy* Hierarchy = GetHierarchy())
	{
		if(Hierarchy->IsTracingChanges())
		{
			Hierarchy->StorePoseForTrace(TEXT("UFKControlRig::EndExecuteUnits"));
			Hierarchy->DumpTransformStackToFile();
		}
	}
#endif
	
	return true;
}

void UFKControlRig::SetBoneInitialTransformsFromSkeletalMeshComponent(USkeletalMeshComponent* InSkelMeshComp,
                                                                      bool bUseAnimInstance)
{
	Super::SetBoneInitialTransformsFromSkeletalMeshComponent(InSkelMeshComp, bUseAnimInstance);

#if WITH_EDITOR
	if(URigHierarchy* Hierarchy = GetHierarchy())
	{
		if(Hierarchy->IsTracingChanges())
		{
			Hierarchy->StorePoseForTrace(TEXT("UFKControlRig::SetBoneInitialTransformsFromSkeletalMeshComponent"));
		}
	}
#endif	

	SetControlOffsetsFromBoneInitials();
}

void UFKControlRig::Initialize(bool bInitRigUnits /*= true*/)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::Initialize);
	PostInitInstanceIfRequired();

	Super::Initialize(bInitRigUnits);

#if WITH_EDITOR
	if(URigHierarchy* Hierarchy = GetHierarchy())
	{
		Hierarchy->bRecordInstructionsAtRuntime = false;
	}
#endif // WITH_EDITOR

	if(const TSharedPtr<IControlRigObjectBinding> Binding = GetObjectBinding())
	{
		// we do this after Initialize because Initialize will copy from CDO. 
		// create hierarchy from the incoming skeleton
		if (USkeletalMeshComponent* SkeletalMeshComponent = Cast<USkeletalMeshComponent>(Binding->GetBoundObject()))
		{
			CreateRigElements(SkeletalMeshComponent->GetSkeletalMeshAsset());
		}
		else if (USkeleton* Skeleton = Cast<USkeleton>(Binding->GetBoundObject()))
		{
			const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
			CreateRigElements(RefSkeleton, Skeleton);
		}
	}
}

TArray<FName> UFKControlRig::GetControlNames()
{
	TArray<FRigControlElement*> Controls;
	GetControlsInOrder(Controls);

	TArray<FName> Names;
	for (FRigControlElement* ControlElement : Controls) 
	{
		Names.Add(ControlElement->GetFName());
	}
	return Names;
}

bool UFKControlRig::GetControlActive(int32 Index) const
{
	if (Index >= 0 && Index < IsControlActive.Num())
	{
		return IsControlActive[Index];
	}
	return false;
}

void UFKControlRig::SetControlActive(int32 Index, bool bActive)
{
	if (Index >= 0 && Index < IsControlActive.Num())
	{
		IsControlActive[Index] = bActive;
	}
}

void UFKControlRig::SetControlActive(const TArray<FFKBoneCheckInfo>& BoneChecks)
{
	for (const FFKBoneCheckInfo& Info : BoneChecks)
	{
		SetControlActive(Info.BoneID, Info.bActive);
	}
}

void UFKControlRig::CreateRigElements(const FReferenceSkeleton& InReferenceSkeleton, const USkeleton* InSkeleton)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::CreateRigElements);
	PostInitInstanceIfRequired();

	const TArray<FMeshBoneInfo>& BoneInfos = InReferenceSkeleton.GetRefBoneInfo();
	const int32 NumSkeletonBones = BoneInfos.Num();
	const TArray<FTransform>& BoneTransforms = InReferenceSkeleton.GetRefBonePose();

	// Gathered once here rather than re-walking the skeleton's curve metadata per consumer: the
	// hash, the name-length pass and the curve-element add all need the same list.
	TArray<FName> SkeletonCurveNames;
	if (InitializationOptions.bImportCurves && InSkeleton != nullptr)
	{
		SkeletonCurveNames.Reserve(InSkeleton->GetNumCurveMetaData());
		InSkeleton->ForEachCurveMetaData([&SkeletonCurveNames](const FName& InCurveName, const FCurveMetaData&)
		{
			SkeletonCurveNames.Add(InCurveName);
		});
	}
	const int32 NumSkeletonCurves = SkeletonCurveNames.Num();

	// compute the hash for the skeleton
	uint32 SkeletonHash = HashCombine(
		GetTypeHash(InitializationOptions.bImportBones),
		GetTypeHash(InitializationOptions.bImportCurveElements),
		GetTypeHash(InitializationOptions.bGenerateBoneControls),
		GetTypeHash(InitializationOptions.bGenerateCurveControls),
		GetTypeHash(InitializationOptions.bImportCurves),
		GetTypeHash(NumSkeletonBones),
		GetTypeHash(NumSkeletonCurves)
	);

	// BoneNames and CurveNames select which elements receive a control, so two callers sharing a
	// skeleton but naming different tracks must not resolve to the same template.
	//
	// Deliberately not gated on bGenerateBoneControls / bImportCurveElements, unlike the skeleton
	// content below: the names identify which tracks the rig was built for even when this build
	// generates no controls for them. AnimSequencerController adds those controls later, and the
	// bInElementsOnly path leaves bGenerateBoneControls false with BoneNames populated -- gating
	// here made every such rig collide with every other.
	for (const FName& BoneName : InitializationOptions.BoneNames)
	{
		SkeletonHash = HashCombine(SkeletonHash, GetTypeHash(BoneName));
	}
	for (const FName& CurveName : InitializationOptions.CurveNames)
	{
		SkeletonHash = HashCombine(SkeletonHash, GetTypeHash(CurveName));
	}

	if (InitializationOptions.bImportCurveElements)
	{
		// Skeleton curve names become element and control names, so NumSkeletonCurves alone would
		// let two skeletons with the same curve count but different names share a template.
		// Accumulated commutatively so that two skeletons holding the same names still agree:
		// SkeletonCurveNames comes from a TMap walk, which is stable per skeleton but ordered by
		// insertion history, so an order-sensitive combine would miss that sharing opportunity.
		// Only reachable when CurveNames is empty -- the branch ImportCurves takes.
		if (InitializationOptions.CurveNames.IsEmpty())
		{
			uint32 SkeletonCurveHash = 0;
			for (const FName& SkeletonCurveName : SkeletonCurveNames)
			{
				SkeletonCurveHash += GetTypeHash(SkeletonCurveName);
			}
			SkeletonHash = HashCombine(SkeletonHash, SkeletonCurveHash);
		}
	}

	if (InitializationOptions.bImportBones)
	{
		for (const FMeshBoneInfo& BoneInfo : BoneInfos)
		{
			SkeletonHash = HashCombine(
				SkeletonHash,
				GetTypeHash(BoneInfo.Name),
				GetTypeHash(BoneInfo.ParentIndex)
			);
		}

		for(const FTransform& BoneTransform : BoneTransforms)
		{
			const FRotator Rotator = BoneTransform.Rotator();

			SkeletonHash = HashCombine(
				SkeletonHash,
				GetTypeHash(FMath::RoundToInt32(BoneTransform.GetLocation().X * 10000.f)),
				GetTypeHash(FMath::RoundToInt32(BoneTransform.GetLocation().Y * 10000.f)),
				GetTypeHash(FMath::RoundToInt32(BoneTransform.GetLocation().Z * 10000.f)),
				GetTypeHash(FMath::RoundToInt32(Rotator.Pitch * 10000.f)),
				GetTypeHash(FMath::RoundToInt32(Rotator.Yaw * 10000.f)),
				GetTypeHash(FMath::RoundToInt32(Rotator.Roll * 10000.f)),
				GetTypeHash(FMath::RoundToInt32(BoneTransform.GetScale3D().X * 10000.f)),
				GetTypeHash(FMath::RoundToInt32(BoneTransform.GetScale3D().Y * 10000.f)),
				GetTypeHash(FMath::RoundToInt32(BoneTransform.GetScale3D().Z * 10000.f))
			);
		}
	}

	FTemplateHierarchyIdentity Identity;
	Identity.Skeleton = InSkeleton;
	Identity.SkeletonPath = FSoftObjectPath(InSkeleton);
	Identity.bImportBones = InitializationOptions.bImportBones;
	Identity.bImportCurveElements = InitializationOptions.bImportCurveElements;
	Identity.bGenerateBoneControls = InitializationOptions.bGenerateBoneControls;
	Identity.bGenerateCurveControls = InitializationOptions.bGenerateCurveControls;
	Identity.bImportCurves = InitializationOptions.bImportCurves;
	Identity.NumSkeletonBones = NumSkeletonBones;
	Identity.NumSkeletonCurves = NumSkeletonCurves;
	Identity.NumRequestedBoneNames = InitializationOptions.BoneNames.Num();
	Identity.NumRequestedCurveNames = InitializationOptions.CurveNames.Num();

	// This rig's own hierarchy already has the requested topology, so there is nothing to build or
	// copy -- only the pose has to go back to its initial state. The reference is deliberately kept.
	if (TemplateHierarchyHash.IsSet() && TemplateHierarchyHash.GetValue() == SkeletonHash &&
		TemplateHierarchyIdentity.IsSet() && TemplateHierarchyIdentity.GetValue().Equals(Identity))
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::CreateRigElements_ReuseExisting);

		GetHierarchy()->ResetPoseToInitial(ERigElementType::All);
		RefreshActiveControls();
		return;
	}

	// Whatever this rig built or shared last is about to be replaced.
	ReleaseTemplateHierarchy(TemplateHierarchyHash, TemplateHierarchyIdentity, bHoldsTemplateHierarchyReference);

	// try to see if this hierarchy has been created before exactly like this.
	if (const URigHierarchy* TemplateHierarchy = AcquireTemplateHierarchy(SkeletonHash, Identity))
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::CreateRigElements_CopyFromTemplate);

		TemplateHierarchyHash = SkeletonHash;
		TemplateHierarchyIdentity = Identity;
		bHoldsTemplateHierarchyReference = true;

		// Shares the template's topology as a refcount bump rather than rebuilding it element by
		// element. Storage is always deep-copied, and a later element add privatizes the topology
		// through CopyTopologyOnWriteIfRequired.
		GetHierarchy()->CopyHierarchy(TemplateHierarchy);
		RefreshActiveControls();
		return;
	}

	// Bone-element count: ImportBones imports every bone in BoneInfos regardless of the
	// InitializationOptions.BoneNames filter (BoneNames only restricts which bones get a control).
	const int32 NumHintBones = InitializationOptions.bImportBones ? NumSkeletonBones : 0;

	// Curve-element count: CurveNames overrides skeleton curves when non-empty.
	const int32 NumHintCurves = InitializationOptions.bImportCurveElements
		? (InitializationOptions.CurveNames.Num() > 0
			? InitializationOptions.CurveNames.Num()
			: NumSkeletonCurves)
		: 0;

	// Bone-control count: when bGenerateBoneControls is on, BoneNames limits the count if set.
	// When off, reserve NumSkeletonBones so AnimSequencerController can add up to that many on demand.
	const int32 NumHintBoneControls = InitializationOptions.bGenerateBoneControls
		? (InitializationOptions.BoneNames.Num() > 0
			? InitializationOptions.BoneNames.Num()
			: NumSkeletonBones)
		: NumSkeletonBones;

	// Curve controls are 1:1 with imported curve elements.
	const int32 NumHintControls = NumHintBoneControls + NumHintCurves;

	const FRigHierarchyElementsInfo ElementsInfo(NumHintBones, NumHintCurves, NumHintControls);
	URigHierarchy* Hierarchy = GetHierarchy();
	URigHierarchyController* Controller = Hierarchy->GetController(true);
	if (Controller == nullptr)
	{
		return;   // leaves TemplateHierarchyHash unset -> next call rebuilds
	}		

	Hierarchy->Reset(ElementsInfo);
	
	// determine the max element name length
	int32 MaxElementName = Hierarchy->GetMaxNameLength();
	for (int32 Index = 0; Index < InitializationOptions.CurveNames.Num(); ++Index)
	{
		MaxElementName = FMath::Max<int32>(MaxElementName, InitializationOptions.CurveNames[Index].GetStringLength() + 14 ); // _CURVE_CONTROL suffix  
	}
	
	for (const FName& SkeletonCurveName : SkeletonCurveNames)
	{
		MaxElementName = FMath::Max<int32>(MaxElementName, SkeletonCurveName.GetStringLength() + 14 ); // _CURVE_CONTROL suffix
	}

	if (InitializationOptions.bImportBones)
	{
		for (const FMeshBoneInfo& BoneInfo : BoneInfos)
		{
			MaxElementName = FMath::Max<int32>(MaxElementName, BoneInfo.Name.GetStringLength() + 8 ); // _CONTROL suffix  
		}
	}
	Hierarchy->SetMaxNameLength(MaxElementName);

	TGuardValue<bool> DisableNotificationsGuard(Hierarchy->GetSuspendNotificationsFlag(), true);
	FRigHierarchySkipDisplayNameCheck SkipDisplayNameCheck(Hierarchy);

	if (InitializationOptions.bImportBones)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::CreateRigElements_ImportBones);
		Controller->ImportBones(BoneInfos, BoneTransforms, NAME_None, false, false, false, false);
	}

	if (InitializationOptions.bImportCurveElements)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::CreateRigElements_ImportCurves);

		// try to add curves for manually specified names
		if (InitializationOptions.CurveNames.Num() > 0)
        {
            for (int32 Index = 0; Index < InitializationOptions.CurveNames.Num(); ++Index)
            {
            	Controller->AddCurve(InitializationOptions.CurveNames[Index], 0.f, false);
            }
        }
		// add all curves found on the skeleton
        else
        {
            for (const FName& SkeletonCurveName : SkeletonCurveNames)
            {
            	Controller->AddCurve(SkeletonCurveName, 0.f, false);
            }
        }
	}

	// add control for all bone hierarchy
	if (InitializationOptions.bGenerateBoneControls)
	{
		auto CreateControlForBoneElement = [this, Hierarchy, Controller](const FRigBoneElement* BoneElement)
		{
			const FName BoneName = BoneElement->GetFName();
			const FName ControlName = GetControlName(BoneName, BoneElement->GetType());
			const FRigElementKey ParentKey = Hierarchy->GetFirstParent(BoneElement->GetKey());

			FRigControlSettings Settings;
			Settings.ControlType = ERigControlType::EulerTransform;
			Settings.DisplayName = BoneName;

			Controller->AddControl(ControlName, ParentKey, Settings, FRigControlValue::Make(FEulerTransform::Identity), FTransform::Identity, FTransform::Identity, false);
		};

		{
			TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::CreateRigElements_AddBoneControls);
			if (InitializationOptions.BoneNames.Num())
			{
				for (const FName& BoneName : InitializationOptions.BoneNames)
				{
					FRigElementKey BoneElementKey(BoneName, ERigElementType::Bone);
					if (const FRigBoneElement* BoneElement = Hierarchy->Find<FRigBoneElement>(BoneElementKey))
					{
						CreateControlForBoneElement(BoneElement);
					}
				}
			}
			else
			{
				Hierarchy->ForEach<FRigBoneElement>([&](const FRigBoneElement* BoneElement) -> bool
				{
					CreateControlForBoneElement(BoneElement);
					return true;
				});
			}
		}

		SetControlOffsetsFromBoneInitials();
	}
	
	if (InitializationOptions.bGenerateCurveControls)
	{
		TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::CreateRigElements_AddCurveControls);

		FRigHierarchyStorage& HierarchyStorage = Hierarchy->GetRigHierarchyStorage();

		Hierarchy->ForEach<FRigCurveElement>([&](const FRigCurveElement* CurveElement) -> bool
		{
			const FName ControlName = GetControlName(CurveElement->GetFName(), CurveElement->GetType());

			FRigControlSettings Settings;
			Settings.ControlType = ERigControlType::Float;
			Settings.DisplayName = CurveElement->GetFName();

			const FName DisplayCurveControlName(*(CurveElement->GetFName().ToString() + TEXT(" Curve")));
			Settings.DisplayName = DisplayCurveControlName;
			Controller->AddControl(ControlName, FRigElementKey(), Settings, FRigControlValue::Make(CurveElement->Get(HierarchyStorage)), FTransform::Identity, FTransform::Identity, false);
			
			return true;
		});
	}

	RefreshActiveControls();

	StoreTemplateHierarchy(SkeletonHash, Identity, Hierarchy, TemplateHierarchyHash, TemplateHierarchyIdentity, bHoldsTemplateHierarchyReference);
}

void UFKControlRig::BeginDestroy()
{
	ReleaseTemplateHierarchy(TemplateHierarchyHash, TemplateHierarchyIdentity, bHoldsTemplateHierarchyReference);

	Super::BeginDestroy();
}

URigHierarchy* UFKControlRig::AcquireTemplateHierarchy(uint32 InSkeletonHash, const FTemplateHierarchyIdentity& InIdentity)
{
	UE::TScopeLock ScopeLock(GetTemplateHierarchyLock());

	FTemplateHierarchy* TemplateHierarchy = GetTemplateHierarchies().Find(InSkeletonHash);
	if (TemplateHierarchy == nullptr)
	{
		return nullptr;
	}
	if (!TemplateHierarchy->Identity.Equals(InIdentity))
	{
		// run Equals again to log the failure reason.
		(void)TemplateHierarchy->Identity.Equals(InIdentity, true);
		
		const FString SkeletonPathA = InIdentity.SkeletonPath.ToString();
		const FString SkeletonPathB = TemplateHierarchy->Identity.SkeletonPath.ToString();

		// Display rather than Warning: the identity check exists to catch this, and it does -- the
		// caller rebuilds instead of sharing an incompatible template. Nothing is wrong, so the only
		// value here is knowing how often the 32-bit key actually collides.
		UE_LOGF(
			LogControlRig,
			Display,
			"FKControlRig: Template Hierarchy Hash Collision on 0x%08x: Skeleton '%ls' (bones=%d curves=%d reqBones=%d reqCurves=%d) vs '%ls' (bones=%d curves=%d reqBones=%d reqCurves=%d)",
			InSkeletonHash,
			*SkeletonPathA,
			InIdentity.NumSkeletonBones,
			InIdentity.NumSkeletonCurves,
			InIdentity.NumRequestedBoneNames,
			InIdentity.NumRequestedCurveNames,
			*SkeletonPathB,
			TemplateHierarchy->Identity.NumSkeletonBones,
			TemplateHierarchy->Identity.NumSkeletonCurves,
			TemplateHierarchy->Identity.NumRequestedBoneNames,
			TemplateHierarchy->Identity.NumRequestedCurveNames
		);

		return nullptr;
	}

	if (!TemplateHierarchy->Identity.Skeleton.IsValid() && InIdentity.Skeleton.IsValid())
	{
		// The template's skeleton was collected and we matched on asset path instead. Adopt the
		// caller's live pointer so later comparisons can go back to comparing content.
		TemplateHierarchy->Identity.Skeleton = InIdentity.Skeleton;
	}

	TemplateHierarchy->RefCount++;
	return TemplateHierarchy->Hierarchy.Get();
}

void UFKControlRig::StoreTemplateHierarchy(uint32 InSkeletonHash, const FTemplateHierarchyIdentity& InIdentity, const URigHierarchy* InHierarchy, TOptional<uint32>& OutSkeletonHash, TOptional<FTemplateHierarchyIdentity>& OutIdentity, bool& OutHoldsReference)
{
	check(InHierarchy != nullptr);

	// Recorded unconditionally: the self-hit path compares only a rig's own last hash, so it must keep
	// working even when nothing below caches a template.
	OutSkeletonHash = InSkeletonHash;
	OutIdentity = InIdentity;
	OutHoldsReference = false;

	UE::TScopeLock ScopeLock(GetTemplateHierarchyLock());

	TMap<uint32, FTemplateHierarchy>& TemplateHierarchies = GetTemplateHierarchies();

	// Another rig may have stored this same skeleton since our lookup missed. Reference that
	// template rather than replacing it, so the count covers every rig holding the key.
	if (FTemplateHierarchy* ExistingTemplate = TemplateHierarchies.Find(InSkeletonHash))
	{
		if (ExistingTemplate->Identity.Equals(InIdentity))
		{
			if (!ExistingTemplate->Identity.Skeleton.IsValid() && InIdentity.Skeleton.IsValid())
			{
				// The template's skeleton was collected and we matched on asset path instead. Adopt the
				// caller's live pointer so later comparisons can go back to comparing content.
				ExistingTemplate->Identity.Skeleton = InIdentity.Skeleton;
			}

			ExistingTemplate->RefCount++;
			OutHoldsReference = true;
		}
		return;
	}

	if (TemplateHierarchies.Num() >= MaxTemplateHierarchies)
	{
		return;
	}

	// Outered to the transient package rather than to the rig that built it: the template has to
	// outlive that rig, since every sharer holds a topology reference into it.
	URigHierarchy* TemplateHierarchy = NewObject<URigHierarchy>(GetTransientPackage(), NAME_None, RF_Transient);
	if (!IsInGameThread())
	{
		// Created on a worker thread (package loading during a cook), so clear the async flag or the
		// template can never be collected once we drop it.
		(void)TemplateHierarchy->AtomicallyClearInternalFlags(EInternalObjectFlags::Async);
	}
	TemplateHierarchy->CopyHierarchy(InHierarchy);

	FTemplateHierarchy& StoredTemplate = TemplateHierarchies.Add(InSkeletonHash);
	StoredTemplate.Hierarchy = TStrongObjectPtr<URigHierarchy>(TemplateHierarchy);
	StoredTemplate.Identity = InIdentity;
	StoredTemplate.RefCount = 1;

	OutHoldsReference = true;
}

void UFKControlRig::ReleaseTemplateHierarchy(TOptional<uint32>& InOutSkeletonHash, TOptional<FTemplateHierarchyIdentity>& InOutIdentity, bool& bInOutHoldsReference)
{
	if (bInOutHoldsReference)
	{
		check(InOutSkeletonHash.IsSet());
		check(InOutIdentity.IsSet());

		UE::TScopeLock ScopeLock(GetTemplateHierarchyLock());

		TMap<uint32, FTemplateHierarchy>& TemplateHierarchies = GetTemplateHierarchies();
		if (FTemplateHierarchy* TemplateHierarchy = TemplateHierarchies.Find(InOutSkeletonHash.GetValue()))
		{
			if (TemplateHierarchy->Identity.Equals(InOutIdentity.GetValue()))
			{
				if (--TemplateHierarchy->RefCount <= 0)
				{
					// Dropping the template only releases this rig's copy source. Hierarchies that copied
					// from it keep the shared topology alive through their own TSharedPtr.
					TemplateHierarchies.Remove(InOutSkeletonHash.GetValue());
				}
			}
		}
	}

	InOutSkeletonHash.Reset();
	InOutIdentity.Reset();
	bInOutHoldsReference = false;
}

void UFKControlRig::ResetTemplateHierarchies()
{
	UE::TScopeLock ScopeLock(GetTemplateHierarchyLock());
	GetTemplateHierarchies().Reset();
}


FTransactionallySafeCriticalSection& UFKControlRig::GetTemplateHierarchyLock()
{
	static FTransactionallySafeCriticalSection TemplateHierarchyLock;
	return TemplateHierarchyLock;
}

TMap<uint32, UFKControlRig::FTemplateHierarchy>& UFKControlRig::GetTemplateHierarchies()
{
	static TMap<uint32, FTemplateHierarchy> TemplateHierarchies;
	return TemplateHierarchies;
}

bool UFKControlRig::FTemplateHierarchyIdentity::Equals(const FTemplateHierarchyIdentity& InOther, bool bLogInfo) const
{
	if (bLogInfo)
	{
		const FString SkeletonPathA = SkeletonPath.ToString();
		const FString SkeletonPathB = InOther.SkeletonPath.ToString();
		UE_LOGF(
			LogControlRig,
			Display,
			"FKControlRig: Comparing Template Hierarchy Skeletons '%ls' and '%ls'",
			*SkeletonPathA,
			*SkeletonPathB
		);
	}

	if (bImportBones != InOther.bImportBones)
	{
		if (bLogInfo)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: bImportBones differs (%d vs %d)",
				bImportBones ? 1 : 0,
				InOther.bImportBones ? 1 : 0
			);
		}
		return false;
	}
	if (bImportCurveElements != InOther.bImportCurveElements)
	{
		if (bLogInfo)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: bImportCurveElements differs (%d vs %d)",
				bImportCurveElements ? 1 : 0,
				InOther.bImportCurveElements ? 1 : 0
			);
		}
		return false;
	}
	if (bGenerateBoneControls != InOther.bGenerateBoneControls)
	{
		if (bLogInfo)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: bGenerateBoneControls differs (%d vs %d)",
				bGenerateBoneControls ? 1 : 0,
				InOther.bGenerateBoneControls ? 1 : 0
			);
		}
		return false;
	}
	if (bGenerateCurveControls != InOther.bGenerateCurveControls)
	{
		if (bLogInfo)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: bGenerateCurveControls differs (%d vs %d)",
				bGenerateCurveControls ? 1 : 0,
				InOther.bGenerateCurveControls ? 1 : 0
			);
		}
		return false;
	}
	if (bImportCurves != InOther.bImportCurves)
	{
		if (bLogInfo)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: bImportCurves differs (%d vs %d)",
				bImportCurves ? 1 : 0,
				InOther.bImportCurves ? 1 : 0
			);
		}
		return false;
	}
	if (NumSkeletonBones != InOther.NumSkeletonBones)
	{
		if (bLogInfo)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: NumSkeletonBones differs (%d vs %d)",
				NumSkeletonBones,
				InOther.NumSkeletonBones
			);
		}
		return false;
	}
	if (NumSkeletonCurves != InOther.NumSkeletonCurves)
	{
		if (bLogInfo)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: NumSkeletonCurves differs (%d vs %d)",
				NumSkeletonCurves,
				InOther.NumSkeletonCurves
			);
		}
		return false;
	}
	if (NumRequestedBoneNames != InOther.NumRequestedBoneNames)
	{
		if (bLogInfo)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: NumRequestedBoneNames differs (%d vs %d)",
				NumRequestedBoneNames,
				InOther.NumRequestedBoneNames
			);
		}
		return false;
	}
	if (NumRequestedCurveNames != InOther.NumRequestedCurveNames)
	{
		if (bLogInfo)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: NumRequestedCurveNames differs (%d vs %d)",
				NumRequestedCurveNames,
				InOther.NumRequestedCurveNames
			);
		}
		return false;
	}

	if (Skeleton.IsValid() != InOther.Skeleton.IsValid())
	{
		const bool bEquals = SkeletonPath == InOther.SkeletonPath;
		if (bLogInfo && !bEquals)
		{
			UE_LOGF(
				LogControlRig,
				Display,
				"FKControlRig: Comparing Template Hierarchy Skeletons: one skeleton was collected, comparing asset paths instead ('%ls' vs '%ls').",
				*SkeletonPath.ToString(),
				*InOther.SkeletonPath.ToString()
			);
		}
		return bEquals;
	}
	
	const USkeleton* SkeletonA = Skeleton.Get();
	const USkeleton* SkeletonB = InOther.Skeleton.Get();

	// this is also true for both being nullptr
	if (SkeletonA == SkeletonB)
	{
		return true;
	}
	if (SkeletonPath == InOther.SkeletonPath)
	{
		return true;
	}

	check(SkeletonA && SkeletonB);
	
	// the checks below are only going to trigger if we have matching skeletons
	// and hashes between multiple assets.
	if (bImportBones)
	{
		const FReferenceSkeleton& ReferenceA = SkeletonA->GetReferenceSkeleton();
		const FReferenceSkeleton& ReferenceB = SkeletonB->GetReferenceSkeleton();
		if (ReferenceA.GetNum() != ReferenceB.GetNum())
		{
			if (bLogInfo)
			{
				UE_LOGF(
					LogControlRig,
					Display,
					"FKControlRig: Comparing Template Hierarchy Skeletons: Number of bones differs."
				);
			}
			return false;
		}

		for (int32 BoneIndex = 0; BoneIndex < ReferenceA.GetNum(); BoneIndex++)
		{
			if (ReferenceA.GetBoneName(BoneIndex) != ReferenceB.GetBoneName(BoneIndex))
			{
				if (bLogInfo)
				{
					UE_LOGF(
						LogControlRig,
						Display,
						"FKControlRig: Comparing Template Hierarchy Skeletons: Bone[%d] names differ: '%ls' vs '%ls'.",
						BoneIndex,
						*ReferenceA.GetBoneName(BoneIndex).ToString(),
						*ReferenceB.GetBoneName(BoneIndex).ToString()
					);
				}
				return false;
			}
			if (ReferenceA.GetParentIndex(BoneIndex) != ReferenceB.GetParentIndex(BoneIndex))
			{
				if (bLogInfo)
				{
					UE_LOGF(
						LogControlRig,
						Display,
						"FKControlRig: Comparing Template Hierarchy Skeletons: Bone[%d] parents differ: %d vs %d.",
						BoneIndex,
						ReferenceA.GetParentIndex(BoneIndex),
						ReferenceB.GetParentIndex(BoneIndex)
					);
				}
				return false;
			}
		
			const FTransform& PoseA = ReferenceA.GetRefBonePose()[BoneIndex];
			const FRotator RotatorA = PoseA.Rotator();
			const FTransform& PoseB = ReferenceB.GetRefBonePose()[BoneIndex];
			const FRotator RotatorB = PoseB.Rotator();
			if (FMath::RoundToInt32(PoseA.GetLocation().X * 10000.f) != FMath::RoundToInt32(PoseB.GetLocation().X * 10000.f) ||  
				FMath::RoundToInt32(PoseA.GetLocation().Y * 10000.f) != FMath::RoundToInt32(PoseB.GetLocation().Y * 10000.f) ||  
				FMath::RoundToInt32(PoseA.GetLocation().Z * 10000.f) != FMath::RoundToInt32(PoseB.GetLocation().Z * 10000.f) ||  
				FMath::RoundToInt32(RotatorA.Pitch * 10000.f) != FMath::RoundToInt32(RotatorB.Pitch * 10000.f) ||  
				FMath::RoundToInt32(RotatorA.Yaw * 10000.f) != FMath::RoundToInt32(RotatorB.Yaw * 10000.f) ||  
				FMath::RoundToInt32(RotatorA.Roll * 10000.f) != FMath::RoundToInt32(RotatorB.Roll * 10000.f) ||  
				FMath::RoundToInt32(PoseA.GetScale3D().X * 10000.f) != FMath::RoundToInt32(PoseB.GetScale3D().X * 10000.f) ||  
				FMath::RoundToInt32(PoseA.GetScale3D().Y * 10000.f) != FMath::RoundToInt32(PoseB.GetScale3D().Y * 10000.f) ||  
				FMath::RoundToInt32(PoseA.GetScale3D().Z * 10000.f) != FMath::RoundToInt32(PoseB.GetScale3D().Z * 10000.f))
			{
				if (bLogInfo)
				{
					UE_LOGF(
						LogControlRig,
						Display,
						"FKControlRig: Comparing Template Hierarchy Skeletons: Bone[%d] poses differ: '%ls' vs '%ls'.",
						BoneIndex,
						*PoseA.ToString(),
						*PoseB.ToString()
					);
				}
				return false;
			}
		}
	}

	// Gated exactly as the hash's curve contribution: when curves are not imported, curve metadata
	// cannot reach the built hierarchy, so a difference there is not a difference in identity.
	if (bImportCurves)
	{
		if (SkeletonA->GetNumCurveMetaData() != SkeletonB->GetNumCurveMetaData())
		{
			return false;
		}

		TArray<FName> SkeletonCurveNamesA;
		SkeletonCurveNamesA.Reserve(SkeletonA->GetNumCurveMetaData());
		SkeletonA->ForEachCurveMetaData([&SkeletonCurveNamesA](const FName& InCurveName, const FCurveMetaData&)
		{
			SkeletonCurveNamesA.Add(InCurveName);
		});

		TArray<FName> SkeletonCurveNamesB;
		SkeletonCurveNamesB.Reserve(SkeletonB->GetNumCurveMetaData());
		SkeletonB->ForEachCurveMetaData([&SkeletonCurveNamesB](const FName& InCurveName, const FCurveMetaData&)
		{
			SkeletonCurveNamesB.Add(InCurveName);
		});

		const TSet<FName> SkeletonCurveSetA(SkeletonCurveNamesA);
		const TSet<FName> SkeletonCurveSetB(SkeletonCurveNamesB);
		if (!SkeletonCurveSetA.Includes(SkeletonCurveSetB))
		{
			return false;
		}
	}
	
	return true;
}

void UFKControlRig::SetControlOffsetsFromBoneInitials()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::SetControlOffsetsFromBoneInitials);
	URigHierarchy* Hierarchy = GetHierarchy();

	// we don't need to use traverse - we only care about the bones.
	// they are in the right order since they've been imported. 
	Hierarchy->ForEach<FRigBoneElement>([&](FRigBoneElement* InBoneElement) -> bool
	{
		const FName BoneName = InBoneElement->GetFName();
		const FName ControlName = GetControlName(BoneName, InBoneElement->GetType());

		FRigControlElement* ControlElement = Hierarchy->Find<FRigControlElement>(FRigElementKey(ControlName, ERigElementType::Control));
		if(ControlElement == nullptr)
		{
			// return true to continue for the other elements
			return true;
		}
			
		const FRigElementKey ParentKey = Hierarchy->GetFirstParent(InBoneElement->GetKey());

		FTransform OffsetTransform;
		if (ParentKey.IsValid())
		{
			FTransform GlobalTransform = Hierarchy->GetGlobalTransformByIndex(InBoneElement->GetIndex(), true);
			FTransform ParentTransform = Hierarchy->GetGlobalTransform(ParentKey, true);
			OffsetTransform = GlobalTransform.GetRelativeTransform(ParentTransform);
		}
		else
		{
			OffsetTransform = Hierarchy->GetLocalTransformByIndex(InBoneElement->GetIndex(), true);
		}

		OffsetTransform.NormalizeRotation();

		Hierarchy->SetControlOffsetTransform(ControlElement, OffsetTransform, ERigTransformType::InitialLocal, false, false, true);

		return true;
	});
}

void UFKControlRig::RefreshActiveControls()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(UFKControlRig::RefreshActiveControls);
	if (const URigHierarchy* Hierarchy = GetHierarchy())
	{
		const int32 NumControls = Hierarchy->Num();
		if (IsControlActive.Num() != NumControls)
		{
			IsControlActive.Empty(NumControls);
			IsControlActive.SetNum(NumControls);
			for (bool& bIsActive : IsControlActive)
			{
				bIsActive = true;
			}
		}
	}
}

void UFKControlRig::CreateRigElements(const USkeletalMesh* InReferenceMesh)
{
	if (InReferenceMesh)
	{
		const USkeleton* Skeleton = InReferenceMesh->GetSkeleton();
		CreateRigElements(InReferenceMesh->GetRefSkeleton(), Skeleton);
	}
}

void UFKControlRig::SetApplyMode(EControlRigFKRigExecuteMode InMode)
{
	if (ApplyMode == InMode)
	{
		return;
	}
	
	ApplyMode = InMode;

	if (URigHierarchy* Hierarchy = GetHierarchy())
	{
		if (ApplyMode == EControlRigFKRigExecuteMode::Additive)
		{
			FRigControlModifiedContext Context;
			Context.SetKey = EControlRigSetKey::Never;
			const bool bSetupUndo = false;

			Hierarchy->ForEach<FRigControlElement>([&](FRigControlElement* ControlElement) -> bool
			{
				const FControlSettingsTopology& TopologyControlSettings = Hierarchy->GetControlSettingsTopology(ControlElement);
				if (TopologyControlSettings.ControlType == ERigControlType::EulerTransform)
				{
					SetControlValue<FEulerTransform>(ControlElement->GetFName(), FEulerTransform::Identity, true, Context, bSetupUndo);
				}
				else if (TopologyControlSettings.ControlType == ERigControlType::Float)
				{
					SetControlValue<float>(ControlElement->GetFName(), 0.f, true, Context, bSetupUndo);
				}

				return true;
			});
		}
		else
		{
			FRigControlModifiedContext Context;
			Context.SetKey = EControlRigSetKey::Never;
			const bool bSetupUndo = false;

			Hierarchy->ForEach<FRigControlElement>([&](FRigControlElement* ControlElement) -> bool
			{
				const FControlSettingsTopology& TopologyControlSettings = Hierarchy->GetControlSettingsTopology(ControlElement);
				if (TopologyControlSettings.ControlType == ERigControlType::EulerTransform)
				{
					const FRigControlValue::FEulerTransform_Float InitValue =
						GetHierarchy()->GetControlValue(ControlElement, ERigControlValueType::Initial).Get<FRigControlValue::FEulerTransform_Float>();
					SetControlValue<FRigControlValue::FEulerTransform_Float>(ControlElement->GetFName(), InitValue, true, Context, bSetupUndo);
				}
				else if (TopologyControlSettings.ControlType == ERigControlType::Float)
				{
					const float InitValue = GetHierarchy()->GetControlValue(ControlElement, ERigControlValueType::Initial).Get<float>();
					SetControlValue<float>(ControlElement->GetFName(), InitValue, true, Context, bSetupUndo);
				}

				return true;
			});
		}
	}
}

void UFKControlRig::ToggleApplyMode()
{
	EControlRigFKRigExecuteMode ModeToApply = ApplyMode;
	if (ApplyMode == EControlRigFKRigExecuteMode::Additive)
	{
		ModeToApply = CachedToggleApplyMode;
	}
	else
	{
		CachedToggleApplyMode = ApplyMode;
		ModeToApply = EControlRigFKRigExecuteMode::Additive;
	}
	SetApplyMode(ModeToApply);
}

#undef LOCTEXT_NAMESPACE



