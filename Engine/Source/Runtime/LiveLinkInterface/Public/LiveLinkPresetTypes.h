// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "LiveLinkRole.h"
#include "LiveLinkTypes.h"
#include "Templates/SubclassOf.h"
#include "LiveLinkPresetTypes.generated.h"


class ULiveLinkSourceSettings;
class ULiveLinkSubjectSettings;
class ULiveLinkVirtualSubject;


USTRUCT()
struct FLiveLinkSourcePreset
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="LiveLinkSourcePresets")
	FGuid Guid;

	UPROPERTY(VisibleAnywhere, Category = "LiveLinkSourcePresets", Instanced)
	TObjectPtr<ULiveLinkSourceSettings> Settings = nullptr;

	/** The SourceType when the source was saved to a Preset. */
	UPROPERTY(VisibleAnywhere, Category = "LiveLinkSourcePresets")
	FText SourceType;
};


USTRUCT()
struct FLiveLinkSubjectPreset
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category = "LiveLinkSubjectPresets")
	FLiveLinkSubjectKey Key;

	UPROPERTY(VisibleAnywhere, Category = "LiveLinkSubjectPresets")
	TSubclassOf<ULiveLinkRole> Role;

	UPROPERTY(VisibleAnywhere, Category = "LiveLinkSubjectPresets", Instanced)
	TObjectPtr<ULiveLinkSubjectSettings> Settings = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "LiveLinkSubjectPresets", Instanced)
	TObjectPtr<ULiveLinkVirtualSubject> VirtualSubject = nullptr;

	UPROPERTY(VisibleAnywhere, Category = "LiveLinkSubjectPresets")
	bool bEnabled = false;
};