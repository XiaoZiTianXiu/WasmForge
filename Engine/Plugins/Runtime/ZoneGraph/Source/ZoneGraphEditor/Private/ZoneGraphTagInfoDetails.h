// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "UnrealClient.h"
#include "IPropertyTypeCustomization.h"
#include "ZoneGraphTypes.h"

class FReply;
class IPropertyHandle;
class SColorBlock;
struct FGeometry;
struct FPointerEvent;

/**
 * Type customization for FZoneGraphTagInfo.
 */
class FZoneGraphTagInfoDetails : public IPropertyTypeCustomization
{
public:
	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	/** IPropertyTypeCustomization interface */
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, class FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, class IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

private:

	FLinearColor GetColor() const;
	FText GetTagDescription() const;

	FReply OnColorPressed(const FGeometry& MyGeometry, const FPointerEvent& MouseEvent);
	void SetColor(FLinearColor NewColor);
	void OnColorPickerCancelled(FLinearColor OriginalColor);

	TSharedPtr<IPropertyHandle> TagProperty;
	TSharedPtr<IPropertyHandle> NameProperty;
	TSharedPtr<IPropertyHandle> ColorProperty;
	TSharedPtr<SColorBlock> ColorWidget;

	class IPropertyUtilities* PropUtils;
	TSharedPtr<IPropertyHandle> StructProperty;

	TArray<FZoneGraphTagInfo> Infos;
};