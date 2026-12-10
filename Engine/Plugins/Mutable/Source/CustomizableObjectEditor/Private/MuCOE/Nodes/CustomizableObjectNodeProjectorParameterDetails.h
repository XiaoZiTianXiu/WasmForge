// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CustomizableObjectNodeParameterDetails.h"

class FReply;
namespace ESelectInfo { enum Type : int; }

class FString;
class IDetailLayoutBuilder;
class IPropertyHandle;
struct EVisibility;


class FCustomizableObjectNodeProjectorParameterDetails : public FCustomizableObjectNodeParameterDetails
{
public:
	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<class IDetailCustomization> MakeInstance();

	/** ILayoutDetails interface */
	virtual void CustomizeDetails( IDetailLayoutBuilder& DetailBuilder ) override;


private:

	/** The combo box that we use to display a list of bone names for the current Skeletal mesh */
	TSharedPtr<class STextComboBox> BoneSelectionComboBox = nullptr;
	
	FName ProjectorBoneName;
	TSharedPtr<FString> BoneToSelect;
	TArray< TSharedPtr<FString> > BoneComboOptions;

	class UCustomizableObjectNodeProjectorConstant* NodeConstant = nullptr;
	class UCustomizableObjectNodeProjectorParameter* NodeParameter = nullptr;

	FReply OnProjectorCopyPressed() const;
	FReply OnProjectorPastePressed() const;

	class USkeletalMesh* SkeletalMesh = nullptr;

	/** Cache the Reference Skeletal Mesh and the Projector Bone name of the node whose descriptor this class edits */
	void CaptureContextData();

	/** Cache the names of the bones present in the cached Skeletal Mesh */
	void CacheSkeletalMeshBoneNames();
	
	void OnBoneComboBoxSelectionChanged(TSharedPtr<FString> InSelection, ESelectInfo::Type InSelectInfo, TSharedRef<IPropertyHandle> InBoneProperty);
	void OnReferenceSkeletalMeshChanged();
	EVisibility ShouldBoneDropdownBeVisible() const;
};
