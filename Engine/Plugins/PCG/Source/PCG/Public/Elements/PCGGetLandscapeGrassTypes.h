// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGContext.h"
#include "PCGElement.h"
#include "PCGSettings.h"

#include "PCGGetLandscapeGrassTypes.generated.h"

/** Emits an attribute set with the landscape grass types declared by the landscape components overlapping the input landscape data. */
UCLASS(MinimalAPI, ClassGroup = (Procedural))
class UPCGGetLandscapeGrassTypesSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	//~Begin UPCGSettings interface
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("GetLandscapeGrassTypes")); }
	virtual FText GetDefaultNodeTitle() const override;
	virtual FText GetNodeTooltipText() const override;
#endif

protected:
	virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	virtual FPCGElementPtr CreateElement() const override;
	//~End UPCGSettings interface

public:
	/** Output attribute name for the material-side grass name (the FName key on the LandscapeGrassOutput input). */
	FName GetGrassNameAttributeName() const { return GrassNameAttributeName; }

	/** Output attribute name for the soft object path to the ULandscapeGrassType asset. */
	FName GetGrassTypeAttributeName() const { return GrassTypeAttributeName; }

protected:
	/** Output attribute name for the material-side grass name (the FName key on the LandscapeGrassOutput input). */
	UPROPERTY(EditAnywhere, Category = Settings, meta = (PCG_Overridable))
	FName GrassNameAttributeName = FName(TEXT("GrassName"));

	/** Output attribute name for the soft object path to the ULandscapeGrassType asset. */
	UPROPERTY(EditAnywhere, Category = Settings, meta = (PCG_Overridable))
	FName GrassTypeAttributeName = FName(TEXT("GrassType"));
};

class FPCGGetLandscapeGrassTypesElement : public IPCGElement
{
public:
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }

protected:
	virtual bool ExecuteInternal(FPCGContext* InContext) const override;
};
