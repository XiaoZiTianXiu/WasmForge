// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LandscapeEditLayer.h"
#include "LandscapeEditTypes.h"
#include "Landscape.h"
#include "LandscapePrivate.h"
#include "LandscapeScriptUtils.h"
#include "Algo/AllOf.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LandscapeEditLayer)

#define LOCTEXT_NAMESPACE "LandscapeEditLayer"

// ----------------------------------------------------------------------------------

#if WITH_EDITOR
bool ULandscapeEditLayerBase::SupportsAlphaForTargetType(ELandscapeToolTargetType InType) const
{
	return (InType == ELandscapeToolTargetType::Heightmap) || (InType == ELandscapeToolTargetType::Weightmap);
}

void ULandscapeEditLayerBase::SetAlphaForTargetType(ELandscapeToolTargetType InType, float InNewValue, bool bInModify, EPropertyChangeType::Type InChangeType)
{
	check(SupportsAlphaForTargetType(InType));

	const FFloatInterval AlphaInterval = GetAlphaRangeForTargetType(InType);
	const float ClampedNewValue = FMath::Clamp(InNewValue, AlphaInterval.Min, AlphaInterval.Max);
	float& AlphaValueRef = GetAlphaForTargetTypeRef(InType);
	const bool bHasValueChanged = (AlphaValueRef != ClampedNewValue);
	if (bHasValueChanged)
	{
		if (bInModify)
		{
			Modify();
		}

		AlphaValueRef = ClampedNewValue;
	}

	FProperty* AlphaProperty = GetAlphaPropertyForTargetType(InType);
	check(AlphaProperty != nullptr);
	BroadcastOnLayerDataChanged(FPropertyChangedEvent(AlphaProperty, InChangeType), /*bInUserTriggered = */true, /*bInRequiresLandscapeUpdate =*/ true, bHasValueChanged);
}

bool ULandscapeEditLayerBase::RaiseIfAlphaIsUnsupported(ELandscapeToolTargetType InType) const
{
	if (SupportsAlphaForTargetType(InType))
	{
		return false;
	}

	UE::Landscape::RaiseScriptError(FString::Printf(TEXT("[InvalidArgument:Arg] (InType) edit layer '%s' of type %s has no %s alpha"),
		*GetLayerName().ToString(), *GetClass()->GetName(), *UE::Landscape::ArgValueToString(InType)));
	return true;
}

bool ULandscapeEditLayerBase::RaiseIfRemovedFromLandscape() const
{
	// Deleting a layer leaves its owning landscape set, so a script can still hold a layer the landscape no longer has
	if (!OwningLandscape.IsValid() || OwningLandscape->GetEditLayersConst().Contains(this))
	{
		return false;
	}

	UE::Landscape::RaiseScriptError(FString::Printf(TEXT("edit layer '%s' was removed from landscape '%s'."),
		*GetLayerName().ToString(), *OwningLandscape->GetActorNameOrLabel()));
	return true;
}

bool ULandscapeEditLayerBase::RaiseIfLocked() const
{
	if (!IsLocked())
	{
		return false;
	}

	UE::Landscape::RaiseScriptError(FString::Printf(TEXT("edit layer '%s' is locked. Call SetLocked(false) on it first."), *GetLayerName().ToString()));
	return true;
}

void ULandscapeEditLayerBase::SetAlphaForTargetType_Script(ELandscapeToolTargetType InType, float InNewValue, bool bInModify)
{
	if (RaiseIfRemovedFromLandscape() || RaiseIfAlphaIsUnsupported(InType))
	{
		return;
	}

	const FFloatInterval AlphaInterval = GetAlphaRangeForTargetType(InType);
	if (UE::Landscape::RaiseIfNotInRange(InNewValue, AlphaInterval.Min, AlphaInterval.Max, TEXTVIEW("InNewValue")))
	{
		return;
	}

	// Setting the current value changes nothing, so it's allowed on a locked edit layer
	if ((InNewValue != GetAlphaForTargetType(InType)) && RaiseIfLocked())
	{
		return;
	}

	SetAlphaForTargetType(InType, InNewValue, bInModify, EPropertyChangeType::ValueSet);
}

