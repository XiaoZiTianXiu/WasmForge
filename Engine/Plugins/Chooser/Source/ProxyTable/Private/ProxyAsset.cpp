// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "ProxyAsset.h"
#include "ProxyTableFunctionLibrary.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ChooserPropertyAccess.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/Package.h"
#include "LookupProxy.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(ProxyAsset)

FName UProxyAsset::TypeTagName = "ProxyType";

void UProxyAsset::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	FString ResultTypeName;
	if (const UClass* OutputType = GetOutputObjectType())
	{
		ResultTypeName = OutputType->GetName();
	}
	Context.AddTag(FAssetRegistryTag(TypeTagName, ResultTypeName, FAssetRegistryTag::TT_Alphabetical));
	
	Super::GetAssetRegistryTags(Context);
}

void UProxyAsset::BeginDestroy()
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

void UProxyAsset::UpdateSignatureSubscription()
{
	if (SubscribedSignature.Get() == Signature)
	{
		return;
	}

	if (UChooserSignature* Old = SubscribedSignature.Get())
	{
		Old->OnContextClassChanged.RemoveAll(this);
		Old->OnOutputObjectTypeChanged.RemoveAll(this);
	}

	SubscribedSignature = Signature;

	if (Signature)
	{
		Signature->OnContextClassChanged.AddUObject(this, &UProxyAsset::OnReferencedSignatureContextChanged);
		Signature->OnOutputObjectTypeChanged.AddUObject(this, &UProxyAsset::OnReferencedSignatureOutputTypeChanged);
	}
}

void UProxyAsset::OnReferencedSignatureContextChanged()
{
	if (bIsBroadcastingSignatureChange)
	{
		return;
	}
	TGuardValue<bool> Guard(bIsBroadcastingSignatureChange, true);

	OnContextClassChanged.Broadcast();
}

void UProxyAsset::OnReferencedSignatureOutputTypeChanged(const UClass*)
{
	if (bIsBroadcastingSignatureChange)
	{
		return;
	}
	TGuardValue<bool> Guard(bIsBroadcastingSignatureChange, true);

	// Re-broadcast our own resolved value rather than the incoming one, so this composes through
	// chained signatures.
	UClass* ResolvedType = GetOutputObjectType();
	const EObjectChooserResultType ResolvedResultType = GetResultType();

	if (CachedPreviousType != ResolvedType || CachedPreviousResultType != ResolvedResultType)
	{
		CachedPreviousType = ResolvedType;
		CachedPreviousResultType = ResolvedResultType;
		OnTypeChanged.Broadcast(ResolvedType);
	}
}

void UProxyAsset::PostEditUndo()
{
	UObject::PostEditUndo();

	// Undo can swap the Signature pointer with no property event, so resync the subscription before
	// testing whether the resolved values changed.
	UpdateSignatureSubscription();

	if (CachedPreviousType != GetOutputObjectType() || CachedPreviousResultType != GetResultType())
	{
		CachedPreviousType = GetOutputObjectType();
		CachedPreviousResultType = GetResultType();
		OnTypeChanged.Broadcast(GetOutputObjectType());
	}

	OnContextClassChanged.Broadcast();
}

EDataValidationResult UProxyAsset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = Super::IsDataValid(Context);

	if (Signature)
	{
		bool bIsCycle = false;
		UE::Chooser::ResolveSignatureChain(Signature, &bIsCycle);
		if (bIsCycle)
		{
			Context.AddError(FText::Format(NSLOCTEXT("ProxyAsset", "SignatureCycle",
				"The Signature chain starting at '{0}' contains a circular reference, or is deeper than the maximum chain depth ({1}), so nothing can be inherited from it. "
				"The local Result Class / Result Type / Parameters will be used instead."),
				FText::FromString(Signature->GetPathName()),
				FText::AsNumber(UE::Chooser::MaxSignatureChainDepth)));
			Result = EDataValidationResult::Invalid;
		}
	}

	return Result;
}

void UProxyAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	UObject::PostEditChangeProperty(PropertyChangedEvent);
	
	static FName SignatureName = "Signature";
	static FName TypeName = "Type";
	static FName ResultTypeName = "ResultType";

	const FName PropertyName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;

	if (PropertyName == SignatureName || PropertyName == NAME_None)
	{
		UpdateSignatureSubscription();
	}

	if (PropertyChangedEvent.Property == nullptr)
	{
		// Property is null (eg on a category-wide reset, or some undo paths), so we can't tell
		// what changed - broadcast everything.
		CachedPreviousType = GetOutputObjectType();
		CachedPreviousResultType = GetResultType();
		OnTypeChanged.Broadcast(GetOutputObjectType());
		OnContextClassChanged.Broadcast();
		return;
	}

	if (PropertyName == SignatureName)
	{
		// Assigning or clearing a Signature can change every part of the signature at once, so fire both.
		CachedPreviousType = GetOutputObjectType();
		CachedPreviousResultType = GetResultType();
		OnTypeChanged.Broadcast(GetOutputObjectType());
		OnContextClassChanged.Broadcast();
	}
	else if (PropertyName == TypeName)
	{
		if (CachedPreviousType != GetOutputObjectType())
		{
			OnTypeChanged.Broadcast(GetOutputObjectType());
		}
		CachedPreviousType = GetOutputObjectType();
	}
	else if (PropertyName == ResultTypeName)
	{
		if (CachedPreviousResultType != GetResultType())
		{
			OnTypeChanged.Broadcast(GetOutputObjectType());
			CachedPreviousResultType = GetResultType();
		}
	}
	else
	{
		OnContextClassChanged.Broadcast();
	}
}

#endif

#if WITH_EDITORONLY_DATA

/////////////////////////////////////////////////////////////////////////////////////////
// Proxy Asset

void UProxyAsset::Serialize(FArchive& Ar)
{
	Super::Serialize(Ar);

#if WITH_EDITORONLY_DATA
	if (Ar.IsLoading())
	{
		if (ContextClass_DEPRECATED)
		{
			ContextData.SetNum(1);
			ContextData[0].InitializeAs<FContextObjectTypeClass>();
			FContextObjectTypeClass& Context = ContextData[0].GetMutable<FContextObjectTypeClass>();
			Context.Class = ContextClass_DEPRECATED;
			Context.Direction = EContextObjectDirection::ReadWrite;
			ContextClass_DEPRECATED = nullptr;
		}

		if (!Guid.IsValid())
		{
			// if we load a ProxyAsset that was created before the Guid, assign it a deterministic guid based on the name and path.
			Guid.A = GetTypeHash(GetName());
			Guid.B = GetTypeHash(GetPackage()->GetPathName());
		}
	}
#endif
}

void UProxyAsset::PostLoad()
{
	Super::PostLoad();

	if (Signature)
	{
		// Make sure the referenced signature's data is readable before anything resolves through it.
		// ConditionalPreload must come first: ConditionalPostLoad ensures on objects which still have
		// RF_NeedLoad set.
		Signature->ConditionalPreload();
		Signature->ConditionalPostLoad();
	}

#if WITH_EDITOR
	UpdateSignatureSubscription();
	CachedPreviousType = GetOutputObjectType();
	CachedPreviousResultType = GetResultType();
#endif
}

void UProxyAsset::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	UObject::PostDuplicate(DuplicateMode);
	if (DuplicateMode == EDuplicateMode::Normal)
	{
		// create a new guid when duplicating
		Guid = FGuid::NewGuid();
	}
}

#endif

UProxyAsset::UProxyAsset(const FObjectInitializer& Initializer)
	: Super(Initializer)
{
}

UObject* UProxyAsset::FindProxyObject(FChooserEvaluationContext& Context) const
{
	return nullptr;
}

FObjectChooserBase::EIteratorStatus UProxyAsset::FindProxyObjectMulti(FChooserEvaluationContext &Context, FObjectChooserBase::FObjectChooserIteratorCallback Callback) const
{
	return FObjectChooserBase::EIteratorStatus::Failed;
}
