// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "IPropertyTypeCustomization.h"

class IDetailPropertyRow;
class IPropertyTypeCustomizationUtils;


/** A type customizer that expands a property reference to display the referenced property directly within a details panel. */
class FDisplayClusterEditorPropertyReferenceTypeCustomization : public IPropertyTypeCustomization
{
public:
	typedef TPair<FText, TSharedPtr<IPropertyHandle>> FPropertyHandlePair;

	/** Metadata specifier to provide the path to a property to display. */
	static const FName PropertyPathMetadataKey;

	/** Metadata specifier to provide a path to a property to use as an edit condition. */
	static const FName EditConditionPathMetadataKey;

	/**
	 * Metadata specifier that shows a referenced name property as a picker of the edited actor's components of this class
	 * (a class path, such as /Script/DisplayCluster.DisplayClusterCameraComponent). In the configuration editor the
	 * components are those of its preview actor.
	 */
	static const FName ComponentPickerMetadataKey;

	/** Metadata specifier for the picker's first option, which writes an empty name. */
	static const FName ComponentPickerDefaultOptionMetadataKey;


	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	//~ IPropertyTypeCustomization interface begin
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> InPropertyHandle, FDetailWidgetRow& InHeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> InPropertyHandle, IDetailChildrenBuilder& InChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	//~ IPropertyTypeCustomization interface end

private:
	bool FindPropertyHandles(const FString& PropertyPath, TSharedRef<IPropertyHandle>& InPropertyHandle);
	TSharedPtr<IPropertyHandle> FindPropertyHandle(const FString& PropertyPath, TSharedRef<IPropertyHandle>& InPropertyHandle);

	TSharedPtr<IPropertyHandle> FindRootPropertyHandle(const FString& PropertyPath, TSharedRef<IPropertyHandle>& InPropertyHandle);
	TSharedPtr<IPropertyHandle> GetChildPropertyHandle(const FString& PropertyName, TSharedPtr<IPropertyHandle>& PropertyHandle);

	void OnReferencedPropertyValueChanged(const FPropertyChangedEvent& PropertyChangedEvent);

	bool IsListType(const TSharedPtr<IPropertyHandle>& PropertyHandle);

	TAttribute<bool> CreateEditConditional() const;
	bool IsEditable() const;

	/** Shows the referenced property as a component picker when the reference asks for one (ComponentPickerMetadataKey). */
	void CustomizeComponentPicker(const TSharedRef<IPropertyHandle>& InPropertyHandle, const TSharedRef<IPropertyHandle>& InReferencedPropertyHandle, IDetailPropertyRow& InPropertyRow) const;

	// Customization utils instance to trigger GUI update on referenced value changes
	TWeakPtr<IPropertyUtilities> PropertyUtilities = nullptr;

	TArray<FPropertyHandlePair> ReferencedPropertyHandles;
	TArray<TSharedRef<IPropertyHandle>> EditConditionPropertyHandles;
	bool bIsIteratedList;
};