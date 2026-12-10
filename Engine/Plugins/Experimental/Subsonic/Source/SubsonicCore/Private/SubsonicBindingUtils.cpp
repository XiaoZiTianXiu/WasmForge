// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SubsonicBindingUtils.h"

#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "StructUtils/StructView.h"
#include "SubsonicEventCollection.h"
#include "UObject/UnrealType.h"

#if WITH_EDITOR
#include "Algo/AllOf.h"
#include "Editor.h"
#include "Misc/MessageDialog.h"
#endif // WITH_EDITOR

#define LOCTEXT_NAMESPACE "SubsonicBindingUtils"


namespace UE::Subsonic::Core::BindingUtils
{
	namespace BindingUtilsPrivate
	{
		FResolvedActionProperty TryResolveInBag(const FInstancedPropertyBag* Bag, FName PropertyName)
		{
			if (const UPropertyBag* BagStruct = Bag ? Bag->GetPropertyBagStruct() : nullptr)
			{
				if (const FPropertyBagPropertyDesc* Desc = BagStruct->FindPropertyDescByName(PropertyName); Desc && Desc->CachedProperty)
				{
					if (const FConstStructView View = Bag->GetValue(); View.IsValid())
					{
						return FResolvedActionProperty
						{
							.Property = Desc->CachedProperty,
							.ValueAddress = Desc->CachedProperty->ContainerPtrToValuePtr<void>(View.GetMemory())
						};
					}
				}
			}

			return { };
		}

		// FStructProperty-only recursion. UStruct schemas are inherently acyclic (a struct cannot
		// contain itself by value), so the traversal terminates naturally at the leaves.
		FResolvedActionProperty SearchBagsRecursive(const UScriptStruct* Struct, const void* Container, FName PropertyName)
		{
			if (!Struct || !Container)
			{
				return { };
			}

			const UScriptStruct* InstancedBagStruct = TBaseStructure<FInstancedPropertyBag>::Get();

			for (TFieldIterator<FProperty> It(Struct); It; ++It)
			{
				FStructProperty* StructProp = CastField<FStructProperty>(*It);
				if (!StructProp)
				{
					continue;
				}

				const void* InnerContainer = StructProp->ContainerPtrToValuePtr<void>(Container);

				if (StructProp->Struct == InstancedBagStruct)
				{
					FResolvedActionProperty Resolved = TryResolveInBag(static_cast<const FInstancedPropertyBag*>(InnerContainer), PropertyName);
					if (Resolved.Property)
					{
						return Resolved;
					}
					continue;
				}

				FResolvedActionProperty Recurse = SearchBagsRecursive(StructProp->Struct, InnerContainer, PropertyName);
				if (Recurse.Property)
				{
					return Recurse;
				}
			}
			return { };
		}
	} // namespace BindingUtilsPrivate

	FName MakePathName(TConstArrayView<FName> Segments)
	{
		if (Segments.IsEmpty())
		{
			return NAME_None;
		}

		if (Segments.Num() == 1)
		{
			return Segments.Last();
		}

		TStringBuilder<256> Builder;
		Segments[0].AppendString(Builder);
		for (int32 Index = 1; Index < Segments.Num(); ++Index)
		{
			Builder.AppendChar(TEXT('.'));
			Segments[Index].AppendString(Builder);
		}

		return FName(Builder.ToView());
	}

	bool ArePropertiesBindingCompatible(const FProperty* FromBag, const FProperty* ToAction)
	{
		check(FromBag);
		check(ToAction);

		if (ToAction->SameType(FromBag))
		{
			return true;
		}

		// FFloatProperty <-> FDoubleProperty in either direction. Blueprint emits "float"
		// pin literals through MakeLiteralDouble (MakeLiteralFloat has no UFUNCTION
		// marker), so the bag entry can be FDoubleProperty while the action UPROPERTY
		// is FFloatProperty -- and vice versa when an action field is typed double.
		// Conversion happens at copy time in CopyCompatibleValue.
		const bool bFromFloat  = FromBag->IsA<FFloatProperty>();
		const bool bFromDouble = FromBag->IsA<FDoubleProperty>();
		const bool bToFloat    = ToAction->IsA<FFloatProperty>();
		const bool bToDouble   = ToAction->IsA<FDoubleProperty>();
		if ((bFromFloat || bFromDouble) && (bToFloat || bToDouble))
		{
			return true;
		}

		const FObjectPropertyBase* ActionObj = CastField<FObjectPropertyBase>(ToAction);
		const FObjectPropertyBase* BagObj = CastField<FObjectPropertyBase>(FromBag);

		return ActionObj && BagObj && BagObj->PropertyClass->IsChildOf(ActionObj->PropertyClass);
	}

