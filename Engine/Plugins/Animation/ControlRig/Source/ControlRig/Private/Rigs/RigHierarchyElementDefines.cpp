// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Rigs/RigHierarchyElementDefines.h"
#include "Rigs/RigHierarchy.h"
#include "Rigs/RigControlHierarchy.h"
#include "RigVMCore/RigVMExecuteContext.h"
#include "ControlRigObjectVersion.h"
#include "ControlRigGizmoLibrary.h"
#include "AnimationCoreLibrary.h"
#include "Rigs/RigHierarchyStorage.h"
#include "UObject/Stack.h"


#include UE_INLINE_GENERATED_CPP_BY_NAME(RigHierarchyElementDefines)

////////////////////////////////////////////////////////////////////////////////
// FRigCompactTransform
////////////////////////////////////////////////////////////////////////////////

FRigCompactTransform::FRigCompactTransform(FTransform& InTransform)
: Transform(InTransform)
{
}

void FRigCompactTransform::Serialize(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, ERepresentation* OutRepresentation)
{
	if(Ar.IsLoading())
	{
		Load(Ar, InSettings, OutRepresentation);
	}
	else if(Ar.IsSaving())
	{
		Save(Ar, InSettings, OutRepresentation);
	}
}

void FRigCompactTransform::Save(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, ERepresentation* OutRepresentation)
{
	uint8 State = Float_Zero_Identity_One;
	if(!InSettings.bStoreCompactTransforms)
	{
		State = Double_Complete;
		if(OutRepresentation)
		{
			*OutRepresentation = (ERepresentation)State;
		}
		Ar << State;
		Ar << Transform;
		return;
	}

	FVector3f Position(Transform.GetLocation());
	if(!Position.IsNearlyZero(UE_SMALL_NUMBER))
	{
		State += 6;
	}
	FQuat4f Rotation(Transform.GetRotation());
	if(!Rotation.IsIdentity(UE_SMALL_NUMBER))
	{
		State += 3;
	}
	FVector3f Scale(Transform.GetScale3D());
	float ScaleX = Scale.X;

	if(!Scale.IsUniform(UE_SMALL_NUMBER))
	{
		State += 2;
	}
	else if(!FMath::IsNearlyEqual(Scale.X, 1.f, UE_SMALL_NUMBER))
	{
		State += 1;
	}

	if(OutRepresentation)
	{
		*OutRepresentation = (ERepresentation)State;
	}

	Ar << State;
	switch(State)
	{
		case Float_Zero_Identity_One:
		{
			// don't store anything
			break;
		}
		case Float_Zero_Identity_Uniform:
		{
			Ar << ScaleX;
			break;
		}
		case Float_Zero_Identity_NonUniform:
		{
			Ar << Scale;
			break;
		}
		case Float_Zero_Quat_One:
		{
			Ar << Rotation;
			break;
		}
		case Float_Zero_Quat_Uniform:
		{
			Ar << Rotation;
			Ar << ScaleX;
			break;
		}
		case Float_Zero_Quat_NonUniform:
		{
			Ar << Rotation;
			Ar << Scale;
			break;
		}
		case Float_Position_Identity_One:
		{
			Ar << Position;
			break;
		}
		case Float_Position_Identity_Uniform:
		{
			Ar << Position;
			Ar << ScaleX;
			break;
		}
		case Float_Position_Identity_NonUniform:
		{
			Ar << Position;
			Ar << Scale;
			break;
		}
		case Float_Position_Quat_One:
		{
			Ar << Position;
			Ar << Rotation;
			break;
		}
		case Float_Position_Quat_Uniform:
		{
			Ar << Position;
			Ar << Rotation;
			Ar << ScaleX;
			break;
		}
		case Float_Position_Quat_NonUniform:
		{
			Ar << Position;
			Ar << Rotation;
			Ar << Scale;
			break;
		}
		case Double_Complete:
		default:
		{
			Ar << Transform;
			break;
		}
	}
}

void FRigCompactTransform::Load(FArchive& Ar, const FRigHierarchySerializationSettings& InSettings, ERepresentation* OutRepresentation)
{
	if(InSettings.ControlRigVersion < FControlRigObjectVersion::RigHierarchyCompactTransformSerialization)
	{
		Ar << Transform;
		return;
	}

	uint8 State = Float_Zero_Identity_One;
	Ar << State;

	if(OutRepresentation)
	{
		*OutRepresentation = (ERepresentation)State;
	}

	if(State == Double_Complete)
	{
		Ar << Transform;
		return;
	}
	
	Transform = FTransform::Identity;
	FVector3f Position = FVector3f::ZeroVector;
	FQuat4f Rotation = FQuat4f::Identity;
	FVector3f Scale = FVector3f::OneVector;
	float ScaleX = 1.f;

	switch(State)
	{
		case Float_Zero_Identity_One:
		{
			// don't load anything
			break;
		}
		case Float_Zero_Identity_Uniform:
		{
			Ar << ScaleX;
			Transform.SetScale3D({ScaleX, ScaleX, ScaleX});
			break;
		}
		case Float_Zero_Identity_NonUniform:
		{
			Ar << Scale;
			Transform.SetScale3D(FVector(Scale));
			break;
		}
		case Float_Zero_Quat_One:
		{
			Ar << Rotation;
			Transform.SetRotation(FQuat(Rotation));
			break;
		}
		case Float_Zero_Quat_Uniform:
		{
			Ar << Rotation;
			Ar << ScaleX;
			Transform.SetRotation(FQuat(Rotation));
			Transform.SetScale3D({ScaleX, ScaleX, ScaleX});
			break;
		}
		case Float_Zero_Quat_NonUniform:
		{
			Ar << Rotation;
			Ar << Scale;
			Transform.SetRotation(FQuat(Rotation));
			Transform.SetScale3D(FVector(Scale));
			break;
		}
		case Float_Position_Identity_One:
		{
			Ar << Position;
			Transform.SetLocation(FVector(Position));
			break;
		}
		case Float_Position_Identity_Uniform:
		{
			Ar << Position;
			Ar << ScaleX;
			Transform.SetLocation(FVector(Position));
			Transform.SetScale3D({ScaleX, ScaleX, ScaleX});
			break;
		}
		case Float_Position_Identity_NonUniform:
		{
			Ar << Position;
			Ar << Scale;
			Transform.SetLocation(FVector(Position));
			Transform.SetScale3D(FVector(Scale));
			break;
		}
		case Float_Position_Quat_One:
		{
			Ar << Position;
			Ar << Rotation;
			Transform.SetLocation(FVector(Position));
			Transform.SetRotation(FQuat(Rotation));
			break;
		}
		case Float_Position_Quat_Uniform:
		{
			Ar << Position;
			Ar << Rotation;
			Ar << ScaleX;
			Transform.SetLocation(FVector(Position));
			Transform.SetRotation(FQuat(Rotation));
			Transform.SetScale3D({ScaleX, ScaleX, ScaleX});
			break;
		}
		case Float_Position_Quat_NonUniform:
		{
			Ar << Position;
			Ar << Rotation;
			Ar << Scale;
			Transform.SetLocation(FVector(Position));
			Transform.SetRotation(FQuat(Rotation));
			Transform.SetScale3D(FVector(Scale));
			break;
		}
		case Double_Complete:
		default:
		{
			Ar << Transform;
			break;
		}
	}
}

////////////////////////////////////////////////////////////////////////////////
// FRigTransformDirtyState
////////////////////////////////////////////////////////////////////////////////

bool FRigTransformDirtyState::Set(FRigHierarchyStorage& InStorage, bool InDirty)
{
	FRigHierarchyStorage::FTransformsDirtyStateStorage& Storage = InStorage.GetTransformsDirtyStateStorage();
	if (Storage.IsValidIndex(StorageIndex))
	{
		bool& bDirty = Storage[StorageIndex];
		if(bDirty != InDirty)
		{
			bDirty = InDirty;
			return true;
		}
	}
	else
	{
		ensure(false);
	}
	return false;
}

FRigTransformDirtyState& FRigTransformDirtyState::CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigTransformDirtyState& InOther)
{
	FRigHierarchyStorage::FTransformsDirtyStateStorage& TargetDirtyStateStorage = InStorage.GetTransformsDirtyStateStorage();
	const FRigHierarchyStorage::FTransformsDirtyStateStorage& SourceDirtyStateStorage = InOtherStorage.GetTransformsDirtyStateStorage();

	if (TargetDirtyStateStorage.IsValidIndex(StorageIndex) && SourceDirtyStateStorage.IsValidIndex(InOther.GetStorageIndex()))
	{
		TargetDirtyStateStorage[StorageIndex] = SourceDirtyStateStorage[InOther.GetStorageIndex()];
	}
	return *this;
}

