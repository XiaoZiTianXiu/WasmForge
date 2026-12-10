// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once
#include "ControlRig.h"
#include "Rigs/RigHierarchyController.h"
#include "Units/Hierarchy/RigUnit_SetTransform.h"
#include "Units/Hierarchy/RigUnit_SetCurveValue.h"
#include "Misc/TransactionallySafeCriticalSection.h"
#include "UObject/StrongObjectPtr.h"
#include "FKControlRig.generated.h"

#define UE_API CONTROLRIG_API

class USkeletalMesh;
class URigHierarchy;
struct FReferenceSkeleton;
struct FSmartNameMapping;
/** Structs used to specify which bones/curves/controls we should have active, since if all controls or active we can't passthrough some previous bone transform*/
struct FFKBoneCheckInfo
{
	FName BoneName;
	int32 BoneID;
	bool  bActive;
};

UENUM(Blueprintable)
enum class EControlRigFKRigExecuteMode: uint8
{
	/** Replaces the current pose */
	Replace,

	/** Applies the authored pose as an additive layer */
	Additive,

	/** Sets the current pose without the use of offset transforms */
	Direct,

	/** MAX - invalid */
	Max UMETA(Hidden),
};

/** Rig that allows override editing per joint */
UCLASS(MinimalAPI, NotBlueprintable, Meta = (DisplayName = "FK Control Rig"))
class UFKControlRig : public UControlRig
{
	GENERATED_UCLASS_BODY()

public: 

	// BEGIN UObject interface
	UE_API virtual void BeginDestroy() override;
	// END UObject interface

	// BEGIN ControlRig
	UE_API virtual void Initialize(bool bInitRigUnits = true) override;
	virtual void InitializeVMs(bool bRequestInit = true) override { URigVMHost::Initialize(bRequestInit); }
	virtual bool InitializeVMs(const FName& InEventName) override { return URigVMHost::InitializeVM(InEventName); }
	virtual void InitializeVMsFromCDO() override { URigVMHost::InitializeFromCDO(); }
	virtual void RequestInitVMs() override { URigVMHost::RequestInit(); }
	UE_API virtual bool Execute_Internal(const FName& InEventName) override;
	UE_API virtual void SetBoneInitialTransformsFromSkeletalMeshComponent(USkeletalMeshComponent* InSkelMeshComp, bool bUseAnimInstance = false) override;
	UE_API virtual void SelectControl(const FName& InControlName, bool bSelect = true, bool bSetupUndo = false) override;
	UE_API virtual bool IsControlSelected(const FName& InControlName) const override;
	// END ControlRig

	// utility function to generate a valid control element name
	static UE_API FName GetControlName(const FName& InName, const ERigElementType& InType);
	// utility function to generate a target element name for control
	static UE_API FName GetControlTargetName(const FName& InName, const ERigElementType& InType);
	// Maps the name of a bone or curve onto the name of the control element driving it.
	UE_API FName ResolveControlName(const FName& InName) const;

	UE_API TArray<FName> GetControlNames();
	UE_API bool GetControlActive(int32 Index) const;
	UE_API void SetControlActive(int32 Index, bool bActive);
	UE_API void SetControlActive(const TArray<FFKBoneCheckInfo>& InBoneChecks);

	UE_API void SetApplyMode(EControlRigFKRigExecuteMode InMode);
	UE_API void ToggleApplyMode();
	bool CanToggleApplyMode() const { return true; }
	bool IsAdditive() const override { return ApplyMode == EControlRigFKRigExecuteMode::Additive; }
	EControlRigFKRigExecuteMode GetApplyMode() const { return ApplyMode; }

	// Ensures that controls mask is updated according to contained ControlRig (control) elements
	UE_API void RefreshActiveControls();

	/**
	 * Selects which parts of the rig CreateRigElements builds.
	 *
	 * Everything defaults to on, which produces a complete FK rig. A caller that only wants some
	 * of it -- notably a data model that uses the hierarchy as an addressing scheme and adds its
	 * own controls as animation data arrives -- should turn the rest off rather than build the
	 * full rig and delete what it does not want.
	 *
	 * The four build steps are independent, but note that controls need their source elements:
	 * bone controls require bones, and curve controls require curve elements.
	 */
	struct FRigElementInitializationOptions
	{
		// Flag whether or not to import bone elements from the reference skeleton
		bool bImportBones = true;
		// Flag whether or not to import curve elements (from CurveNames, or the skeleton when bImportCurves is set)
		bool bImportCurveElements = true;
		// Flag whether or not to generate a transform control for bones
		bool bGenerateBoneControls = true;
		// Flag whether or not to generate a float control for all curves in the hierarchy
		bool bGenerateCurveControls = true;

		// Flag whether or not to import all curves from SmartNameMapping
		bool bImportCurves = true;

		// Set of bone names to generate a transform control for
		TArray<FName> BoneNames;
		// Set of curve names to generate a float control for (requires bImportCurves to be false)
		TArray<FName> CurveNames;
	};
	void SetInitializationOptions(const FRigElementInitializationOptions& Options) { InitializationOptions = Options; }