	bool CopyCompatibleValue(const FProperty* FromProp, const void* FromAddr, const FProperty* ToProp, void* ToAddr)
	{
		if (!FromProp || !ToProp || !FromAddr || !ToAddr)
		{
			return false;
		}

		// Exact-type match: strict memcpy via the destination property's CopyCompleteValue.
		if (ToProp->SameType(FromProp))
		{
			ToProp->CopyCompleteValue(ToAddr, FromAddr);
			return true;
		}

		// Float <-> double conversion. Read via the source's typed getter to avoid relying on
		// the byte-level layout of either property; cast via static_cast<double>, write via the
		// destination's typed setter.
		const FFloatProperty*  FromFloat  = CastField<FFloatProperty>(FromProp);
		const FDoubleProperty* FromDouble = CastField<FDoubleProperty>(FromProp);
		if (FromFloat || FromDouble)
		{
			const double Value = FromFloat
				? static_cast<double>(FromFloat->GetPropertyValue(FromAddr))
				: FromDouble->GetPropertyValue(FromAddr);

			if (const FFloatProperty* ToFloat = CastField<FFloatProperty>(ToProp))
			{
				ToFloat->SetPropertyValue(ToAddr, static_cast<float>(Value));
				return true;
			}
			if (const FDoubleProperty* ToDouble = CastField<FDoubleProperty>(ToProp))
			{
				ToDouble->SetPropertyValue(ToAddr, Value);
				return true;
			}
		}

		// Object subclass widening: pointer copy is type-stable across an IsChildOf relation.
		// Mirrors the asymmetric direction (FromBag IsChildOf ToAction) ArePropertiesBindingCompatible
		// admits so the two helpers stay in sync on accepted shapes.
		const FObjectPropertyBase* FromObj = CastField<FObjectPropertyBase>(FromProp);
		const FObjectPropertyBase* ToObj   = CastField<FObjectPropertyBase>(ToProp);
		if (FromObj && ToObj && FromObj->PropertyClass->IsChildOf(ToObj->PropertyClass))
		{
			ToProp->CopyCompleteValue(ToAddr, FromAddr);
			return true;
		}

		return false;
	}

	FResolvedActionProperty ResolveProperty(const void* ContainerPtr, const UScriptStruct* OwningStruct, FName PropertyName)
	{
		if (!ContainerPtr || !OwningStruct || PropertyName.IsNone())
		{
			return { };
		}

		if (FProperty* Direct = OwningStruct->FindPropertyByName(PropertyName))
		{
			return FResolvedActionProperty
			{
				.Property = Direct,
				.ValueAddress = Direct->ContainerPtrToValuePtr<void>(ContainerPtr)
			};
		}

		// Property living inside an FInstancedPropertyBag reachable via wrapper structs
		// (e.g. FGeneratorSourceParameterStore::Parameters, FSubsonicParameterStore::Parameters).
		return BindingUtilsPrivate::SearchBagsRecursive(OwningStruct, ContainerPtr, PropertyName);
	}

