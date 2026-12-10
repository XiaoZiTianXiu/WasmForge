// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::AssetProvenance::Sensitivity
{
/** Why a backend could not hand back stored records. */
enum class ESensitiveDataRetrievalErrorCode : uint8
{
	/** The backend holds nothing under the URL. */
	NotFound,

	/** The backend refused the current user. */
	PermissionDenied,

	/** The backend could not be reached or did not answer in time. */
	Unavailable,

	/** Some otherwise unspecified error happened while retrieving. */
	GenericError,

	Count
};

struct FSensitiveDataRetrievalError
{
	/** Why retrieving failed. */
	ESensitiveDataRetrievalErrorCode ErrorCode;

	/** What the backend said, for the log. */
	FString Message;
};
}
