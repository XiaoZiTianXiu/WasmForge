// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "BoneSelectionWidget.h"
#include "IPropertyTypeCustomization.h"

class USkeleton;
struct FReferenceSkeleton;

// This builds a custom details view for FBoneNamePair types, showing a bone-selection dropdown for
// both SourceBone and TargetBone. See IRetargetBoneMapSkeletonProvider for source/target skel finding.
class FBoneNamePairCustomization : public IPropertyTypeCustomization
{
public:

	static TSharedRef<IPropertyTypeCustomization> MakeInstance()
	{
		return MakeShared<FBoneNamePairCustomization>();
	}

	// IPropertyTypeCustomization interface
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils) override;
	// IPropertyTypeCustomization interface

private:
	// Make bone-picker widget dropdown if skeleton, otherwise just text entry
	TSharedRef<SWidget> MakeBoneWidget(bool bSource, TSharedPtr<IPropertyHandle> InBoneProperty) const;

	// Writes a chosen bone name back through the given property handle (source or target)
	void OnBoneSelectionChanged(FName InBoneName, TSharedPtr<IPropertyHandle> InBoneProperty) const;

	// Gets the bone name currently stored in the given property handle (source or target)
	FName GetSelectedBone(TSharedPtr<IPropertyHandle> InBoneProperty, bool& bOutMultipleValues) const;

	// Gets the reference skeleton to populate the bone picker for the source or target bone widget
	const FReferenceSkeleton& GetReferenceSkeleton(bool bSource) const;

	// Finds the source or target skeleton
	USkeleton* GetSkeleton(bool bSource) const;

	TSharedPtr<IPropertyHandle> StructProperty;
	TSharedPtr<IPropertyHandle> SourceBoneProperty;
	TSharedPtr<IPropertyHandle> TargetBoneProperty;

	/** Objects being customized, recorded in case they are needed to find the skeleton provider. */
	TArray<TWeakObjectPtr<UObject>> SelectedObjects;
};
