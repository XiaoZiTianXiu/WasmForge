// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

class IFileHandle;

namespace UE::AssetProvenance
{
/**
 * A file whose own content is being recorded as an ingredient. @see IActionBuilder::AddIngredientFromFile
 *
 * The file and what it is, together, because the two are only meaningful as a pair: bytes nothing states the format of
 * cannot be recorded, and a format naming no bytes describes nothing.
 */
struct FIngredientFile
{
	/**
	 * The content to record. Read from its current position, so seek to the start first.
	 *
	 * **Must stay open until the call recording the action returns**, which is longer than the callback naming the
	 * ingredient runs for. Nothing is read while the callback runs: the bytes are wanted when the action is written, and
	 * that happens once the callback has returned.
	 */
	IFileHandle& Handle;

	/**
	 * MIME type or file extension of Handle's content, e.g. "image/png" or "png".
	 *
	 * Reaches the manifest as the ingredient's format, verbatim, so a MIME type is worth passing over an extension where
	 * one is known. Empty is a failure rather than a request to detect it.
	 */
	FString Format;

	/**
	 * What to call the file when it is shown to a person, used only when FUnrealIngredientData::Label is empty.
	 *
	 * Optional, and free text like the label it stands in for. Passed rather than read off Handle because a file handle
	 * does not know what it was opened from.
	 */
	FString Name;
};
}
