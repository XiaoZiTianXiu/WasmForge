// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "Containers/Array.h"

struct FHttpConnection;

/**
 * Utility unique identifier for FHttpConnections
 */
typedef FGuid HttpConnectionIdType;

/** Newly allocated connections need no uniqueness check, and index iteration stays valid when a nested tick appends them. */
typedef TArray<TSharedPtr<FHttpConnection>> FHttpConnectionPool;

/**
 * FHttpConnection state model
 */
enum class EHttpConnectionState
{
	// Awaiting available data
	AwaitingRead,
	// Reading available data
	Reading,
	// Awaiting request handler completion
	AwaitingProcessing,
	// Writing response to client
	Writing,
	// Awaiting destruction via listener
	Destroyed,
};

