// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CrossRig/RigMapperRigDescriptorBuilder.h"

#include "Animation/AnimCurveMetadata.h"
#include "Animation/Skeleton.h"
#include "ControlRigEditorAsset.h"
#include "ControlRigRuntimeAsset.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigHierarchyDefines.h"
#include "Rigs/RigHierarchyElements.h"

namespace UE::RigMapper::CrossRig::Private
{
	/**
	 * Channel suffixes, matching the vocabulary RigMapper already parses in GetChannelIndexFromCurveName:
	 * a leading t, r or s selects Location, Rotation or Scale, and the trailing axis letter selects the
	 * component.
	 */
	static const TCHAR* TranslateChannelSuffixes[] = { TEXT(".tx"), TEXT(".ty"), TEXT(".tz") };
	static const TCHAR* RotateChannelSuffixes[] = { TEXT(".rx"), TEXT(".ry"), TEXT(".rz") };
	static const TCHAR* ScaleChannelSuffixes[] = { TEXT(".sx"), TEXT(".sy"), TEXT(".sz") };

	static void AppendSuffixed(const FString& InControlName, const TCHAR* const* InSuffixes, int32 InCount, TArray<FString>& OutChannelNames)
	{
		for (int32 SuffixIndex = 0; SuffixIndex < InCount; ++SuffixIndex)
		{
			OutChannelNames.Add(InControlName + InSuffixes[SuffixIndex]);
		}
	}

	/**
	 * Add an element only if this exact name and source pair has not been seen.
	 *
	 * Deduplication is by name AND source, matching FRigMapperRigElement's identity: the same name
	 * legitimately appears as both a bone and a control, and collapsing those would lose the drivable one
	 * or the non-drivable one depending on gather order. Within a single source, a duplicate name is
	 * genuinely redundant - a skeleton curve and a mesh curve of the same name are the same curve.
	 */
	static void AddUniqueElement(
		const FString& InName,
		ERigMapperRigElementSource InSource,
		TArray<FRigMapperRigElement>& OutElements,
		FRigMapperNameSet& InOutSeenNames)
	{
		if (InName.IsEmpty())
		{
			return;
		}

		/**
		 * FRigMapperNameSet, not TSet<FString>, and the distinction is load-bearing: a bare TSet<FString>
		 * compares case-insensitively, so two genuinely distinct curves differing only in casing would
		 * collapse here and one would be silently dropped from the descriptor entirely. These names leave
		 * the engine as text, where casing is significant.
		 */
		const FString SeenKey = FString::Printf(TEXT("%d|%s"), static_cast<int32>(InSource), *InName);
		if (InOutSeenNames.Contains(SeenKey))
		{
			return;
		}

		InOutSeenNames.Add(SeenKey);
		OutElements.Add(FRigMapperRigElement(InName, InSource));
	}
}

void FRigMapperRigDescriptorBuilder::AppendControlChannelNames(
	const FString& InControlName,
	ERigControlType InControlType,
	TArray<FString>& OutChannelNames)
{
	using namespace UE::RigMapper::CrossRig::Private;

	switch (InControlType)
	{
	case ERigControlType::Bool:
	case ERigControlType::Float:
	case ERigControlType::Integer:
	case ERigControlType::ScaleFloat:
		// Single-channel controls are addressed by their bare name, with no suffix.
		OutChannelNames.Add(InControlName);
		break;

	case ERigControlType::Vector2D:
		// Two translate channels. Directly evidenced by shipping MetaHuman definitions
		// ("CTRL_L_eye.tx" / "CTRL_L_eye.ty").
		AppendSuffixed(InControlName, TranslateChannelSuffixes, 2, OutChannelNames);
		break;

	case ERigControlType::Position:
		AppendSuffixed(InControlName, TranslateChannelSuffixes, 3, OutChannelNames);
		break;

	case ERigControlType::Rotator:
		AppendSuffixed(InControlName, RotateChannelSuffixes, 3, OutChannelNames);
		break;

	case ERigControlType::Scale:
		AppendSuffixed(InControlName, ScaleChannelSuffixes, 3, OutChannelNames);
		break;

	case ERigControlType::TransformNoScale:
		AppendSuffixed(InControlName, TranslateChannelSuffixes, 3, OutChannelNames);
		AppendSuffixed(InControlName, RotateChannelSuffixes, 3, OutChannelNames);
		break;

	case ERigControlType::Transform:
	case ERigControlType::EulerTransform:
		AppendSuffixed(InControlName, TranslateChannelSuffixes, 3, OutChannelNames);
		AppendSuffixed(InControlName, RotateChannelSuffixes, 3, OutChannelNames);
		AppendSuffixed(InControlName, ScaleChannelSuffixes, 3, OutChannelNames);
		break;

	default:
		// An unrecognized control type still contributes its bare name rather than vanishing, so a new
		// engine control type degrades to "one channel" instead of silently dropping out of the rig.
		OutChannelNames.Add(InControlName);
		break;
	}
}

