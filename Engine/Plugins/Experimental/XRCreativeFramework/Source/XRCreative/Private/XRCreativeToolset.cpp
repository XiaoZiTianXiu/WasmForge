// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "XRCreativeToolset.h"

#include "InputMappingContext.h"
#include "XRCreativeLog.h"
#include "Logging/LogMacros.h"

#if WITH_EDITOR
#	include "XRCreativeSettings.h"
#endif

DEFINE_LOG_CATEGORY(LogXRCreativeToolset);

UInputMappingContext* UXRCreativeBlueprintableTool::GetToolInputMappingContext()
{
	UInputMappingContext* InputMappingContext = RightHandedInputMappingContext;
	
	#if WITH_EDITOR
		UXRCreativeEditorSettings* Settings = UXRCreativeEditorSettings::GetXRCreativeEditorSettings();

		if (Settings->Handedness == EXRCreativeHandedness::Left && LeftHandedInputMappingContext)
		{
			InputMappingContext = LeftHandedInputMappingContext;
		}
		else if (Settings->Handedness == EXRCreativeHandedness::Left && !LeftHandedInputMappingContext)
		{
			InputMappingContext = RightHandedInputMappingContext;
			UE_LOGF(LogXRCreativeToolset, Warning, "Handedness is Left but no Left Handed Input Mapping Context found in Toolset - Using RightHand.");
		}
	
	#endif
	
	return InputMappingContext; 
}