	FResolvedActionProperty ResolvePropertyByPath(const void* ContainerPtr, const UScriptStruct* OwningStruct, FName PropertyName)
	{
		if (!ContainerPtr || !OwningStruct || PropertyName.IsNone())
		{
			return { };
		}

		TStringBuilder<256> NameBuilder;
		PropertyName.ToString(NameBuilder);
		const FStringView NameView(NameBuilder);

		// Splits a segment that may carry a "[N]" suffix into its property name and
		// optional integer index. "Modifiers[0]" -> ("Modifiers", 0); "Sound" -> ("Sound", INDEX_NONE).
		auto ParseSegment = [](FStringView SegmentView, FName& OutName, int32& OutArrayIndex)
		{
			OutArrayIndex = INDEX_NONE;

			int32 BracketStart = INDEX_NONE;
			if (!SegmentView.FindChar(TEXT('['), BracketStart))
			{
				OutName = FName(SegmentView);
				return;
			}

			OutName = FName(SegmentView.Left(BracketStart));

			const FStringView AfterBracket = SegmentView.RightChop(BracketStart + 1);
			int32 BracketEnd = INDEX_NONE;
			if (!AfterBracket.FindChar(TEXT(']'), BracketEnd))
			{
				return;
			}

			OutArrayIndex = FCString::Atoi(AfterBracket.GetData());
		};

		const UScriptStruct* InstancedBagStruct = TBaseStructure<FInstancedPropertyBag>::Get();
		const UScriptStruct* InstancedStructStruct = TBaseStructure<FInstancedStruct>::Get();

		const void* CurrentContainer = ContainerPtr;
		const UScriptStruct* CurrentStruct = OwningStruct;

		int32 SegmentStart = 0;
		while (SegmentStart < NameView.Len())
		{
			int32 RelativeDot = INDEX_NONE;
			const FStringView Tail = NameView.RightChop(SegmentStart);
			Tail.FindChar(TEXT('.'), RelativeDot);
			const int32 SegmentEnd = (RelativeDot == INDEX_NONE) ? NameView.Len() : SegmentStart + RelativeDot;
			const bool bIsLastSegment = (SegmentEnd == NameView.Len());

			FName SegmentName;
			int32 ArrayIndex = INDEX_NONE;
			ParseSegment(NameView.Mid(SegmentStart, SegmentEnd - SegmentStart), SegmentName, ArrayIndex);

			FProperty* Found = CurrentStruct ? CurrentStruct->FindPropertyByName(SegmentName) : nullptr;
			if (!Found)
			{
				return { };
			}

			// Array indexing: "Modifiers[N]" -- the property must be an FArrayProperty and
			// the index must be in range. The element value sits at FScriptArrayHelper::GetRawPtr(N);
			// when the path continues past this segment, descend into the element's struct (unwrapping
			// FInstancedStruct if the array element is one).
			if (ArrayIndex != INDEX_NONE)
			{
				FArrayProperty* ArrayProp = CastField<FArrayProperty>(Found);
				if (!ArrayProp)
				{
					return { };
				}

				FScriptArrayHelper ArrayHelper(ArrayProp, ArrayProp->ContainerPtrToValuePtr<void>(const_cast<void*>(CurrentContainer)));
				if (ArrayIndex < 0 || ArrayIndex >= ArrayHelper.Num())
				{
					return { };
				}

				void* ElementAddr = ArrayHelper.GetRawPtr(ArrayIndex);

				if (bIsLastSegment)
				{
					return FResolvedActionProperty
					{
						.Property = ArrayProp->Inner,
						.ValueAddress = ElementAddr
					};
				}

				FStructProperty* InnerStructProp = CastField<FStructProperty>(ArrayProp->Inner);
				if (!InnerStructProp)
				{
					return { };
				}

				if (InnerStructProp->Struct == InstancedStructStruct)
				{
					const FInstancedStruct* Inst = static_cast<const FInstancedStruct*>(ElementAddr);
					CurrentStruct = Inst->GetScriptStruct();
					CurrentContainer = Inst->GetMemory();
					if (!CurrentStruct || !CurrentContainer)
					{
						return { };
					}
				}
				else
				{
					CurrentStruct = InnerStructProp->Struct;
					CurrentContainer = ElementAddr;
				}

				SegmentStart = SegmentEnd + 1; // skip the dot
				continue;
			}

			if (bIsLastSegment)
			{
				return FResolvedActionProperty
				{
					.Property = Found,
					.ValueAddress = Found->ContainerPtrToValuePtr<void>(CurrentContainer)
				};
			}

			FStructProperty* StructProp = CastField<FStructProperty>(Found);
			if (!StructProp)
			{
				// Path passes through a non-struct field -- invalid (no way to descend).
				return { };
			}

			const void* InnerContainer = StructProp->ContainerPtrToValuePtr<void>(CurrentContainer);

			// FInstancedPropertyBag transition: the bag's contents are dynamic and not part
			// of the bag's UScriptStruct, so the next segment is looked up as a bag entry.
			// If that entry is itself an FStructProperty and more path segments follow, the
			// walk continues into the entry's struct value memory.
			if (StructProp->Struct == InstancedBagStruct)
			{
				const int32 BagKeyStart = SegmentEnd + 1; // skip the dot
				if (BagKeyStart >= NameView.Len())
				{
					return { };
				}

				int32 BagKeyRelDot = INDEX_NONE;
				NameView.RightChop(BagKeyStart).FindChar(TEXT('.'), BagKeyRelDot);
				const int32 BagKeyEnd = (BagKeyRelDot == INDEX_NONE) ? NameView.Len() : BagKeyStart + BagKeyRelDot;
				const FName BagKey(NameView.Mid(BagKeyStart, BagKeyEnd - BagKeyStart));

				const FResolvedActionProperty BagEntry = BindingUtilsPrivate::TryResolveInBag(
					static_cast<const FInstancedPropertyBag*>(InnerContainer), BagKey);
				if (!BagEntry.Property)
				{
					return { };
				}

				if (BagKeyEnd == NameView.Len())
				{
					// Bag entry is the terminal segment.
					return BagEntry;
				}

				// More segments follow -- the bag entry must be a FStructProperty for the
				// descent to continue into its struct value memory.
				const FStructProperty* EntryStructProp = CastField<FStructProperty>(BagEntry.Property);
				if (!EntryStructProp)
				{
					return { };
				}

				CurrentContainer = BagEntry.ValueAddress;
				CurrentStruct = EntryStructProp->Struct;
				SegmentStart = BagKeyEnd + 1; // skip the dot
				continue;
			}

			// Unwrap a standalone FInstancedStruct UPROPERTY the same way the array path does,
			// so paths like "SomeField.InnerField" work when SomeField is an FInstancedStruct.
			if (StructProp->Struct == InstancedStructStruct)
			{
				const FInstancedStruct* Inst = static_cast<const FInstancedStruct*>(InnerContainer);
				CurrentStruct = Inst->GetScriptStruct();
				CurrentContainer = Inst->GetMemory();
				if (!CurrentStruct || !CurrentContainer)
				{
					return { };
				}
				SegmentStart = SegmentEnd + 1; // skip the dot
				continue;
			}

			CurrentContainer = InnerContainer;
			CurrentStruct = StructProp->Struct;
			SegmentStart = SegmentEnd + 1; // skip the dot
		}

		return { };
	}

#if WITH_EDITOR
	FStaleBindingsMap FindStaleBindings(const FSubsonicEventCollectionDefinition& Definition, const FCollectionHandle& ParentHandle)
	{
		FStaleBindingsMap StaleBindings;

		for (const TPair<FGameplayTag, FSubsonicEvent>& EventPair : Definition.GetEvents())
		{
			const FSubsonicEvent& Event = EventPair.Value;
			const FEventHandle EventHandle = { .Collection = ParentHandle, .EventName = EventPair.Key.GetTagName() };

			int32 ActionIndex = 0;
			for (const FSubsonicEventActionDefinition& ActionDef : Event.GetActionCollection())
			{
				const FActionHandle ActionHandle = { .Event = EventHandle, .Index = ActionIndex++ };
				const TInstancedStruct<FSubsonicEventActionBase>& Action = ActionDef.GetAction();
				const FSubsonicEventActionBase* ActionBase = Action.GetPtr();
				const UScriptStruct* ActionStructType = Action.GetScriptStruct();
				if (!ActionBase || !ActionStructType)
				{
					continue;
				}

				for (const TPair<FName, FSubsonicEventActionBoundProperties>& BindingPair : ActionBase->GetBindings())
				{
					const FName& ParamName = BindingPair.Key;
					const FPropertyBagPropertyDesc* BagDesc = Event.GetParameters().FindPropertyDescByName(ParamName);
					if (!BagDesc)
					{
						BagDesc = Definition.GetParameters().FindPropertyDescByName(ParamName);
					}

					const bool bNoParamFound = !BagDesc || !BagDesc->CachedProperty;
					for (const FName& BoundPropName : BindingPair.Value.Properties)
					{
						if (!bNoParamFound)
						{
							// const_cast is safe here: ResolvePropertyByPath does not write through
							// ContainerPtr. Only the returned ValueAddress would permit writes, and
							// it is discarded. ResolvePropertyByPath is required (not ResolveProperty)
							// because BoundPropName is a dot- and bracket-qualified path produced by
							// SubsonicPropertyBindingExtension::ComputePropertyPath (e.g. "Context.Sound",
							// "Modifiers[0].Sound"); the leaf-only resolver cannot match such paths
							// and would flag every path-keyed binding as stale.
							FResolvedActionProperty Resolved = ResolvePropertyByPath(const_cast<FSubsonicEventActionBase*>(ActionBase), ActionStructType, BoundPropName);
							if (Resolved.Property && BagDesc->CachedProperty && ArePropertiesBindingCompatible(BagDesc->CachedProperty, Resolved.Property))
							{
								continue;
							}
						}

						StaleBindings.FindOrAdd(ParamName).Add(FStalePropertyHandle { .Action = ActionHandle, .Property = BoundPropName });
					}
				}
			}
		}

		return StaleBindings;
	}

