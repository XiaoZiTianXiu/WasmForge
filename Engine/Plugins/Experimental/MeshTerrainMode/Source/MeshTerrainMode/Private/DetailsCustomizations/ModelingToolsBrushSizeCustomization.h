// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IPropertyTypeCustomization.h"

class IDetailLayoutBuilder;

namespace UE::MeshTerrain
{

// defining this here so we can use in FModelingToolsBrushSizeCustomization, should move to some shared constants header/file
class FSculptToolsUIConstants
{
public:
	// sculpt panel packs in the widgets w/ short fixed-width labels
	static constexpr int SculptShortLabelWidth = 40;

};

// Details customization for FBrushToolRadius struct.
// This maybe should be removed in favor of just doing custom UI in FSculptBrushPropertiesDetails...
class FModelingToolsBrushSizeCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, class FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, class IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
};

}