float ULandscapeEditLayerBase::GetAlphaForTargetType(ELandscapeToolTargetType InType) const
{
	return const_cast<ULandscapeEditLayerBase*>(this)->GetAlphaForTargetTypeRef(InType);
}

float ULandscapeEditLayerBase::GetAlphaForTargetType_Script(ELandscapeToolTargetType InType) const
{
	if (RaiseIfAlphaIsUnsupported(InType))
	{
		return 0.0f;
	}

	return GetAlphaForTargetType(InType);
}

// The accessors below are the sanctioned path to the deprecated properties. Remove the pragmas when the properties become private.
PRAGMA_DISABLE_DEPRECATION_WARNINGS

float& ULandscapeEditLayerBase::GetAlphaForTargetTypeRef(ELandscapeToolTargetType InType)
{
	switch (InType)
	{
	case ELandscapeToolTargetType::Heightmap: 
	{
		return HeightmapAlpha;
	}
	case ELandscapeToolTargetType::Weightmap: 
	{
		return WeightmapAlpha;
	}
	default:
	{
		static float DefaultValue = 1.0f;
		return DefaultValue;
	}
	}
}

FProperty* ULandscapeEditLayerBase::GetAlphaPropertyForTargetType(ELandscapeToolTargetType InType) const
{
	switch (InType)
	{
	case ELandscapeToolTargetType::Heightmap:
	{
		return FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, HeightmapAlpha));
	}
	case ELandscapeToolTargetType::Weightmap:
	{
		return FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, WeightmapAlpha));
	}
	default:
	{
		return nullptr;
	}
	}
}

FFloatInterval ULandscapeEditLayerBase::GetAlphaRangeForTargetType(ELandscapeToolTargetType InType) const
{
	switch (InType)
	{
	case ELandscapeToolTargetType::Heightmap:
	{
		return FFloatInterval(-1.0f, 1.0f);
	}
	case ELandscapeToolTargetType::Weightmap:
	{
		return FFloatInterval(0.0f, 1.0f);
	}
	default:
	{
		return FFloatInterval(0.0f, 1.0f);
	}
	}
}

FFloatInterval ULandscapeEditLayerBase::GetAlphaRangeForTargetType_Script(ELandscapeToolTargetType InType) const
{
	// GetAlphaRangeForTargetType returns a default interval for a target type the layer has no alpha for
	if (RaiseIfAlphaIsUnsupported(InType))
	{
		return FFloatInterval(0.0f, 0.0f);
	}

	return GetAlphaRangeForTargetType(InType);
}

void ULandscapeEditLayerBase::SetGuid(const FGuid& InGuid, bool bInModify)
{
	const bool bHasValueChanged = (InGuid != Guid);
	if (bHasValueChanged)
	{
		if (bInModify)
		{
			Modify();
		}

		Guid = InGuid;
	}

	FProperty* Property = FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, Guid));
	check(Property != nullptr);
	BroadcastOnLayerDataChanged(FPropertyChangedEvent(Property, EPropertyChangeType::ValueSet), /*bInUserTriggered = */true, /*bInRequiresLandscapeUpdate =*/ true, bHasValueChanged);
}

const FGuid& ULandscapeEditLayerBase::GetGuid() const
{
	return Guid;
}

void ULandscapeEditLayerBase::SetName(FName InName, bool bInModify)
{
	SetLayerName(InName, bInModify);
}

void ULandscapeEditLayerBase::SetLayerName(FName InName, bool bInModify)
{
	check(OwningLandscape.IsValid())
	if (!OwningLandscape->IsLayerNameUnique(InName) || LayerName == InName)
	{
		return;
	}

	const bool bHasValueChanged = (InName != LayerName);
	if (bHasValueChanged)
	{
		if (bInModify)
		{
			Modify();
		}

		LayerName = InName;
	}

	FProperty* Property = FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, LayerName));
	check(Property != nullptr);
	BroadcastOnLayerDataChanged(FPropertyChangedEvent(Property, EPropertyChangeType::ValueSet), /*bInUserTriggered = */true, /*bInRequiresLandscapeUpdate =*/ true, bHasValueChanged);
}