	FName FindRenameCandidate(const FSubsonicEventCollectionDefinition& Definition, FName OldParamName, const TArray<FStalePropertyHandle>& StaleEntries)
	{
		// Collect the set of action property types that were bound to the old parameter name.
		TArray<const FProperty*> StaleActionProps;
		for (const FStalePropertyHandle& Entry : StaleEntries)
		{
			if (const FSubsonicEventActionDefinition* ActionDef = Definition.FindAction(Entry.Action))
			{
				if (const UScriptStruct* ActionStruct = ActionDef->GetAction().GetScriptStruct())
				{
					if (const FProperty* ActionProp = ActionStruct->FindPropertyByName(Entry.Property))
					{
						StaleActionProps.AddUnique(ActionProp);
					}
				}
			}
		}

		if (StaleActionProps.IsEmpty())
		{
			return NAME_None;
		}

		// Collect all parameter names referenced by ANY binding across the ENTIRE collection,
		// so that pre-existing parameters bound elsewhere are excluded as rename candidates.
		TSet<FName> ExistingBoundParams;
		for (const TPair<FGameplayTag, FSubsonicEvent>& EventPair : Definition.GetEvents())
		{
			for (const FSubsonicEventActionDefinition& ActionDef : EventPair.Value.GetActionCollection())
			{
				if (const FSubsonicEventActionBase* ActionBase = ActionDef.GetAction().GetPtr())
				{
					for (const TPair<FName, FSubsonicEventActionBoundProperties>& BindingPair : ActionBase->GetBindings())
					{
						ExistingBoundParams.Add(BindingPair.Key);
					}
				}
			}
		}

		// Scan a single bag for exactly one candidate parameter that:
		// 1. Is NOT the old name
		// 2. Is NOT already referenced by an existing binding
		// 3. Is type-compatible with the stale action properties
		// Returns NAME_None if zero or multiple candidates (ambiguous).
		auto FindCandidateInBag = [&](const UPropertyBag* Bag)
		{
			const FName* BagCandidate = nullptr;

			if (Bag)
			{
				for (const FPropertyBagPropertyDesc& Desc : Bag->GetPropertyDescs())
				{
					if (Desc.Name != OldParamName && !ExistingBoundParams.Contains(Desc.Name) && Desc.CachedProperty)
					{
						const bool bAllCompatible = Algo::AllOf(StaleActionProps, [&Desc](const FProperty* ActionProp)
						{
							return ArePropertiesBindingCompatible(Desc.CachedProperty, ActionProp);
						});

						if (bAllCompatible)
						{
							if (!BagCandidate || *BagCandidate == Desc.Name)
							{
								BagCandidate = &Desc.Name;
							}
							else
							{
								// Ambiguous within this bag
								BagCandidate = nullptr;
								break;
							}
						}
					}
				}
			}
			return BagCandidate;
		};

		// Check collection bags first (most common rename target), then each event bag independently.
		// Scanning per-bag prevents unrelated parameters in other bags from creating false ambiguity.
		if (const FName* Result = FindCandidateInBag(Definition.GetParameters().GetConstParameters().GetPropertyBagStruct()))
		{
			return *Result;
		}

		for (const TPair<FGameplayTag, FSubsonicEvent>& EventPair : Definition.GetEvents())
		{
			if (const FName* Result = FindCandidateInBag(EventPair.Value.GetParameters().GetConstParameters().GetPropertyBagStruct()))
			{
				return *Result;
			}
		}

		return NAME_None;
	}