////////////////////////////////////////////////////////////////////////////////
// FRigLocalAndGlobalDirtyState
////////////////////////////////////////////////////////////////////////////////

FRigLocalAndGlobalDirtyState& FRigLocalAndGlobalDirtyState::CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigLocalAndGlobalDirtyState& InOther)
{
	Local.CopyFrom(InStorage, InOtherStorage, InOther.Local);
	Global.CopyFrom(InStorage, InOtherStorage, InOther.Global);
	return *this;
}

////////////////////////////////////////////////////////////////////////////////
// FRigCurrentAndInitialDirtyState
////////////////////////////////////////////////////////////////////////////////

FRigCurrentAndInitialDirtyState& FRigCurrentAndInitialDirtyState::CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigCurrentAndInitialDirtyState& InOther)
{
	Current.CopyFrom(InStorage, InOtherStorage, InOther.Current);
	Initial.CopyFrom(InStorage, InOtherStorage, InOther.Initial);
	return *this;
}

////////////////////////////////////////////////////////////////////////////////
// FRigComputedTransform
////////////////////////////////////////////////////////////////////////////////

void FRigComputedTransform::Save(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, const FRigTransformDirtyState& InDirtyState)
{
	FTransform Transform = Get(InStorage);
	bool bDirty = InDirtyState.Get(InStorage);

	Ar << bDirty;
	if(!bDirty)
	{
		FRigCompactTransform(Transform).Save(Ar, InSettings);
	}
}

void FRigComputedTransform::Load(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, FRigTransformDirtyState& InDirtyState)
{
	FTransform Transform = FTransform::Identity;
	bool bDirty = false;

	if(InSettings.ControlRigVersion < FControlRigObjectVersion::RigHierarchyCompactTransformSerialization)
	{
		Ar << Transform;
		Ar << bDirty;
		if (StorageIndex == INDEX_NONE)
		{
			return;
		}
	}
	else
	{
		Ar << bDirty;
		if(!bDirty)
		{
			FRigCompactTransform(Transform).Load(Ar, InSettings);
		}
	}

	Set(InStorage, Transform);
	(void)InDirtyState.Set(InStorage, bDirty);
}

void FRigComputedTransform::Set(FRigHierarchyStorage& InStorage, const FTransform& InTransform)
{
#if WITH_EDITOR
	const bool bIsRotationNormalized = InTransform.GetRotation().IsNormalized();

	// When a script frame is active, warn about a rotation that is not normalized and store it normalized, so a script cannot trigger the ensure.
	if (!bIsRotationNormalized && FFrame::GetThreadLocalTopStackFrame())
	{
		FFrame::KismetExecutionMessage(TEXT("The rotation of the transform is not normalized. Normalizing it."), ELogVerbosity::Warning);
		FTransform NormalizedTransform = InTransform;
		NormalizedTransform.NormalizeRotation();
		Set(InStorage, NormalizedTransform);
		return;
	}

	ensure(bIsRotationNormalized);
#endif
	// ensure(!FMath::IsNearlyZero(InTransform.GetScale3D().X));
	// ensure(!FMath::IsNearlyZero(InTransform.GetScale3D().Y));
	// ensure(!FMath::IsNearlyZero(InTransform.GetScale3D().Z));
	FRigHierarchyStorage::FTransformsStorage& Storage = InStorage.GetTransformsStorage();
	if (Storage.IsValidIndex(StorageIndex))
	{
		Storage[StorageIndex] = InTransform;
	}
	else
	{
		ensure(false);
	}
}

FRigComputedTransform& FRigComputedTransform::CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigComputedTransform& InOther)
{
	FRigHierarchyStorage::FTransformsStorage& TargetTransformsStorage = InStorage.GetTransformsStorage();
	const FRigHierarchyStorage::FTransformsStorage& SourceTransformsStorage = InOtherStorage.GetTransformsStorage();

	if (TargetTransformsStorage.IsValidIndex(StorageIndex) && SourceTransformsStorage.IsValidIndex(InOther.GetStorageIndex()))
	{
		TargetTransformsStorage[StorageIndex] = SourceTransformsStorage[InOther.GetStorageIndex()];
	}
	return *this;
}

////////////////////////////////////////////////////////////////////////////////
// FRigLocalAndGlobalTransform
////////////////////////////////////////////////////////////////////////////////

void FRigLocalAndGlobalTransform::Save(FArchive& Ar, FRigHierarchyStorage& InStorage,  const FRigHierarchySerializationSettings& InSettings, const FRigLocalAndGlobalDirtyState& InDirtyState)
{
	if(InSettings.bSerializeLocalTransform)
	{
		if(!InSettings.bSerializeGlobalTransform)
		{
			check(!InDirtyState.Local.Get(InStorage));
		}
		Local.Save(Ar, InStorage, InSettings, InDirtyState.Local);
	}
	if(InSettings.bSerializeGlobalTransform)
	{
		if(!InSettings.bSerializeLocalTransform)
		{
			check(!InDirtyState.Global.Get(InStorage));
		}
		Global.Save(Ar, InStorage, InSettings, InDirtyState.Global);
	}
}

void FRigLocalAndGlobalTransform::Load(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, FRigLocalAndGlobalDirtyState& OutDirtyState)
{
	if(InSettings.bSerializeLocalTransform)
	{
		Local.Load(Ar, InStorage, InSettings, OutDirtyState.Local);
		if(!InSettings.bSerializeGlobalTransform)
		{
			check(!OutDirtyState.Local.Get(InStorage));
			OutDirtyState.Global.Set(InStorage, true);
		}
	}
	if(InSettings.bSerializeGlobalTransform)
	{
		Global.Load(Ar, InStorage, InSettings, OutDirtyState.Global);
		if(!InSettings.bSerializeLocalTransform)
		{
			check(!OutDirtyState.Global.Get(InStorage));
			OutDirtyState.Local.Set(InStorage, true);
		}
	}
}

FRigLocalAndGlobalTransform& FRigLocalAndGlobalTransform::CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigLocalAndGlobalTransform& InOther)
{
	Local.CopyFrom(InStorage, InOtherStorage, InOther.Local);
	Global.CopyFrom(InStorage, InOtherStorage, InOther.Global);
	return (*this);
}

////////////////////////////////////////////////////////////////////////////////
// FRigCurrentAndInitialTransform
////////////////////////////////////////////////////////////////////////////////

void FRigCurrentAndInitialTransform::Save(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, const FRigCurrentAndInitialDirtyState& InDirtyState)
{
	if(InSettings.bSerializeCurrentTransform)
	{
		Current.Save(Ar, InStorage, InSettings, InDirtyState.Current);
	}
	if(InSettings.bSerializeInitialTransform)
	{
		Initial.Save(Ar, InStorage, InSettings, InDirtyState.Initial);
	}
}

void FRigCurrentAndInitialTransform::Load(FArchive& Ar, FRigHierarchyStorage& InStorage, const FRigHierarchySerializationSettings& InSettings, FRigCurrentAndInitialDirtyState& OutDirtyState)
{
	if(InSettings.bSerializeCurrentTransform)
	{
		Current.Load(Ar, InStorage, InSettings, OutDirtyState.Current);
	}
	if(InSettings.bSerializeInitialTransform)
	{
		Initial.Load(Ar, InStorage, InSettings, OutDirtyState.Initial);
		if(!InSettings.bSerializeCurrentTransform)
		{
			Current.CopyFrom(InStorage, InStorage, Initial);
			OutDirtyState.Current.CopyFrom(InStorage, InStorage, OutDirtyState.Initial);
		}
	}
}

FRigCurrentAndInitialTransform& FRigCurrentAndInitialTransform::CopyFrom(FRigHierarchyStorage& InStorage, const FRigHierarchyStorage& InOtherStorage, const FRigCurrentAndInitialTransform& InOther)
{
	Current.CopyFrom(InStorage, InOtherStorage, InOther.Current);
	Initial.CopyFrom(InStorage, InOtherStorage, InOther.Initial);
	return *this;
}

////////////////////////////////////////////////////////////////////////////////
// FRigPreferredEulerAngles
////////////////////////////////////////////////////////////////////////////////

void FRigPreferredEulerAngles::Save(FArchive& Ar)
{
	static const UEnum* RotationOrderEnum = StaticEnum<EEulerRotationOrder>();
	FName RotationOrderName = RotationOrderEnum->GetNameByValue((int64)RotationOrder);
	Ar << RotationOrderName;
	Ar << Current;
	Ar << Initial;
}

void FRigPreferredEulerAngles::Load(FArchive& Ar)
{
	static const UEnum* RotationOrderEnum = StaticEnum<EEulerRotationOrder>();
	FName RotationOrderName;
	Ar << RotationOrderName;
	RotationOrder = (EEulerRotationOrder)RotationOrderEnum->GetValueByName(RotationOrderName);
	Ar << Current;
	Ar << Initial;
}

