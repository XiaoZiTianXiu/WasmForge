// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
/**
*  Data To Store and Apply the Control Rig Pose
*/

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "TransformNoScale.h"
#include "Engine/SkeletalMesh.h"
#include "ControlRigToolAsset.h"
#include "Tools/ControlRigPoseMirrorTable.h"
#include "Rigs/RigControlHierarchy.h"
#include "ControlRigPose.generated.h"

#define UE_API CONTROLRIG_API

class UControlRig;
/**
* The Data Stored For Each Control in A Pose.
*/
USTRUCT(BlueprintType)
struct FRigControlCopy
{
	GENERATED_BODY()

		FRigControlCopy()
		: Name(NAME_None)
		, ControlType(ERigControlType::Transform)
		, ParentKey()
		, Value()
		, OffsetTransform(FTransform::Identity)
		, ParentTransform(FTransform::Identity)
		, LocalTransform(FTransform::Identity)
		, GlobalTransform(FTransform::Identity)

	{
	}

	FRigControlCopy(FRigControlElement* InControlElement, URigHierarchy* InHierarchy, bool bGetValues = true)
	{
		Name = InControlElement->GetFName();
		ControlType = InHierarchy->GetControlType(InControlElement);
		if (bGetValues)
		{
			Value = InHierarchy->GetControlValue(InControlElement, ERigControlValueType::Current);
			ParentKey = InHierarchy->GetFirstParent(InControlElement->GetKey());
			OffsetTransform = InHierarchy->GetControlOffsetTransform(InControlElement, ERigTransformType::CurrentLocal);

			ParentTransform = InHierarchy->GetParentTransform(InControlElement, ERigTransformType::CurrentGlobal);
			LocalTransform = InHierarchy->GetTransform(InControlElement, ERigTransformType::CurrentLocal);
			GlobalTransform = InHierarchy->GetTransform(InControlElement, ERigTransformType::CurrentGlobal);
		}
	}

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Names")
	FName Name;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Type")
	ERigControlType ControlType;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Names")
	FRigElementKey ParentKey;

	UPROPERTY()
	FRigControlValue Value;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Transforms")
	FTransform OffsetTransform;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Transforms")
	FTransform ParentTransform;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Transforms")
	FTransform LocalTransform;

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Transforms")
	FTransform GlobalTransform;

};

/**
* Optional context for FControlRigControlPose::PastePoseInternal, used by the editor pose controller to
* paste at a specific time and key only specific channels (e.g. mirroring on selected keys). Left at its
* defaults it reproduces the legacy paste exactly: current time, all transform channels, per-call mirror table.
*/
struct FControlRigPastePoseContext
{
	/** Time in seconds to write keys at. FLT_MAX means "use the current sequencer time" (legacy behavior). */
	float LocalTimeSeconds = FLT_MAX;

	/**
	* When non-null, the paste is restricted to the controls in this map and each control keys only the
	* listed channels. When null, the legacy rule applies: selected controls paste with the full mask.
	*/
	const TMap<FName, EControlRigContextChannelToKey>* ChannelMask = nullptr;

	/**
	* Explicit set of controls to paste onto, overriding the default "paste onto the rig's currently selected
	* controls" rule. Only consulted when ChannelMask is null. A non-null empty set pastes the entire pose (every
	* control present in the pose); a non-null non-empty set pastes only the named controls; null keeps the legacy
	* rule (only the controls the rig currently has selected).
	*/
	const TSet<FName>* SelectedControls = nullptr;

	/** When non-null, shared across a multi-pose paste instead of building a per-call local mirror table. */
	FControlRigPoseMirrorTable* SharedMirrorTable = nullptr;

	/**
	* When true, control values are applied with EControlRigSetKey::Never - no per-control auto-key fan-out and no
	* forced additive solve. The caller is expected to key separately (e.g. one batched pass). Overrides bDoKey.
	*/
	bool bSuppressAutoKey = false;

	/** When true, control values are set with undo (the hierarchy's transform undo stack). */
	bool bSetupUndo = false;
};

/** Per-local-axis value flip signs (+1/-1) that mirroring applies to a control's translation, rotation and scale channels. */
struct FControlRigMirrorChannelSigns
{
	FVector Translation = FVector::OneVector;
	FVector Rotation = FVector::OneVector; // euler XYZ
	FVector Scale = FVector::OneVector;
};

