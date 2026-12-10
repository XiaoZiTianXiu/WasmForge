// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Retargeter/IKRetargetOps.h"

#include "IKRig.h"
#include "IKRigLogger.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Retargeter/IKRetargeter.h"
#include "Retargeter/IKRetargetOverrides.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(IKRetargetOps)

#define LOCTEXT_NAMESPACE "RetargetOpBase"

const UClass* FIKRetargetOpSettingsBase::GetControllerType() const
{
	return UIKRetargetOpControllerBase::StaticClass();
}

void UIKRetargetOpControllerBase::ModifyOwningRetargeter() const
{
	if (UIKRetargeter* Retargeter = OwningRetargeter.Get())
	{
		Retargeter->Modify();
		Retargeter->IncrementVersion();
	}
}

FIKRetargetOpSettingsBase::~FIKRetargetOpSettingsBase()
{
	// during the exit purge objects are destroyed in any order, so the controller may already be gone (the strong pointer skips its release then too)
	if (GExitPurge)
	{
		return;
	}

	// the controller is never copied with the settings, so it points here; checked anyway
	if (UIKRetargetOpControllerBase* OpController = Controller.Get())
	{
		if (OpController->OpSettingsToControl == this)
		{
			OpController->bOpSettingsDestroyed = true;
		}
	}
}

bool UIKRetargetOpControllerBase::HasOpSettings(const TCHAR* InFunctionName) const
{
	if (OpSettingsToControl && !bOpSettingsDestroyed)
	{
		return true;
	}
	UE_LOGF(LogIKRig, Warning, "%ls: The op this controller edited is gone (an undo or redo restored the retargeter, the op was removed, or the asset was reloaded).", InFunctionName);
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: The op this controller edited is gone (an undo or redo restored the retargeter, the op was removed, or the asset was reloaded). Get the controller again with GetOpController()."), InFunctionName));
	return false;
}

#if WITH_EDITOR
FIKRetargetCheckAssetReference& UIKRetargetOpControllerBase::OnCheckAssetReference()
{
	static FIKRetargetCheckAssetReference CheckAssetReference;
	return CheckAssetReference;
}

namespace UE::IKRig::Private
{
	using FVisitObjectReference = TFunctionRef<bool(const FSoftObjectPath&, TConstArrayView<const FProperty*>)>;

	static bool VisitChangedObjectReferences(const FProperty& InProperty, const void* InRequested, const void* InCurrent, TArray<const FProperty*>& InOutChain, FVisitObjectReference InVisit);