void FRigPreferredEulerAngles::Reset()
{
	RotationOrder = DefaultRotationOrder;
	Initial = Current = FVector::ZeroVector;
}

FRotator FRigPreferredEulerAngles::GetRotator(bool bInitial) const
{
	return FRotator::MakeFromEuler(GetAngles(bInitial, RotationOrder));
}

FRotator FRigPreferredEulerAngles::SetRotator(const FRotator& InValue, bool bInitial, bool bFixEulerFlips)
{
	SetAngles(InValue.Euler(), bInitial, RotationOrder, bFixEulerFlips);
	return InValue;
}

FVector FRigPreferredEulerAngles::GetAngles(bool bInitial, EEulerRotationOrder InRotationOrder) const
{
	if(RotationOrder == InRotationOrder)
	{
		return Get(bInitial);
	}
	return AnimationCore::ChangeEulerRotationOrder(Get(bInitial), RotationOrder, InRotationOrder);
}

void FRigPreferredEulerAngles::SetAngles(const FVector& InValue, bool bInitial, EEulerRotationOrder InRotationOrder, bool bFixEulerFlips)
{
	FVector Value = InValue;
	if(RotationOrder != InRotationOrder)
	{
		Value = AnimationCore::ChangeEulerRotationOrder(Value, InRotationOrder, RotationOrder);
	}

	if(bFixEulerFlips)
	{
		const FRotator CurrentRotator = FRotator::MakeFromEuler(GetAngles(bInitial, RotationOrder));
		const FRotator InRotator = FRotator::MakeFromEuler(Value);

		//Find Diff of the rotation from current and just add that instead of setting so we can go over/under -180
		FRotator CurrentWinding;
		FRotator CurrentRotRemainder;
		CurrentRotator.GetWindingAndRemainder(CurrentWinding, CurrentRotRemainder);

		FRotator DeltaRot = InRotator - CurrentRotRemainder;
		DeltaRot.Normalize();
		const FRotator FixedValue = CurrentRotator + DeltaRot;

		Get(bInitial) = FixedValue.Euler();
		return;

	}
	
	Get(bInitial) = Value;
}

void FRigPreferredEulerAngles::SetRotationOrder(EEulerRotationOrder InRotationOrder)
{
	if(RotationOrder != InRotationOrder)
	{
		const EEulerRotationOrder PreviousRotationOrder = RotationOrder;
		const FVector PreviousAnglesCurrent = GetAngles(false, RotationOrder);
		const FVector PreviousAnglesInitial = GetAngles(true, RotationOrder);
		RotationOrder = InRotationOrder;
		SetAngles(PreviousAnglesCurrent, false, PreviousRotationOrder);
		SetAngles(PreviousAnglesInitial, true, PreviousRotationOrder);
	}
}

FRotator FRigPreferredEulerAngles::GetRotatorFromQuat(const FQuat& InQuat) const
{
	FVector Vector = AnimationCore::EulerFromQuat(InQuat, RotationOrder, true);
	return FRotator::MakeFromEuler(Vector);
}

FQuat FRigPreferredEulerAngles::GetQuatFromRotator(const FRotator& InRotator) const
{
	FVector Vector = InRotator.Euler();
	return AnimationCore::QuatFromEuler(Vector, RotationOrder, true);
}


////////////////////////////////////////////////////////////////////////////////
// FRigElementHandle
////////////////////////////////////////////////////////////////////////////////

FRigElementHandle::FRigElementHandle(URigHierarchy* InHierarchy, const FRigElementKey& InKey)
: Hierarchy(InHierarchy)
, Key(InKey)
{
}

FRigElementHandle::FRigElementHandle(URigHierarchy* InHierarchy, const FRigBaseElement* InElement)
: Hierarchy(InHierarchy)
, Key(InElement->GetKey())
{
}

const FRigBaseElement* FRigElementHandle::Get() const
{
	if(Hierarchy.IsValid())
	{
		return Hierarchy->Find(Key);
	}
	return nullptr;
}

