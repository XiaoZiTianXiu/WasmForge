// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FJsonObject;
class FUnrealCanvasNodeKindManifest;

/** What to call a node on screen. */
namespace UnrealCanvasNodeDisplay
{
	/**
	 * The node's title: its own `name`, else the kind's label from the manifest, else the raw kind.
	 *
	 * Three fallbacks rather than one because each covers a real document: most nodes carry no `name`
	 * at all and are titled by their kind, and a canvas written by a newer web build can carry a kind
	 * this manifest has never heard of -- which should read as its id rather than as blank.
	 *
	 * Lives here, in the headless module, because the graph node is no longer the only thing that
	 * needs it: a chain that stops has to say *which* node stopped it, and a message naming a UUID is
	 * a message the user cannot act on.
	 */
	UNREALCANVASCLIENT_API FString Label(const TSharedPtr<FJsonObject>& NodeJson, const FUnrealCanvasNodeKindManifest& Manifest);
}
