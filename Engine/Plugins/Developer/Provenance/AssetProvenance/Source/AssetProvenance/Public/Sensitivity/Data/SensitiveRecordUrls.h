// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Sensitivity/Data/SensitiveURL.h"

namespace UE::AssetProvenance::Sensitivity
{
/** The URLs of one batch of sensitive data. */
struct FSensitiveRecordUrls
{
	/** Entry i belongs to FSensitiveDataRecords::Strings[i]. */
	TArray<FSensitiveURL> StringUrls;

	/** Entry i belongs to FSensitiveDataRecords::Blobs[i]. */
	TArray<FSensitiveURL> BlobUrls;
};
}