FRigBaseElement* FRigElementHandle::Get()
{
	if(Hierarchy.IsValid())
	{
		return Hierarchy->Find(Key);
	}
	return nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// FRigComponentHandle
////////////////////////////////////////////////////////////////////////////////

FRigComponentHandle::FRigComponentHandle(URigHierarchy* InHierarchy, const FRigComponentKey& InKey)
: Hierarchy(InHierarchy)
, Key(InKey)
{
}

FRigComponentHandle::FRigComponentHandle(URigHierarchy* InHierarchy, const FRigBaseComponent* InComponent)
: Hierarchy(InHierarchy)
, Key(InComponent->GetKey())
{
}

const FRigBaseComponent* FRigComponentHandle::Get() const
{
	if(const URigHierarchy* CurrentHierarchy = Hierarchy.Get())
	{
		return CurrentHierarchy->FindComponent(Key);
	}
	return nullptr;
}

FRigBaseComponent* FRigComponentHandle::Get()
{
	if(URigHierarchy* CurrentHierarchy = Hierarchy.Get())
	{
		return CurrentHierarchy->FindComponent(Key);
	}
	return nullptr;
}

////////////////////////////////////////////////////////////////////////////////
// FRigElementParentConstraintTopology
////////////////////////////////////////////////////////////////////////////////
FRigElementParentConstraintTopology::FRigElementParentConstraintTopology(FRigTransformElement* InParent, const FName& InDisplayLabel)
	: Parent(InParent)
	, DisplayLabel(InDisplayLabel)
{
}

FRigElementKey FRigElementParentConstraintTopology::GetParentElementKey() const
{
	return Parent != nullptr ? Parent->GetKey() : FRigElementKey();
}

void FRigElementParentConstraintTopology::Save(FArchive& Ar)
{
	FRigElementKey ParentKey = Parent != nullptr ? Parent->GetKey() : FRigElementKey();
	Ar << ParentKey;
	Ar << DisplayLabel;
}

void FRigElementParentConstraintTopology::Load(FArchive& Ar, URigHierarchy* OwnerHierarchy)
{
	FRigElementKey TmpParentKey;
	Ar << TmpParentKey;
	ensure(TmpParentKey.IsValid());
	SetParent(OwnerHierarchy->FindChecked<FRigTransformElement>(TmpParentKey));
	Ar << DisplayLabel;
}

void FRigElementParentConstraintData::Save(FArchive& Ar)
{
	Ar << InitialWeight;
	Ar << CurrentWeight;
}

void FRigElementParentConstraintData::Load(FArchive& Ar)
{
	Ar << InitialWeight;
	Ar << CurrentWeight;
	SetCacheDirty();
}

////////////////////////////////////////////////////////////////////////////////
// FRigElementParentConstraintRef
////////////////////////////////////////////////////////////////////////////////
FRigElementKey FRigElementParentConstraintRef::GetParentKey() const
{ 
	return Parent != nullptr ? Parent->GetKey() : FRigElementKey();
}

////////////////////////////////////////////////////////////////////////////////
// FRigControlSettings
////////////////////////////////////////////////////////////////////////////////

FRigControlSettings::FRigControlSettings()
	: AnimationType(ERigControlAnimationType::AnimationControl)
	, ControlType(ERigControlType::EulerTransform)
	, LayeredCombineMode(ERigControlLayeredCombineMode::Default)
	, DisplayName(NAME_None)
	, PrimaryAxis(ERigControlAxis::X)
	, bIsCurve(false)
	, LimitEnabled()
	, bDrawLimits(true)
	, MinimumValue()
	, MaximumValue()
	, bShapeVisible(true)
	, ShapeVisibility(ERigControlVisibility::UserDefined)
	, ShapeName(NAME_None)
	, ShapeColor(FLinearColor::Red)
	, bIsTransientControl(false)
	, ControlEnum(nullptr)
	, Customization()
	, bGroupWithParentControl(false)
	, bRestrictSpaceSwitching(false) 
	, PreferredRotationOrder(FRigPreferredEulerAngles::DefaultRotationOrder)
	, bUsePreferredRotationOrder(false)
	, ShapeTransform(FTransform::Identity)
{
	// rely on the default provided by the shape definition
	ShapeName = FControlRigShapeDefinition().ShapeName; 
}

void FRigControlSettings::Save(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	static const UEnum* AnimationTypeEnum = StaticEnum<ERigControlAnimationType>();
	static const UEnum* ControlTypeEnum = StaticEnum<ERigControlType>();
	static const UEnum* ShapeVisibilityEnum = StaticEnum<ERigControlVisibility>();
	static const UEnum* ControlAxisEnum = StaticEnum<ERigControlAxis>();

	FName AnimationTypeName = AnimationTypeEnum->GetNameByValue((int64)AnimationType);
	FName ControlTypeName = ControlTypeEnum->GetNameByValue((int64)ControlType);
	FName ShapeVisibilityName = ShapeVisibilityEnum->GetNameByValue((int64)ShapeVisibility);
	FName PrimaryAxisName = ControlAxisEnum->GetNameByValue((int64)PrimaryAxis);

	FString ControlEnumPathName;
	if(ControlEnum)
	{
		ControlEnumPathName = ControlEnum->GetPathName();
		if (Ar.IsObjectReferenceCollector())
		{
			FSoftObjectPath DeclareControlEnumToCooker(ControlEnumPathName);
			Ar << DeclareControlEnumToCooker;
		}
	}

	Ar << AnimationTypeName;
	Ar << ControlTypeName;
	Ar << DisplayName;
	Ar << PrimaryAxisName;
	Ar << bIsCurve;
	Ar << LimitEnabled;
	Ar << bDrawLimits;
	Ar << MinimumValue;
	Ar << MaximumValue;
	Ar << bShapeVisible;
	Ar << ShapeVisibilityName;
	Ar << ShapeName;
	Ar << ShapeColor;
	Ar << bIsTransientControl;
	Ar << ControlEnumPathName;
	Ar << Customization.AvailableSpaces;
	Ar << DrivenControls;
	Ar << bGroupWithParentControl;
	Ar << bRestrictSpaceSwitching;
	Ar << FilteredChannels;
	Ar << PreferredRotationOrder;
	Ar << bUsePreferredRotationOrder;

	static const UEnum* LayeredCombineModeEnum = StaticEnum<ERigControlLayeredCombineMode>();
	FName LayeredCombineModeName = LayeredCombineModeEnum->GetNameByValue((int64)LayeredCombineMode);
	Ar << LayeredCombineModeName;
}

void FRigControlSettings::Load(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	static const UEnum* AnimationTypeEnum = StaticEnum<ERigControlAnimationType>();
	static const UEnum* ControlTypeEnum = StaticEnum<ERigControlType>();
	static const UEnum* ShapeVisibilityEnum = StaticEnum<ERigControlVisibility>();
	static const UEnum* ControlAxisEnum = StaticEnum<ERigControlAxis>();

	FName AnimationTypeName, ControlTypeName, ShapeVisibilityName, PrimaryAxisName;
	FString ControlEnumPathName;

	bool bLimitTranslation_DEPRECATED = false;
	bool bLimitRotation_DEPRECATED = false;
	bool bLimitScale_DEPRECATED = false;
	bool bAnimatableDeprecated = false;
	bool bShapeEnabledDeprecated = false;

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::ControlAnimationType)
	{
		Ar << AnimationTypeName;
	}
	Ar << ControlTypeName;
	Ar << DisplayName;
	Ar << PrimaryAxisName;
	Ar << bIsCurve;
	if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::ControlAnimationType)
	{
		Ar << bAnimatableDeprecated;
	}
	if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::PerChannelLimits)
	{
		Ar << bLimitTranslation_DEPRECATED;
		Ar << bLimitRotation_DEPRECATED;
		Ar << bLimitScale_DEPRECATED;
	}
	else
	{
		Ar << LimitEnabled;
	}
	Ar << bDrawLimits;

	FTransform MinimumTransform, MaximumTransform;
	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::StorageMinMaxValuesAsFloatStorage)
	{
		Ar << MinimumValue;
		Ar << MaximumValue;
	}
	else
	{
		Ar << MinimumTransform;
		Ar << MaximumTransform;
	}

	ControlType = (ERigControlType)ControlTypeEnum->GetValueByName(ControlTypeName);
	
	if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::ControlAnimationType)
	{
		Ar << bShapeEnabledDeprecated;
		SetAnimationTypeFromDeprecatedData(bAnimatableDeprecated, bShapeEnabledDeprecated);
		AnimationTypeName = AnimationTypeEnum->GetNameByValue((int64)AnimationType);
	}
	
	Ar << bShapeVisible;
	
	if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::ControlAnimationType)
	{
		ShapeVisibilityName = ShapeVisibilityEnum->GetNameByValue((int64)ERigControlVisibility::UserDefined);
	}
	else
	{
		Ar << ShapeVisibilityName;
	}
	Ar << ShapeName;

	if(Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::RenameGizmoToShape)
	{
		if(ShapeName == FRigControl().GizmoName)
		{
			ShapeName = FControlRigShapeDefinition().ShapeName; 
		}
	}
	
	Ar << ShapeColor;
	Ar << bIsTransientControl;
	Ar << ControlEnumPathName;

	AnimationType = (ERigControlAnimationType)AnimationTypeEnum->GetValueByName(AnimationTypeName);
	PrimaryAxis = (ERigControlAxis)ControlAxisEnum->GetValueByName(PrimaryAxisName);
	ShapeVisibility = (ERigControlVisibility)ShapeVisibilityEnum->GetValueByName(ShapeVisibilityName);

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::StorageMinMaxValuesAsFloatStorage)
	{
		MinimumValue.SetFromTransform(MinimumTransform, ControlType, PrimaryAxis);
		MaximumValue.SetFromTransform(MaximumTransform, ControlType, PrimaryAxis);
	}

	ControlEnum = nullptr;
	if(!ControlEnumPathName.IsEmpty())
	{
		if (IsInGameThread())
		{
			ControlEnum = LoadObject<UEnum>(nullptr, *ControlEnumPathName);
		}
		else
		{			
			ControlEnum = FindObject<UEnum>(nullptr, *ControlEnumPathName);
		}
	}

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyParentContraintWithLabel)
	{
		Ar << Customization.AvailableSpaces;
	}
	else if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyControlSpaceFavorites)
	{
		TArray<FRigElementKey> AvailableSpaceKeys;
		Ar << AvailableSpaceKeys;
		Customization.AvailableSpaces.Reset();
		Customization.AvailableSpaces.Reserve(AvailableSpaceKeys.Num());
		for(const FRigElementKey& AvailableSpaceKey : AvailableSpaceKeys)
		{
			Customization.AvailableSpaces.Emplace(AvailableSpaceKey, NAME_None);
		}
	}
	else
	{
		Customization.AvailableSpaces.Reset();
	}

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::ControlAnimationType)
	{
		Ar << DrivenControls;
	}
	else
	{
		DrivenControls.Reset();
	}

	PreviouslyDrivenControls.Reset();

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) < FControlRigObjectVersion::PerChannelLimits)
	{
		SetupLimitArrayForType(bLimitTranslation_DEPRECATED, bLimitRotation_DEPRECATED, bLimitScale_DEPRECATED);
	}

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::ControlAnimationType)
	{
		Ar << bGroupWithParentControl;
	}
	else
	{
		bGroupWithParentControl = IsAnimatable() && (
			ControlType == ERigControlType::Bool ||
			ControlType == ERigControlType::Float ||
			ControlType == ERigControlType::ScaleFloat ||
			ControlType == ERigControlType::Integer ||
			ControlType == ERigControlType::Vector2D
		);
	}

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RestrictSpaceSwitchingForControls)
	{
		Ar << bRestrictSpaceSwitching;
	}
	else
	{
		bRestrictSpaceSwitching = false;
	}

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::ControlTransformChannelFiltering)
	{
		Ar << FilteredChannels;
	}
	else
	{
		FilteredChannels.Reset();
	}

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyControlPreferredRotationOrder)
	{
		Ar << PreferredRotationOrder;
	}
	else
	{
		PreferredRotationOrder = FRigPreferredEulerAngles::DefaultRotationOrder;
	}

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyControlPreferredRotationOrderFlag)
	{
		Ar << bUsePreferredRotationOrder;
	}
	else
	{
		bUsePreferredRotationOrder = false;
	}

	// Assets saved before this version have no combine mode. Default keeps their old behaviour.
	LayeredCombineMode = ERigControlLayeredCombineMode::Default;
	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::ControlLayeredCombineMode)
	{
		static const UEnum* LayeredCombineModeEnum = StaticEnum<ERigControlLayeredCombineMode>();
		FName LayeredCombineModeName;
		Ar << LayeredCombineModeName;
		LayeredCombineMode =
			(ERigControlLayeredCombineMode)LayeredCombineModeEnum->GetValueByName(LayeredCombineModeName);
	}

	ShapeTransform = FTransform::Identity;
}

