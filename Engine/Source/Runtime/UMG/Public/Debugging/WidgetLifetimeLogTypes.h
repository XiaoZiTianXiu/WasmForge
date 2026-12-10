// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/UnrealString.h"
#include "UObject/ObjectMacros.h"
#include "WidgetLifetimeLogTypes.generated.h"

UENUM()
enum class EUMGWidgetLifetimeEventType : uint8
{
	/** The widget entered the Slate hierarchy (NativeConstruct). */
	Constructed,

	/** The widget left the Slate hierarchy (NativeDestruct). */
	Destructed,

	/** The widget's Slate tree was built or rebuilt (OnWidgetRebuilt). Precedes each Constructed. */
	Rebuilt,

	/** Root Slate widget invalidated; Detail holds the reasons. Opt-in at Start. */
	Invalidated
};

/** The spelling GetWidgetLifetimeEvents accepts as EventTypeFilter. */
UMG_API const TCHAR* LexToString(EUMGWidgetLifetimeEventType EventType);

/** One recorded user widget lifetime event. */
USTRUCT(BlueprintType, MinimalAPI)
struct FUMGWidgetLifetimeEvent
{
	GENERATED_BODY()

	/** Monotonic sequence number. Resets to 0 on Start and Clear. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	int64 Seq = 0;

	/** FPlatformTime::Seconds() at capture. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	double TimeSeconds = 0.0;

	/** Engine frame at capture. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	int64 FrameCounter = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	EUMGWidgetLifetimeEventType EventType = EUMGWidgetLifetimeEventType::Constructed;

	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	FString WidgetName;

	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	FString ClassName;

	/** Full object path, which carries the owning outer chain. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	FString PathName;

	/** Object address, pairing one widget's events. Reused after GC, so match only within a recording. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	FString ObjectId;

	/** Owning local player at capture, or INDEX_NONE. Indices compact when a player leaves. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	int32 PlayerIndex = INDEX_NONE;

	/** Platform user of the owning player, INDEX_NONE when the widget has no owning player. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	int32 PlatformUserId = INDEX_NONE;

	/** PIE instance of the widget's world, INDEX_NONE outside PIE. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	int32 PIEInstance = INDEX_NONE;

	/** Invalidated only: the EInvalidateWidgetReason flags and the Slate type that raised them. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	FString Detail;
};

USTRUCT(BlueprintType, MinimalAPI)
struct FUMGWidgetLifetimeLogStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	bool bRecording = false;

	/** Whether the running recording also captures Invalidated events. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	bool bCapturingInvalidations = false;

	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	int32 RecordCount = 0;

	/** Events evicted from a full buffer; non-zero means raise BufferSize. */
	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	int32 DroppedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	double FirstTimeSeconds = 0.0;

	UPROPERTY(BlueprintReadOnly, Category = "UMGToolSet")
	double LastTimeSeconds = 0.0;
};