void ULandscapeEditLayerBase::SetLayerName_Script(FName InName, bool bInModify)
{
	if (!OwningLandscape.IsValid())
	{
		UE::Landscape::RaiseScriptError(
			FString::Printf(TEXT("edit layer '%s' does not belong to a landscape, so it cannot be renamed."), *LayerName.ToString()));
		return;
	}

	if (RaiseIfRemovedFromLandscape())
	{
		return;
	}

	if (InName == LayerName)
	{
		return;
	}

	if (RaiseIfLocked())
	{
		return;
	}

	if (!OwningLandscape->IsLayerNameUnique(InName))
	{
		UE::Landscape::RaiseScriptError(FString::Printf(TEXT("landscape '%s' already has an edit layer named '%s'."),
			*OwningLandscape->GetActorNameOrLabel(), *InName.ToString()));
		return;
	}

	SetLayerName(InName, bInModify);
}

FName ULandscapeEditLayerBase::GetName() const
{
	return GetLayerName();
}

FName ULandscapeEditLayerBase::GetLayerName() const
{
	return LayerName;
}

void ULandscapeEditLayerBase::SetVisible(bool bInVisible, bool bInModify)
{
	const bool bHasValueChanged = (bInVisible != bVisible);
	if (bHasValueChanged)
	{
		if (bInModify)
		{
			Modify();
		}

		bVisible = bInVisible;
	}

	FProperty* Property = FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, bVisible));
	check(Property != nullptr);
	BroadcastOnLayerDataChanged(FPropertyChangedEvent(Property, EPropertyChangeType::ValueSet), /*bInUserTriggered = */true, /*bInRequiresLandscapeUpdate =*/ true, bHasValueChanged);
}

void ULandscapeEditLayerBase::SetVisible_Script(bool bInVisible, bool bInModify)
{
	if (RaiseIfRemovedFromLandscape())
	{
		return;
	}

	// Setting the current value changes nothing, so it's allowed on a locked edit layer
	if ((bInVisible != IsVisible()) && RaiseIfLocked())
	{
		return;
	}

	SetVisible(bInVisible, bInModify);
}

bool ULandscapeEditLayerBase::IsVisible() const
{
	return bVisible;
}

void ULandscapeEditLayerBase::SetLocked(bool bInLocked, bool bInModify)
{
	const bool bHasValueChanged = (bInLocked != bLocked);
	if (bHasValueChanged)
	{
		if (bInModify)
		{
			Modify();
		}

		bLocked = bInLocked;
	}
	
	FProperty* Property = FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, bLocked));
	check(Property != nullptr);
	BroadcastOnLayerDataChanged(FPropertyChangedEvent(Property, EPropertyChangeType::ValueSet), /*bInUserTriggered = */true, /*bInRequiresLandscapeUpdate =*/ true, bHasValueChanged);
}

void ULandscapeEditLayerBase::SetLocked_Script(bool bInLocked, bool bInModify)
{
	if (RaiseIfRemovedFromLandscape())
	{
		return;
	}

	SetLocked(bInLocked, bInModify);
}

bool ULandscapeEditLayerBase::IsLocked() const
{
	return bLocked;
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS

ELandscapeBlendMode ULandscapeEditLayerBase::GetBlendMode() const
{
	return ELandscapeBlendMode::LSBM_AdditiveBlend;
}

bool ULandscapeEditLayerBase::RemoveAndCopyWeightmapAllocationLayerBlend(TObjectPtr<ULandscapeLayerInfoObject> InKey, bool& bOutValue, bool bInModify)
{
	bool bHasValueChanged = false;

	if (WeightmapLayerAllocationBlend.RemoveAndCopyValue(InKey, bOutValue))
	{
		Modify(bInModify);

		bHasValueChanged = true;
	}

	FProperty* Property = FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, WeightmapLayerAllocationBlend));
	check(Property != nullptr);
	BroadcastOnLayerDataChanged(FPropertyChangedEvent(Property, EPropertyChangeType::ValueSet), /*bInUserTriggered = */true, /*bInRequiresLandscapeUpdate =*/ true, bHasValueChanged);

	// return true if and only if RemoveAndCopy returns true
	return bHasValueChanged;
}