	// one value of InProperty (one element of a fixed-size array); InOutChain ends with InProperty
	static bool VisitChangedObjectReferencesInValue(const FProperty& InProperty, const void* InRequested, const void* InCurrent, TArray<const FProperty*>& InOutChain, FVisitObjectReference InVisit)
	{
		if (InCurrent && InProperty.Identical(InRequested, InCurrent, PPF_None))
		{
			return true;
		}

		if (const FSoftObjectProperty* SoftObjectProperty = CastField<FSoftObjectProperty>(&InProperty))
		{
			const FSoftObjectPath Path = SoftObjectProperty->GetPropertyValue(InRequested).ToSoftObjectPath();
			return Path.IsNull() || InVisit(Path, InOutChain);
		}

		if (const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(&InProperty))
		{
			const UObject* Object = ObjectProperty->GetObjectPropertyValue(InRequested);
			return !Object || InVisit(FSoftObjectPath(Object), InOutChain);
		}

		if (const FStructProperty* StructProperty = CastField<FStructProperty>(&InProperty))
		{
			for (TFieldIterator<FProperty> FieldIt(StructProperty->Struct); FieldIt; ++FieldIt)
			{
				const FProperty* Field = *FieldIt;
				const void* RequestedField = Field->ContainerPtrToValuePtr<void>(InRequested);
				const void* CurrentField = InCurrent ? Field->ContainerPtrToValuePtr<void>(InCurrent) : nullptr;
				if (!VisitChangedObjectReferences(*Field, RequestedField, CurrentField, InOutChain, InVisit))
				{
					return false;
				}
			}
			return true;
		}

		if (const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(&InProperty))
		{
			FScriptArrayHelper RequestedArray(ArrayProperty, InRequested);
			for (int32 Index = 0; Index < RequestedArray.Num(); ++Index)
			{
				const void* CurrentElement = nullptr;
				if (InCurrent)
				{
					FScriptArrayHelper CurrentArray(ArrayProperty, InCurrent);
					CurrentElement = CurrentArray.IsValidIndex(Index) ? CurrentArray.GetRawPtr(Index) : nullptr;
				}
				if (!VisitChangedObjectReferences(*ArrayProperty->Inner, RequestedArray.GetRawPtr(Index), CurrentElement, InOutChain, InVisit))
				{
					return false;
				}
			}
			return true;
		}

		if (const FSetProperty* SetProperty = CastField<FSetProperty>(&InProperty))
		{
			FScriptSetHelper RequestedSet(SetProperty, InRequested);
			for (int32 Index = 0; Index < RequestedSet.GetMaxIndex(); ++Index)
			{
				if (!RequestedSet.IsValidIndex(Index))
				{
					continue;
				}
				const void* RequestedElement = RequestedSet.GetElementPtr(Index);
				bool bInCurrent = false;
				if (InCurrent)
				{
					FScriptSetHelper CurrentSet(SetProperty, InCurrent);
					for (int32 CurrentIndex = 0; CurrentIndex < CurrentSet.GetMaxIndex() && !bInCurrent; ++CurrentIndex)
					{
						bInCurrent = CurrentSet.IsValidIndex(CurrentIndex) && SetProperty->ElementProp->Identical(RequestedElement, CurrentSet.GetElementPtr(CurrentIndex), PPF_None);
					}
				}
				if (!bInCurrent && !VisitChangedObjectReferences(*SetProperty->ElementProp, RequestedElement, nullptr, InOutChain, InVisit))
				{
					return false;
				}
			}
			return true;
		}

		if (const FMapProperty* MapProperty = CastField<FMapProperty>(&InProperty))
		{
			FScriptMapHelper RequestedMap(MapProperty, InRequested);
			for (int32 Index = 0; Index < RequestedMap.GetMaxIndex(); ++Index)
			{
				if (!RequestedMap.IsValidIndex(Index))
				{
					continue;
				}
				const void* RequestedKey = RequestedMap.GetKeyPtr(Index);
				const void* CurrentKey = nullptr;
				const void* CurrentValue = nullptr;
				if (InCurrent)
				{
					FScriptMapHelper CurrentMap(MapProperty, InCurrent);
					for (int32 CurrentIndex = 0; CurrentIndex < CurrentMap.GetMaxIndex() && !CurrentKey; ++CurrentIndex)
					{
						if (CurrentMap.IsValidIndex(CurrentIndex) && MapProperty->KeyProp->Identical(RequestedKey, CurrentMap.GetKeyPtr(CurrentIndex), PPF_None))
						{
							CurrentKey = CurrentMap.GetKeyPtr(CurrentIndex);
							CurrentValue = CurrentMap.GetValuePtr(CurrentIndex);
						}
					}
				}
				if (!VisitChangedObjectReferences(*MapProperty->KeyProp, RequestedKey, CurrentKey, InOutChain, InVisit)
					|| !VisitChangedObjectReferences(*MapProperty->ValueProp, RequestedMap.GetValuePtr(Index), CurrentValue, InOutChain, InVisit))
				{
					return false;
				}
			}
			return true;
		}

		return true;
	}

