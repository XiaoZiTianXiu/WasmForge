// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "ChooserSignature.h"

#include "Containers/Array.h"

#if WITH_EDITOR
#include "Chooser.h"
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(ChooserSignature)

#define LOCTEXT_NAMESPACE "ChooserSignature"

const UChooserSignature* UE::Chooser::ResolveSignatureChain(const UChooserSignature* InSignature, bool* OutIsCycle)
{
	if (OutIsCycle)
	{
		*OutIsCycle = false;
	}

	if (InSignature == nullptr)
	{
		return nullptr;
	}

	TArray<const UChooserSignature*, TInlineAllocator<MaxSignatureChainDepth>> Visited;
	Visited.Add(InSignature);

	const UChooserSignature* Current = InSignature;
	while (const UChooserSignature* Next = Current->Signature.Get())
	{
		if (Visited.Contains(Next) || Visited.Num() >= MaxSignatureChainDepth)
		{
			if (OutIsCycle)
			{
				*OutIsCycle = true;
			}
			// Degrade to the local (un-inherited) data.  Returning the entry point rather than some
			// arbitrary node of the cycle keeps this deterministic regardless of where we entered.
			return InSignature;
		}

		Visited.Add(Next);
		Current = Next;
	}

	return Current;
}

bool UE::Chooser::WouldSignatureReferenceCreateCycle(const UChooserSignature* InOwner, const UChooserSignature* InCandidate)
{
	if (InOwner == nullptr || InCandidate == nullptr)
	{
		return false;
	}

	// Walk the candidate's chain looking for InOwner.  The visited set is what terminates the walk if the
	// candidate's chain contains a pre-existing cycle of its own - in that case we fall out and return
	// false, because that cycle is not this assignment's doing.
	TArray<const UChooserSignature*, TInlineAllocator<MaxSignatureChainDepth>> Visited;

	const UChooserSignature* Current = InCandidate;
	while (Current != nullptr && !Visited.Contains(Current))
	{
		if (Current == InOwner)
		{
			return true;
		}

		Visited.Add(Current);
		Current = Current->Signature.Get();
	}

	return false;
}

void UE::Chooser::PreloadSignatureChain(UChooserSignature* InSignature)
{
	TArray<UChooserSignature*, TInlineAllocator<MaxSignatureChainDepth>> Visited;

	UChooserSignature* Current = InSignature;
	while (Current != nullptr && !Visited.Contains(Current) && Visited.Num() < MaxSignatureChainDepth)
	{
		Visited.Add(Current);

		Current->ConditionalPreload();

		// Read Signature only after preloading Current: until Current has been serialized its Signature
		// reference isn't populated yet.
		Current = Current->Signature.Get();
	}
}

UChooserSignature::UChooserSignature(const FObjectInitializer& Initializer)
	: Super(Initializer)
{

}

void UChooserSignature::PostLoad()
{
	Super::PostLoad();

	if (Signature)
	{
		// Make sure the referenced signature's data is readable before anything resolves through it.
		// ConditionalPreload must come first: ConditionalPostLoad ensures on objects which still have
		// RF_NeedLoad set.  Both are no-ops on a second visit, so a cyclic reference can't recurse here.
		Signature->ConditionalPreload();
		Signature->ConditionalPostLoad();
	}

#if WITH_EDITOR
	UpdateSignatureSubscription();

	// Seed the change detection cache, so the first edit doesn't look like a signature change.
	CachedPreviousOutputObjectType = GetOutputObjectType();
	CachedPreviousResultType = GetResultType();
	CachedPreviousContextData.Reset();
	CachedPreviousContextData.Append(GetContextData());
#endif
}

void UChooserSignature::BeginDestroy()
{
#if WITH_EDITOR
	if (UChooserSignature* Subscribed = SubscribedSignature.Get())
	{
		Subscribed->OnContextClassChanged.RemoveAll(this);
		Subscribed->OnOutputObjectTypeChanged.RemoveAll(this);
	}
	SubscribedSignature = nullptr;
#endif

	Super::BeginDestroy();
}

#if WITH_EDITOR

void UChooserSignature::CompileForSignatureChange()
{
	Compile(true);
}

