// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "EnvironmentLightingActorDetails.h"

#include "DetailLayoutBuilder.h"

TSharedRef<IDetailCustomization> FEnvironmentLightingActorDetails::MakeInstance()
{
	return MakeShared<FEnvironmentLightingActorDetails>();
}

void FEnvironmentLightingActorDetails::CustomizeDetails(IDetailLayoutBuilder& DetailLayout)
{
	// Hide the Environment category that holds our subobject components since that UI is not useful.
	DetailLayout.HideCategory("Environment");
	
	DetailLayout.HideCategory("Rendering");
	DetailLayout.HideCategory("Physics");
	DetailLayout.HideCategory("HLOD");
	DetailLayout.HideCategory("Activation");
	DetailLayout.HideCategory("Input");
	DetailLayout.HideCategory("Collision");
	DetailLayout.HideCategory("Actor");
	DetailLayout.HideCategory("Lod");
	DetailLayout.HideCategory("Cooking");
	DetailLayout.HideCategory("DataLayers");
	DetailLayout.HideCategory("WorldPartition");
}