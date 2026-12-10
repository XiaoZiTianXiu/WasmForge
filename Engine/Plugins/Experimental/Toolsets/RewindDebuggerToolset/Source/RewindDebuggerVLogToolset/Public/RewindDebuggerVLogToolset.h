// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetRegistry/ToolsetPermissionProvider.h"

#include "RewindDebuggerVLogToolset.generated.h"

class FSubsystemCollectionBase;

/**
 * Rewind Debugger Visual Logger inspection toolset.
 *
 * Exposes the Visual Logger text lines and shapes recorded in the current Rewind Debugger analysis session to MCP
 * clients. It needs the Rewind Debugger's Visual Logger integration (the RewindDebuggerVLog module), which is why it is
 * separate from RewindDebuggerToolset: a build without that integration still has the rest of the Rewind Debugger tools.
 * The session, object and scrub tools (GetSessionInfo, ListObjects, GetSelectedObject, SetScrubTime, CenterView and the
 * rest) are in RewindDebuggerToolset.
 *
 * Typical workflow:
 *   1. RewindDebuggerToolset's GetSessionInfo() to confirm a session is active.
 *   2. RewindDebuggerToolset's GetSelectedObject() or ListObjects() to get the ObjectId of the pawn, controller or other
 *      object to read.
 *   3. ListVisualLogEntries() for its Visual Logger text and shapes; pass the pawn with
 *      bFollowPossessingController = true for bots.
 *   4. RewindDebuggerToolset's SetScrubTime() / CenterView() with a row's "RecordingTime" to surface it in the Rewind
 *      Debugger UI.
 *
 * Note: ObjectId parameters are typed `int64` because UFUNCTION reflection has no `uint64` binding,
 * but the underlying gameplay-provider object-id space is `uint64`. Values are bit-cast across the
 * boundary, so ids above 2^63 will round-trip as negative int64 through the MCP layer. In practice
 * engine-allocated ids stay well below that range.
 */
UCLASS(BlueprintType, MinimalAPI)
class URewindDebuggerVLogToolset : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:

	REWINDDEBUGGERVLOGTOOLSET_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	REWINDDEBUGGERVLOGTOOLSET_API virtual void Deinitialize() override;

	/** Register or unregister the toolset at runtime. */
	void SetToolsetEnabled(bool bEnabled);

	/** Lists Visual Logger text lines and shapes recorded for ObjectId within [StartTraceTime, EndTraceTime] (trace time,
	 * seconds since trace capture start), one row per line or shape, sorted by TraceTime.
	 * Trace time is not the axis RewindDebuggerToolset's SetScrubTime / CenterView take (recording time); each row's "RecordingTime" is.
	 * A possessed (bot) pawn's Visual Logger output is filed under its controller, so querying the pawn with
	 * bFollowPossessingController = false returns TotalRows 0 and no error; OwnerObjectIds shows which timelines were read.
	 * @param ObjectId                     Id from RewindDebuggerToolset's ListObjects / GetSelectedObject (pawn, controller or any object).
	 * @param StartTraceTime               Inclusive lower bound, trace time (seconds since capture start).
	 *                                     Must be finite and not greater than EndTraceTime.
	 * @param EndTraceTime                 Inclusive upper bound, trace time. Must be finite.
	 * @param CategoryFilter               Empty = every category. Otherwise compared with each line's / shape's category.
	 * @param bExactCategory               true: category name equality (case-insensitive). false: case-insensitive
	 *                                     substring of the category name.
	 * @param Verbosity                    Empty = all. Else one of Error, Warning, Display, Log, Verbose, VeryVerbose
	 *                                     (case-insensitive); keeps rows at that level or more severe. Any other name is an error.
	 * @param bFollowPossessingController  Pass true for a possessed (bot) pawn: its Visual Logger output is filed under the
	 *                                     controller, so every controller that possessed the pawn at any time in
	 *                                     [StartTraceTime, EndTraceTime] is read as well. Pass false unless ObjectId is a possessed pawn.
	 * @param Limit                        Maximum number of rows after sorting. <= 0 means no cap. Recommended Limit: 100.
	 * @param Offset                       Number of rows to skip before returning Limit rows. Negative values treated as 0.
	 * @return JSON object: {"OwnerObjectIds": [..], "TotalRows": N, "Rows": [..]} or {"Error": "..."}.
	 *         OwnerObjectIds lists ObjectId, then (with bFollowPossessingController) every controller that possessed the pawn at
	 *         any time in [StartTraceTime, EndTraceTime]. A followed controller's rows are not clipped to its possession
	 *         interval: every row of that controller in [StartTraceTime, EndTraceTime] is returned, tagged with its OwnerObjectId.
	 *         TotalRows counts every matching row before Offset / Limit. Each row has "TraceTime", "WorldTime",
	 *         "OwnerObjectId", "Kind" ("Text" or "Shape"), "Category", "Verbosity", "Text" (the line, or the shape's
	 *         description); shape rows add "Shape": {"Type", "Points": [[x, y, z], ...]} plus "Radius" or "Thickness"
	 *         for shape types that store one; Box and WireBox shapes also add "TransformationMatrix" (the shape's matrix as
	 *         four rows of four numbers). "TraceTime" is trace time (seconds since trace capture start; the axis of
	 *         StartTraceTime / EndTraceTime here). "WorldTime" is the Visual Logger entry's world time stamp: the world's
	 *         time in seconds (UWorld::TimeSeconds) when the logging object has a world; when it has no world, the Visual
	 *         Logger's own time stamp for the entry (FVisualLogger::GetTimeStampForObject), which is not recording time.
	 *         "RecordingTime", last in the row, is the recording time the row was logged at (seconds since the recording
	 *         started; RewindDebuggerToolset's SetScrubTime / CenterView's axis), the time the Visual Logger track plots
	 *         the row at.
	 *         RecordingTime is absent when it is at or before the first recorded frame's time and the recording holds more
	 *         than one frame: the scrub cursor cannot rest there, because RewindDebuggerToolset's SetScrubTime selects the second recorded frame for
	 *         any such time. Otherwise RewindDebuggerToolset's SetScrubTime(RecordingTime) selects the recorded frame nearest that time (read from
	 *         FRewindDebugger::GetScrubTimeInformation). "Points" holds each shape type's raw Visual Logger encoding for its
	 *         "Type", not always world positions: boxes are local-space min/max corners (apply their TransformationMatrix to place
	 *         them), and cones, cylinders, circles, capsules, coordinate systems and meshes pack parameters or indices into
	 *         Points. An Arrow row has no size field: its head size is stored by the Visual Logger but not emitted. Each
	 *         type's layout is set by its FVisualLogEntry::Add* function. */
	UFUNCTION(meta = (AICallable, AIAccessMode = "Read"), Category = "RewindDebuggerVLogToolset")
	static REWINDDEBUGGERVLOGTOOLSET_API FString ListVisualLogEntries(
		int64 ObjectId,
		double StartTraceTime,
		double EndTraceTime,
		const FString& CategoryFilter,
		bool bExactCategory,
		const FString& Verbosity,
		bool bFollowPossessingController,
		int32 Limit,
		int32 Offset);

	//~ Begin IToolsetProvider Interface
	virtual bool IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const override;
	//~ End IToolsetProvider Interface

private:

	bool bToolsetRegistered = false;
};