uint32 GetTypeHash(const FRigControlSettings& Settings)
{
	uint32 Hash = GetTypeHash(Settings.ControlType);
	Hash = HashCombine(Hash, GetTypeHash(Settings.AnimationType));
	Hash = HashCombine(Hash, GetTypeHash(Settings.LayeredCombineMode));
	Hash = HashCombine(Hash, GetTypeHash(Settings.DisplayName));
	Hash = HashCombine(Hash, GetTypeHash(Settings.PrimaryAxis));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bIsCurve));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bDrawLimits));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bShapeVisible));
	Hash = HashCombine(Hash, GetTypeHash(Settings.ShapeVisibility));
	Hash = HashCombine(Hash, GetTypeHash(Settings.ShapeName));
	Hash = HashCombine(Hash, GetTypeHash(Settings.ShapeColor));
	Hash = HashCombine(Hash, GetTypeHash(Settings.ControlEnum));
	Hash = HashCombine(Hash, GetTypeHash(Settings.DrivenControls));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bGroupWithParentControl));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bRestrictSpaceSwitching));
	Hash = HashCombine(Hash, GetTypeHash(Settings.FilteredChannels.Num()));
	for(const ERigControlTransformChannel& Channel : Settings.FilteredChannels)
	{
		Hash = HashCombine(Hash, GetTypeHash(Channel));
	}
	Hash = HashCombine(Hash, GetTypeHash(Settings.PreferredRotationOrder));
	return Hash;
}

bool FRigControlSettings::operator==(const FRigControlSettings& InOther) const
{
	if(AnimationType != InOther.AnimationType)
	{
		return false;
	}
	if(ControlType != InOther.ControlType)
	{
		return false;
	}
	if(LayeredCombineMode != InOther.LayeredCombineMode)
	{
		return false;
	}
	if(DisplayName != InOther.DisplayName)
	{
		return false;
	}
	if(PrimaryAxis != InOther.PrimaryAxis)
	{
		return false;
	}
	if(bIsCurve != InOther.bIsCurve)
	{
		return false;
	}
	if(LimitEnabled != InOther.LimitEnabled)
	{
		return false;
	}
	if(bDrawLimits != InOther.bDrawLimits)
	{
		return false;
	}
	if(bShapeVisible != InOther.bShapeVisible)
	{
		return false;
	}
	if(ShapeVisibility != InOther.ShapeVisibility)
	{
		return false;
	}
	if(ShapeName != InOther.ShapeName)
	{
		return false;
	}
	if(bIsTransientControl != InOther.bIsTransientControl)
	{
		return false;
	}
	if(ControlEnum != InOther.ControlEnum)
	{
		return false;
	}
	if(!ShapeColor.Equals(InOther.ShapeColor, 0.001f))
	{
		return false;
	}
	if(Customization.AvailableSpaces != InOther.Customization.AvailableSpaces)
	{
		return false;
	}
	if(DrivenControls != InOther.DrivenControls)
	{
		return false;
	}
	if(bGroupWithParentControl != InOther.bGroupWithParentControl)
	{
		return false;
	}
	if(bRestrictSpaceSwitching != InOther.bRestrictSpaceSwitching)
	{
		return false;
	}
	if(FilteredChannels != InOther.FilteredChannels)
	{
		return false;
	}
	if(PreferredRotationOrder != InOther.PreferredRotationOrder)
	{
		return false;
	}
	if (bUsePreferredRotationOrder != InOther.bUsePreferredRotationOrder)
	{
		return false;
	}


	const FTransform MinimumTransform = MinimumValue.GetAsTransform(ControlType, PrimaryAxis);
	const FTransform OtherMinimumTransform = InOther.MinimumValue.GetAsTransform(ControlType, PrimaryAxis);
	if(!MinimumTransform.Equals(OtherMinimumTransform, 0.001))
	{
		return false;
	}

	const FTransform MaximumTransform = MaximumValue.GetAsTransform(ControlType, PrimaryAxis);
	const FTransform OtherMaximumTransform = InOther.MaximumValue.GetAsTransform(ControlType, PrimaryAxis);
	if(!MaximumTransform.Equals(OtherMaximumTransform, 0.001))
	{
		return false;
	}

	return true;
}

void FRigControlSettings::SetupLimitArrayForType(bool bLimitTranslation, bool bLimitRotation, bool bLimitScale)
{
	switch(ControlType)
	{
		case ERigControlType::Integer:
		case ERigControlType::Float:
		{
			LimitEnabled.SetNum(1);
			LimitEnabled[0].Set(bLimitTranslation);
			break;
		}
		case ERigControlType::ScaleFloat:
		{
			LimitEnabled.SetNum(1);
			LimitEnabled[0].Set(bLimitScale);
			break;
		}
		case ERigControlType::Vector2D:
		{
			LimitEnabled.SetNum(2);
			LimitEnabled[0].Set(bLimitTranslation);
			LimitEnabled[1].Set(bLimitTranslation);
			break;
		}
		case ERigControlType::Position:
		{
			LimitEnabled.SetNum(3);
			LimitEnabled[0].Set(bLimitTranslation);
			LimitEnabled[1].Set(bLimitTranslation);
			LimitEnabled[2].Set(bLimitTranslation);
			break;
		}
		case ERigControlType::Scale:
		{
			LimitEnabled.SetNum(3);
			LimitEnabled[0].Set(bLimitScale);
			LimitEnabled[1].Set(bLimitScale);
			LimitEnabled[2].Set(bLimitScale);
			break;
		}
		case ERigControlType::Rotator:
		{
			LimitEnabled.SetNum(3);
			LimitEnabled[0].Set(bLimitRotation);
			LimitEnabled[1].Set(bLimitRotation);
			LimitEnabled[2].Set(bLimitRotation);
			break;
		}
		case ERigControlType::TransformNoScale:
		{
			LimitEnabled.SetNum(6);
			LimitEnabled[0].Set(bLimitTranslation);
			LimitEnabled[1].Set(bLimitTranslation);
			LimitEnabled[2].Set(bLimitTranslation);
			LimitEnabled[3].Set(bLimitRotation);
			LimitEnabled[4].Set(bLimitRotation);
			LimitEnabled[5].Set(bLimitRotation);
			break;
		}
		case ERigControlType::EulerTransform:
		case ERigControlType::Transform:
		{
			LimitEnabled.SetNum(9);
			LimitEnabled[0].Set(bLimitTranslation);
			LimitEnabled[1].Set(bLimitTranslation);
			LimitEnabled[2].Set(bLimitTranslation);
			LimitEnabled[3].Set(bLimitRotation);
			LimitEnabled[4].Set(bLimitRotation);
			LimitEnabled[5].Set(bLimitRotation);
			LimitEnabled[6].Set(bLimitScale);
			LimitEnabled[7].Set(bLimitScale);
			LimitEnabled[8].Set(bLimitScale);
			break;
		}
		case ERigControlType::Bool:
		default:
		{
			LimitEnabled.Reset();
			break;
		}
	}
}

////////////////////////////////////////////////////////////////////////////////
// FRigControlShapeData
////////////////////////////////////////////////////////////////////////////////
void FRigControlShapeData::Save(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	static const UEnum* ShapeVisibilityEnum = StaticEnum<ERigControlVisibility>();

	Ar << ShapeName;
	Ar << ShapeColor;
	//ShapeTransform;

	// ShapeVisibility
	FName ShapeVisibilityName = ShapeVisibilityEnum->GetNameByValue((int64)ShapeVisibility);
	Ar << ShapeVisibilityName; 

	Ar << bShapeVisible;
}

void FRigControlShapeData::Load(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	Ar << ShapeName;
	Ar << ShapeColor;
	//ShapeTransform;

	// ShapeVisibility
	FName ShapeVisibilityName;
	Ar << ShapeVisibilityName; 
	static const UEnum* ShapeVisibilityEnum = StaticEnum<ERigControlVisibility>();
	ShapeVisibility = (ERigControlVisibility)ShapeVisibilityEnum->GetValueByName(ShapeVisibilityName);

	Ar << bShapeVisible;
}

bool FRigControlShapeData::IsVisible(const FControlSettingsTopology& InTopologyControlSettings) const
{
	return InTopologyControlSettings.SupportsShape() && bShapeVisible;
}

bool FRigControlShapeData::SetVisible(const FControlSettingsTopology& InTopologyControlSettings, bool bVisible, bool bForce)
{
	if (!bForce)
	{
		if (InTopologyControlSettings.AnimationType == ERigControlAnimationType::ProxyControl)
		{
			if (ShapeVisibility == ERigControlVisibility::BasedOnSelection)
			{
				return false;
			}
		}
	}

	if (InTopologyControlSettings.SupportsShape())
	{
		if (bShapeVisible == bVisible)
		{
			return false;
		}
		bShapeVisible = bVisible;
	}
	return InTopologyControlSettings.SupportsShape();
}

