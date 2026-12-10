// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Elements/ControlFlow/PCGPlatformSwitchBase.h"

#include "PCGEditorSwitch.generated.h"

namespace PCGEditorSwitchConstants
{
    inline const FName WithEditorLabel = TEXT("With Editor");
    inline const FName StandaloneLabel = TEXT("Standalone");
}

/** Statically activates the With Editor or Standalone output pin based on whether the target build has editor support, like #if WITH_EDITOR. */
UCLASS(BlueprintType, ClassGroup = (Procedural), meta=(Keywords = "if branch editor standalone cooked game with_editor"))
class UPCGEditorSwitchSettings : public UPCGPlatformSwitchSettingsBase
{
    GENERATED_BODY()

public:
    //~ Begin UPCGSettings interface
#if WITH_EDITOR
    virtual FName GetDefaultNodeName() const override { return FName(TEXT("EditorSwitch")); }
    virtual FText GetDefaultNodeTitle() const override { return NSLOCTEXT("PCGEditorSwitchElement", "NodeTitle", "Editor Switch"); }
    virtual FText GetNodeTooltipText() const override;
#endif // WITH_EDITOR
    virtual bool IsPinStaticallyActive(const FName& PinLabel) const override;
    virtual bool HasFlippedTitleLines() const override { return false; }

protected:
#if WITH_EDITOR
    virtual bool IsGPUFriendly(const FPCGPreConfiguredSettingsInfo* PreconfiguredInfo = nullptr) const override { return true; }
#endif
    virtual TArray<FPCGPinProperties> InputPinProperties() const override;
    virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
    virtual FPCGElementPtr CreateElement() const override;
    //~ End UPCGSettings interface

public:
    /** True when the graph will run with editor support. During a cook this reflects the cook target, so cooked task lists resolve to Standalone. */
    static bool IsWithEditorActive();

    /** Label of the output pin that is active for the current build. */
    static FName GetActivePinLabel();
};

class FPCGEditorSwitchElement : public IPCGElement
{
protected:
    virtual bool ExecuteInternal(FPCGContext* InContext) const override;
    virtual bool SupportsGPUResidentData(FPCGContext* InContext) const override { return true; }
    virtual bool SupportsBasePointDataInputs(FPCGContext* InContext) const override { return true; }
};