void ULandscapeEditLayerBase::AddOrUpdateWeightmapAllocationLayerBlend(TObjectPtr<ULandscapeLayerInfoObject> InKey, bool bInValue, bool bInModify)
{ 
	const bool* bValueExists = WeightmapLayerAllocationBlend.Find(InKey);
	bool& bFoundValue = WeightmapLayerAllocationBlend.FindOrAdd(InKey, bInValue);

	// changed if existing value has been toggled or a new entry is added to the map
	const bool bHasValueChanged = ((bValueExists == nullptr) || (bFoundValue != bInValue));

	bFoundValue = bInValue;
	
	if (bHasValueChanged)
	{
		if (bInModify)
		{
			Modify();
		}
	}

	FProperty* Property = FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, WeightmapLayerAllocationBlend));
	check(Property != nullptr);
	BroadcastOnLayerDataChanged(FPropertyChangedEvent(Property, EPropertyChangeType::ValueSet), /*bInUserTriggered = */true, /*bInRequiresLandscapeUpdate =*/ true, bHasValueChanged);
}

const TMap<TObjectPtr<ULandscapeLayerInfoObject>, bool>& ULandscapeEditLayerBase::GetWeightmapLayerAllocationBlend() const
{
	return WeightmapLayerAllocationBlend;
}

void ULandscapeEditLayerBase::SetWeightmapLayerAllocationBlend(const TMap<TObjectPtr<ULandscapeLayerInfoObject>, bool>& InWeightmapLayerAllocationBlend, bool bInModify)
{
	const bool bHasValueChanged = !(WeightmapLayerAllocationBlend.Num() == InWeightmapLayerAllocationBlend.Num() &&
		Algo::AllOf(WeightmapLayerAllocationBlend, [&InWeightmapLayerAllocationBlend](const TPair<TObjectPtr<ULandscapeLayerInfoObject>, bool>& ExistingPair)
			{
				const bool* BlendValue = InWeightmapLayerAllocationBlend.Find(ExistingPair.Key);
				return BlendValue != nullptr && *BlendValue == ExistingPair.Value;
			}));

	WeightmapLayerAllocationBlend = InWeightmapLayerAllocationBlend;

	if (bHasValueChanged)
	{
		if (bInModify)
		{
			Modify();
		}
	}

	FProperty* Property = FindFProperty<FProperty>(StaticClass(), GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, WeightmapLayerAllocationBlend));
	check(Property != nullptr);
	BroadcastOnLayerDataChanged(FPropertyChangedEvent(Property, EPropertyChangeType::ValueSet), /*bInUserTriggered = */true, /*bInRequiresLandscapeUpdate =*/ true, bHasValueChanged);
}

void ULandscapeEditLayerBase::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Currently, every property requires a landscape update but this could be specialized per property to avoid unnecessary updates when new properties are added
	BroadcastOnLayerDataChanged(PropertyChangedEvent, /*bInUserTriggered = */true, /* bRequiresLandscapeUpdate =*/ true, /*bHasValueChanged =*/true);
}

void ULandscapeEditLayerBase::PostEditUndo()
{
	Super::PostEditUndo();

	BroadcastOnLayerDataChanged(FPropertyChangedEvent(/*InProperty = */nullptr), /*bInUserTriggered = */false, /*bInRequiresLandscapeUpdate =*/ true, /*bInHasValueChanged = */true);
}

PRAGMA_DISABLE_DEPRECATION_WARNINGS