bool UChooserSignature::RefreshCachedSignatureData(bool& bOutOutputTypeChanged, bool& bOutContextDataChanged)
{
	// Resolve once - this runs on every editor operation which reports no property, so it's worth not
	// walking the signature chain three times.
	const UChooserSignature* Resolved = GetResolvedSignature();
	UClass* ResolvedOutputObjectType = Resolved->OutputObjectType;
	const EObjectChooserResultType ResolvedResultType = Resolved->ResultType;
	const TConstArrayView<FInstancedStruct> ResolvedContextData = Resolved->ContextData;

	bOutOutputTypeChanged = CachedPreviousOutputObjectType != ResolvedOutputObjectType
		|| CachedPreviousResultType != ResolvedResultType;

	// FInstancedStruct::operator== deep compares, so this correctly detects changes to entry types which
	// this module doesn't know about (eg UAF's FUAFSharedVariablesContext).
	bOutContextDataChanged = CachedPreviousContextData.Num() != ResolvedContextData.Num();
	if (!bOutContextDataChanged)
	{
		for (int32 Index = 0; Index < ResolvedContextData.Num(); ++Index)
		{
			if (CachedPreviousContextData[Index] != ResolvedContextData[Index])
			{
				bOutContextDataChanged = true;
				break;
			}
		}
	}

	if (bOutOutputTypeChanged)
	{
		CachedPreviousOutputObjectType = ResolvedOutputObjectType;
		CachedPreviousResultType = ResolvedResultType;
	}

	if (bOutContextDataChanged)
	{
		CachedPreviousContextData.Reset();
		CachedPreviousContextData.Append(ResolvedContextData);
	}

	return bOutOutputTypeChanged || bOutContextDataChanged;
}

void UChooserSignature::CompileAndBroadcastSignatureChanges()
{
	bool bOutputTypeChanged = false;
	bool bContextDataChanged = false;
	RefreshCachedSignatureData(bOutputTypeChanged, bContextDataChanged);

	// Only the Parameters affect how property bindings compile, so a recompile is only warranted when
	// those actually changed.  CompileForSignatureChange is CompileAll on a ChooserTable, which is
	// expensive on large tables.
	if (bContextDataChanged)
	{
		CompileForSignatureChange();
		OnContextClassChanged.Broadcast();
	}

	if (bOutputTypeChanged)
	{
		// RefreshCachedSignatureData just updated this to the resolved value.
		OnOutputObjectTypeChanged.Broadcast(CachedPreviousOutputObjectType);
	}
}

void UChooserSignature::UpdateSignatureSubscription()
{
	// Subclasses which opt out ignore any assigned Signature, so don't subscribe to it either.
	UChooserSignature* Target = SupportsSignatureAsset() ? Signature.Get() : nullptr;

	if (SubscribedSignature.Get() == Target)
	{
		return;
	}

	if (UChooserSignature* Old = SubscribedSignature.Get())
	{
		Old->OnContextClassChanged.RemoveAll(this);
		Old->OnOutputObjectTypeChanged.RemoveAll(this);
	}

	SubscribedSignature = Target;

	if (Target)
	{
		Target->OnContextClassChanged.AddUObject(this, &UChooserSignature::OnReferencedSignatureContextChanged);
		Target->OnOutputObjectTypeChanged.AddUObject(this, &UChooserSignature::OnReferencedSignatureOutputTypeChanged);
	}
}

void UChooserSignature::OnReferencedSignatureContextChanged()
{
	if (bIsBroadcastingSignatureChange)
	{
		return;
	}
	TGuardValue<bool> Guard(bIsBroadcastingSignatureChange, true);

	// Diff rather than compiling unconditionally: the referenced signature may have broadcast for a change
	// which doesn't affect the data we inherit from it.
	CompileAndBroadcastSignatureChanges();
}

void UChooserSignature::OnReferencedSignatureOutputTypeChanged(const UClass*)
{
	if (bIsBroadcastingSignatureChange)
	{
		return;
	}
	TGuardValue<bool> Guard(bIsBroadcastingSignatureChange, true);

	// Re-broadcast our own resolved values rather than the incoming one, so that this composes correctly
	// through chained signatures and through the nested chooser indirection.
	CompileAndBroadcastSignatureChanges();
}

void UChooserSignature::PostEditUndo()
{
	Super::PostEditUndo();

	// Undo can swap the Signature pointer with no property event, so resync the subscription before
	// testing whether the resolved values changed.
	UpdateSignatureSubscription();

	bool bOutputTypeChanged = false;
	bool bContextDataChanged = false;
	RefreshCachedSignatureData(bOutputTypeChanged, bContextDataChanged);

	if (bContextDataChanged)
	{
		CompileForSignatureChange();
	}

	if (bOutputTypeChanged)
	{
		OnOutputObjectTypeChanged.Broadcast(GetOutputObjectType());
	}

	// Undo can change rows and columns as well as the signature, so always let widgets rebuild here.
	// This matches the behaviour before signature support was added.
	OnContextClassChanged.Broadcast();
}

