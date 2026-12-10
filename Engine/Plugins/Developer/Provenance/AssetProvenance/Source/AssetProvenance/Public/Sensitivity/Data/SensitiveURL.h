// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/Crc.h"

namespace UE::AssetProvenance::Sensitivity
{
/**
 * Where a sensitive value is stored. Written in plaintext into every signed manifest and export.
 *
 * For security reasons, it must be an unpredictable id that grants nothing on its own:
 * - at least 128 bits from a cryptographically secure random source, never a counter;
 * - no credentials, tokens or signatures, so no pre-signed or share URLs;
 * - nothing derived from the value, its hash or its salt, so no content-addressed paths;
 * - no hosts, and nothing that names a project, asset or user.
 * The backend checks the user's access on every request.
 */
struct FSensitiveURL
{
	/** Handed out by the storage service, one per record and never empty. Opaque to everything else. */
	FString Url;

	// Compared and hashed case-sensitively: FString's own == and GetTypeHash ignore case, but the ids in a URL may not.
	friend bool operator==(const FSensitiveURL& InLhs, const FSensitiveURL& InRhs) { return InLhs.Url.Equals(InRhs.Url, ESearchCase::CaseSensitive); }
	friend uint32 GetTypeHash(const FSensitiveURL& InUrl) { return FCrc::StrCrc32(*InUrl.Url); }
};
}