	// every value of InProperty (all its fixed-size array elements), with InProperty added to the chain
	static bool VisitChangedObjectReferences(const FProperty& InProperty, const void* InRequested, const void* InCurrent, TArray<const FProperty*>& InOutChain, FVisitObjectReference InVisit)
	{
		InOutChain.Push(&InProperty);
		bool bContinue = true;
		for (int32 ArrayIndex = 0; ArrayIndex < InProperty.ArrayDim && bContinue; ++ArrayIndex)
		{
			const size_t Offset = static_cast<size_t>(InProperty.GetElementSize()) * ArrayIndex;
			const void* RequestedValue = static_cast<const uint8*>(InRequested) + Offset;
			const void* CurrentValue = InCurrent ? static_cast<const uint8*>(InCurrent) + Offset : nullptr;
			bContinue = VisitChangedObjectReferencesInValue(InProperty, RequestedValue, CurrentValue, InOutChain, InVisit);
		}
		InOutChain.Pop();
		return bContinue;
	}
}

bool UE::IKRig::ForEachChangedObjectReference(
	const FProperty& InProperty,
	const void* InRequested,
	const void* InCurrent,
	TFunctionRef<bool(const FSoftObjectPath& InReferencedAsset, TConstArrayView<const FProperty*> InPropertyChain)> InVisit)
{
	if (!InRequested)
	{
		return true;
	}
	TArray<const FProperty*> Chain;
	return Private::VisitChangedObjectReferences(InProperty, InRequested, InCurrent, Chain, InVisit);
}
#endif

bool UIKRetargetOpControllerBase::PassesAssetReferenceCheck(const TCHAR* InFunctionName, const FSoftObjectPath& InReferencedAsset, TConstArrayView<const FProperty*> InPropertyChain) const
{
#if WITH_EDITOR
	const UIKRetargeter* Retargeter = OwningRetargeter.Get();
	const FIKRetargetCheckAssetReference& CheckAssetReference = OnCheckAssetReference();
	if (InReferencedAsset.IsNull() || !Retargeter || !CheckAssetReference.IsBound())
	{
		return true;
	}

	FString Refusal;
	if (CheckAssetReference.Execute(Retargeter, InReferencedAsset, InPropertyChain, Refusal))
	{
		return true;
	}

	UE_LOGF(LogIKRig, Warning, "%ls: %ls", InFunctionName, *Refusal);
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), InFunctionName, *Refusal));
	return false;
#else
	return true;
#endif
}