	/**
	 * Evicts every cached template, ignoring reference counts.
	 *
	 * Rigs that already copied from a template are unaffected -- they hold the shared topology
	 * themselves -- but rigs still holding a key will find it gone when they release, so the
	 * counts do not survive this. Intended for tests and shutdown, not steady-state eviction.
	 */
	static UE_API void ResetTemplateHierarchies();

private:

	/** Create RigElements - bone hierarchy and curves - from incoming skeleton */
	UE_API void CreateRigElements(const USkeletalMesh* InReferenceMesh);
	UE_API void CreateRigElements(const FReferenceSkeleton& InReferenceSkeleton, const USkeleton* InSkeleton);
	UE_API void SetControlOffsetsFromBoneInitials();

	struct FTemplateHierarchyIdentity
	{
		TWeakObjectPtr<const USkeleton> Skeleton;
		FSoftObjectPath SkeletonPath;
		bool bImportBones = false;
		bool bImportCurveElements = false;
		bool bGenerateBoneControls = false;
		bool bGenerateCurveControls = false;
		bool bImportCurves = false;
		int32 NumSkeletonBones = 0;
		int32 NumSkeletonCurves = 0;
		int32 NumRequestedBoneNames = 0;
		int32 NumRequestedCurveNames = 0;

		bool Equals(const FTemplateHierarchyIdentity& InOther, bool bLogInfo = false) const;
	};

	/**
	 * A cached hierarchy plus the number of rigs currently referencing it.
	 *
	 * The template is not itself the shared topology -- it is the source each rig copies from, and
	 * a copy takes a topology reference that outlives this entry. RefCount therefore tracks rigs
	 * that may still be sharing, not the topology refcount, which URigHierarchy owns.
	 */
	struct FTemplateHierarchy
	{
		TStrongObjectPtr<URigHierarchy> Hierarchy;
		FTemplateHierarchyIdentity Identity;
		int32 RefCount = 0;
	};

	/**
	 * Returns the template whose skeleton and initialization options hash to InSkeletonHash and
	 * takes a reference on it, or nullptr when none is cached.
	 *
	 * A hit is copied with URigHierarchy::CopyHierarchy, which shares the topology rather than
	 * rebuilding it element by element. The caller owns the returned reference until it calls
	 * ReleaseTemplateHierarchy.
	 */
	static UE_API URigHierarchy* AcquireTemplateHierarchy(uint32 InSkeletonHash, const FTemplateHierarchyIdentity& InIdentity);

	/**
	 * Caches a copy of InHierarchy as the template for InSkeletonHash and takes a reference on it,
	 * or references the existing template when another rig stored this key first.
	 *
	 * Always records InSkeletonHash in OutSkeletonHash so the self-hit path works, but sets
	 * OutHoldsReference false when the cache was full and nothing was stored.
	 */
	static UE_API void StoreTemplateHierarchy(uint32 InSkeletonHash, const FTemplateHierarchyIdentity& InIdentity, const URigHierarchy* InHierarchy, TOptional<uint32>& OutSkeletonHash, TOptional<FTemplateHierarchyIdentity>& OutIdentity, bool& OutHoldsReference);

	/** Drops the reference when one is held, evicting the template once no rig references it. Clears both. */
	static UE_API void ReleaseTemplateHierarchy(TOptional<uint32>& InOutSkeletonHash, TOptional<FTemplateHierarchyIdentity>& InOutIdentity, bool& bInOutHoldsReference);

	static UE_API FTransactionallySafeCriticalSection& GetTemplateHierarchyLock();
	static UE_API TMap<uint32, FTemplateHierarchy>& GetTemplateHierarchies();

	/**
	 * Bounds the template cache. One entry per distinct skeleton and option set.
	 */
	static constexpr int32 MaxTemplateHierarchies = 1024;

	/**
	 * Identity of the hierarchy this rig currently holds: a rebuild requesting this same key reuses
	 * what is already built instead of rebuilding. Released on any other rebuild, and on destruction.
	 */
	TOptional<uint32> TemplateHierarchyHash;
	TOptional<FTemplateHierarchyIdentity> TemplateHierarchyIdentity;

	/**
	 * Whether TemplateHierarchyHash also owns a reference in the template cache.
	 *
	 * False when the cache was full at store time -- the key is still tracked so the self-hit path
	 * works, but there is no entry to release, and decrementing one another rig later created for
	 * that same key would corrupt its count.
	 */
	bool bHoldsTemplateHierarchyReference = false;

	UPROPERTY()
	TArray<bool> IsControlActive;

	UPROPERTY()
	EControlRigFKRigExecuteMode ApplyMode;
	EControlRigFKRigExecuteMode CachedToggleApplyMode;

	FRigElementInitializationOptions InitializationOptions;
	friend class FControlRigInteractionTest;
};

#undef UE_API
