// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "AssetRegistry/AssetData.h"
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "IObjectChooser.h"
#include "StructUtils/InstancedStruct.h"
#include "IHasContext.h"
#include "ChooserSignature.generated.h"

class UChooserSignature;

namespace UE::Chooser
{
	// Maximum number of links followed through chained Signature references before giving up.
	inline constexpr int32 MaxSignatureChainDepth = 8;

	/**
	 * Follows InSignature's Signature reference chain and returns the terminal link - the object which
	 * holds the signature data that should actually be used.
	 * Never returns null when InSignature is non null.  If the chain contains a cycle, or is longer than
	 * MaxSignatureChainDepth, returns InSignature itself, which is deterministic regardless of where the
	 * cycle was entered.
	 *
	 * Note what that fallback means depends on what you passed in.  Callers which pass *themselves* (as
	 * UChooserSignature does) get "behaves as though no Signature were set" for free.  Callers which pass
	 * the *referenced* asset (as UProxyAsset does, since it isn't a UChooserSignature) get the referenced
	 * asset back, so they must check OutIsCycle and map it to "no signature" themselves if that's the
	 * behaviour they want.
	 *
	 * @param OutIsCycle	if provided, set to true when a cycle or depth overflow was detected.
	 */
	CHOOSER_API const UChooserSignature* ResolveSignatureChain(const UChooserSignature* InSignature, bool* OutIsCycle = nullptr);

	/**
	 * Serializes InSignature and every asset reachable through its Signature chain, so that
	 * GetContextData() / GetResultType() / GetOutputObjectType() return real data rather than defaults.
	 * Null safe, and guards against cyclic chains.
	 *
	 * Call this from UK2Node::PreloadRequiredAssets on any node which builds its pins from a chooser's or
	 * proxy's resolved signature.  UObject::ConditionalPreload only serializes the object it is called on;
	 * it does not run PostLoad, which is where the chain is otherwise preloaded.  Without this, a chained
	 * Signature asset can still have RF_NeedLoad - and therefore a default/empty ContextData - while the
	 * node is allocating pins, which silently produces no pins for the inherited Parameters and orphans
	 * any existing connections to them.
	 */
	CHOOSER_API void PreloadSignatureChain(UChooserSignature* InSignature);

	/**
	 * Returns true if assigning InCandidate as InOwner's Signature would close a reference loop through
	 * InOwner - ie InCandidate's chain leads back to InOwner, or is InOwner.
	 *
	 * This is deliberately narrower than ResolveSignatureChain's OutIsCycle, which also reports a cycle
	 * that exists purely between other assets, and reports a chain that is merely longer than
	 * MaxSignatureChainDepth.  Neither of those is caused by - or fixable by - this assignment, so they
	 * must not be used to reject the user's edit.
	 */
	CHOOSER_API bool WouldSignatureReferenceCreateCycle(const UChooserSignature* InOwner, const UChooserSignature* InCandidate);
}

/**
* Data table used to choose an asset based on input parameters
*/
UCLASS(MinimalAPI, BlueprintType)
class UChooserSignature : public UObject, public IHasContextClass
{
	GENERATED_UCLASS_BODY()
public:
	UChooserSignature() {}

	// An optional shared Chooser Signature asset to inherit the Result Type, Result Class and Parameters from.
	// While this is set, the values authored below are ignored - but they are preserved, so clearing this
	// restores them.
	UPROPERTY(EditAnywhere, Category = "Signature", Meta = (DisplayPriority = 0, DisallowedClasses = "/Script/Chooser.ChooserTable", EditConditionHides, EditCondition="SupportsSignatureAsset"))
	TObjectPtr<UChooserSignature> Signature;

	// CODE: do not read this property directly - call GetResultType(), which resolves the Signature asset
	// reference and (on a nested chooser) the root chooser.  Reading this member only sees the locally
	// authored value, which is ignored whenever a Signature is assigned.
	// Note: the user facing description lives in the ToolTip meta, because UHT would otherwise turn this
	// comment into the editor tooltip.
    UPROPERTY(EditAnywhere, DisplayName = "Result Type", Category="Result", Meta = (ToolTip = "The kind of output this chooser has (Object or Class or No primary result)", EditConditionHides, EditCondition="IsUsingLocalSignatureData && ResultType != EObjectChooserResultType::NoPrimaryResult"))
    EObjectChooserResultType ResultType = EObjectChooserResultType::ObjectResult;

	// CODE: do not read this property directly - call GetOutputObjectType(), which resolves the Signature
	// asset reference and (on a nested chooser) the root chooser.  Reading this member only sees the locally
	// authored value, which is ignored whenever a Signature is assigned.
	UPROPERTY(EditAnywhere, DisplayName= "Result Class", Category="Result", Meta = (ToolTip = "The Class of Object this Chooser returns when ResultType is set to ObjectOfType, or the Parent Class of the Classes returned by this chooser when ResultType is set to ClassOfType", AllowAbstract=true, EditConditionHides, EditCondition="IsUsingLocalSignatureData && ResultType != EObjectChooserResultType::NoPrimaryResult"))
	TObjectPtr<UClass> OutputObjectType;

	// CODE: do not read this property directly - call GetContextData(), which resolves the Signature asset
	// reference and (on a nested chooser) the root chooser.  Reading this member only sees the locally
	// authored value, which is ignored whenever a Signature is assigned.  Note that
	// FChooserPropertyBinding::ContextIndex indexes the *resolved* array, so indexing this one directly will
	// silently pick the wrong entry.
	UPROPERTY(EditAnywhere, NoClear, DisplayName = "Parameters", Meta = (ToolTip = "Parameter Objects or Structs from which the chooser can read or write properties", ExcludeBaseStruct, BaseStruct = "/Script/Chooser.ContextObjectTypeBase", EditConditionHides, EditCondition="IsUsingLocalSignatureData"), Category = "Parameters")
	TArray<FInstancedStruct> ContextData;

