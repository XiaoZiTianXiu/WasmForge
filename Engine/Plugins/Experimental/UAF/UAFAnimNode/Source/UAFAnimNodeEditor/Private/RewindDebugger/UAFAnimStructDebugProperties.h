// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IPropertyTypeCustomization.h"
#include "UAF/AnimNodeCore/UAFAnimStructDebugProperties.h"

class FStructOnScope;

namespace UE::UAF::Editor
{

// True while PIE is running (not paused) and actively recording.
bool IsLiveRecording();

// Displays traced properties for a Anim Struct Instance (Anim Node or Anim Op)
class FUAFAnimStructDebugPropertiesCustomization : public IPropertyTypeCustomization
{
public:
	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> StructPropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;
	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> StructPropertyHandle, IDetailChildrenBuilder& StructBuilder, IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

private:
	// Keeps deserialized struct-value memory alive for as long as the detail rows exist.
	TArray<TSharedRef<FStructOnScope>> StructScopes;
};

}
