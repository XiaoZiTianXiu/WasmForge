// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// Definitions shared by every Coverage/ test file.

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "CoreGlobals.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformMath.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "UObject/NameTypes.h"

// Muted coverage checks. Two gates, so every muted check says why it is muted. Both default to 0; define either before this
// header (or on the compiler command line) as 1 to compile the muted checks back in.
//   UAF_COVERAGE_KNOWN_BUGS       - fails (or crashes) on a product or content bug. Unmute once the bug is fixed.
//   UAF_COVERAGE_NONDETERMINISTIC - the result depends on timing or an unseeded RNG. Muting is temporary: the fix is to make the
//                                   check deterministic (fixed seed, fixed timestep, ...), never to loosen it until it passes.
// Keep the list below in step with the #if blocks (search for the gate name). "part" = only that block is muted, the rest of
// the test still runs.
//
// UAF_COVERAGE_KNOWN_BUGS
//   UAFCVarTests              OffsetRootBone_EnabledTurnsOffEverywhere_KnownBug                 whole  G4-138 legacy trait reads a.UAF.OffsetRootBone.Enable, not .Enabled (DOC-357)
//   UAFControlRigTests        ReadOnlyPublicVariableGetsNoPin_RuntimeAsset_KnownBug             whole  G4-007 read-only flag lost for runtime Control Rig asset variables
//   UAFControlRigTests        SameNamedSystemVariableIsNotAutoBound                             whole  leaks its world: URigVMWorldTransformDataSource keeps the Async flag
//                                                                                                       (FUAFMeshTransformComponent::GetWorldTransformDataSource)
//   UAFEditorTests            CopyPaste_NodesWithMissingVariableRefs_KnownBug                   whole  G1-179 pasting variable nodes into a System without the variables fails
//   UAFEditorTests            CopyPaste_NodesWithMissingVariableRefs_RejectedCleanly            whole  G1-179 rejected paste leaves the RigVM "Import Nodes." undo bracket open
//   UAFVerseTests             VersePanelsRegisteredInSystemEditorPerCVar                        whole  G4-182 ensure in VerseClassTypeAdapterDetails with EnablePanels=1
//   UAFCompileTests           UserDefinedEnumEdit_RecompilesDependents_KeepsValueByName         part   G1-127 enum reorder keeps the variable default by index, not name
//   UAFOutputTriageTests      MisconfiguredOutputComponent_LeavesALogEntry                      part   misconfigured Output Component replaced silently (DOC-013/346)
//   UAFStateTreeCoverageTests SharedVariables_ImportResolution                                  part   G3-036 no unresolved-binding report when nothing imports the SV
//   UAFVariablesTests         CreateSharedVariablesFromSelection_MovesAndRewires_UndoRestores   part   undo of Create Shared Variables crashes the editor
//   UAFGASPTests (AnimSandbox CL)  MovementModeNameToEnumMap_AnimSandbox                        part   content: UAF_SYS_Main movement mode map off by one (DOC-341)
//   UAFLayeringTests (A2 CL)  ExternalPoseLayer_PlaysPoseFromAnotherUAFComponent                whole  UNRESOLVED: not yet attributed to product vs harness. Triage, then
//                                                                                                       fix the harness or keep it here as a bug
//
// UAF_COVERAGE_NONDETERMINISTIC
//   UAFMoverTests             GenerateTrajectory_StoredAccumulatesHistory_FreshDoesNot          part   G3-183 prediction check: the frame compared 0.1 s later drifts under
//                                                                                                       load. Suspected cause: tick order between the Mover ApplyState tick
//                                                                                                       and the System PrePhysics event; FMoverRunner::Start sets that order.
//                                                                                                       Re-run with the gate on under load before unmuting.
//
// Known nondeterminism, not muted (failure odds negligible; still to be made deterministic)
//   UAFChooserTests           Player_OnUpdate_RandomizeRerollsEveryFrame                                unseeded global RNG in RandomizeColumn (P(fail) ~1.7e-7 per run)
#ifndef UAF_COVERAGE_KNOWN_BUGS
#define UAF_COVERAGE_KNOWN_BUGS 0
#endif

#ifndef UAF_COVERAGE_NONDETERMINISTIC
#define UAF_COVERAGE_NONDETERMINISTIC 0
#endif

namespace UE::UAF::Coverage
{
	// Frame time the coverage tests tick their worlds and systems with (30 fps)
	inline constexpr float DefaultTickDelta = 1.0f / 30.0f;

	// Captures log lines of a category (NAME_None: any category) at or above a severity (Warning also captures Error and
	// Fatal; VeryVerbose captures everything), from any thread, while in scope. Lines hold the message text only.
	struct FLogCapture : public FOutputDevice
	{
		explicit FLogCapture(FName InCategory = NAME_None, ELogVerbosity::Type InVerbosity = ELogVerbosity::Warning)
			: Category(InCategory)
			, Verbosity(InVerbosity)
		{
			GLog->AddOutputDevice(this);
		}
		virtual ~FLogCapture() override
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual bool CanBeUsedOnAnyThread() const override { return true; }
		virtual bool CanBeUsedOnMultipleThreads() const override { return true; }
		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type InLineVerbosity, const FName& InCategory) override
		{
			if ((Category.IsNone() || InCategory == Category) && (InLineVerbosity & ELogVerbosity::VerbosityMask) <= Verbosity)
			{
				FScopeLock ScopeLock(&Lock);
				Lines.Add(V);
			}
		}

		int32 CountContaining(const TCHAR* InText) const
		{
			// Lines logged on worker threads reach output devices when the redirector flushes them
			if (IsInGameThread())
			{
				GLog->FlushThreadedLogs();
			}
			FScopeLock ScopeLock(&Lock);
			int32 Count = 0;
			for (const FString& Line : Lines)
			{
				Count += Line.Contains(InText) ? 1 : 0;
			}
			return Count;
		}

		FName Category;
		ELogVerbosity::Type Verbosity;
		mutable FCriticalSection Lock;
		TArray<FString> Lines;
	};
}
