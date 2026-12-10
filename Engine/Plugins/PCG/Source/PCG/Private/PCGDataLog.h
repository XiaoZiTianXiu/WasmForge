// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#if !NO_LOGGING

class IPCGElement;
class UPCGBasePointData;
class UPCGData;
struct FPCGContext;

struct FPCGDescriptionParams
{
	/** Hint for whether to output full data or just meta descriptions. Expectation is that per-element data is only emitted when this is true, for example. */
	bool bDeepDescription = false;

	/** Maximum number of element rows to include per metadata domain (or per data type specific listing) when bDeepDescription is true. */
	uint32 MaxElementCount = 32;

	/** Hint to prefer dumping raw values over a more compact/visual representation (e.g. dump raw texel values rather than an ascii thumbnail). */
	bool bPreferRawValues = false;
};

namespace PCGDataLog
{
	/** Generates a description of an executed element's output data to the log. */
	void LogElementOutput(const IPCGElement& InElement, const FPCGContext& InContext);

	/** Standard ASCII texture thumbnail grid size, shared by the single-texture and texture-array descriptions. */
	constexpr int32 ThumbnailCols = 16;
	constexpr int32 ThumbnailRows = 16;

	/** Logs an ASCII image thumbnail from a pre-sampled grid of luminance values, with options for labels and normalizing the values. */
	FString RenderTextureThumbnail(const TArray<float>& Luminances, int32 Cols, int32 Rows, bool bShowNormalized, const FString& TopLabel, const TCHAR* IndentString);

	/** Describes each present metadata domain of InData, plus a value table in deep mode. */
	FString BuildMetadataDomainsDescription(const UPCGData& InData, const FPCGDescriptionParams& Params);

	/** Generates something similar to the attribute list view for point data to the log. */
	FString BuildPointDataTable(const UPCGBasePointData& InPointData, uint32 InMaxElementCount, const TCHAR* IndentString);
}

#endif // !NO_LOGGING
