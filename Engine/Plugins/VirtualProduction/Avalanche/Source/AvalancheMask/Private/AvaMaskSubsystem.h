// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Subsystems/EngineSubsystem.h"
#include "AvaMaskSubsystem.generated.h"

class UMaterialInterface;

UCLASS()
class UAvaMaskSubsystem : public UEngineSubsystem
{
	GENERATED_BODY()

public:
	/** Gets the material to use for masking when there's no material set */
	static UMaterialInterface* StaticGetDefaultMaskMaterial();

	/** Gets the material to use for masking when there's no material set */
	UMaterialInterface* GetDefaultMaskMaterial() const;

#if WITH_EDITORONLY_DATA
	/** Stores the last specified (user or auto) channel name to use for subsequently added modifiers in Target mode. */
	void SetLastSpecifiedChannelName(const FName InName);
#endif

	//~ Begin USubsystem
	virtual void Initialize(FSubsystemCollectionBase& InCollection) override;
	//~ End USubsystem

private:
	/** Soft object ptr to the default mask material to use when there's no material set */
	UPROPERTY()
	TSoftObjectPtr<UMaterialInterface> DefaultMaskMaterialSoft;

	/** Default mask material to use when there's no material set */
	UPROPERTY()
	mutable TObjectPtr<UMaterialInterface> DefaultMaskMaterial;

#if WITH_EDITORONLY_DATA
	/** Stores the last specified (user or auto) channel name to use for subsequently added modifiers in Target mode. */
	UPROPERTY(Transient, Getter = "Auto", Setter)
	FName LastSpecifiedChannelName;
#endif
};
