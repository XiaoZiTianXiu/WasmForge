// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "EnhancedInputEditorSettings.h"
#include "EnhancedInputDeveloperSettings.h"
#include "EnhancedPlayerInput.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(EnhancedInputEditorSettings)

////////////////////////////////////////////////////////////////////////
// UEnhancedInputEditorProjectSettings
UEnhancedInputEditorProjectSettings::UEnhancedInputEditorProjectSettings(const FObjectInitializer& Initializer)
	: Super(Initializer)
	, DefaultEditorInputClass(UEnhancedPlayerInput::StaticClass())
{
}

////////////////////////////////////////////////////////////////////////
// UEnhancedInputEditorSettings
UEnhancedInputEditorSettings::UEnhancedInputEditorSettings()
	: bLogAllInput(false)
	, bAutomaticallyStartConsumingInput(false)
	// By default only show the triggered event 
	, VisibleEventPinsByDefault(static_cast<uint8>(ETriggerEvent::Triggered))
{
}