////////////////////////////////////////////////////////////////////////////////
// FControlSettingsTopology
////////////////////////////////////////////////////////////////////////////////
void FControlSettingsTopology::Save(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	static const UEnum* AnimationTypeEnum = StaticEnum<ERigControlAnimationType>();
	static const UEnum* ControlTypeEnum = StaticEnum<ERigControlType>();
	static const UEnum* ControlAxisEnum = StaticEnum<ERigControlAxis>();

	FName AnimationTypeName = AnimationTypeEnum->GetNameByValue((int64)AnimationType);
	FName ControlTypeName = ControlTypeEnum->GetNameByValue((int64)ControlType);
	FName PrimaryAxisName = ControlAxisEnum->GetNameByValue((int64)PrimaryAxis);

	FString ControlEnumPathName;
	if (ControlEnum)
	{
		ControlEnumPathName = ControlEnum->GetPathName();
		if (Ar.IsObjectReferenceCollector())
		{
			FSoftObjectPath DeclareControlEnumToCooker(ControlEnumPathName);
			Ar << DeclareControlEnumToCooker;
		}
	}

	Ar << AnimationTypeName;
	Ar << ControlTypeName;
	Ar << DisplayName;
	Ar << PrimaryAxisName;
	Ar << bIsCurve;
	Ar << LimitEnabled;
	Ar << bDrawLimits;
	Ar << MinimumValue;
	Ar << MaximumValue;
	Ar << bIsTransientControl;
	Ar << ControlEnumPathName;
	//Ar << Customization.AvailableSpaces;
	Ar << bGroupWithParentControl;
	Ar << bRestrictSpaceSwitching;
	Ar << FilteredChannels;
	Ar << PreferredRotationOrder;
	Ar << bUsePreferredRotationOrder;

	static const UEnum* LayeredCombineModeEnum = StaticEnum<ERigControlLayeredCombineMode>();
	FName LayeredCombineModeName = LayeredCombineModeEnum->GetNameByValue((int64)LayeredCombineMode);
	Ar << LayeredCombineModeName;
}

void FControlSettingsTopology::Load(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	static const UEnum* AnimationTypeEnum = StaticEnum<ERigControlAnimationType>();
	static const UEnum* ControlTypeEnum = StaticEnum<ERigControlType>();
	static const UEnum* ShapeVisibilityEnum = StaticEnum<ERigControlVisibility>();
	static const UEnum* ControlAxisEnum = StaticEnum<ERigControlAxis>();

	FName AnimationTypeName, ControlTypeName, ShapeVisibilityName, PrimaryAxisName;
	FString ControlEnumPathName;

	Ar << AnimationTypeName;

	Ar << ControlTypeName;
	Ar << DisplayName;
	Ar << PrimaryAxisName;
	Ar << bIsCurve;

	Ar << LimitEnabled;
	Ar << bDrawLimits;

	Ar << MinimumValue;
	Ar << MaximumValue;

	ControlType = (ERigControlType)ControlTypeEnum->GetValueByName(ControlTypeName);

	Ar << bIsTransientControl;
	Ar << ControlEnumPathName;

	AnimationType = (ERigControlAnimationType)AnimationTypeEnum->GetValueByName(AnimationTypeName);
	PrimaryAxis = (ERigControlAxis)ControlAxisEnum->GetValueByName(PrimaryAxisName);

	ControlEnum = nullptr;
	if (!ControlEnumPathName.IsEmpty())
	{
		if (IsInGameThread())
		{
			ControlEnum = LoadObject<UEnum>(nullptr, *ControlEnumPathName);
		}
		else
		{
			ControlEnum = FindObject<UEnum>(nullptr, *ControlEnumPathName);
		}
	}

	//Ar << Customization.AvailableSpaces;

	Ar << bGroupWithParentControl;
	Ar << bRestrictSpaceSwitching;
	Ar << FilteredChannels;
	Ar << PreferredRotationOrder;
	Ar << bUsePreferredRotationOrder;

	// Assets saved before this version have no combine mode. Default keeps their old behaviour.
	LayeredCombineMode = ERigControlLayeredCombineMode::Default;
	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::ControlLayeredCombineMode)
	{
		static const UEnum* LayeredCombineModeEnum = StaticEnum<ERigControlLayeredCombineMode>();
		FName LayeredCombineModeName;
		Ar << LayeredCombineModeName;
		LayeredCombineMode =
			(ERigControlLayeredCombineMode)LayeredCombineModeEnum->GetValueByName(LayeredCombineModeName);
	}
}

// Must hash every topology-resident field of FControlSettingsTopology that HasEqualTopologyData treats as
// topology -- otherwise two hierarchies that differ only in those fields hash equal and could COW-share
// inappropriately. Keep this in lockstep with HasEqualTopologyData.
uint32 GetTypeHash(const FControlSettingsTopology& Settings)
{
	uint32 Hash = GetTypeHash(Settings.ControlType);
	Hash = HashCombine(Hash, GetTypeHash(Settings.AnimationType));
	Hash = HashCombine(Hash, GetTypeHash(Settings.LayeredCombineMode));
	Hash = HashCombine(Hash, UE::ControlRig::Private::GetPersistentHash(Settings.DisplayName));
	Hash = HashCombine(Hash, GetTypeHash(Settings.PrimaryAxis));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bIsCurve));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bDrawLimits));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bShapeVisible));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bIsTransientControl));
	Hash = HashCombine(Hash, GetTypeHash(Settings.ControlEnum));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bGroupWithParentControl));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bRestrictSpaceSwitching));
	Hash = HashCombine(Hash, GetTypeHash(Settings.MinimumValue));
	Hash = HashCombine(Hash, GetTypeHash(Settings.MaximumValue));
	Hash = HashCombine(Hash, GetTypeHash(Settings.LimitEnabled.Num()));
	for (const FRigControlLimitEnabled& Limit : Settings.LimitEnabled)
	{
		Hash = HashCombine(Hash, GetTypeHash(Limit.bMinimum));
		Hash = HashCombine(Hash, GetTypeHash(Limit.bMaximum));
	}
	Hash = HashCombine(Hash, GetTypeHash(Settings.FilteredChannels.Num()));
	for (const ERigControlTransformChannel& Channel : Settings.FilteredChannels)
	{
		Hash = HashCombine(Hash, GetTypeHash(Channel));
	}
	Hash = HashCombine(Hash, GetTypeHash(Settings.PreferredRotationOrder));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bUsePreferredRotationOrder));
	return Hash;
}

TOptional<EEulerRotationOrder> FControlSettingsTopology::GetRotationOrder() const
{
	TOptional<EEulerRotationOrder> RotationOrder;
	if (bUsePreferredRotationOrder)
	{
		RotationOrder = PreferredRotationOrder;
	}
	return RotationOrder;
}

/**
*  Set the rotation order if the rotation is set otherwise use default rotator
*/
void FControlSettingsTopology::SetRotationOrder(const TOptional<EEulerRotationOrder>& EulerRotation)
{
	if (EulerRotation.IsSet())
	{
		bUsePreferredRotationOrder = true;
		PreferredRotationOrder = EulerRotation.GetValue();
	}
	else
	{
		bUsePreferredRotationOrder = false;
	}
}

void FControlSettingsTopology::ApplyLimits(FRigControlValue& InOutValue) const
{
	InOutValue.ApplyLimits(LimitEnabled, ControlType, MinimumValue, MaximumValue);
}

/** Applies the limits expressed by these settings to a transform */
void FControlSettingsTopology::ApplyLimits(FTransform& InOutValue) const
{
	FRigControlValue Value;
	Value.SetFromTransform(InOutValue, ControlType, PrimaryAxis);
	ApplyLimits(Value);
	InOutValue = Value.GetAsTransform(ControlType, PrimaryAxis);
}

TArray<int32> FControlSettingsTopology::GetLimitedEnumValues() const
{
	TArray<int32> Values;

	if(ControlType != ERigControlType::Integer || ControlEnum == nullptr || LimitEnabled.IsEmpty())
	{
		return Values;
	}

	const FRigControlLimitEnabled& Limit = LimitEnabled[0];
	if(!Limit.IsOn())
	{
		return Values;
	}

	int32 Minimum = MinimumValue.Get<int32>();
	int32 Maximum = MaximumValue.Get<int32>();

	// FRigControlLimitEnabled::Apply tolerates an inverted range, so do the same here
	if(Limit.bMinimum && Limit.bMaximum && Minimum > Maximum)
	{
		Swap(Minimum, Maximum);
	}

	// the last entry of an enum is its (hidden) max value - it is never a valid choice
	const int32 NumValues = ControlEnum->NumEnums() - 1;
	Values.Reserve(NumValues);

	for(int32 Index = 0; Index < NumValues; Index++)
	{
		const int32 Value = static_cast<int32>(ControlEnum->GetValueByIndex(Index));
		if((Limit.bMinimum && Value < Minimum) || (Limit.bMaximum && Value > Maximum))
		{
			continue;
		}
		Values.Add(Value);
	}

	return Values;
}

