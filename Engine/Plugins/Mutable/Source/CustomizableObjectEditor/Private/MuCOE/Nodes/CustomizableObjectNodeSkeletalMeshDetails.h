// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CustomizableObjectNodeDetails.h"
#include "IDetailCustomization.h"

class IDetailLayoutBuilder;
struct FLayoutEditorMeshSection;


class FCustomizableObjectNodeSkeletalMeshDetails : public FCustomizableObjectNodeDetails
{
public:
	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<IDetailCustomization> MakeInstance();

	/** ILayoutDetails interface */
	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:

	void GenerateMeshSectionOptions(TArray<FLayoutEditorMeshSection>& OutMeshSections);

	// Pointer to the node represented in this details
	class UCustomizableObjectNodeSkeletalMesh* Node;
};
