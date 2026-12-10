// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::AssetProvenance
{
/** Why ISensitiveDataRetriever could not hand back a sensitive value a manifest references. */
enum class ESensitiveProvenanceRetrievalErrorCode : uint8
{
	/** The backend holds nothing under the URL. */
	NotFound,

	/** The backend refused the current user. */
	PermissionDenied,

	/** The backend could not be reached or did not answer in time. */
	Unavailable,

	/** The value was modified after it was recorded. */
	HashMismatch,

	/** The manifest does not reference the URL, or references it as the other kind of value. */
	UnknownUrl,

	/** The custom data names a struct this build does not have. */
	UnknownStruct,

	/** The manifest's context data names a storage service this editor has not registered. */
	ServiceNotRegistered,

	/** The manifest's sensitive data was not signed by the asset level, or its storage service could not read the context data. */
	InvalidContextData,

	/** The asset's provenance was signed, reloaded or destroyed before the value arrived. */
	ManifestExpired,

	/** Some otherwise unspecified error happened while retrieving. */
	GenericError,

	Count
};

struct FSensitiveProvenanceRetrievalError
{
	/** Why retrieving failed. */
	ESensitiveProvenanceRetrievalErrorCode ErrorCode;

	/** Names the URL that failed, for the log. */
	FString Message;
};
}