FRigControlValue FControlSettingsTopology::GetIdentityValue() const
{
	FRigControlValue Value;
	Value.SetFromTransform(FTransform::Identity, ControlType, PrimaryAxis);
	return Value;
}

bool FControlSettingsTopology::TypeAllowsAdditiveValues() const
{
	// These cases cannot compose with the backwards solve. Bool and enum controls are discrete, and a
	// proxy control drives another control, so none of them can add to a backwards solve value. This is
	// how they have always behaved, which is also why their combine mode is always Override.
	return ControlType != ERigControlType::Bool
		&& !(ControlType == ERigControlType::Integer && ControlEnum != nullptr)
		&& AnimationType != ERigControlAnimationType::ProxyControl;
}

bool FControlSettingsTopology::operator == (const FControlSettingsTopology& InOther) const
{
	if (AnimationType != InOther.AnimationType)
	{
		return false;
	}
	if (ControlType != InOther.ControlType)
	{
		return false;
	}
	if (LayeredCombineMode != InOther.LayeredCombineMode)
	{
		return false;
	}
	if (DisplayName != InOther.DisplayName)
	{
		return false;
	}
	if (PrimaryAxis != InOther.PrimaryAxis)
	{
		return false;
	}
	if (bIsCurve != InOther.bIsCurve)
	{
		return false;
	}
	if (LimitEnabled != InOther.LimitEnabled)
	{
		return false;
	}
	if (bDrawLimits != InOther.bDrawLimits)
	{
		return false;
	}
	if (bShapeVisible != InOther.bShapeVisible)
	{
		return false;
	}
	if (bIsTransientControl != InOther.bIsTransientControl)
	{
		return false;
	}
	if (ControlEnum != InOther.ControlEnum)
	{
		return false;
	}
	if (bGroupWithParentControl != InOther.bGroupWithParentControl)
	{
		return false;
	}
	if (bRestrictSpaceSwitching != InOther.bRestrictSpaceSwitching)
	{
		return false;
	}
	if (FilteredChannels != InOther.FilteredChannels)
	{
		return false;
	}
	if (PreferredRotationOrder != InOther.PreferredRotationOrder)
	{
		return false;
	}
	if (bUsePreferredRotationOrder != InOther.bUsePreferredRotationOrder)
	{
		return false;
	}

	const FTransform MinimumTransform = MinimumValue.GetAsTransform(ControlType, PrimaryAxis);
	const FTransform OtherMinimumTransform = InOther.MinimumValue.GetAsTransform(ControlType, PrimaryAxis);
	if (!MinimumTransform.Equals(OtherMinimumTransform, 0.001))
	{
		return false;
	}

	const FTransform MaximumTransform = MaximumValue.GetAsTransform(ControlType, PrimaryAxis);
	const FTransform OtherMaximumTransform = InOther.MaximumValue.GetAsTransform(ControlType, PrimaryAxis);
	if (!MaximumTransform.Equals(OtherMaximumTransform, 0.001))
	{
		return false;
	}

	return true;
}

bool FControlSettingsTopology::operator != (const FControlSettingsTopology& InOther) const
{
	return !(*this == InOther);
}

bool FControlSettingsTopology::HasEqualTopologyData(const FRigControlSettings& InSettings) const
{
	if (AnimationType != InSettings.AnimationType)             { return false; }
	if (ControlType != InSettings.ControlType)                 { return false; }
	if (LayeredCombineMode != InSettings.LayeredCombineMode)   { return false; }
	if (DisplayName != InSettings.DisplayName)                 { return false; }
	if (PrimaryAxis != InSettings.PrimaryAxis)                 { return false; }
	if (bIsCurve != InSettings.bIsCurve)                       { return false; }
	if (LimitEnabled != InSettings.LimitEnabled)               { return false; }
	if (bDrawLimits != InSettings.bDrawLimits)                 { return false; }
	if (bShapeVisible != InSettings.bShapeVisible)             { return false; }
	if (bIsTransientControl != InSettings.bIsTransientControl) { return false; }
	if (ControlEnum != InSettings.ControlEnum)                 { return false; }
	if (bGroupWithParentControl != InSettings.bGroupWithParentControl)     { return false; }
	if (bRestrictSpaceSwitching != InSettings.bRestrictSpaceSwitching)     { return false; }
	if (FilteredChannels != InSettings.FilteredChannels)                   { return false; }
	if (PreferredRotationOrder != InSettings.PreferredRotationOrder)       { return false; }
	if (bUsePreferredRotationOrder != InSettings.bUsePreferredRotationOrder) { return false; }

	const FTransform MinimumTransform = MinimumValue.GetAsTransform(ControlType, PrimaryAxis);
	const FTransform OtherMinimumTransform = InSettings.MinimumValue.GetAsTransform(ControlType, PrimaryAxis);
	if (!MinimumTransform.Equals(OtherMinimumTransform, 0.001))
	{
		return false;
	}

	const FTransform MaximumTransform = MaximumValue.GetAsTransform(ControlType, PrimaryAxis);
	const FTransform OtherMaximumTransform = InSettings.MaximumValue.GetAsTransform(ControlType, PrimaryAxis);
	if (!MaximumTransform.Equals(OtherMaximumTransform, 0.001))
	{
		return false;
	}

	return true;
}

FControlSettingsTopology::FControlSettingsTopology(const FRigControlSettings& InSettings)
{
	CopyFrom(InSettings);
	if (LimitEnabled.IsEmpty())
	{
		SetupLimitArrayForType(false, false, false);
	}
}

void FControlSettingsTopology::SetupLimitArrayForType(bool bLimitTranslation, bool bLimitRotation, bool bLimitScale)
{
	switch(ControlType)
	{
		case ERigControlType::Integer:
		case ERigControlType::Float:
		{
			LimitEnabled.SetNum(1);
			LimitEnabled[0].Set(bLimitTranslation);
			break;
		}
		case ERigControlType::ScaleFloat:
		{
			LimitEnabled.SetNum(1);
			LimitEnabled[0].Set(bLimitScale);
			break;
		}
		case ERigControlType::Vector2D:
		{
			LimitEnabled.SetNum(2);
			LimitEnabled[0].Set(bLimitTranslation);
			LimitEnabled[1].Set(bLimitTranslation);
			break;
		}
		case ERigControlType::Position:
		{
			LimitEnabled.SetNum(3);
			LimitEnabled[0].Set(bLimitTranslation);
			LimitEnabled[1].Set(bLimitTranslation);
			LimitEnabled[2].Set(bLimitTranslation);
			break;
		}
		case ERigControlType::Scale:
		{
			LimitEnabled.SetNum(3);
			LimitEnabled[0].Set(bLimitScale);
			LimitEnabled[1].Set(bLimitScale);
			LimitEnabled[2].Set(bLimitScale);
			break;
		}
		case ERigControlType::Rotator:
		{
			LimitEnabled.SetNum(3);
			LimitEnabled[0].Set(bLimitRotation);
			LimitEnabled[1].Set(bLimitRotation);
			LimitEnabled[2].Set(bLimitRotation);
			break;
		}
		case ERigControlType::TransformNoScale:
		{
			LimitEnabled.SetNum(6);
			LimitEnabled[0].Set(bLimitTranslation);
			LimitEnabled[1].Set(bLimitTranslation);
			LimitEnabled[2].Set(bLimitTranslation);
			LimitEnabled[3].Set(bLimitRotation);
			LimitEnabled[4].Set(bLimitRotation);
			LimitEnabled[5].Set(bLimitRotation);
			break;
		}
		case ERigControlType::EulerTransform:
		case ERigControlType::Transform:
		{
			LimitEnabled.SetNum(9);
			LimitEnabled[0].Set(bLimitTranslation);
			LimitEnabled[1].Set(bLimitTranslation);
			LimitEnabled[2].Set(bLimitTranslation);
			LimitEnabled[3].Set(bLimitRotation);
			LimitEnabled[4].Set(bLimitRotation);
			LimitEnabled[5].Set(bLimitRotation);
			LimitEnabled[6].Set(bLimitScale);
			LimitEnabled[7].Set(bLimitScale);
			LimitEnabled[8].Set(bLimitScale);
			break;
		}
		case ERigControlType::Bool:
		default:
		{
			LimitEnabled.Reset();
			break;
		}
	}
}

bool FControlSettingsTopology::IsSelectable(bool bInIsVisible, bool bInRespectVisibility) const
{
	return (AnimationType == ERigControlAnimationType::AnimationControl ||
		AnimationType == ERigControlAnimationType::ProxyControl) &&
		(bInIsVisible || !bInRespectVisibility);
}

bool FControlSettingsTopology::IsAnimatable() const
{
	return (AnimationType == ERigControlAnimationType::AnimationControl) ||
		(AnimationType == ERigControlAnimationType::AnimationChannel);
}