void FRigMapperRigDescriptorBuilder::AppendSkeletonCurves(
	USkeletalMesh& InSkeletalMesh,
	TArray<FRigMapperRigElement>& OutElements,
	FRigMapperNameSet& InOutSeenNames)
{
	using namespace UE::RigMapper::CrossRig::Private;

	USkeleton* Skeleton = InSkeletalMesh.GetSkeleton();
	if (!Skeleton)
	{
		return;
	}

	if (UAnimCurveMetaData* SkeletonCurveData = Skeleton->GetAssetUserData<UAnimCurveMetaData>())
	{
		SkeletonCurveData->ForEachCurveMetaData(
			[&OutElements, &InOutSeenNames](const FName& InCurveName, const FCurveMetaData& InMetaData)
			{
				AddUniqueElement(InCurveName.ToString(), ERigMapperRigElementSource::SkeletonCurve, OutElements, InOutSeenNames);
			});
	}
}

void FRigMapperRigDescriptorBuilder::AppendMeshCurves(
	USkeletalMesh& InSkeletalMesh,
	TArray<FRigMapperRigElement>& OutElements,
	FRigMapperNameSet& InOutSeenNames)
{
	using namespace UE::RigMapper::CrossRig::Private;

	if (UAnimCurveMetaData* MeshCurveData = InSkeletalMesh.GetAssetUserData<UAnimCurveMetaData>())
	{
		MeshCurveData->ForEachCurveMetaData(
			[&OutElements, &InOutSeenNames](const FName& InCurveName, const FCurveMetaData& InMetaData)
			{
				AddUniqueElement(InCurveName.ToString(), ERigMapperRigElementSource::MeshCurve, OutElements, InOutSeenNames);
			});
	}
}

const URigHierarchy* FRigMapperRigDescriptorBuilder::GetDefaultRigHierarchy(USkeletalMesh& InSkeletalMesh)
{
	UObject* DefaultAnimatingRig = InSkeletalMesh.GetDefaultAnimatingRig().LoadSynchronous();
	if (!DefaultAnimatingRig)
	{
		return nullptr;
	}

	// The default animating rig is a Control Rig Blueprint, a Blueprint Independent editor asset, or a runtime asset.
	const URigHierarchy* Hierarchy = nullptr;
	if (DefaultAnimatingRig->Implements<UControlRigEditorAssetInterface>())
	{
		Hierarchy = FControlRigAssetInterfacePtr(DefaultAnimatingRig)->GetHierarchy();
	}
	else if (DefaultAnimatingRig->Implements<UControlRigRuntimeAssetInterface>())
	{
		Hierarchy = TScriptInterface<IControlRigRuntimeAssetInterface>(DefaultAnimatingRig)->GetHierarchy();
	}
	return Hierarchy;
}