/**
* Computes the per-axis value flip signs the pose mirror applies to ControlName - the matched-pair factors when a
* mirror match exists, otherwise the mirror-axis reflection. Scalar/Vector2D controls are not spatially mirrored
* (their values are copied), so their signs are all +1. Used to optionally flip copied key tangents when mirroring.
*/
UE_API FControlRigMirrorChannelSigns GetControlRigMirrorChannelSigns(UControlRig* ControlRig, const FName& ControlName);

/**
* The Data Stored For Each Pose and associated Functions to Store and Paste It
*/
USTRUCT(BlueprintType)
struct FControlRigControlPose
{
	GENERATED_USTRUCT_BODY()

	FControlRigControlPose() {};
	FControlRigControlPose(UControlRig* InControlRig, bool bUseAll)
	{
		SavePose(InControlRig, bUseAll);
	}
	~FControlRigControlPose() = default;

	/** Rebuilds CopyOfControlsNameToIndex from Other.CopyOfControls, so the copy holds a current cache even when Other does not. */
	FControlRigControlPose(const FControlRigControlPose& Other)
		: CopyOfControls(Other.CopyOfControls)
	{
		SetUpControlMap();
	}

	/** Rebuilds CopyOfControlsNameToIndex from Other.CopyOfControls, so this pose holds a current cache even when Other does not. */
	FControlRigControlPose& operator=(const FControlRigControlPose& Other)
	{
		CopyOfControls = Other.CopyOfControls;
		SetUpControlMap();

		return *this;
	}

	FControlRigControlPose(FControlRigControlPose&& Other) noexcept = default;
	FControlRigControlPose& operator=(FControlRigControlPose&& Other) noexcept = default;

	UE_API void SavePose(UControlRig* ControlRig, bool bUseAll, bool bSaveValues = true);
	/** Saves only the named controls (cheaper than bUseAll when mirroring a subset - avoids per-control space-switch evaluates for controls you don't need). */
	UE_API void SavePose(UControlRig* ControlRig, const TSet<FName>& InControlNames, bool bSaveValues = true);
	UE_API void PastePose(UControlRig* ControlRig, bool bDoKey, bool bDoMirror, const TSet<FName>* InSelectedControls = nullptr);
	UE_API void SetControlMirrorTransform(bool bDoLocalSpace, UControlRig* ControlRig, const FName& Name, bool bIsMatched,
		const FTransform& GlobalTrnnsform, const FTransform& LocalTransform, bool bNotify, const  FRigControlModifiedContext& Context, bool bSetupUndo);
	UE_API void PastePoseInternal(UControlRig* ControlRig, bool bDoKey, bool bDoMirror, const TArray<FRigControlCopy>& ControlsToPaste);
	UE_API void PastePoseInternal(UControlRig* ControlRig, bool bDoKey, bool bDoMirror, const TArray<FRigControlCopy>& ControlsToPaste, const FControlRigPastePoseContext& PasteContext);
	UE_API void BlendWithInitialPoses(FControlRigControlPose& InitialPose, UControlRig* ControlRig, bool bDoKey, bool bDoMirror, float BlendValue, bool bDoAdditive = false);

	UE_API bool ContainsName(const FName& Name) const;
	UE_API void ReplaceControlName(const FName& Name, const FName& NewName);
	UE_API TArray<FName> GetControlNames() const;

	/** Returns the index of the control named Name in CopyOfControls, or INDEX_NONE. Scans CopyOfControls when the cache entry for Name holds another index. */
	int32 FindControlIndex(const FName& Name) const;

	UE_API void SetUpControlMap();
	void PostSerialize(const FArchive& Ar);
	TArray<FRigControlCopy> GetPoses() const {return CopyOfControls;};

public:
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Controls")
	TArray<FRigControlCopy> CopyOfControls;

	//Cache of the Map, Used to make pasting faster.
	//A direct write to CopyOfControls leaves it out of date until SetUpControlMap runs, so read it through FindControlIndex.
	TMap<FName, int32>  CopyOfControlsNameToIndex;
};

template<>
struct TStructOpsTypeTraits<FControlRigControlPose> : public TStructOpsTypeTraitsBase2<FControlRigControlPose>
{
	enum
	{
		WithPostSerialize = true,
	};
};


/**
* An individual Pose made of Control Rig Controls
*/
UCLASS(MinimalAPI, BlueprintType)
class UControlRigPoseAsset : public UObject
{
	GENERATED_UCLASS_BODY()

public:

	//UOBJECT
	UE_API virtual void PostLoad() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/**
	* Replaces the stored pose with the current values of the Control Rig's animatable controls, stored in each control's default parent space.
	* @param InControlRig Control Rig to read from
	* @param bUseAll True to store every animatable control, false to store only the currently selected controls
	* @param bSaveValues True to store control values and transforms; false stores only control names and types
	* Raises a script error if InControlRig is null. From script, bUseAll false with no controls selected raises and leaves the pose unchanged;
	* native callers get an empty pose instead.
	*/
	UFUNCTION(BlueprintCallable, Category = "Pose")
	UE_API void SavePose(UControlRig* InControlRig, bool bUseAll, bool bSaveValues = true);

	/**
	* Non-Blueprint overload taking an explicit control override (see FControlRigPastePoseContext::SelectedControls):
	* null keeps the legacy selection, an empty set pastes the whole pose, a non-empty set only its controls. Honored on
	* the non-additive path only. Intentionally has no default arg so it stays unambiguous with the 4-arg Blueprint overload.
	*/
	UE_API void PastePose(UControlRig* InControlRig, bool bDoKey, bool bDoMirror, bool bDoAdditive, const TSet<FName>* InSelectedControls);

	/**
	* Applies the stored pose to the Control Rig's currently selected controls only; unselected controls are left untouched.
	* When not additive, controls constrained or switched to another space are compensated so they reach the stored pose.
	* @param InControlRig Control Rig to paste onto
	* @param bDoKey True to key the pasted controls at the current Sequencer time; keys are only created when a Sequencer is listening to the rig
	* @param bDoMirror True to paste each control's mirrored counterpart from the pose (matched left/right pair or mirrored across the mirror axis)
	* @param bDoAdditive True to add the pose on top of the current values instead of replacing them
	* Raises a script error if InControlRig is null or no controls are selected.
	*/
	UFUNCTION(BlueprintCallable, Category = "Pose")
	UE_API void PastePose(UControlRig* InControlRig, bool bDoKey = false, bool bDoMirror = false, bool bDoAdditive = false);

	/**
	* Selects the Control Rig controls stored in the pose.
	* @param InControlRig Control Rig whose controls are selected
	* @param bDoMirror True to select each stored control's mirrored counterpart instead (animation channels are skipped)
	* @param bClearSelection True to clear the current selection first
	* Raises a script error if InControlRig is null or none of the pose's controls exist on it.
	*/
	UFUNCTION(BlueprintCallable, Category = "Pose")
	UE_API void SelectControls(UControlRig* InControlRig, bool bDoMirror = false, bool bClearSelection = true);

	UE_API TArray<FRigControlCopy> GetCurrentPose(UControlRig* InControlRig);

	/**
	* Captures every animatable control of the Control Rig into OutPose without changing the stored pose.
	* Raises a script error if InControlRig is null.
	*/
	UFUNCTION(BlueprintCallable, Category = "Pose")
	UE_API void GetCurrentPose(UControlRig* InControlRig, FControlRigControlPose& OutPose);

	/** Returns the names of the controls stored in the pose. */
	UFUNCTION(BlueprintPure, Category = "Pose")
	UE_API TArray<FName> GetControlNames() const;

	/**
	* Renames a control stored in the pose, for example to paste onto a rig with different control names.
	* Raises a script error if CurrentName is not in the pose, NewName is empty, or NewName is already in the pose.
	*/
	UFUNCTION(BlueprintCallable, Category = "Pose")
	UE_API void ReplaceControlName(const FName& CurrentName, const FName& NewName);

	/** No longer has any effect; the mirror match table is built on demand. */
	UE_DEPRECATED(5.7, "Function is no longer needed.")
	UFUNCTION(BlueprintCallable, Category = "Pose")
	void SetUpMirrorMatchTable(UControlRig* InControlRig){};

	/**
	* Returns whether ControlName has a matched left/right counterpart on the Control Rig, using the pose mirror settings.
	* Raises a script error and returns false if ControlRig is null.
	*/
	UFUNCTION(BlueprintPure, Category = "Pose")
	UE_API bool DoesMirrorMatch(UControlRig* ControlRig, const FName& ControlName);

	UE_API void BlendWithInitialPoses(FControlRigControlPose& InitialPose, UControlRig* ControlRig, bool bDoKey, bool bdoMirror, float BlendValue, bool bDoAdditive = false);

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = "Pose")
	FControlRigControlPose Pose;

private:
	FControlRigPoseMirrorTable MirrorMatchTable;
};

#undef UE_API
