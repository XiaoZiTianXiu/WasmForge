// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IAvaTagHandleCustomizer.h"

/** Customizer for FAvaTagAlias */
class FAvaTagAliasCustomizer : public IAvaTagHandleCustomizer
{
public:
	//~ Begin IAvaTagHandleCustomizer
	virtual TSharedPtr<IPropertyHandle> GetTagCollectionHandle(const TSharedRef<IPropertyHandle>& InStructHandle) const override;
	virtual const UAvaTagCollection* GetOrLoadTagCollection(const void* InStructRawData) const override;
	virtual void SetTagHandleAdded(const TSharedRef<IPropertyHandle>& InContainerProperty, const FAvaTagHandle& InTagHandle, bool bInAdd) const override;
	virtual bool ContainsTagHandle(const void* InStructRawData, const FAvaTagHandle& InTagHandle) const override;
	virtual FName GetDisplayValueName(const void* InStructRawData) const override;
	virtual bool AllowMultipleTags() const override { return true; }
	virtual bool AllowAliasTags() const override { return false; }
	//~ End IAvaTagHandleCustomizer
};
