// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Data/History/ManifestHistory.h"

void FProvenanceC2PA_ManifestHistory::CopyRetainedSuccessorInfo(
	FProvenanceC2PA_ManifestHistory& OutSuccessor, const FProvenanceC2PA_ManifestHistory& InPredecessor
	)
{
	// Which asset this is carries, because an export signs the successor as it stands and one that named no asset would
	// show no title - and because a path change can only be recorded against a path already on record.
	OutSuccessor.MetaData.AssetInfo = InPredecessor.MetaData.AssetInfo;
	OutSuccessor.MetaData.bHasAssetInfo = InPredecessor.MetaData.bHasAssetInfo;

	// Which build recorded the actions this signature just spent carries too, because it is what the next build compares
	// itself against. Dropping it would leave the successor with nothing to have changed from, and the first upgrade
	// after every signature would go unrecorded.
	OutSuccessor.MetaData.Engine = InPredecessor.MetaData.Engine;
	OutSuccessor.MetaData.FormatVersion = InPredecessor.MetaData.FormatVersion;

	// What the asset looks like does not. Every version restating it means every manifest in the chain carrying its own
	// copy of the same image, which is the single largest thing an asset's provenance accumulates. A tool that wants the
	// next version to show one records it again. @see IUnrealAssetEditScope::RecordThumbnail.
}