	// Whether this asset can inherit its signature from a shared UChooserSignature asset.
	// Subclasses which build their Parameters from their own data (eg UAF chooser tables, whose context is
	// generated from their UAF shared variables) override this to opt out: the Signature picker is then
	// hidden, and any Signature which somehow got assigned is ignored.
	UFUNCTION()
	virtual bool SupportsSignatureAsset() const { return true; }

	// True when the locally authored Result Type / Result Class / Parameters below are the ones actually in
	// use - ie no Signature is assigned, the subclass opted out, or the reference chain was cyclic.
	UFUNCTION()
	bool IsUsingLocalSignatureData() const { return GetResolvedSignature() == GetSignatureOwner(); }

	CHOOSER_API virtual void PostLoad() override;
	CHOOSER_API virtual void BeginDestroy() override;

#if WITH_EDITOR
	// Broadcast when the effective Result Class or Result Type changes - including when it changes because
	// the Signature reference was assigned, cleared, or edited.
	FChooserOutputObjectTypeChanged OnOutputObjectTypeChanged;

	CHOOSER_API virtual void PostEditUndo() override;
	CHOOSER_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	CHOOSER_API virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

protected:
	// The object which holds the authoritative signature data (ResultType, OutputObjectType, ContextData)
	// for this object, before the Signature reference is followed.  UChooserTable overrides this to return
	// the root chooser, so that nested choosers always share the root's signature.
	virtual const UChooserSignature* GetSignatureOwner() const { return this; }

#if WITH_EDITOR
	// Recompile in response to the referenced Signature's data changing.
	// UChooserTable overrides this to compile its nested choosers as well.
	CHOOSER_API virtual void CompileForSignatureChange();

	// Rebinds our delegate subscriptions when the Signature reference has been swapped.
	CHOOSER_API void UpdateSignatureSubscription();

	// Diffs the currently resolved signature against the cached copy and updates the cache.
	// Returns true if anything changed, with the two out params saying which parts did.
	CHOOSER_API bool RefreshCachedSignatureData(bool& bOutOutputTypeChanged, bool& bOutContextDataChanged);

	// Diffs the resolved signature against the cache, then recompiles and broadcasts only for the parts
	// which actually changed.  Use this on any path which can't tell from the event what changed.
	CHOOSER_API void CompileAndBroadcastSignatureChanges();
#endif

public:
	// Returns the UChooserSignature whose ResultType, OutputObjectType and ContextData this object
	// actually uses.  Never returns null.
	const UChooserSignature* GetResolvedSignature() const
	{
		const UChooserSignature* Owner = GetSignatureOwner();

		// Subclasses which opt out ignore any assigned Signature entirely.
		if (!Owner->SupportsSignatureAsset())
		{
			return Owner;
		}

		return UE::Chooser::ResolveSignatureChain(Owner);
	}

	// The kind of output this chooser has.  Prefer this over reading ResultType directly, so that
	// nested choosers and Signature references resolve correctly.
	EObjectChooserResultType GetResultType() const { return GetResolvedSignature()->ResultType; }

	// The Class of Object (or parent Class of the Classes) this chooser returns.  Prefer this over
	// reading OutputObjectType directly, so that nested choosers and Signature references resolve correctly.
	UClass* GetOutputObjectType() const { return GetResolvedSignature()->OutputObjectType; }

	// IHasContextClass implementation
	virtual TConstArrayView<FInstancedStruct> GetContextData() const override { return GetResolvedSignature()->ContextData; }
	virtual FString GetContextOwnerName() const override { return GetName(); }
	virtual UObject* GetContextOwnerAsset() override { return this; }

private:
#if WITH_EDITOR
	void OnReferencedSignatureContextChanged();
	void OnReferencedSignatureOutputTypeChanged(const UClass* OutputObjectType);

	// The signature we currently hold delegate subscriptions on.  Weak, because the Signature pointer can be
	// cleared by undo or the asset deleted between the change happening and us noticing it.
	TWeakObjectPtr<UChooserSignature> SubscribedSignature;

	// Guards against infinite recursion when re-broadcasting along a cyclic reference graph.
	bool bIsBroadcastingSignatureChange = false;
#endif

#if WITH_EDITORONLY_DATA
	// caching the resolved OutputObjectType and ResultType so that on Undo, we can tell if we should fire
	// the changed delegate.  These cache the *resolved* values, so that undoing a change to the Signature
	// reference is detected the same way as undoing a change to the local values.
	UClass* CachedPreviousOutputObjectType = nullptr;
	EObjectChooserResultType CachedPreviousResultType = EObjectChooserResultType::ObjectResult;

	// Cached copy of the resolved ContextData, so that edit paths which don't say what changed can tell
	// whether the signature actually changed before paying for a recompile.
	//
	// UPROPERTY so the UClass/UScriptStruct references inside the entries are kept alive and GC visible.
	// Transient because it's purely a change-detection cache.
	// NonTransactional is load bearing: Transient alone does NOT keep a property out of the transaction
	// buffer (FProperty::ShouldSerializeValue only skips CPF_Transient when the archive IsPersistent, and
	// a transaction archive is not).  Without it, undo would restore this cache in lockstep with
	// ContextData and Signature, RefreshCachedSignatureData would then see no difference, and bindings
	// would be left compiled against the pre-undo Parameters.
	UPROPERTY(Transient, NonTransactional)
	TArray<FInstancedStruct> CachedPreviousContextData;
#endif
};