	void PromptForStaleBindings(const FSubsonicEventCollectionDefinition& Definition, const FStaleBindingsMap& StaleBindings, EStaleBindingResponse& OutResponse)
	{
		// Detect rename candidates for each stale parameter.
		TMap<FName, FName> RenameMap;
		for (const TPair<FName, TArray<FStalePropertyHandle>>& Pair : StaleBindings)
		{
			const FName Candidate = FindRenameCandidate(Definition, Pair.Key, Pair.Value);
			if (!Candidate.IsNone())
			{
				RenameMap.Add(Pair.Key, Candidate);
			}
		}

		const bool bCanRebind = RenameMap.Num() == StaleBindings.Num();

		if (bCanRebind)
		{
			// All stale params have rename candidates -- offer the rebind option.
			TArray<FText> RenameTexts;
			for (const TPair<FName, FName>& Pair : RenameMap)
			{
				RenameTexts.Add(FText::Format(LOCTEXT("RenameMapping", "{0} -> {1}"),
					FText::FromName(Pair.Key), FText::FromName(Pair.Value)));
			}
			const FText RenameList = FText::Join(FText::FromString(TEXT("\r\n\t* ")), RenameTexts);

			const FText Title = LOCTEXT("StaleBindingRename_Title", "Parameter Renamed");
			const FText Message = FText::Format(
				LOCTEXT("StaleBindingRenameWarning",
					"The following parameter(s) have been renamed:\r\n\t{0}\r\n"
					"- Update affected action property bindings to the new name? (Yes)\r\n"
					"- Remove the stale bindings? (No)\r\n"
					"- Cancel the parameter rename? (Cancel)"),
				RenameList);

			const EAppReturnType::Type Result = FMessageDialog::Open(EAppMsgType::YesNoCancel, Message, Title);
			switch (Result)
			{
				case EAppReturnType::Yes:
				{
					OutResponse = EStaleBindingResponse::Rebind;
				}
				break;

				case EAppReturnType::No:
				{
					OutResponse = EStaleBindingResponse::RemoveBindings;
				}
				break;

				case EAppReturnType::Cancel:
				default:
				{
					OutResponse = EStaleBindingResponse::Revert;
				}
				break;
			}
		}
		else
		{
			// No rename candidates -- show the standard removal/revert dialog.
			TArray<FText> ParamTexts;
			Algo::Transform(StaleBindings, ParamTexts, [](const TPair<FName, TArray<FStalePropertyHandle>>& Pair) { return FText::FromName(Pair.Key); });
			const FText ParamList = FText::Join(FText::FromString(TEXT("\r\n\t* ")), ParamTexts);

			const FText Title = LOCTEXT("StaleBindingWarning_Title", "Binding Removal Required");
			const FText Message = FText::Format(
				LOCTEXT("StaleBindingWarning",
					"The following parameter(s) have property bindings that are no longer valid "
					"due to removal or type/name change:\r\n\t{0}\r\n\r\n"
					"Would you like to remove the affected bindings (Yes) or revert the parameter change (No)?"),
				ParamList);

			const EAppReturnType::Type Result = FMessageDialog::Open(EAppMsgType::YesNo, Message, Title);
			OutResponse = Result == EAppReturnType::No
				? EStaleBindingResponse::Revert
				: EStaleBindingResponse::RemoveBindings;
		}
	}
#endif // WITH_EDITOR
} // namespace UE::Subsonic::Core::BindingUtils

#undef LOCTEXT_NAMESPACE
