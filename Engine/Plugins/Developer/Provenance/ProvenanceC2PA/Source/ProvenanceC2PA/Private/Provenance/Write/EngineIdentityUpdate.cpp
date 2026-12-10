// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Write/EngineIdentityUpdate.h"

#include "LogProvenanceC2PA.h"
#include "Provenance/Data/History/Actions/ERecordedActionType.h"
#include "Provenance/Data/History/EngineIdentity.h"
#include "Provenance/Data/History/PerActionType/EngineVersionChangedDetails.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Payload/UnrealProvenanceFormatVersionC2PA.h"
#include "Provenance/Write/HistoryRecordUtils.h"
#include "StructUtils/InstancedStruct.h"

namespace UE::ProvenanceC2PA::EngineIdentityUpdateDetail
{
/** Says that the recorded data is in a shape this build does not write, which is as far as anything goes about it. */
static void WarnAboutUnhandledFormatVersion(EUnrealProvenanceFormatVersionC2PA InRecorded)
{
	// Nothing brings data from another format forward, and nothing refuses to read it either: a history written in one
	// shape and added to in another produces a manifest whose assertion names only the newer one, and whose older
	// entries are read as though they were written in it. There has only ever been one format, so this cannot happen
	// yet - and the assert is what makes the second one impossible to add without settling what should.
	static_assert(CurrentUnrealProvenanceFormatVersionC2PA == EUnrealProvenanceFormatVersionC2PA::V1,
		"A provenance format version was added. This path only warns that recorded data is in another format; give it a way to bring that data forward, or to refuse it.");

	if (InRecorded == CurrentUnrealProvenanceFormatVersionC2PA)
	{
		return;
	}

	UE_LOGF(LogProvenanceC2PA, Warning,
		"This asset's provenance was recorded in format %d and this build writes format %d. Nothing brings the older data forward, so what it records is read as though it were in the current format.",
		static_cast<int32>(InRecorded), static_cast<int32>(CurrentUnrealProvenanceFormatVersionC2PA)
		);
}
}

namespace UE::ProvenanceC2PA::EngineIdentityUpdate
{
void ReconcileWithRunningEngine(FManifestHistory& InOutHistory)
{
	if (!InOutHistory.MetaData.Engine.IsSet())
	{
		return;
	}

	EngineIdentityUpdateDetail::WarnAboutUnhandledFormatVersion(InOutHistory.MetaData.FormatVersion);

	const FEngineIdentity RunningEngine = EngineIdentityUtils::MakeFromRunningEngine();
	if (InOutHistory.MetaData.Engine == RunningEngine)
	{
		return;
	}

	UE_LOGF(LogProvenanceC2PA, Log, "This asset's provenance was recorded by engine %u.%u.%u-%u, and this build is %u.%u.%u-%u, so the change is being recorded as an action.",
		InOutHistory.MetaData.Engine.Major, InOutHistory.MetaData.Engine.Minor, InOutHistory.MetaData.Engine.Patch, InOutHistory.MetaData.Engine.Changelist,
		RunningEngine.Major, RunningEngine.Minor, RunningEngine.Patch, RunningEngine.Changelist
		);

	FEngineVersionChangedDetails Details;
	Details.PreviousEngine = InOutHistory.MetaData.Engine;

	// Appending is also what moves the history onto the running build, so recording the change and stating the new
	// answer are one step and cannot end up disagreeing. @see HistoryRecordUtils::AppendAction.
	const AssetProvenance::FUnrealActionData ActionData;
	HistoryRecordUtils::AppendAction(
		InOutHistory, ERecordedActionType::EngineVersionChanged, ActionData, {}, FInstancedStruct::Make(Details));
}
}
