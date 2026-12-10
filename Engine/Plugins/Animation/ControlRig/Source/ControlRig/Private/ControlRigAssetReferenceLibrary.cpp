// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ControlRigAssetReferenceLibrary.h"
#include "ControlRig.h"
#include "ControlRigRuntimeAsset.h"

bool UControlRigAssetReferenceLibrary::IsControlRigStrongReferenceValid(const FControlRigAssetStrongReference& InRef)
{
	return InRef.IsValid();
}

bool UControlRigAssetReferenceLibrary::IsControlRigSoftReferenceValid(const FControlRigAssetSoftReference& InRef)
{
	return InRef.IsValid();
}

FControlRigAssetStrongReference UControlRigAssetReferenceLibrary::GetStrongReferenceFromSoftReference(const FControlRigAssetSoftReference& InRef, bool bForceLoad)
{
	return InRef.LoadStrongReference(bForceLoad);
}

FControlRigAssetStrongReference UControlRigAssetReferenceLibrary::GetStrongReferenceFromAsset(UObject* InAsset)
{
	if (InAsset == nullptr)
	{
		return FControlRigAssetStrongReference();
	}

	// The constructor stores any Blueprint's generated class, so reject classes that are not Control Rigs.
	const FControlRigAssetStrongReference Reference(InAsset);
	if (!Reference.IsValid() || (Reference.GetControlRigAsset() == nullptr && Reference.GetBlueprintClass().Get() == nullptr))
	{
		UE_LOGF(LogControlRig, Warning, "GetStrongReferenceFromAsset: '%ls' is not a Control Rig asset or class.", *InAsset->GetPathName());
		return FControlRigAssetStrongReference();
	}
	return Reference;
}

FControlRigAssetSoftReference UControlRigAssetReferenceLibrary::GetSoftReferenceFromStrongReference(const FControlRigAssetStrongReference& InRef)
{
	return FControlRigAssetSoftReference(InRef.Get());
}

FControlRigAssetStrongReference UControlRigAssetReferenceLibrary::Conv_ClassToControlRigStrongReference(TSubclassOf<UControlRig> InClass)
{
	return FControlRigAssetStrongReference(InClass);
}

FControlRigAssetStrongReference UControlRigAssetReferenceLibrary::Conv_RuntimeAssetToControlRigStrongReference(UControlRigRuntimeAsset* InAsset)
{
	return FControlRigAssetStrongReference(TObjectPtr<UControlRigRuntimeAsset>(InAsset));
}

FControlRigAssetSoftReference UControlRigAssetReferenceLibrary::Conv_SoftRuntimeAssetToControlRigSoftReference(TSoftObjectPtr<UControlRigRuntimeAsset> InAsset)
{
	return FControlRigAssetSoftReference(InAsset);
}

FControlRigAssetSoftReference UControlRigAssetReferenceLibrary::Conv_SoftClassToControlRigSoftReference(TSoftClassPtr<UControlRig> InClass)
{
	return FControlRigAssetSoftReference(InClass);
}

bool UControlRigAssetReferenceLibrary::EqualEqual_ControlRigAssetSoftReference(const FControlRigAssetSoftReference& A, const FControlRigAssetSoftReference& B)
{
	return A == B;
}

bool UControlRigAssetReferenceLibrary::NotEqual_ControlRigAssetSoftReference(const FControlRigAssetSoftReference& A, const FControlRigAssetSoftReference& B)
{
	return !(A == B);
}

bool UControlRigAssetReferenceLibrary::EqualEqual_ControlRigAssetStrongReference(const FControlRigAssetStrongReference& A, const FControlRigAssetStrongReference& B)
{
	return A == B;
}

bool UControlRigAssetReferenceLibrary::NotEqual_ControlRigAssetStrongReference(const FControlRigAssetStrongReference& A, const FControlRigAssetStrongReference& B)
{
	return !(A == B);
}

FString UControlRigAssetReferenceLibrary::GetControlRigStrongReferencePathName(const FControlRigAssetStrongReference& InRef)
{
	return InRef.GetPathName();
}

FString UControlRigAssetReferenceLibrary::GetControlRigSoftReferencePathName(const FControlRigAssetSoftReference& InRef)
{
	return InRef.GetPathName();
}

FString UControlRigAssetReferenceLibrary::Conv_ControlRigStrongReferenceToString(const FControlRigAssetStrongReference& InRef)
{
	return InRef.GetPathName();
}

FString UControlRigAssetReferenceLibrary::Conv_ControlRigSoftReferenceToString(const FControlRigAssetSoftReference& InRef)
{
	return InRef.GetPathName();
}