void UIKRetargetOpControllerBase::ApplySettings(const TCHAR* InFunctionName, const UScriptStruct* InSettingsType, const FIKRetargetOpSettingsBase& InSettings) const
{
#if WITH_EDITOR
	// an asset reference the requested settings change (an op's IK Rig, or one nested deeper such as the FK Chains op's chain mapping) must pass
	// the asset reference check before anything changes
	if (OwningRetargeter.IsValid() && OnCheckAssetReference().IsBound())
	{
		for (TFieldIterator<FProperty> PropertyIt(InSettingsType); PropertyIt; ++PropertyIt)
		{
			const FProperty* Property = *PropertyIt;
			const void* Requested = Property->ContainerPtrToValuePtr<void>(&InSettings);
			const void* Current = Property->ContainerPtrToValuePtr<void>(OpSettingsToControl);
			const bool bPasses = UE::IKRig::ForEachChangedObjectReference(*Property, Requested, Current,
				[this, InFunctionName](const FSoftObjectPath& InReferencedAsset, TConstArrayView<const FProperty*> InPropertyChain)
				{
					return PassesAssetReferenceCheck(InFunctionName, InReferencedAsset, InPropertyChain);
				});
			if (!bPasses)
			{
				return;
			}
		}
	}
#endif

	ModifyOwningRetargeter();
#if WITH_EDITORONLY_DATA
	// the op's own name is not a setting: a struct built from scratch would set it to None and the op's details panel would lose the op
	const FName OwningOpName = OpSettingsToControl->OwningOpName;
#endif
	OpSettingsToControl->CopySettingsAtRuntime(&InSettings);
#if WITH_EDITORONLY_DATA
	OpSettingsToControl->OwningOpName = OwningOpName;
#endif

	// a controller on a retarget profile's settings has no owning retargeter and can be called every frame at runtime, so it copies as it
	// always has and reports nothing
	if (!OwningRetargeter.IsValid())
	{
		return;
	}

	// name every requested value the op does not have now
	static const FName ChainNameProperty = TEXT("TargetChainName");
	TArray<FString> NotApplied;
	for (TFieldIterator<FProperty> PropertyIt(InSettingsType); PropertyIt; ++PropertyIt)
	{
		const FProperty* Property = *PropertyIt;
		const void* Requested = Property->ContainerPtrToValuePtr<void>(&InSettings);
		const void* Current = Property->ContainerPtrToValuePtr<void>(OpSettingsToControl);
#if WITH_EDITORONLY_DATA
		if (Property->GetFName() == GET_MEMBER_NAME_CHECKED(FIKRetargetOpSettingsBase, OwningOpName))
		{
			continue;
		}
#endif
		if (Property->Identical(Requested, Current))
		{
			continue;
		}

		// chain settings are copied by chain name, so name the requested chains the op does not have (or did not take as given)
		const FArrayProperty* ArrayProperty = CastField<FArrayProperty>(Property);
		const FStructProperty* EntryProperty = ArrayProperty ? CastField<FStructProperty>(ArrayProperty->Inner) : nullptr;
		const FNameProperty* EntryNameProperty = EntryProperty ? CastField<FNameProperty>(EntryProperty->Struct->FindPropertyByName(ChainNameProperty)) : nullptr;
		if (EntryNameProperty)
		{
			FScriptArrayHelper RequestedEntries(ArrayProperty, Requested);
			FScriptArrayHelper CurrentEntries(ArrayProperty, Current);
			for (int32 RequestedIndex = 0; RequestedIndex < RequestedEntries.Num(); ++RequestedIndex)
			{
				const uint8* RequestedEntry = RequestedEntries.GetRawPtr(RequestedIndex);
				const FName ChainName = EntryNameProperty->GetPropertyValue_InContainer(RequestedEntry);
				bool bHasChain = false;
				bool bTookEntry = false;
				for (int32 CurrentIndex = 0; CurrentIndex < CurrentEntries.Num() && !bTookEntry; ++CurrentIndex)
				{
					const uint8* CurrentEntry = CurrentEntries.GetRawPtr(CurrentIndex);
					bHasChain |= EntryNameProperty->GetPropertyValue_InContainer(CurrentEntry) == ChainName;
					bTookEntry = EntryProperty->Identical(RequestedEntry, CurrentEntry, PPF_None);
				}
				if (!bTookEntry)
				{
					NotApplied.Add(bHasChain
						? FString::Printf(TEXT("%s entry for chain %s"), *Property->GetName(), *ChainName.ToString())
						: FString::Printf(TEXT("%s entry for chain %s (the op has no chain by that name)"), *Property->GetName(), *ChainName.ToString()));
				}
			}

			// and a chain the request has more than once: the op has one entry per chain, so it keeps one of them
			TArray<FName> SeenChains;
			TArray<FName> RepeatedChains;
			for (int32 RequestedIndex = 0; RequestedIndex < RequestedEntries.Num(); ++RequestedIndex)
			{
				const FName ChainName = EntryNameProperty->GetPropertyValue_InContainer(RequestedEntries.GetRawPtr(RequestedIndex));
				if (SeenChains.Contains(ChainName))
				{
					RepeatedChains.AddUnique(ChainName);
				}
				SeenChains.Add(ChainName);
			}
			for (const FName ChainName : RepeatedChains)
			{
				NotApplied.Add(FString::Printf(TEXT("%s: chain %s is in the request more than once (the op has one entry per chain and keeps one)"), *Property->GetName(), *ChainName.ToString()));
			}

			// and the chains the request left out, which the op keeps: its chains come from its IK Rig, so SetSettings cannot remove one
			for (int32 CurrentIndex = 0; CurrentIndex < CurrentEntries.Num(); ++CurrentIndex)
			{
				const FName ChainName = EntryNameProperty->GetPropertyValue_InContainer(CurrentEntries.GetRawPtr(CurrentIndex));
				bool bRequested = false;
				for (int32 RequestedIndex = 0; RequestedIndex < RequestedEntries.Num() && !bRequested; ++RequestedIndex)
				{
					bRequested = EntryNameProperty->GetPropertyValue_InContainer(RequestedEntries.GetRawPtr(RequestedIndex)) == ChainName;
				}
				if (!bRequested)
				{
					NotApplied.Add(FString::Printf(TEXT("%s: chain %s was left out (the op keeps it; its chains come from its IK Rig)"), *Property->GetName(), *ChainName.ToString()));
				}
			}

			// and the order of the chains both have, which the op keeps: its chains come from its IK Rig, so SetSettings cannot reorder them
			TArray<FName> RequestedOrder;
			TArray<FName> CurrentOrder;
			for (int32 CurrentIndex = 0; CurrentIndex < CurrentEntries.Num(); ++CurrentIndex)
			{
				CurrentOrder.Add(EntryNameProperty->GetPropertyValue_InContainer(CurrentEntries.GetRawPtr(CurrentIndex)));
			}
			for (int32 RequestedIndex = 0; RequestedIndex < RequestedEntries.Num(); ++RequestedIndex)
			{
				const FName ChainName = EntryNameProperty->GetPropertyValue_InContainer(RequestedEntries.GetRawPtr(RequestedIndex));
				if (CurrentOrder.Contains(ChainName) && !RequestedOrder.Contains(ChainName))
				{
					RequestedOrder.Add(ChainName);
				}
			}
			CurrentOrder.RemoveAll([&RequestedOrder](const FName ChainName) { return !RequestedOrder.Contains(ChainName); });
			if (RequestedOrder != CurrentOrder)
			{
				NotApplied.Add(FString::Printf(TEXT("%s: the chain order (the op keeps its chains in the order its IK Rig gives them)"), *Property->GetName()));
			}
			continue;
		}

		NotApplied.Add(FString::Printf(TEXT("%s (SetSettings cannot change it; use this controller's own functions for it)"), *Property->GetName()));
	}

	if (!NotApplied.IsEmpty())
	{
		const FString NotAppliedList = FString::Join(NotApplied, TEXT("; "));
		UE_LOGF(LogIKRig, Warning, "%ls: These settings were not applied: %ls. The others were.", InFunctionName, *NotAppliedList);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: These settings were not applied: %s. The others were."), InFunctionName, *NotAppliedList));
	}
}

