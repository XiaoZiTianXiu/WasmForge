// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "CrossRig/RigMapperCrossRigTypes.h"

#define UE_API RIGMAPPEREDITOR_API

class URigHierarchy;
class USkeletalMesh;
enum class ERigControlType : uint8;

/**
 * FRigMapperRigDescriptorBuilder
 *
 * Builds an FRigMapperRigDescriptor from a SkeletalMesh, headlessly.
 *
 * The existing curve gathering (OpenImportCurvesDialogue in RigMapperEditorModule.cpp, behind the
 * "Populate from Mesh" toolbar buttons) is not reusable here for two reasons: it is a modal-dialog
 * function that cannot be called without UI, and it only gathers ERigControlType::Float controls and
 * curve elements. Float-only would miss nearly all body controls, which are Transform/EulerTransform/
 * Vector2D/Position/Rotator/Scale types - this builder expands every animatable control type into one
 * element per channel.
 */
class FRigMapperRigDescriptorBuilder
{
public:
	struct FOptions
	{
		bool bIncludeSkeletonCurves = true;
		bool bIncludeMeshCurves = true;
		bool bIncludeControlRigElements = true;
		bool bIncludeBones = true;
	};

	/**
	 * Gathers every drivable element on a mesh.
	 *
	 * @param InSkeletalMesh Mesh to describe. Null returns an invalid (SkeletalMesh unset) descriptor.
	 * @param InOptions      Which element sources to gather.
	 */
	static UE_API FRigMapperRigDescriptor BuildDescriptor(USkeletalMesh* InSkeletalMesh, const FOptions& InOptions);

	/**
	 * As above, gathering every source.
	 *
	 * A separate overload rather than a defaulted `= FOptions()` argument: a default argument that
	 * constructs a nested type is evaluated inside the enclosing class definition, where FOptions'
	 * default member initializers are not yet usable. MSVC accepts it; Clang rejects it, so the
	 * defaulted form fails to compile on Mac.
	 */
	static UE_API FRigMapperRigDescriptor BuildDescriptor(USkeletalMesh* InSkeletalMesh);

	/**
	 * Expand one control into its per-channel element names.
	 *
	 * Verified against RigMapper's own GetChannelIndexFromCurveName (RigMapperEditorSubsystem.cpp): a
	 * multi-channel control decomposes to "<ControlName>.tx/ty/tz/rx/ry/rz/sx/sy/sz", one name per
	 * channel; a single-channel control (Bool, Integer, Float, ScaleFloat) contributes its bare name.
	 * Vector2D's two-channel translate form is directly evidenced in shipping definitions
	 * (MHH_CDH.json: "CTRL_L_eye.tx", "CTRL_L_eye.ty").
	 *
	 * NOT directly evidenced: no shipping RigMapperDefinition in this project drives a body rig yet, so
	 * the Position/Rotator/Scale/Transform/EulerTransform decompositions below are inferred by extending
	 * the same verified suffix vocabulary, not confirmed against a real body export. Re-check this
	 * against a real body ControlRig curve export before trusting it for a solver run.
	 */
	static UE_API void AppendControlChannelNames(const FString& InControlName, ERigControlType InControlType, TArray<FString>& OutChannelNames);

	/**
	 * @returns the hierarchy of the mesh's default animating rig, loading it synchronously, or nullptr when the mesh has
	 * none, it fails to load, or it provides no hierarchy. BuildDescriptor lists no Control Rig elements in those cases.
	 */
	static UE_API const URigHierarchy* GetDefaultRigHierarchy(USkeletalMesh& InSkeletalMesh);

private:
	// InOutSeenNames is an FRigMapperNameSet rather than a TSet<FString> because dedup here must be
	// case-SENSITIVE - a bare TSet<FString> would collapse two curves differing only in casing and drop
	// one of them. See AddUniqueElement and FRigMapperNameKeyFuncs.
	static void AppendSkeletonCurves(USkeletalMesh& InSkeletalMesh, TArray<FRigMapperRigElement>& OutElements, FRigMapperNameSet& InOutSeenNames);
	static void AppendMeshCurves(USkeletalMesh& InSkeletalMesh, TArray<FRigMapperRigElement>& OutElements, FRigMapperNameSet& InOutSeenNames);
	static void AppendControlRigElements(USkeletalMesh& InSkeletalMesh, TArray<FRigMapperRigElement>& OutElements, FRigMapperNameSet& InOutSeenNames);
	static void AppendBones(USkeletalMesh& InSkeletalMesh, TArray<FRigMapperRigElement>& OutElements);
};

#undef UE_API
