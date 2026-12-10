// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"

class IPropertyHandle;
class IPropertyUtilities;
class SWidget;
struct FWorldConditionContextDataRef;
class UWorldConditionSchema;

/**
 * Type customization for FWorldConditionContextDataRef.
 */

class FWorldConditionContextDataRefDetails : public IPropertyTypeCustomization
{
public:
	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

private:
	/** IPropertyTypeCustomization interface */
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

	void CacheContextData();
	TSharedRef<SWidget> OnGetContent() const;
	FText GetCurrentDesc() const;

	void OnSetContextData(const FName ContextDataName) const;
	FWorldConditionContextDataRef* GetCommonContextDataRef() const;
	
	TArray<FName> CachedContextData;

	const UWorldConditionSchema* Schema = nullptr;
	TArray<const UStruct*> BaseStructs;
	
	IPropertyUtilities* PropUtils = nullptr;
	TSharedPtr<IPropertyHandle> StructProperty;
};