FIKRetargetOpBase* UIKRetargetOpControllerBase::FindOwnedOp(const FIKRetargetOpBase*& OutParentOp) const
{
	OutParentOp = nullptr;
	UIKRetargeter* Retargeter = OwningRetargeter.Get();
	if (!Retargeter || !OpSettingsToControl)
	{
		return nullptr;
	}

	for (const FInstancedStruct& OpStruct : Retargeter->GetRetargetOps())
	{
		const FIKRetargetOpBase* Op = OpStruct.GetPtr<FIKRetargetOpBase>();
		if (Op && Op->GetSettingsConst() == OpSettingsToControl)
		{
			OutParentOp = Retargeter->GetRetargetOpByName(Op->GetParentOpName());
			return Retargeter->GetRetargetOpByNameNonConst(Op->GetName());
		}
	}
	return nullptr;
}

bool UIKRetargetOpControllerBase::AssignTargetIKRigToOp(const TCHAR* InFunctionName, const UIKRigDefinition* InIKRig) const
{
	const FIKRetargetOpBase* ParentOp = nullptr;
	FIKRetargetOpBase* Op = FindOwnedOp(ParentOp);
	if (!Op)
	{
		UE_LOGF(LogIKRig, Warning, "%ls: This controller edits no op in a retargeter, so there is no op to assign the IK Rig to.", InFunctionName);
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: This controller edits no op in a retargeter, so there is no op to assign the IK Rig to. Use a controller from the retargeter controller's GetOpController()."), InFunctionName));
		return false;
	}

	// the op's own target IK Rig is in its settings; the IK Rig the op already has is not checked again
	if (InIKRig != Op->GetCustomTargetIKRig())
	{
		const UScriptStruct* SettingsType = Op->GetSettingsType();
		const FProperty* IKRigProperty = SettingsType ? SettingsType->FindPropertyByName(TEXT("IKRigAsset")) : nullptr;
		TArray<const FProperty*, TInlineAllocator<1>> PropertyChain;
		if (IKRigProperty)
		{
			PropertyChain.Add(IKRigProperty);
		}
		if (!PassesAssetReferenceCheck(InFunctionName, FSoftObjectPath(InIKRig), PropertyChain))
		{
			return false;
		}
	}

	ModifyOwningRetargeter();
	Op->OnAssignIKRig(ERetargetSourceOrTarget::Target, InIKRig, ParentOp);

	// child ops take their chains from this op, so they update after it, as they do in the editor's Assign IK Rig
	if (UIKRetargeter* Retargeter = OwningRetargeter.Get())
	{
		TArray<FName> ChildOpNames;
		for (const FInstancedStruct& OpStruct : Retargeter->GetRetargetOps())
		{
			const FIKRetargetOpBase* ChildOp = OpStruct.GetPtr<FIKRetargetOpBase>();
			if (ChildOp && ChildOp->GetParentOpName() == Op->GetName())
			{
				ChildOpNames.Add(ChildOp->GetName());
			}
		}
		for (const FName ChildOpName : ChildOpNames)
		{
			if (FIKRetargetOpBase* ChildOp = Retargeter->GetRetargetOpByNameNonConst(ChildOpName))
			{
				ChildOp->OnAssignIKRig(ERetargetSourceOrTarget::Target, InIKRig, Op);
			}
		}
	}
	return true;
}