void UChooserSignature::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	static const FName SignatureName = "Signature";
	static const FName OutputObjectTypeName = "OutputObjectType";
	static const FName ResultTypeName = "ResultType";

	const FName PropertyName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;

	if (PropertyName == SignatureName)
	{
		// Reject a Signature reference which would form a cycle *through this asset*, rather than silently
		// degrading to the local data and leaving the user wondering why nothing was inherited.
		//
		// Only on a real edit of the property, and only for a loop this assignment actually closes.  A
		// cycle that exists purely between other signature assets, or a chain that is merely deeper than
		// MaxSignatureChainDepth, is neither caused nor fixed by clearing this reference - those degrade
		// gracefully via GetResolvedSignature and are reported by IsDataValid.  Clearing here on anything
		// broader would silently destroy user authored data on unrelated edits.
		if (UE::Chooser::WouldSignatureReferenceCreateCycle(this, Signature))
		{
			UE_ASSET_LOG(LogChooser, Warning, this,
				TEXT("Signature reference '%s' was rejected because it would create a circular reference."),
				*Signature->GetPathName());
			Signature = nullptr;
		}
	}

	if (PropertyName == SignatureName || PropertyName == NAME_None)
	{
		// Non destructive, so it's fine to resync on any event which might have swapped the pointer.
		UpdateSignatureSubscription();
	}

	if (PropertyChangedEvent.Property == nullptr)
	{
		// Property is null on a lot of editor operations - category wide resets, some undo paths, and the
		// many chooser table editor actions which call PostEditChange() with no property.  We can't tell
		// what changed from the event, so diff the resolved signature against the cache and only pay for
		// a recompile if it really changed.
		CompileAndBroadcastSignatureChanges();
		return;
	}

	if (PropertyName == SignatureName)
	{
		// Assigning or clearing a Signature can change every part of the signature at once - but it can
		// also change nothing (eg a Signature whose data matches the local data), so diff it too.
		CompileAndBroadcastSignatureChanges();
	}
	else if (PropertyName == OutputObjectTypeName)
	{
		if (CachedPreviousOutputObjectType != GetOutputObjectType())
		{
			CachedPreviousOutputObjectType = GetOutputObjectType();
			OnOutputObjectTypeChanged.Broadcast(GetOutputObjectType());
		}
	}
	else if (PropertyName == ResultTypeName)
	{
		if (CachedPreviousResultType != GetResultType())
		{
			CachedPreviousResultType = GetResultType();
			OnOutputObjectTypeChanged.Broadcast(GetOutputObjectType());
		}
	}
	else
	{
		// Some other property - most importantly an edit somewhere inside ContextData.  Keep the cache
		// coherent, and recompile only when the Parameters really changed.
		bool bOutputTypeChanged = false;
		bool bContextDataChanged = false;
		RefreshCachedSignatureData(bOutputTypeChanged, bContextDataChanged);

		if (bContextDataChanged)
		{
			CompileForSignatureChange();
		}

		OnContextClassChanged.Broadcast();
	}
}

EDataValidationResult UChooserSignature::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (Signature && SupportsSignatureAsset())
	{
		if (Signature == this)
		{
			Context.AddError(LOCTEXT("SignatureSelfReference",
				"Signature references this asset. The local Result Type / Result Class / Parameters will be used instead."));
			Result = EDataValidationResult::Invalid;
		}
		else
		{
			bool bIsCycle = false;
			UE::Chooser::ResolveSignatureChain(this, &bIsCycle);
			if (bIsCycle)
			{
				Context.AddError(FText::Format(LOCTEXT("SignatureCycle",
					"Signature reference '{0}' forms a circular reference, or exceeds the maximum chain depth ({1}). "
					"The local Result Type / Result Class / Parameters will be used instead."),
					FText::FromString(Signature->GetPathName()),
					FText::AsNumber(UE::Chooser::MaxSignatureChainDepth)));
				Result = EDataValidationResult::Invalid;
			}
		}

		if (Signature->IsA<UChooserTable>())
		{
			Context.AddWarning(LOCTEXT("SignatureIsChooserTable",
				"Signature references a Chooser Table rather than a Chooser Signature asset, which makes the whole "
				"table a load dependency. Use a Chooser Signature asset instead."));
		}
	}

	return Result;
}

#endif // WITH_EDITOR

#undef LOCTEXT_NAMESPACE
