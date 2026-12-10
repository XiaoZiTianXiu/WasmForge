// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "CoreTypes.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyTypeCustomization.h"
#include "Internationalization/Text.h"
#include "Math/IntPoint.h"
#include "Misc/Optional.h"
#include "PropertyHandle.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SComboBox.h"

/**
 * Property type customization for FIntPoint render target resolution properties.
 * Displays a resolution combobox with named presets and an aspect ratio lock.
 */
class FResolutionTypeCustomization : public IPropertyTypeCustomization
{
public:
	struct FNamedResolution
	{
		FText Name = FText::GetEmpty();
		FIntPoint Resolution = FIntPoint::ZeroValue;
		FText ToolTip = FText::GetEmpty();

		FNamedResolution(const FText& InName, const FIntPoint& InResolution, const FText& InToolTip)
			: Name(InName)
			, Resolution(InResolution)
			, ToolTip(InToolTip)
		{
		}
	};
	using FNamedResolutionPtr = TSharedPtr<FNamedResolution>;

	/** Shared preset list, kept in ascending order and terminated by the "Custom" entry. */
	static TArray<FNamedResolutionPtr> NamedResolutions;

	/** Returns the preset with this exact resolution, or the "Custom" entry if none matches. */
	static FNamedResolutionPtr FindNamedResolution(const FIntPoint& InResolution);

	virtual void CustomizeHeader(
		TSharedRef<IPropertyHandle> InPropertyHandle,
		FDetailWidgetRow& InHeaderRow,
		IPropertyTypeCustomizationUtils& InCustomizationUtils) override;
	virtual void CustomizeChildren(
		TSharedRef<IPropertyHandle> InPropertyHandle,
		IDetailChildrenBuilder& InChildBuilder,
		IPropertyTypeCustomizationUtils& InCustomizationUtils) override;

private:
	FText GetResolutionText() const;
	void SetResolution(FNamedResolutionPtr InNamedResolution, ESelectInfo::Type SelectInfo);
	/** Selects the preset matching the property's current value, without treating it as a user edit. */
	void SyncComboBoxToPropertyValue();
	bool GetAspectRatio(double& OutAspectRatio) const;
	void SetDimensionFromAspectRatio(
		const TSharedPtr<IPropertyHandle>& SrcDimHandle,
		const TSharedPtr<IPropertyHandle>& DestDimHandle,
		double AspectRatio);

private:
	TSharedPtr<IPropertyHandle> PropertyHandle;
	TSharedPtr<IPropertyHandle> XPropertyHandle;
	TSharedPtr<IPropertyHandle> YPropertyHandle;

	TSharedPtr<SComboBox<FNamedResolutionPtr>> ResolutionComboBox;

	TOptional<double> LockedAspectRatio = TOptional<double>();

	bool bAspectRatioRecursionGuard = false;
	bool bSettingNamedResolution = false;
};

/**
 * Property type identifier that matches FIntPoint properties by name, selecting them for
 * FResolutionTypeCustomization. Defaults to the scene capture layers' "RenderTargetResolution";
 * passes that size something other than a render target supply their own property name.
 */
class FResolutionPropertyIdentifier : public IPropertyTypeIdentifier
{
public:
	explicit FResolutionPropertyIdentifier(FName InPropertyName = FName("RenderTargetResolution"))
		: PropertyName(InPropertyName)
	{
	}

	virtual bool IsPropertyTypeCustomized(const IPropertyHandle& PropertyHandle) const override
	{
		return PropertyHandle.GetProperty()->GetFName() == PropertyName;
	}

private:
	FName PropertyName;
};