UIKRetargetOpControllerBase* FIKRetargetOpSettingsBase::GetController(UObject* Outer)
{
	return CreateControllerIfNeeded(Outer);
}

UIKRetargetOpControllerBase* FIKRetargetOpSettingsBase::CreateControllerIfNeeded(UObject* Outer)
{
	if (!Controller.IsValid())
	{
		const UClass* ClassType = GetControllerType();
		if (ensure(ClassType && ClassType->IsChildOf(UIKRetargetOpControllerBase::StaticClass())))
		{
			Controller = TStrongObjectPtr(NewObject<UIKRetargetOpControllerBase>(Outer, ClassType));
			Controller->OpSettingsToControl = this;
		}
	}
	return Controller.Get();
}

void FIKRetargetOpBase::PostLoad(const FIKRigObjectVersion::Type InVersion)
{
	GetSettings()->PostLoad(InVersion);
}

void FIKRetargetOpBase::SetSettings(const FIKRetargetOpSettingsBase* InSettings)
{
	GetSettings()->CopySettingsAtRuntime(InSettings);
}

#if WITH_EDITOR

void FIKRetargetOpSettingsBase::AssignSkeletonAssets(const USkeleton* InSourceSkeleton, const USkeleton* InTargetSkeleton)
{
	SourceSkeletonAsset = InSourceSkeleton;
	TargetSkeletonAsset = InTargetSkeleton;
}