bool ULandscapeEditLayerBase::CanEditChange(const FProperty* InProperty) const
{
	bool bCanEdit = Super::CanEditChange(InProperty);

	const FName MemberPropertyName = InProperty ? InProperty->GetFName() : NAME_None;

	// Always able to update locked property
	if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, bLocked))
	{
		return true;
	}

	// All other properties disabled when layer is locked
	if (IsLocked())
	{
		return false;
	}

	if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, HeightmapAlpha))
	{
		bCanEdit &= SupportsAlphaForTargetType(ELandscapeToolTargetType::Heightmap);
	}
	else if (MemberPropertyName == GET_MEMBER_NAME_CHECKED(ULandscapeEditLayerBase, WeightmapAlpha))
	{
		bCanEdit &= SupportsAlphaForTargetType(ELandscapeToolTargetType::Weightmap);
	}

	return bCanEdit;
}

PRAGMA_ENABLE_DEPRECATION_WARNINGS

void ULandscapeEditLayerBase::PostLoad()
{
	Super::PostLoad();

	// Needed because we might have saved some layers before we realized we were missing this flag
	SetFlags(RF_Transactional);
}

void ULandscapeEditLayerBase::BroadcastOnLayerDataChanged(const FPropertyChangedEvent& InPropertyChangeEvent, bool bInUserTriggered, bool bInRequiresLandscapeUpdate, bool bInHasValueChanged)
{
	FOnLandscapeEditLayerDataChangedParams OnLayerDataChangedParams(InPropertyChangeEvent);
	OnLayerDataChangedParams.bUserTriggered = bInUserTriggered;
	OnLayerDataChangedParams.bRequiresLandscapeUpdate = bInRequiresLandscapeUpdate;
	OnLayerDataChangedParams.bHasValueChanged = bInHasValueChanged;
	OnLayerDataChangedDelegate.Broadcast(OnLayerDataChangedParams);
}

ELandscapeToolTargetTypeFlags ULandscapeEditLayerBase::GetEnabledTargetTypeMask() const
{
	// Compute the default state of each target type : 
	ELandscapeToolTargetTypeFlags EnabledTargetTypeMask = ELandscapeToolTargetTypeFlags::None;
	if (IsVisible())
	{
		//  HeightmapAlpha might still be set to a different value)
		if (GetAlphaForTargetType(ELandscapeToolTargetType::Heightmap) != 0.0f)
		{
			EnabledTargetTypeMask |= ELandscapeToolTargetTypeFlags::Heightmap;
		}
		if (GetAlphaForTargetType(ELandscapeToolTargetType::Weightmap) > 0.0f)
		{
			EnabledTargetTypeMask |= ELandscapeToolTargetTypeFlags::Weightmap;
		}
		// If the layer is visible, visibility is always considered enabled since it does not depend on WeightmapAlpha 
		EnabledTargetTypeMask |= ELandscapeToolTargetTypeFlags::Visibility;
	}
	return EnabledTargetTypeMask;
}

void ULandscapeEditLayerBase::SetBackPointer(ALandscape* Landscape)
{
	OwningLandscape = Landscape;
}
#endif //WITH_EDITOR

FName ULandscapeEditLayerBase::GetNameBP() const
{
#if WITH_EDITOR
	return GetName();
#else // WITH_EDITOR
	return NAME_None;
#endif // !WITH_EDITOR
}

// ----------------------------------------------------------------------------------

bool ULandscapeEditLayer::SupportsTargetType(ELandscapeToolTargetType InType) const
{
	return (InType == ELandscapeToolTargetType::Heightmap) || (InType == ELandscapeToolTargetType::Weightmap) || (InType == ELandscapeToolTargetType::Visibility);
}

// ----------------------------------------------------------------------------------

bool ULandscapeEditLayerSplines::SupportsTargetType(ELandscapeToolTargetType InType) const
{
	return (InType == ELandscapeToolTargetType::Heightmap) || (InType == ELandscapeToolTargetType::Weightmap) || (InType == ELandscapeToolTargetType::Visibility);
}

#undef LOCTEXT_NAMESPACE