void FRigMapperRigDescriptorBuilder::AppendControlRigElements(
	USkeletalMesh& InSkeletalMesh,
	TArray<FRigMapperRigElement>& OutElements,
	FRigMapperNameSet& InOutSeenNames)
{
	using namespace UE::RigMapper::CrossRig::Private;

	const URigHierarchy* Hierarchy = GetDefaultRigHierarchy(InSkeletalMesh);
	if (!Hierarchy)
	{
		return;
	}

	for (const FRigControlElement* Control : Hierarchy->GetControlElements())
	{
		if (!Control)
		{
			continue;
		}

		/**
		 * Only animatable controls can carry the curve data a definition reads or writes. Uses the
		 * hierarchy's own predicate rather than testing ERigControlAnimationType, so this stays correct if
		 * a future animation type is added: it admits AnimationControl and AnimationChannel, and excludes
		 * ProxyControl (driven by other controls, not keyable) and VisualCue (feedback only).
		 */
		if (!Hierarchy->IsAnimatable(Control))
		{
			continue;
		}

		TArray<FString> ChannelNames;
		AppendControlChannelNames(Control->GetFName().ToString(), Hierarchy->GetControlType(Control), ChannelNames);

		for (const FString& ChannelName : ChannelNames)
		{
			AddUniqueElement(ChannelName, ERigMapperRigElementSource::ControlRigControl, OutElements, InOutSeenNames);
		}
	}

	for (const FRigCurveElement* Curve : Hierarchy->GetCurveElements())
	{
		if (Curve)
		{
			AddUniqueElement(Curve->GetFName().ToString(), ERigMapperRigElementSource::ControlRigCurve, OutElements, InOutSeenNames);
		}
	}
}

void FRigMapperRigDescriptorBuilder::AppendBones(USkeletalMesh& InSkeletalMesh, TArray<FRigMapperRigElement>& OutElements)
{
	// Straight from the reference skeleton rather than the ControlRig hierarchy: the mesh is the authority
	// on which bones exist, and a mesh need not have an animating rig at all.
	//
	// No deduplication against the curve sources here, because a bone that shares a name with a control is
	// a DIFFERENT element - that name collision is the whole reason FRigMapperRigElement carries a source.
	const FReferenceSkeleton& ReferenceSkeleton = InSkeletalMesh.GetRefSkeleton();

	OutElements.Reserve(OutElements.Num() + ReferenceSkeleton.GetNum());

	for (int32 BoneIndex = 0; BoneIndex < ReferenceSkeleton.GetNum(); ++BoneIndex)
	{
		OutElements.Add(FRigMapperRigElement(ReferenceSkeleton.GetBoneName(BoneIndex).ToString(), ERigMapperRigElementSource::Bone));
	}
}

FRigMapperRigDescriptor FRigMapperRigDescriptorBuilder::BuildDescriptor(USkeletalMesh* InSkeletalMesh)
{
	return BuildDescriptor(InSkeletalMesh, FOptions());
}

FRigMapperRigDescriptor FRigMapperRigDescriptorBuilder::BuildDescriptor(USkeletalMesh* InSkeletalMesh, const FOptions& InOptions)
{
	FRigMapperRigDescriptor Descriptor;

	if (!InSkeletalMesh)
	{
		return Descriptor;
	}

	Descriptor.SkeletalMesh = FSoftObjectPath(InSkeletalMesh);

	// Keyed by source and name together, so the same name from two different sources is kept.
	FRigMapperNameSet SeenNames;

	if (InOptions.bIncludeSkeletonCurves)
	{
		AppendSkeletonCurves(*InSkeletalMesh, Descriptor.Elements, SeenNames);
	}

	if (InOptions.bIncludeMeshCurves)
	{
		AppendMeshCurves(*InSkeletalMesh, Descriptor.Elements, SeenNames);
	}

	if (InOptions.bIncludeControlRigElements)
	{
		AppendControlRigElements(*InSkeletalMesh, Descriptor.Elements, SeenNames);
	}

	if (InOptions.bIncludeBones)
	{
		AppendBones(*InSkeletalMesh, Descriptor.Elements);
	}

	Descriptor.RecomputeElementListHash();

	return Descriptor;
}