FName FIKRetargetOpBase::GetDefaultName() const
{
	// calls virtual GetType() to get the derived type
	const UScriptStruct* ScriptStruct = GetType();

	// try to get the "nice name" from metadata
	FString TypeName;
    if (ScriptStruct->HasMetaData(TEXT("DisplayName")))
    {
    	TypeName = ScriptStruct->GetMetaData(TEXT("DisplayName"));
    }

	// if no "DisplayName" metadata is found, fall back to the struct name
	if (TypeName.IsEmpty())
	{
		TypeName = ScriptStruct->GetName();
	}
	
	return FName(TypeName);
}

FText FIKRetargetOpBase::GetWarningMessage() const
{
	if (bIsInitialized)
	{
		if (!IsEnabled())
		{
			return LOCTEXT("OpReadyAndOff", "Ready, but disabled.");
		}

		return LOCTEXT("OpReadyAndOn", "Running.");
	}
	
	return LOCTEXT("OpNotReady", "Not initialized. See output log.");
}

void FOpExecutionTimer::Reset()
{
	TimeThisFrame = 0.0f;
	RunningAverageTime = 0.0f;
}

void FOpExecutionTimer::AddTimeThisFrame(const double InSeconds)
{
	TimeThisFrame += InSeconds;
}

void FOpExecutionTimer::StartNewFrame()
{
	constexpr double FrameWindow = 30.0;
	constexpr double Alpha = 2.0 / (FrameWindow + 1.0);
	RunningAverageTime += Alpha * (TimeThisFrame - RunningAverageTime);

	TimeThisFrame = 0.0f;
}

double FOpExecutionTimer::GetRunningAverage() const
{
	return RunningAverageTime;
}

void FIKRetargetOpBase::GetOverrideableProperties(TSharedPtr<FRetargetPropertyOverrideNode>& OutRootNode) const
{
	const UScriptStruct* SettingsStruct = GetSettingsType();
	const uint8* SettingsData = reinterpret_cast<const uint8*>(GetSettingsConst());
	if (!ensure(SettingsStruct && SettingsData))
	{
		return;
	}

	OutRootNode = MakeShared<FRetargetPropertyOverrideNode>();
	OutRootNode->NodeName = TEXT("Root");
	OutRootNode->AddPropertiesFromStruct(SettingsStruct, SettingsData, TEXT(""));
}

#endif

FName FIKRetargetOpBase::GetName() const
{
	return Name;
}

void FIKRetargetOpBase::SetName(const FName InName)
{
	ensure(InName != NAME_None);
	Name = InName;
#if WITH_EDITOR
	GetSettings()->OwningOpName = GetName();
#endif
}

void FIKRetargetOpBase::SetParentOpName(const FName InName)
{
	ParentOpName = InName;
}

FName FIKRetargetOpBase::GetParentOpName() const
{
	return ParentOpName;
}

void FIKRetargetOpBase::CopySettingsRaw(const FIKRetargetOpSettingsBase* InSettings, const TArray<FName>& InPropertiesToIgnore)
{
	// copy everything except any property that is filtered
	FIKRetargetOpBase::CopyStructProperties(
		GetSettingsType(),
		InSettings,
		GetSettings(),
		InPropertiesToIgnore);
}

void FIKRetargetOpBase::CopyStructProperties(
	const UStruct* InStructType,
	const void* InSrcStruct,
	void* InOutDestStruct,
	const TArray<FName>& InPropertiesToIgnore)
{
	if (!InStructType || !InSrcStruct || !InOutDestStruct)
	{
		return;
	}

	for (TFieldIterator<FProperty> PropIt(InStructType); PropIt; ++PropIt)
	{
		FProperty* Property = *PropIt;
		if (!Property)
		{
			continue;
		}

		// check if this property should be ignored
		if (InPropertiesToIgnore.Contains(Property->GetFName()))
		{
			continue;
		}

		// copy the property value from Src to Dest
		Property->CopyCompleteValue(
			Property->ContainerPtrToValuePtr<void>(InOutDestStruct),
			Property->ContainerPtrToValuePtr<void>(InSrcStruct));
	}
}

#undef LOCTEXT_NAMESPACE
