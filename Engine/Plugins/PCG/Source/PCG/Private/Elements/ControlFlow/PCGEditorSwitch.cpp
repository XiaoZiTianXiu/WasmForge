// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Elements/ControlFlow/PCGEditorSwitch.h"

#include "PCGContext.h"
#include "Elements/PCGGather.h"

#if WITH_EDITOR
#include "Interfaces/ITargetPlatform.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#endif

#include UE_INLINE_GENERATED_CPP_BY_NAME(PCGEditorSwitch)

#define LOCTEXT_NAMESPACE "PCGEditorSwitchElement"

bool UPCGEditorSwitchSettings::IsWithEditorActive()
{
#if WITH_EDITOR
    // The active target platforms are the running editor platform in a session and the cook targets during a cook.
    const TArray<ITargetPlatform*>& ActiveTargetPlatforms = GetTargetPlatformManagerRef().GetActiveTargetPlatforms();

    if (ActiveTargetPlatforms.IsEmpty())
    {
        return true;
    }

    for (const ITargetPlatform* TargetPlatform : ActiveTargetPlatforms)
    {
        if (TargetPlatform && TargetPlatform->HasEditorOnlyData())
        {
            return true;
        }
    }
#endif

    return false;
}

FName UPCGEditorSwitchSettings::GetActivePinLabel()
{
    return IsWithEditorActive() ? PCGEditorSwitchConstants::WithEditorLabel : PCGEditorSwitchConstants::StandaloneLabel;
}

bool UPCGEditorSwitchSettings::IsPinStaticallyActive(const FName& PinLabel) const
{
    return PinLabel == GetActivePinLabel();
}

#if WITH_EDITOR
FText UPCGEditorSwitchSettings::GetNodeTooltipText() const
{
    return LOCTEXT("NodeTooltip", "Statically activates the With Editor pin in builds with editor support (editor, Play In Editor, Play Standalone) and the Standalone pin otherwise (cooked and game builds), useful for culling downstream nodes. Cooking resolves to Standalone.");
}
#endif // WITH_EDITOR

TArray<FPCGPinProperties> UPCGEditorSwitchSettings::InputPinProperties() const
{
    TArray<FPCGPinProperties> PinProperties;
    PinProperties.Emplace(PCGPinConstants::DefaultInputLabel, EPCGDataType::Any, /*bInAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true,
        LOCTEXT("InputPinTooltip", "Optional. All input will be forwarded directly to the active output pin."));

    return PinProperties;
}

TArray<FPCGPinProperties> UPCGEditorSwitchSettings::OutputPinProperties() const
{
    TArray<FPCGPinProperties> PinProperties;
    PinProperties.Emplace(PCGEditorSwitchConstants::WithEditorLabel, EPCGDataType::Any, /*bInAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true,
        LOCTEXT("WithEditorPinTooltip", "Editor is present. Generation in Editor or in PIE."));
    PinProperties.Emplace(PCGEditorSwitchConstants::StandaloneLabel, EPCGDataType::Any, /*bInAllowMultipleConnections=*/true, /*bAllowMultipleData=*/true,
        LOCTEXT("StandalonePinTooltip", "Standalone build without Editor present."));

    return PinProperties;
}

FPCGElementPtr UPCGEditorSwitchSettings::CreateElement() const
{
    return MakeShared<FPCGEditorSwitchElement>();
}

bool FPCGEditorSwitchElement::ExecuteInternal(FPCGContext* InContext) const
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FPCGEditorSwitchElement::ExecuteInternal);

    const FName ActivePinLabel = UPCGEditorSwitchSettings::GetActivePinLabel();
    InContext->OutputData = PCGGather::GatherDataForPin(InContext->InputData, PCGPinConstants::DefaultInputLabel, ActivePinLabel);

    return true;
}

#undef LOCTEXT_NAMESPACE
