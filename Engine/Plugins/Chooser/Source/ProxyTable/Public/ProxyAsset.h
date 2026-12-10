// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "ChooserSignature.h"
#include "IHasContext.h"
#include "StructUtils/InstancedStruct.h"
#include "Misc/Guid.h"
#include "IObjectChooser.h"
#include "ProxyAsset.generated.h"

DECLARE_MULTICAST_DELEGATE_OneParam(FProxyTypeChanged, const UClass* OutputObjectType);

/**
* EXPERIMENTAL: An indirect mapping to an asset. The direct mapping is defined in a Proxy Table.
*/
UCLASS(MinimalAPI,BlueprintType,Experimental)
class UProxyAsset : public UObject, public IHasContextClass
{
	GENERATED_UCLASS_BODY()
public:
	UProxyAsset() {}

	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;

	static PROXYTABLE_API FName TypeTagName;

	PROXYTABLE_API virtual void BeginDestroy() override;

#if WITH_EDITOR
	FProxyTypeChanged OnTypeChanged;
	virtual void PostEditUndo() override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	PROXYTABLE_API virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;

	// caching the resolved type so that on Undo, we can tell if we should fire the changed delegate
	UClass* CachedPreviousType = nullptr;
	EObjectChooserResultType CachedPreviousResultType = EObjectChooserResultType::ObjectResult;

private:
	// Rebinds our delegate subscriptions when the Signature reference has been swapped.
	void UpdateSignatureSubscription();
	void OnReferencedSignatureContextChanged();
	void OnReferencedSignatureOutputTypeChanged(const UClass* OutputObjectType);

	// The signature we currently hold delegate subscriptions on.  Weak, because the Signature pointer can
	// be cleared by undo or the asset deleted between the change happening and us noticing it.
	TWeakObjectPtr<UChooserSignature> SubscribedSignature;

	// Guards against infinite recursion when re-broadcasting along a cyclic reference graph.
	bool bIsBroadcastingSignatureChange = false;

public:
#endif


	// An optional shared Chooser Signature asset to inherit the Result Class, Result Type and Parameters from.
	// While this is set, the values authored below are ignored - but they are preserved, so clearing this
	// restores them.
	UPROPERTY(EditAnywhere, Category = "Signature", Meta = (DisplayPriority = 0, DisallowedClasses = "/Script/Chooser.ChooserTable"))
	TObjectPtr<UChooserSignature> Signature;

	// CODE: do not read this property directly - call GetOutputObjectType(), which resolves the Signature
	// asset reference.  Reading this member only sees the locally authored value, which is ignored whenever
	// a Signature is assigned.
	// Note: the user facing description lives in the ToolTip meta, because UHT would otherwise turn this
	// comment into the editor tooltip.
	UPROPERTY(EditAnywhere, Category = "Proxy", Meta = (ToolTip = "The Class of Object this proxy resolves to", AllowAbstract=true, EditConditionHides, EditCondition="IsUsingLocalSignatureData"))
	TObjectPtr<UClass> Type;

	// CODE: do not read this property directly - call GetResultType(), which resolves the Signature asset
	// reference.  Reading this member only sees the locally authored value, which is ignored whenever a
	// Signature is assigned.
	UPROPERTY(EditAnywhere, Category = "Proxy", Meta = (ToolTip = "The kind of output this proxy has", EditConditionHides, EditCondition="IsUsingLocalSignatureData"))
	EObjectChooserResultType ResultType = EObjectChooserResultType::ObjectResult;

	// CODE: do not read this property directly - call GetContextData(), which resolves the Signature asset
	// reference.  Reading this member only sees the locally authored value, which is ignored whenever a
	// Signature is assigned.  Note that FChooserPropertyBinding::ContextIndex indexes the *resolved* array,
	// so indexing this one directly will silently pick the wrong entry.
	UPROPERTY(EditAnywhere, Meta = (ToolTip = "Parameter Objects or Structs from which the proxy can read or write properties", ExcludeBaseStruct, BaseStruct = "/Script/Chooser.ContextObjectTypeBase", EditConditionHides, EditCondition="IsUsingLocalSignatureData"), Category = "Input")
	TArray<FInstancedStruct> ContextData;

	UPROPERTY()
	FGuid Guid;

	// Returns the UChooserSignature supplying this proxy's signature, or null when the locally authored
	
	const UChooserSignature* GetResolvedSignature() const
	{
		if (!Signature)
		{
			return nullptr;
		}

		// Note ResolveSignatureChain returns its input on a cycle.  Our input is the *referenced* asset
		// rather than this proxy, so we have to map that back to "no signature" ourselves, otherwise a
		// cyclic chain would silently keep using the referenced asset's data - which is not what
		// IsDataValid tells the user will happen.
		bool bIsCycle = false;
		const UChooserSignature* Resolved = UE::Chooser::ResolveSignatureChain(Signature, &bIsCycle);
		return bIsCycle ? nullptr : Resolved;
	}

	// True when the locally authored Type / Result Type / Parameters are the ones actually in use.
	UFUNCTION()
	bool IsUsingLocalSignatureData() const { return GetResolvedSignature() == nullptr; }

	// The kind of output this proxy has.  Prefer this over reading ResultType directly.
	EObjectChooserResultType GetResultType() const
	{
		const UChooserSignature* Resolved = GetResolvedSignature();
		return Resolved ? Resolved->ResultType : ResultType;
	}

	// The Class of Object this proxy resolves to.  Prefer this over reading Type directly.
	// Named to match UChooserSignature::GetOutputObjectType so the two can be used interchangeably.
	UClass* GetOutputObjectType() const
	{
		const UChooserSignature* Resolved = GetResolvedSignature();
		return Resolved ? Resolved->OutputObjectType.Get() : Type.Get();
	}

	virtual TConstArrayView<FInstancedStruct> GetContextData() const override
	{
		const UChooserSignature* Resolved = GetResolvedSignature();
		return Resolved ? TConstArrayView<FInstancedStruct>(Resolved->ContextData) : TConstArrayView<FInstancedStruct>(ContextData);
	}
	virtual FString GetContextOwnerName() const override { return GetName(); }
	virtual UObject* GetContextOwnerAsset() override { return this; }

	UObject* FindProxyObject(struct FChooserEvaluationContext& Context) const;
	FObjectChooserBase::EIteratorStatus FindProxyObjectMulti(FChooserEvaluationContext &Context, FObjectChooserBase::FObjectChooserIteratorCallback Callback) const;

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	TObjectPtr<UClass> ContextClass_DEPRECATED;
	
	virtual void Serialize(FArchive& Ar) override;
	virtual void PostLoad() override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
#endif
};