bool FControlSettingsTopology::ShouldBeGrouped() const
{
	return IsAnimatable() && bGroupWithParentControl;
}

bool FControlSettingsTopology::SupportsShape() const
{
	return (AnimationType != ERigControlAnimationType::AnimationChannel) &&
		(ControlType != ERigControlType::Bool);
}

void FControlSettingsTopology::CopyFrom(const FRigControlSettings& InSettings)
{
	AnimationType = InSettings.AnimationType;
	ControlType = InSettings.ControlType;
	LayeredCombineMode = InSettings.LayeredCombineMode;
	DisplayName = InSettings.DisplayName;
	PrimaryAxis = InSettings.PrimaryAxis;
	bIsCurve = InSettings.bIsCurve;
	LimitEnabled = InSettings.LimitEnabled;
	bDrawLimits = InSettings.bDrawLimits;
	MinimumValue = InSettings.MinimumValue;
	MaximumValue = InSettings.MaximumValue;
	bShapeVisible = InSettings.bShapeVisible;
	bIsTransientControl = InSettings.bIsTransientControl;
	ControlEnum = InSettings.ControlEnum;
	//Customization = InSettings.Customization;
	bGroupWithParentControl = InSettings.bGroupWithParentControl;
	bRestrictSpaceSwitching = InSettings.bRestrictSpaceSwitching;
	FilteredChannels = InSettings.FilteredChannels;
	PreferredRotationOrder = InSettings.PreferredRotationOrder;
	bUsePreferredRotationOrder = InSettings.bUsePreferredRotationOrder;
}

void FControlSettingsTopology::CopyTo(FRigControlSettings& OutSettings) const
{
	OutSettings.AnimationType = AnimationType;
	OutSettings.ControlType = ControlType;
	OutSettings.LayeredCombineMode = LayeredCombineMode;
	OutSettings.DisplayName = DisplayName;
	OutSettings.PrimaryAxis = PrimaryAxis;
	OutSettings.bIsCurve = bIsCurve;
	OutSettings.LimitEnabled = LimitEnabled;
	OutSettings.bDrawLimits = bDrawLimits;
	OutSettings.MinimumValue = MinimumValue;
	OutSettings.MaximumValue = MaximumValue;
	OutSettings.bShapeVisible = bShapeVisible;
	OutSettings.bIsTransientControl = bIsTransientControl;
	OutSettings.ControlEnum = ControlEnum;
	//OutSettings.Customization = Customization;
	OutSettings.bGroupWithParentControl = bGroupWithParentControl;
	OutSettings.bRestrictSpaceSwitching = bRestrictSpaceSwitching;
	OutSettings.FilteredChannels = FilteredChannels;
	OutSettings.PreferredRotationOrder = PreferredRotationOrder;
	OutSettings.bUsePreferredRotationOrder = bUsePreferredRotationOrder;
}

////////////////////////////////////////////////////////////////////////////////
// FControlSettingsData
////////////////////////////////////////////////////////////////////////////////
void FControlSettingsData::Save(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	Ar << DrivenControls;

	Ar << Customization.AvailableSpaces;

	ShapeSettings.Save(Ar);
}

void FControlSettingsData::Load(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	Ar << DrivenControls;
	PreviouslyDrivenControls.Reset();

	Ar << Customization.AvailableSpaces;

	ShapeSettings.Load(Ar);
}

void FControlSettingsData::CopyFrom(const FRigControlSettings& InSettings)
{
	DrivenControls = InSettings.DrivenControls;
	PreviouslyDrivenControls = InSettings.PreviouslyDrivenControls;

	Customization = InSettings.Customization;

	ShapeSettings.ShapeName = InSettings.ShapeName;
	ShapeSettings.ShapeColor = InSettings.ShapeColor;
	ShapeSettings.ShapeTransform = InSettings.ShapeTransform;
	ShapeSettings.ShapeVisibility = InSettings.ShapeVisibility;
	ShapeSettings.bShapeVisible = InSettings.bShapeVisible;
}

void FControlSettingsData::CopyTo(FRigControlSettings& OutSettings) const
{
	OutSettings.DrivenControls = DrivenControls;
	OutSettings.PreviouslyDrivenControls = PreviouslyDrivenControls;

	OutSettings.Customization = Customization;

	OutSettings.ShapeName = ShapeSettings.ShapeName;
	OutSettings.ShapeColor = ShapeSettings.ShapeColor;
	OutSettings.ShapeTransform = ShapeSettings.ShapeTransform;
	OutSettings.ShapeVisibility = ShapeSettings.ShapeVisibility;
	OutSettings.bShapeVisible = ShapeSettings.bShapeVisible;
}

////////////////////////////////////////////////////////////////////////////////
// FRigConnectorSettings
////////////////////////////////////////////////////////////////////////////////

FRigConnectorSettings::FRigConnectorSettings()
	: Type(EConnectorType::Primary)
	, bOptional(false)
	, bIsArray(false)
	, bPostConstruction(false)
{
}

FRigConnectorSettings FRigConnectorSettings::DefaultSettings()
{
	FRigConnectorSettings Settings;
	Settings.AddRule(FRigTypeConnectionRule(ERigElementType::Socket));
	return Settings;
}

void FRigConnectorSettings::Save(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	Ar << Description;
	Ar << Type;
	Ar << bOptional;
	Ar << bIsArray;
	Ar << bPostConstruction;

	int32 NumRules = Rules.Num();
	Ar << NumRules;
	for(int32 Index = 0; Index < NumRules; Index++)
	{

		Rules[Index].Save(Ar);
	}
}

void FRigConnectorSettings::Load(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	Ar << Description;

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::ConnectorsWithType)
	{
		Ar << Type;
		Ar << bOptional;
	}

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyArrayConnectors)
	{
		Ar << bIsArray;
	}
	else
	{
		bIsArray = false;
	}

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchyPostConstructionConnectors)
	{
		Ar << bPostConstruction;
	}
	else
	{
		bPostConstruction = false;
	}

	int32 NumRules = 0;
	Ar << NumRules;
	Rules.SetNumZeroed(NumRules);
	for(int32 Index = 0; Index < NumRules; Index++)
	{
		Rules[Index].Load(Ar);
	}
}

bool FRigConnectorSettings::operator==(const FRigConnectorSettings& InOther) const
{
	if(!Description.Equals(InOther.Description, ESearchCase::CaseSensitive))
	{
		return false;
	}
	if(Type != InOther.Type)
	{
		return false;
	}
	if(bOptional != InOther.bOptional)
	{
		return false;
	}
	if(bIsArray != InOther.bIsArray)
	{
		return false;
	}
	if(bPostConstruction != InOther.bPostConstruction)
	{
		return false;
	}
	if(Rules.Num() != InOther.Rules.Num())
	{
		return false;
	}
	for(int32 Index = 0; Index < Rules.Num(); Index++)
	{
		if(Rules[Index] != InOther.Rules[Index])
		{
			return false;
		}
	}
	return true;
}

uint32 FRigConnectorSettings::GetRulesHash() const
{
	uint32 Hash = GetTypeHash(Rules.Num());
	for(const FRigConnectionRuleStash& Rule : Rules)
	{
		Hash = HashCombine(Hash, GetTypeHash(Rule));
	}
	return Hash;
}

uint32 GetTypeHash(const FRigConnectorSettings& Settings)
{
	uint32 Hash = HashCombine(GetTypeHash(Settings.Type), Settings.GetRulesHash());
	Hash = HashCombine(Hash, GetTypeHash(Settings.bOptional));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bIsArray));
	Hash = HashCombine(Hash, GetTypeHash(Settings.bPostConstruction));
	// GetTypeHash(FString) is case-insensitive; use FCrc::StrCrc32 to match operator==.
	Hash = HashCombine(Hash, FCrc::StrCrc32(*Settings.Description));
	return Hash;
}

////////////////////////////////////////////////////////////////////////////////
// FRigSocketSettings
////////////////////////////////////////////////////////////////////////////////

void FRigSocketSettings::Save(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	Ar << Name;
	Ar << Color;
	Ar << Parent;
}

void FRigSocketSettings::Load(FArchive& Ar)
{
	Ar.UsingCustomVersion(FControlRigObjectVersion::GUID);

	if (Ar.CustomVer(FControlRigObjectVersion::GUID) >= FControlRigObjectVersion::RigHierarchySocketSettings)
	{
		Ar << Name;
		Ar << Color;
		Ar << Parent;
	}
}

uint32 GetTypeHash(const FRigSocketSettings& Settings)
{
	uint32 Hash = HashCombine(UE::ControlRig::Private::GetPersistentHash(Settings.Name), GetTypeHash(Settings.Color));
	Hash = HashCombine(Hash, GetTypeHash(Settings.Parent));
	return Hash;
}
