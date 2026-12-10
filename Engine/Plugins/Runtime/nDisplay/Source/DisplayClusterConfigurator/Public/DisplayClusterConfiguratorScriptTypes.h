// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "MediaOutput.h"
#include "MediaSource.h"
#include "Templates/SubclassOf.h"
#include "UObject/ObjectPtr.h"

#include "DisplayClusterConfiguratorScriptTypes.generated.h"

/** Severity of a finding returned by UDisplayClusterConfiguratorEditorSubsystem::ValidateConfig. */
UENUM(BlueprintType)
enum class EDisplayClusterConfigValidationSeverity : uint8
{
	Error,
	Warning,
	Info
};

/** One finding of UDisplayClusterConfiguratorEditorSubsystem::ValidateConfig. */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATOR_API FDisplayClusterConfigValidationMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	EDisplayClusterConfigValidationSeverity Severity = EDisplayClusterConfigValidationSeverity::Error;

	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	FString Message;

	/** The config object or component the message is about; null when it isn't about one object. */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	TObjectPtr<UObject> Object = nullptr;
};

/** Options for UDisplayClusterConfiguratorEditorSubsystem::ImportMPCDI. Component names are SCS component names of the asset. */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATOR_API FDisplayClusterMPCDIImportOptions
{
	GENERATED_BODY()

	/** Component the generated screens are attached to; empty = the root component. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	FString ParentComponentName;

	/** View point (camera) component the generated viewports use; empty = the default view point. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	FString ViewPointComponentName;

	/** Origin component of the generated projection policies; empty = the root component. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	FString OriginComponentName;

	/** IPv4 address of the first generated node. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	FString FirstHostAddress = TEXT("127.0.0.1");

	/** Give each generated node the next IPv4 address after the previous node's; false = every node uses FirstHostAddress. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	bool bIncrementHostAddress = true;

	/** Also create stage geometry components that match the MPCDI screens. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	bool bCreateStageGeometry = true;
};

/** A region of an MPCDI file, as returned by UDisplayClusterConfiguratorEditorSubsystem::GetMPCDIRegions. */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATOR_API FDisplayClusterMPCDIRegion
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	FString BufferId;

	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	FString RegionId;

	/** In pixels. */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	FIntPoint Resolution = FIntPoint::ZeroValue;

	/** Top-left corner, normalized 0-1 in the buffer. */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	FVector2D Position = FVector2D::ZeroVector;

	/** Normalized 0-1 in the buffer. */
	UPROPERTY(BlueprintReadOnly, Category = "nDisplay")
	FVector2D Size = FVector2D::ZeroVector;
};

/** What UDisplayClusterConfiguratorEditorSubsystem::ConfigureMediaTiles splits into tiles. */
UENUM(BlueprintType)
enum class EDisplayClusterMediaTileTarget : uint8
{
	/** A cluster node's backbuffer. */
	NodeBackbuffer,
	/** An ICVFX camera's inner frustum. */
	ICVFXCamera
};

/** How UDisplayClusterConfiguratorEditorSubsystem::ConfigureMediaTiles lays out ICVFX tile groups (the dialog derives it from the media classes). */
UENUM(BlueprintType)
enum class EDisplayClusterMediaTileDistribution : uint8
{
	/** Use what the registered media initializer reports for OutputClass and InputClass, as the dialog does (e.g. Rivermax: Multicast, shared memory: LocalMulticast). */
	Auto,
	/** Each tile is sent once, by one node, to receivers on any host. */
	Multicast,
	/** Every host with media renders, sends and receives its own full set of tiles. */
	LocalMulticast
};

/** Input of UDisplayClusterConfiguratorEditorSubsystem::ConfigureMediaTiles (the "Configure Tiles" dialog). */
USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATOR_API FDisplayClusterMediaTileSetup
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	EDisplayClusterMediaTileTarget Target = EDisplayClusterMediaTileTarget::ICVFXCamera;

	/** Node id for NodeBackbuffer, ICVFX camera component name for ICVFXCamera. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	FString TargetName;

	/** Tiles in X and Y, each 1-4; 1x1 is not allowed (use full-frame media). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	FIntPoint Layout = FIntPoint(2, 2);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	TSubclassOf<UMediaOutput> OutputClass;

	/** ICVFX only; null = no media input. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	TSubclassOf<UMediaSource> InputClass;

	/**
	 * ICVFX only: nodes that render and send tiles; tiles are distributed across them in order, row by row, reusing
	 * them when there are fewer nodes than tiles (LocalMulticast: per host, in alphabetical order). A node backbuffer's
	 * tiles are sent by the target node itself: leave this empty or list only that node.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	TArray<FString> SendingNodeIds;

	/** ICVFX only: nodes that receive the tiles; empty = every node. A node gets no input for the tiles it sends. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	TArray<FString> ReceivingNodeIds;

	/** ICVFX only. Auto raises if no registered media initializer supports OutputClass and InputClass. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "nDisplay")
	EDisplayClusterMediaTileDistribution Distribution = EDisplayClusterMediaTileDistribution::Auto;
};
