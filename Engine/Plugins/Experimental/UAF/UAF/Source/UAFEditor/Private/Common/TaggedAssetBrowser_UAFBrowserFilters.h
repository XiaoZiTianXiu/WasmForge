// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TaggedAssetBrowserFilters/TaggedAssetBrowser_CommonFilters.h"
#include "TaggedAssetBrowser_UAFBrowserFilters.generated.h"

#define UE_API UAFEDITOR_API

class USkeleton;

/** 
 * Experimental. Temp filter to allow us to find BP whose BPGC would match a class filter.
 * 
 * Our solution here isn't as robust as we would like. But it does work for UAF Browser MVP needs.
 */
UCLASS(MinimalAPI, DisplayName="Native Classes")
class UTaggedAssetBrowserFilter_NativeClass : public UTaggedAssetBrowserFilter_Class
{
	GENERATED_BODY()

public:

	UE_API virtual void ModifyARFilterInternal(FARFilter& Filter) const override;

	/** True to search for a native parent class, useful for finding BPs whose BPGCs would match but BP itself does not match. */
	UPROPERTY(EditAnywhere, Category = "Filter")
	bool bSearchNativeParentClasses = false;
};


/** Filter for a specifc skeleton */
UCLASS(MinimalAPI, DisplayName="Skeleton")
class UTaggedAssetBrowserFilter_Skeleton : public UTaggedAssetBrowserFilterBase
{
	GENERATED_BODY()

public:

	UE_API virtual FString ToString() const override;
	virtual TOptional<FString> GetInstanceIdentifier() const override { return ToString(); }
	UE_API virtual FText GetTooltip() const override;
	UE_API virtual FSlateIcon GetIcon() const override;

	UE_API virtual void ModifyARFilterInternal(FARFilter& Filter) const override;

	/** Skeleton to search for. */
	UPROPERTY(EditAnywhere, Category = "Filter")
	TObjectPtr<USkeleton> Skeleton;

	/** Name for this class filter, by default will use name of the skeleton */
	UPROPERTY(EditAnywhere, Category = "Filter")
	FName FilterName;
};

#undef UE_API
