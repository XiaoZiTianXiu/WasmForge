// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Misc/EnumClassFlags.h"
#include "Templates/SharedPointer.h"
#include "Templates/Tuple.h"
#include "TraceServices/AnalysisService.h"

#include "GpuSessionRecords.h"
#include "SessionRecords.h"

// Default result caps / window sizes for the net-analysis tools. Applied when the caller passes a
// non-positive value, and used as the tool-schema defaults in McpProtocol so both layers agree on
// one source of truth.
namespace UE::InsightsMCP::NetDefaults
{
	inline constexpr int32 TopResults = 20;            // top objects / classes / event types by size
	inline constexpr int32 TopComponents = 15;         // components per type in the huge-object breakdown
	inline constexpr int32 TopSpikePackets = 5;        // byte-spike packets per connection (hitches)
	inline constexpr int32 TopWriteEvents = 8;         // biggest-write event types per connection (hitches)
	inline constexpr double HitchBinMs = 100.0;        // bandwidth window size for hitch peak-detection
	inline constexpr double TimelineBinSeconds = 5.0;  // timeline window size
	inline constexpr int32 TopPeakWindows = 3;         // peak bandwidth windows per connection
	inline constexpr int32 SampleNetIds = 5;           // sample NetIds retained per huge object
}

// Default result caps / thresholds for the CPU-timing tools, used when the caller omits the argument, and mirrored
// in the tool-schema description text. A top_n of 0 or less lifts the cap (every row is returned), a max_samples of
// 0 or less restores the default, and hitch_threshold_ms must be above 0.
namespace UE::InsightsMCP::CpuDefaults
{
	inline constexpr double HitchThresholdMs = 33.3;     // frame time at which a frame counts as a hitch
	inline constexpr int32 TopResults = 20;              // top timers / frames by cost
	inline constexpr int32 TopCallTreeEntries = 10;      // entries per call-tree section
	inline constexpr int32 TopHitchTimers = 10;          // timers reported per hitch window
	inline constexpr int32 TopComparedTimers = 15;       // timers in a frame-range comparison
	inline constexpr int32 TopRegions = 100;             // regions, or region names, listed by trace_regions
	inline constexpr int32 MaxSeriesSamples = 500;       // LTTB target for counter / CSV-frame series
}

// Default result caps for the log tools.
namespace UE::InsightsMCP::LogDefaults
{
	inline constexpr int32 MaxMessages = 100;
}

// Default caps / timeouts for the memory tools.
namespace UE::InsightsMCP::MemoryDefaults
{
	inline constexpr int32 TopTags = 20;                 // LLM tags reported by allocation growth
	inline constexpr int32 TopCallstacksPerTag = 5;      // callstacks retained per tag
	inline constexpr int32 QueryTimeoutMs = 30000;       // allocation-query poll ceiling
	inline constexpr int32 MaxSeriesSamples = 500;       // LTTB target for the bytes-over-time series
	inline constexpr int32 TopPackages = 50;             // packages reported by per-package residency
	inline constexpr int32 PackageQueryTimeoutMs = 60000; // per-package residency scans every live alloc
	inline constexpr int32 SeriesTopPackages = 25;       // groups given a full per-sample series
	inline constexpr double SeriesSampleStep = 1.0;      // sample grid step when neither step nor count is given
	inline constexpr int32 MaxSeriesSampleCount = 20000; // ceiling on the sample grid (guards output size)
	inline constexpr int64 MaxSeriesCells = 2000000;     // runaway backstop on emitted curve points (series groups x samples)
	inline constexpr int32 SeriesQueryTimeoutMs = 900000; // the lifetime pass walks every alloc event in the range
	inline constexpr int32 SeriesHistoricalScanWeight = 5; // historical allocs enumerate ~5x slower than live ones; Auto weights by it
}

// Default caps for the asset-loading tools.
namespace UE::InsightsMCP::AssetDefaults
{
	inline constexpr int32 TopRequests = 100;
}

// Default caps / window sizes for the Verse-sampling tools.
namespace UE::InsightsMCP::VerseDefaults
{
	inline constexpr int32 TopResults = 20;              // top Verse functions by cost
	inline constexpr int32 TopCallTreeEntries = 10;      // entries per call-tree section
	inline constexpr double TimelineBinSeconds = 1.0;    // sample-density window size
	inline constexpr int32 MaxTimelineBins = 2000;       // ceiling on emitted windows (guards output size)
}

// Defaults for the GPU tools, used when the caller omits the argument, and mirrored in the tool-schema
// description text and in the default-budget warning.
namespace UE::InsightsMCP::GpuDefaults
{
	inline constexpr double BudgetMs = 33.3;             // GPU budget per frame for the over-budget counts
	inline constexpr int32 TopWorstFrames = 10;          // worst frames listed by the frame summary
	inline constexpr int32 MaxWorstFrames = 100;         // ceiling on top_n for the worst frames (guards output size)
}

// Precondition errors shared by the Verse tools and FInsightsTraceSession, so both layers report the
// same text for the same failure.
namespace UE::InsightsMCP::VerseErrors
{
	inline constexpr TCHAR NotEnabled[] = TEXT("Trace was opened without Verse analysis. Call trace_open again with include_verse=true.");
	inline constexpr TCHAR NoSamples[] = TEXT("This trace contains no Verse samples. Verse sampling is recorded by servers traced with the verse channel.");
}

// Session metadata (from Diagnostics::Session2 event)
struct FSessionMetadata
{
	FString Platform;
	FString AppName;
	FString ProjectName;
	FString Branch;
	FString BuildVersion;
	FString CommandLine;
	uint32 Changelist = 0;
	uint8 ConfigurationType = 0; // 0=Unknown,1=Debug,2=DebugGame,3=Development,4=Shipping,5=Test
	uint8 TargetType = 0;        // 0=Unknown,1=Game,2=Server,3=Client,4=Editor,5=Program
	// The session duration: the time of the last timestamped event. Trace times count from process
	// launch, so for a tail or late-connect capture this is process uptime, not the time the trace covers.
	double TraceDurationSeconds = 0.0;
	// The first and last frames' start times; together they bound the time the trace covers.
	// Only meaningful when bHasFrames.
	double FirstFrameSeconds = 0.0;
	double LastFrameSeconds = 0.0;
	bool bHasFrames = false;
	bool bIsValid = false;
};

struct FTimerAggregation
{
	FString Name;
	uint32 TimerId = 0;
	uint64 Count = 0;
	double TotalInclusiveTime = 0.0;
	double MinInclusiveTime = 0.0;
	double MaxInclusiveTime = 0.0;
	double AvgInclusiveTime = 0.0;
	double MedianInclusiveTime = 0.0;
	double TotalExclusiveTime = 0.0;
	double MinExclusiveTime = 0.0;
	double MaxExclusiveTime = 0.0;
	double AvgExclusiveTime = 0.0;
	double MedianExclusiveTime = 0.0;
};

struct FFrameData
{
	TMap<uint8, TArray<double>> FrameStartTimes; // Key: 0=Game, 1=Render
};

// Log message entry
struct FLogEntry
{
	double Time = 0.0;
	uint8 Verbosity = 0; // ELogVerbosity: 1=Fatal, 2=Error, 3=Warning, 4=Display, 5=Log, 6=Verbose, 7=VeryVerbose
	FString Category;
	FString Message;
	FString File;
	int32 Line = 0;
};

// One trace region (named time span) retained in-session, copied out of the shared
// FRegionProvider after pass-1 analysis. EndTime is -1.0 for an unterminated region --
// the same sentinel the CLI `region` record uses; the two frontends must not disagree.
struct FRegionRecord
{
	FString Name;
	double BeginTime = 0.0;
	double EndTime = -1.0;
};

// One package within an async-loading request.
struct FAssetLoadPackage
{
	FString Name;
	uint64 SerializedSize = 0;   // this package's header + exports serial size
};

// One async-loading request row from the LoadTimeProfiler provider's Requests table.
// Mirrors TraceServices::FRequestsTableRow plus the derived PackageCount/SerializedSize/
// FirstPackage columns the Asset Loading Insights "Requests" panel shows. Packages holds
// the per-package detail (optionally name-filtered and capped by the query).
struct FAssetLoadRequest
{
	uint64 Id = 0;
	FString Name;
	double StartTime = 0.0;
	double Duration = 0.0;       // seconds; meaningless when bUnterminated
	bool bUnterminated = false;  // the request never finished in the trace (its end time lies past the trace's end)
	uint32 PackageCount = 0;     // total packages in the request (pre-filter, pre-cap)
	uint64 SerializedSize = 0;   // header + exports serial size summed over ALL packages
	FString FirstPackage;        // Packages[0]->Name, or empty when the request has none
	TArray<FAssetLoadPackage> Packages; // per-package detail, possibly filtered/truncated
};

// Result of an asset-load request query: the (possibly truncated) rows plus the
// total number of rows that matched the window before truncation.
struct FAssetLoadRequestResult
{
	int32 TotalMatched = 0;
	TArray<FAssetLoadRequest> Requests;
};

// Frame stats result
struct FFrameStats
{
	int32 Count = 0;
	double MinMs = 0.0;
	double MaxMs = 0.0;
	double AvgMs = 0.0;
	double P50Ms = 0.0;
	double P95Ms = 0.0;
	double P99Ms = 0.0;
	double AvgFps = 0.0;
	int32 HitchCount = 0;
};

namespace TraceServices { class IAnalysisSession; }

enum class EMemoryTimelineMetric
{
	MaxTotalBytes,
	MaxLiveAllocs,
};

// Kinds of allocation an allocation query counts. A heap block contains the allocations made
// inside it and a swap entry is a page of an allocation, so combining kinds counts those bytes
// twice. Insights' Investigation view and the total-memory timeline count only regular allocations.
enum class EMemoryAllocKinds : uint8
{
	None   = 0,
	Allocs = 1 << 0, // regular allocations: neither IsHeap() nor IsSwap()
	Heaps  = 1 << 1, // heap blocks: IsHeap()
	Swaps  = 1 << 2, // swap entries: IsSwap()
};
ENUM_CLASS_FLAGS(EMemoryAllocKinds);

// One class's instance count and memory within an object snapshot.
struct FObjectClassAggregate
{
	FString ClassName;
	uint32 InstanceCount = 0;
	uint64 SystemMemoryBytes = 0;
	uint64 VideoMemoryBytes = 0;
};

// One object that accounts for memory in a snapshot.
struct FObjectInstance
{
	FString Name;
	FString ClassName;
	FString PackagePath;
	uint64 SystemMemoryBytes = 0;
	uint64 VideoMemoryBytes = 0;
};

// Summary of the object snapshots in a trace. A UEFN memory snapshot carries one. With several, the counts
// and memory are summed across them, and TracedObjectArrayNum and SnapshotTime are the last snapshot's.
struct FObjectSnapshotOverview
{
	bool bHasObjectData = false;
	uint32 SnapshotCount = 0;
	uint32 ObjectCount = 0;
	uint32 ReferenceCount = 0;
	uint32 TracedObjectArrayNum = 0;
	bool bHasTotalMemorySizes = false;
	uint64 TotalSystemMemoryBytes = 0;
	uint64 TotalVideoMemoryBytes = 0;
	double SnapshotTime = 0.0;
	int32 ClassCount = 0;
};

struct FMemoryOverview
{
	bool bHasMemoryData = false;
	uint64 AllocEventCount = 0;
	uint64 FreeEventCount = 0;
	uint64 PeakTotalBytes = 0;
	double PeakTotalBytesTime = 0.0;
	uint32 PeakLiveAllocations = 0;
	int32 TagCount = 0;
	TArray<FString> RootHeaps;
	// Every distinct LLM tag full path seen in the trace (verbatim, deduped, sorted).
	TArray<FString> TagPaths;
};

struct FAllocationDetail
{
	uint64 Size = 0;
	uint64 Address = 0;
	double StartTime = 0.0;
	uint32 CallstackId = 0;
	TArray<FString> Callstack; // resolved frames; empty when no callstack id
};

struct FTagGrowth
{
	FString TagPath;
	uint64 Bytes = 0;
	uint64 AllocCount = 0;
	TArray<FAllocationDetail> TopAllocations;
};

struct FMemoryGrowthResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	FString Rule;          // the query rule actually used (e.g. "AaBf")
	double TimeA = 0.0;
	double TimeB = 0.0;
	double TimeC = 0.0;
	double TimeD = 0.0;
	uint64 TotalGrowthBytes = 0;
	uint64 AllocCountGrown = 0;
	TArray<FString> Warnings;
	TArray<FTagGrowth> Tags;
};

// One package's resident bytes at a point in time (Asset/Package grouping).
struct FPackageMemory
{
	FString Package;
	uint64 Bytes = 0;
	uint64 AllocCount = 0;
};

// Result of the per-package residency query (mirrors Insights' "Asset (Package)" view).
struct FPackageMemoryResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	double TimeA = 0.0;
	FString PackageFilter;
	uint64 TotalBytes = 0;
	uint64 MatchAllocCount = 0;
	TArray<FString> Warnings;
	TArray<FPackageMemory> Packages;
};

// How a package-memory series buckets allocations into groups.
enum class EPackageGrouping : uint8
{
	Package,  // full package path, e.g. "/MyPlugin/Sub/Asset"
	Mount,    // leading path element only, e.g. "MyPlugin" -- one row per plugin/mount
};

// Which enumeration a package-memory series uses. All three produce the same measurement --
// every sample's bytes and alloc counts, and so every peak and every total -- and differ only
// in cost; Sampled is the reference the others were validated against. The two diagnostic
// counters are the documented exception: ScannedAllocCount and MatchedAllocCount describe the
// pass that ran rather than the trace, and are expected to differ by mode. See
// FPackageMemorySeriesResult.
enum class EPackageSeriesMode : uint8
{
	Auto,     // estimate both from the trace's own event counts and take the cheaper
	Lifetime, // one pass over allocation lifetimes; cost is independent of sample count
	Sampled,  // one aAf residency scan per sample, as RunPackageMemoryQuery does
};

// Inputs to RunPackageMemorySeriesQuery.
struct FPackageMemorySeriesParams
{
	TArray<double> Times;      // sample times, strictly ascending; must be non-empty
	FString PackageFilter;     // case-sensitive substring on the package path; empty = all
	EPackageGrouping Grouping = EPackageGrouping::Package;
	EPackageSeriesMode Mode = EPackageSeriesMode::Auto;
	// Non-positive means "use the default". To return every group pass a count above the group
	// count, not 0 -- a package-grouped sweep can match tens of thousands.
	int32 TopN = 0;            // groups summarised in the result (default 50)
	int32 SeriesTopN = 0;      // of those, how many carry a full per-sample series (default 25)
	int32 TimeoutMs = 0;       // default 900000
};

// One group's curve over the sample grid. Bytes/AllocCounts are empty for groups outside
// SeriesTopN -- their peak is still exact, since peaks are computed before the cut.
struct FPackageMemoryGroupSeries
{
	FString Name;
	uint64 PeakBytes = 0;
	uint64 PeakAllocCount = 0;  // alloc count at the peak-bytes sample, not its own maximum
	double PeakTime = 0.0;
	bool bHasSeries = false;
	TArray<uint64> Bytes;
	TArray<uint64> AllocCounts;
};

// Result of the per-package residency series (the time-series form of FPackageMemoryResult).
struct FPackageMemorySeriesResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	FString PackageFilter;
	EPackageGrouping Grouping = EPackageGrouping::Package;
	EPackageSeriesMode Mode = EPackageSeriesMode::Lifetime; // the mode that actually ran
	TArray<double> Times;
	TArray<uint64> TotalBytes;       // summed over every matching group, per sample
	TArray<uint64> TotalAllocCounts;
	uint64 PeakTotalBytes = 0;
	double PeakTotalTime = 0.0;
	int32 GroupCount = 0;            // distinct groups matched anywhere in the range
	uint64 ScannedAllocCount = 0;    // allocations examined (the pass's real cost)
	uint64 MatchedAllocCount = 0;    // of those, the matching ones; a visit count -- Sampled repeats per sample
	double ElapsedSeconds = 0.0;
	TArray<FString> Warnings;
	TArray<FPackageMemoryGroupSeries> Groups; // peak bytes desc, capped by TopN
};

// One NetProfiler game instance (server or client world).
struct FNetGameInstanceInfo
{
	uint32 Index = 0;
	FString Name;
	bool bIsServer = false;
	bool bIsIrisReplication = false;
};

// One NetProfiler connection and its per-mode packet counts.
struct FNetConnectionInfo
{
	uint32 Index = 0;
	uint32 GameInstanceIndex = 0;
	FString Name;
	FString Address;
	bool bHasIncoming = false;
	bool bHasOutgoing = false;
	uint32 IncomingPacketCount = 0;
	uint32 OutgoingPacketCount = 0;
};

// Bytes-on-wire aggregated for one net event type (a named object/property/RPC/bunch
// element) over the selected connection+mode. Sizes are the content event bit sizes;
// TotalBytes is TotalBits/8.
struct FNetEventTypeStat
{
	FString Name;
	uint32 InstanceCount = 0;
	uint64 TotalBits = 0;
	uint32 MaxBits = 0;
};

// Result of a net-stats query: the connection topology plus, for the selected
// connection+mode, the per-event-type byte breakdown (data transferred).
struct FNetStatsResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	uint32 NetTraceVersion = 0;
	TArray<FNetGameInstanceInfo> GameInstances;
	TArray<FNetConnectionInfo> Connections;

	// Selection (populated when a connection with packets was resolved).
	bool bHasSelection = false;
	uint32 SelectedConnectionIndex = 0;
	FString SelectedMode;          // "incoming" or "outgoing"
	uint32 SelectedPacketCount = 0;
	uint64 SelectedWireBytes = 0;  // sum of TotalPacketSizeInBytes (actual socket bytes)
	uint64 SelectedContentBits = 0;
	TArray<FNetEventTypeStat> TopEventTypes;
};

// One outlier packet (a bytes-on-wire spike), timestamped.
struct FNetPacketSpike
{
	double Time = 0.0;
	uint32 Sequence = 0;
	uint32 WireBytes = 0;
	uint32 ContentBits = 0;
	FString Delivery;  // "delivered", "dropped", or "unknown"
};

// Aggregate bytes sent/received in one fixed time window (bandwidth-over-time bin).
struct FNetBandwidthWindow
{
	double StartTime = 0.0;
	double EndTime = 0.0;
	uint64 Bytes = 0;
	double BytesPerSec = 0.0;
	uint32 PacketCount = 0;
};

// Per-connection network hitch profile for one mode: size distribution, byte spikes,
// bandwidth peaks, drops, and the event types responsible for the biggest single writes.
struct FNetConnectionHitches
{
	uint32 ConnectionIndex = 0;
	uint32 GameInstanceIndex = 0;
	FString Name;
	FString Address;
	uint32 PacketCount = 0;
	uint64 WireBytes = 0;

	// Wire-byte (TotalPacketSizeInBytes) distribution across the connection's packets.
	uint32 P50Bytes = 0;
	uint32 P95Bytes = 0;
	uint32 P99Bytes = 0;
	uint32 MaxBytes = 0;
	double AvgBytes = 0.0;

	uint32 DroppedCount = 0;
	uint32 UnknownCount = 0;

	TArray<FNetPacketSpike> TopPackets;         // largest packets by wire bytes, timestamped
	TArray<FNetBandwidthWindow> PeakWindows;    // busiest time windows by bytes
	TArray<FNetEventTypeStat> TopWriteEvents;   // event types by biggest single write (max_bits)
};

// Result of a net-hitch query for one mode: per-connection profiles, ranked by peak packet size.
struct FNetHitchesResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	uint32 NetTraceVersion = 0;
	FString Mode;                       // "incoming" or "outgoing"
	double BinMs = 0.0;                 // bandwidth window size actually used
	TArray<FNetConnectionHitches> Connections;
};

// Per-replicated-class write cost from NetProfiler's type-stats aggregation. WriteBits is the
// real bytes-on-wire attributed to that class (including bytes sent via the HugeObjectState
// fragmentation path), so matching a class's WriteBits/WriteCount to a reassembled
// HugeObjectState size identifies the object being fragmented.
struct FNetTypeStat
{
	FString Name;
	uint64 PollCount = 0;
	uint64 WriteCount = 0;
	uint64 WriteBits = 0;
	uint64 WriteWasteBits = 0;
};

// Result of a per-class net cost query for one connection+mode, ranked by WriteBits.
struct FNetObjectCostsResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	uint32 NetTraceVersion = 0;
	FString Mode;
	uint32 ConnectionIndex = 0;
	uint32 PacketCount = 0;
	TArray<FNetTypeStat> Types;
};

// HugeObjectState bytes attributed to the object class that produced them (resolved from the
// enclosing object event's ObjectInstanceIndex -> name + NetObjectId). This is the definitive
// "what is going huge".
struct FNetHugeObjectStat
{
	FString Name;                 // object class name (e.g. BP_Vehicle_C)
	uint64 HugeEventCount = 0;    // number of HugeObjectState events attributed to this class
	uint64 HugeBits = 0;          // total HugeObjectState bits for this class
	uint32 MaxBits = 0;           // largest single HugeObjectState under this class
	int32 DistinctNetIds = 0;     // number of distinct NetObjectIds seen
	TArray<uint64> SampleNetIds;  // up to a few example NetObjectIds
};

// Result of huge-object attribution for one connection+mode, ranked by total huge bits.
struct FNetHugeObjectsResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	uint32 NetTraceVersion = 0;
	FString Mode;
	uint32 ConnectionIndex = 0;
	uint32 PacketCount = 0;
	uint64 TotalHugeEvents = 0;
	uint64 TotalHugeBits = 0;
	uint64 UnattributedHugeEvents = 0;  // HugeObjectState events with no resolvable enclosing object
	TArray<FNetHugeObjectStat> Objects;
};

// One component/property inside a huge object, summed across all huge instances of a type.
struct FNetHugeComponentStat
{
	FString Name;
	uint64 Bits = 0;
	uint64 Count = 0;   // number of occurrences across all huge instances
};

// Per top-level object type: the component breakdown inside its reassembled huge objects.
struct FNetHugeTypeBreakdown
{
	FString ObjectName;
	uint64 HugeInstanceCount = 0;   // number of reassembled huge objects of this type
	uint64 TotalBits = 0;           // total reassembled huge bits for this type
	TArray<FNetHugeComponentStat> Components;
};

// Result of the inside-the-huge-object component breakdown for one connection+mode.
struct FNetHugeBreakdownResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	uint32 NetTraceVersion = 0;
	FString Mode;
	uint32 ConnectionIndex = 0;
	uint32 PacketCount = 0;
	uint64 LogicalHugeObjects = 0;   // reassembled huge objects found (with inner structure)
	TArray<FNetHugeTypeBreakdown> Types;
};

// One fixed time window of a net-event timeline: count + bits of matching events in the window.
struct FNetEventTimelineBin
{
	double StartTime = 0.0;
	uint64 Count = 0;
	uint64 Bits = 0;
};

// Result of a name-filtered net-event timeline for one connection+mode: per-matching-type
// totals plus a time-binned series, so callers can split e.g. loading vs gameplay.
struct FNetEventTimelineResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	uint32 NetTraceVersion = 0;
	FString Mode;
	uint32 ConnectionIndex = 0;
	uint32 PacketCount = 0;
	FString Filter;
	double BinSeconds = 0.0;
	double StartTime = 0.0;
	double EndTime = 0.0;
	uint64 TotalCount = 0;
	uint64 TotalBits = 0;
	TArray<FNetEventTypeStat> Types;   // matching event types (name, InstanceCount, TotalBits, MaxBits)
	TArray<FNetEventTimelineBin> Bins;
};

// Aggregated cost of one Verse function on the Verse sampling timeline. Times are sample-derived
// estimates: FVerseAnalyzer::ComputeSampleGap draws each sample back to the previous one while its
// context keeps running Verse, so a function's inclusive time is roughly (samples it appears in) x
// (sampling interval). Exclusive time is the function's own bytecode and native samples, folded in
// from the analyzer's ">bytecode" / ">native" leaf markers; those markers are never reported as
// functions.
struct FVerseFunctionStat
{
	FString Name;
	uint64 InstanceCount = 0;
	double TotalInclusiveMs = 0.0;
	double TotalExclusiveMs = 0.0;
	double MaxInclusiveMs = 0.0;
	double AvgInclusiveMs = 0.0;
	uint64 BytecodeSampleCount = 0;    // samples that landed in this function's bytecode
	uint64 NativeSampleCount = 0;      // samples that landed in native code called from this function
};

// Result of a Verse summary query over [StartTime, EndTime].
struct FVerseSummaryResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	double StartTime = 0.0;
	double EndTime = 0.0;
	uint64 SampleCount = 0;            // Verse sample points in the window
	uint64 BytecodeSampleCount = 0;
	uint64 NativeSampleCount = 0;
	int32 FunctionCount = 0;           // Verse functions with time in the window that pass Filter, before truncation
	TArray<FVerseFunctionStat> Functions;
};

// One caller or callee of a Verse function in a butterfly aggregation. Carries no exclusive time: a
// caller's or callee's own time lives in marker leaves outside this butterfly path.
struct FVerseCallTreeEntry
{
	FString Name;
	uint64 Count = 0;
	double InclusiveMs = 0.0;
};

// Result of a Verse call-tree (butterfly) query for one function. ExclusiveMs and the sample counts
// come from the function's own ">bytecode" / ">native" marker callees, which are not listed in Callees.
struct FVerseCallTreeResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	FString Function;
	double StartTime = 0.0;
	double EndTime = 0.0;
	uint64 Count = 0;
	double InclusiveMs = 0.0;
	double ExclusiveMs = 0.0;
	uint64 BytecodeSampleCount = 0;
	uint64 NativeSampleCount = 0;
	TArray<FVerseCallTreeEntry> Callers;
	TArray<FVerseCallTreeEntry> Callees;
};

// One fixed time window of Verse sample density.
struct FVerseTimelineBin
{
	double StartTime = 0.0;
	uint64 SampleCount = 0;
	uint64 BytecodeSampleCount = 0;
	uint64 NativeSampleCount = 0;
};

// Sampled time on one Verse source line, attributed to the function executing it.
struct FVerseLineStat
{
	FString Function;
	int32 Line = 0;
	uint64 SampleCount = 0;
	double TimeMs = 0.0;
};

// Result of a hot-lines query over [StartTime, EndTime].
struct FVerseLinesResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	double StartTime = 0.0;
	double EndTime = 0.0;
	uint64 BytecodeSampleCount = 0;    // bytecode samples in the window (the ones carrying a line) that pass FunctionName
	uint64 NativeSampleCount = 0;      // native samples in the window carrying the line of their call that pass FunctionName
	int32 LineCount = 0;               // distinct (function, line) pairs before truncation
	TArray<FVerseLineStat> Lines;
};

// Result of a Verse sample-density timeline query.
struct FVerseTimelineResult
{
	bool bSuccess = false;
	FString ErrorMessage;
	double BinSeconds = 0.0;
	double StartTime = 0.0;
	double EndTime = 0.0;
	uint64 SampleCount = 0;
	TArray<FVerseTimelineBin> Bins;
};

// Main session class -- holds all trace data after analysis
class FInsightsTraceSession
{
public:
	/**
	 * Load a .utrace file and run analysis. Populates the session fields
	 * (metadata, frames, timers, scope events, counters, samples, logs).
	 * After success, IsLoaded() returns true.
	 *
	 * @param FilePath        Absolute path to the .utrace file.
	 * @param bIncludeMemory  When true, run a second analysis pass using the official
	 *                        TraceServices Memory module (Allocations + Callstacks +
	 *                        Module + Metadata) so the memory tools can query it.
	 *                        Enables IsMemoryModeEnabled(); sets HasMemoryData() when
	 *                        the trace actually contains allocation events. Adds load
	 *                        time and memory; leave false to skip memory analysis.
	 * @param bIncludeAssetLoading  When true, enable the official TraceServices
	 *                        LoadTimeProfiler module in the second analysis pass so the
	 *                        asset-loading request tool can query it. Much cheaper than
	 *                        the memory pass (no symbol resolution). Enables
	 *                        IsAssetLoadingModeEnabled(); sets HasAssetLoadingData() when
	 *                        the provider is present.
	 * @param bIncludeNet     When true, also run the official TraceServices analysis pass
	 *                        (shared with memory mode) with the NetProfiler module enabled so
	 *                        the net_stats tool can query bytes-on-wire. Enables
	 *                        IsNetModeEnabled(); sets HasNetData() when the trace actually
	 *                        contains net trace data (captured with -trace=net).
	 *                        The second pass runs when any of bIncludeMemory,
	 *                        bIncludeAssetLoading, bIncludeNet, or bIncludeVerse is true.
	 * @param bIncludeCsvFrames  When true, wire the CPU provider's shared CSV frame-number
	 *                        decode so trace_csv_frames can query (time, csv_frame) pairs.
	 *                        Runs inside pass 1 (no extra pass; negligible cost). Enables
	 *                        IsCsvFramesModeEnabled(); HasCsvFrameData() becomes true when
	 *                        the trace actually carries "Frame" breadcrumb metadata.
	 * @param bIncludeVerse   When true, run the official analysis pass with the TimingProfiler
	 *                        module enabled; its Verse analyzer decodes the VerseVM sampling
	 *                        events (server traces with the verse channel) into the Verse
	 *                        timeline the trace-verse tools query. Enables IsVerseModeEnabled();
	 *                        sets HasVerseData() when the trace actually contains Verse samples.
	 * @param bIncludeGpu     When true, add the GPU profiler analyzer to pass 1 so the trace-gpu
	 *                        tools can query the GPU queues and work intervals; it also writes
	 *                        the per-queue draw and primitive counters. Adds load time and
	 *                        memory. Enables IsGpuModeEnabled(); HasGpuData() becomes true when
	 *                        the trace actually contains at least one GPU queue.
	 * @return Empty string on success; otherwise a human-readable error message.
	 */
	FString LoadTrace(const FString& FilePath, bool bIncludeMemory, bool bIncludeAssetLoading, bool bIncludeNet, bool bIncludeCsvFrames, bool bIncludeObjects, bool bIncludeVerse, bool bIncludeGpu);

	/** True once LoadTrace has succeeded. */
	bool IsLoaded() const
	{
		return bIsLoaded;
	}

	/**
	 * Absolute path of the currently loaded .utrace file; empty until LoadTrace succeeds.
	 * Used by trace_export_stream to hand the session's open trace to its one-shot CLI child.
	 */
	const FString& GetLoadedFilePath() const
	{
		return LoadedFilePath;
	}

	/** An error or a warning the analysis engine reported while LoadTrace analyzed the trace. */
	struct FAnalysisMessage
	{
		FString Text;
		bool bIsError = false;
	};

	/**
	 * The first errors and warnings (up to 8, each once) the analysis engine reported while LoadTrace analyzed the trace:
	 * a corrupt trace, or one cut short. The engine also stops at some warnings (an event of an unknown uid, an
	 * attachment without its end). A trace with events and such messages still loads what was analyzed.
	 */
	const TArray<FAnalysisMessage>& GetAnalysisMessages() const
	{
		return AnalysisMessages;
	}

	/** True iff LoadTrace was called with bIncludeMemory=true. */
	bool IsMemoryModeEnabled() const
	{
		return bMemoryModeEnabled;
	}

	/** True iff LoadTrace was called with bIncludeObjects=true. */
	bool IsObjectsModeEnabled() const
	{
		return bObjectsModeEnabled;
	}

	/**
	 * True iff objects mode is enabled AND the trace's object provider reported at least one
	 * snapshot. Populated during LoadTrace.
	 */
	bool HasObjectData() const
	{
		return ObjectOverview.bHasObjectData;
	}

	/** Summary of the object snapshots. Zero-initialised when HasObjectData() is false. */
	const FObjectSnapshotOverview& GetObjectSnapshotOverview() const
	{
		return ObjectOverview;
	}

	/**
	 * Per-class instance counts and memory, aggregated by class name across every object snapshot
	 * during LoadTrace.
	 *
	 * @param TopN        Maximum classes to return; 0 returns all.
	 * @param SortBy      "instance_count" (default), "system_bytes" or "video_bytes".
	 * @param NameFilter  Case-sensitive substring match on the class name; empty matches all.
	 */
	TArray<FObjectClassAggregate> GetObjectClassAggregates(int32 TopN, const FString& SortBy, const FString& NameFilter) const;

	/**
	 * Individual objects that account for memory, named. Only objects with non-zero system or video
	 * memory are retained during LoadTrace, so this reports the assets a snapshot can attribute
	 * memory to rather than every UObject in the process. An object in several snapshots is listed
	 * once per snapshot.
	 *
	 * @param TopN         Maximum objects to return; 0 returns all retained.
	 * @param SortBy       "system_bytes" (default) or "video_bytes".
	 * @param ClassFilter  Case-sensitive substring match on the class name; empty matches all.
	 * @param NameFilter   Case-sensitive substring match on the object name or package path.
	 */
	TArray<FObjectInstance> GetObjectInstances(int32 TopN, const FString& SortBy, const FString& ClassFilter, const FString& NameFilter) const;

	/** True iff LoadTrace was called with bIncludeNet=true. */
	bool IsNetModeEnabled() const
	{
		return bNetModeEnabled;
	}

	/**
	 * True iff net mode is enabled AND the trace's NetProfiler provider reports a
	 * non-zero net trace version (i.e. the capture actually contains net data).
	 */
	bool HasNetData() const
	{
		return bHasNetData;
	}

	/** True iff LoadTrace was called with bIncludeVerse=true. */
	bool IsVerseModeEnabled() const
	{
		return bVerseModeEnabled;
	}

	/** True iff Verse mode is enabled AND the official pass decoded at least one Verse sample. */
	bool HasVerseData() const
	{
		return VerseSampleCount > 0;
	}

	/** Verse sample points decoded by the official pass; 0 unless Verse mode is enabled. */
	uint64 GetVerseSampleCount() const
	{
		return VerseSampleCount;
	}

	/**
	 * Verse sampling events counted (not decoded) by pass 1, whatever the mode. Lets trace_open and
	 * trace_overview point out Verse data a caller would otherwise miss by not passing include_verse.
	 */
	uint64 GetVerseSamplesInTrace() const
	{
		return VerseSamplesInTrace;
	}

	/** True iff LoadTrace was called with bIncludeCsvFrames=true. */
	bool IsCsvFramesModeEnabled() const
	{
		return bCsvFramesModeEnabled;
	}

	/**
	 * True iff CSV frame mode is enabled AND the "Frame" timer's breadcrumbs yielded at
	 * least one (time, csv_frame) pair during pass-1 analysis. (The sequence is only ever
	 * populated when the mode is enabled -- the wiring is the enable switch.)
	 */
	bool HasCsvFrameData() const
	{
		return CsvFrameNumbers.Num() > 0;
	}

	/**
	 * Query NetProfiler data. Always returns the connection topology (game instances +
	 * connections). When a connection with packets is resolved, also returns the
	 * per-event-type bytes-on-wire breakdown for that connection and mode.
	 *
	 * @param ConnectionIndex Global connection index to aggregate. Negative means auto-select
	 *                        the connection with the most packets in the requested mode.
	 * @param Mode            "incoming" or "outgoing" (default outgoing). Determines which
	 *                        packet stream is aggregated.
	 * @param TopN            Max event types to return, sorted by total bits desc. <= 0 means 20.
	 * @return Populated FNetStatsResult; bSuccess is false with ErrorMessage when net data is
	 *         unavailable (net mode off, or the trace has none).
	 */
	FNetStatsResult GetNetStats(int32 ConnectionIndex, const FString& Mode, int32 TopN) const;

	/**
	 * Find network hitches for one mode across all connections. For each connection with
	 * packets, computes the wire-byte distribution, the top byte-spike packets (timestamped),
	 * the busiest bandwidth windows, dropped-packet counts, and the event types with the
	 * biggest single writes. Connections are returned ranked by peak packet size.
	 *
	 * @param Mode                "incoming" or "outgoing" (default outgoing).
	 * @param BinMs               Bandwidth window size in ms (<= 0 means 100).
	 * @param TopPacketsN         Max spike packets per connection (<= 0 means 5).
	 * @param TopWriteEventsN     Max event types by max-write per connection (<= 0 means 8).
	 * @return Populated FNetHitchesResult; bSuccess is false with ErrorMessage when net data
	 *         is unavailable.
	 */
	FNetHitchesResult GetNetHitches(const FString& Mode, double BinMs, int32 TopPacketsN, int32 TopWriteEventsN) const;

	/**
	 * Per-replicated-class write costs for one connection+mode, via NetProfiler's type-stats
	 * aggregation. Use to attribute HugeObjectState bytes to the class being fragmented:
	 * the class whose WriteBits matches the reassembled huge-object size is the culprit.
	 *
	 * @param ConnectionIndex Global connection index; negative auto-selects the busiest in mode.
	 * @param Mode            "incoming" or "outgoing" (default outgoing).
	 * @param TopN            Max classes to return, sorted by WriteBits desc (<= 0 means 20).
	 * @return Populated FNetObjectCostsResult; bSuccess is false with ErrorMessage when net
	 *         data is unavailable.
	 */
	FNetObjectCostsResult GetNetObjectCosts(int32 ConnectionIndex, const FString& Mode, int32 TopN) const;

	/**
	 * Attribute HugeObjectState bytes to the object class producing them, for one connection+mode.
	 * Each HugeObjectState content event is a nested child of its owning object event; this walks
	 * each huge event up to the innermost enclosing event carrying an ObjectInstanceIndex, resolves
	 * that to a class name + NetObjectId, and aggregates. Answers "what is going huge".
	 *
	 * @param ConnectionIndex Global connection index; negative auto-selects the busiest in mode.
	 * @param Mode            "incoming" or "outgoing" (default outgoing).
	 * @param TopN            Max object classes returned, sorted by total huge bits (<= 0 means 20).
	 * @return Populated FNetHugeObjectsResult; bSuccess is false with ErrorMessage when net data
	 *         is unavailable. Enumerates all packet content events for the connection (can be slow).
	 */
	FNetHugeObjectsResult GetNetHugeObjects(int32 ConnectionIndex, const FString& Mode, int32 TopN) const;

	/**
	 * Break down the *contents* of reassembled huge objects by component, per top-level object
	 * type, for one connection+mode. For each logical HugeObjectState (which wraps an object and
	 * its serialized components), identifies the inner object type and sums its direct-child
	 * component events by name. Answers "what inside the huge <type> is taking the space" (e.g.
	 * is the vehicle's huge cost cosmetics vs physics vs Verse).
	 *
	 * @param ConnectionIndex  Global connection index; negative auto-selects the busiest in mode.
	 * @param Mode             "incoming" or "outgoing" (default outgoing).
	 * @param TopTypesN        Max object types returned, sorted by total bits (<= 0 means 20).
	 * @param TopComponentsN   Max components per type, sorted by bits (<= 0 means 15).
	 * @param Depth            Descendant depth to aggregate relative to the object event:
	 *                         1 = direct-child components (default), 2 = properties inside those
	 *                         components (the property-level drill), etc. Clamped to >= 1.
	 * @return Populated FNetHugeBreakdownResult; bSuccess false with ErrorMessage when net data
	 *         is unavailable. Enumerates all packet content events (can be slow).
	 */
	FNetHugeBreakdownResult GetNetHugeObjectBreakdown(int32 ConnectionIndex, const FString& Mode, int32 TopTypesN, int32 TopComponentsN, int32 Depth) const;

	/**
	 * Time-binned timeline of net content events whose type name contains Filter, for one
	 * connection+mode. Returns per-matching-type totals and a per-time-window count/bit series
	 * (binned by packet timestamp), so callers can separate phases (e.g. loading vs gameplay).
	 *
	 * @param ConnectionIndex Global connection index; negative auto-selects the busiest in mode.
	 * @param Mode            "incoming" or "outgoing" (default outgoing).
	 * @param Filter          Case-insensitive substring on event-type name (empty matches all).
	 * @param BinSeconds      Time window size in seconds (<= 0 means 5).
	 * @param TopTypesN       Max matching event types returned, sorted by bits (<= 0 means 20).
	 * @return Populated FNetEventTimelineResult; bSuccess false with ErrorMessage when net data
	 *         is unavailable. Enumerates all packet content events (can be slow).
	 */
	FNetEventTimelineResult GetNetEventTimeline(int32 ConnectionIndex, const FString& Mode, const FString& Filter, double BinSeconds, int32 TopTypesN) const;

	/**
	 * Top Verse functions on the Verse sampling timeline over [StartTime, EndTime], aggregated
	 * by the official TimingProfiler provider (Verse timeline only; CPU/GPU excluded). The
	 * analyzer's ">bytecode" / ">native" leaf markers are folded into each function's exclusive
	 * time and sample counts rather than listed.
	 *
	 * @param StartTime  Window start in seconds (negative means trace start).
	 * @param EndTime    Window end in seconds (negative means trace end).
	 * @param TopN       Max functions returned (<= 0 means 20).
	 * @param SortBy     "total_inclusive" (default), "total_exclusive", "max_inclusive", or "count".
	 * @param Filter     Case-insensitive substring on function name (empty matches all).
	 * @return Populated FVerseSummaryResult; bSuccess false with ErrorMessage when Verse data is
	 *         unavailable.
	 */
	FVerseSummaryResult GetVerseSummary(double StartTime, double EndTime, int32 TopN, const FString& SortBy, const FString& Filter) const;

	/**
	 * Callers and callees of one Verse function (butterfly over the Verse timeline).
	 *
	 * @param FunctionName  Exact Verse function name, falling back to the first case-insensitive
	 *                      substring match. Must not be empty.
	 * @param StartTime     Window start in seconds (negative means trace start).
	 * @param EndTime       Window end in seconds (negative means trace end).
	 * @param TopN          Max entries per section (<= 0 means 10).
	 */
	FVerseCallTreeResult GetVerseCallTree(const FString& FunctionName, double StartTime, double EndTime, int32 TopN) const;

	/**
	 * Verse sample density over time in fixed windows, to line samples up with frame spikes.
	 *
	 * @param StartTime   Window start in seconds (negative means first sample).
	 * @param EndTime     Window end in seconds (negative means last sample). Explicit bounds
	 *                    given in the wrong order are swapped.
	 * @param BinSeconds  Window size in seconds (<= 0 means 1); widened when it would exceed
	 *                    MaxTimelineBins windows.
	 */
	FVerseTimelineResult GetVerseTimeline(double StartTime, double EndTime, double BinSeconds) const;

	/**
	 * Hot Verse source lines: sampled time per (function, line) on the Verse timeline. Each bytecode
	 * sample carries its line; it is attributed to the Verse function executing it (its parent on
	 * the sampled call stack). A native sample carrying the line of its Verse call is attributed to
	 * the function that made the call (the native function's parent). Other native samples carry no
	 * line and are not counted.
	 *
	 * @param StartTime     Window start in seconds (negative means trace start).
	 * @param EndTime       Window end in seconds (negative means trace end).
	 * @param TopN          Max lines returned (<= 0 means 20).
	 * @param FunctionName  Case-insensitive substring on the function name (empty matches all).
	 */
	FVerseLinesResult GetVerseLines(double StartTime, double EndTime, int32 TopN, const FString& FunctionName) const;

	/**
	 * True iff memory mode is enabled AND the trace's allocations provider
	 * reports HasAllocationEvents()==true. Populated during LoadTrace.
	 */
	bool HasMemoryData() const
	{
		return bHasMemoryData;
	}

	/** True iff LoadTrace was called with bIncludeAssetLoading=true. */
	bool IsAssetLoadingModeEnabled() const
	{
		return bAssetLoadingModeEnabled;
	}

	/**
	 * True iff asset-loading mode is enabled AND the trace's LoadTimeProfiler provider is present
	 * after analysis AND holds at least one timeline. Populated during LoadTrace.
	 */
	bool HasAssetLoadingData() const
	{
		return bHasAssetLoadingData;
	}

	/**
	 * Query the LoadTimeProfiler provider's async-loading Requests table over the
	 * window [StartTime, EndTime] (the same data behind Unreal Insights' Asset Loading
	 * "Requests" panel). Returns raw rows; no investigation-specific aggregation.
	 *
	 * @param StartTime  Window start in seconds. Negative means "from trace start".
	 * @param EndTime    Window end in seconds. Negative means "to trace end".
	 * @param TopN       Max rows to return after sorting. 0 or negative means no limit.
	 * @param SortBy     One of start_time (default), serialized_size, duration,
	 *                   package_count. start_time sorts ascending; the others descending
	 *                   (so a TopN cap keeps the largest/longest). Result also carries the
	 *                   total matched count before truncation.
	 * @param PackageNameFilter  Optional substring; when non-empty, only requests that
	 *                   contain at least one package whose name contains this substring are
	 *                   returned, and each surviving request's Packages list is limited to
	 *                   the matching packages. PackageCount/SerializedSize still reflect the
	 *                   full (unfiltered) request. Empty = no package filtering.
	 * @param MaxPackagesPerRequest  Cap on per-request Packages entries emitted (after any
	 *                   filter). <= 0 means no per-request package detail is emitted (just
	 *                   the count/size/first_package scalars). Default caller passes a small
	 *                   cap to bound row size.
	 */
	FAssetLoadRequestResult GetAssetLoadRequests(double StartTime, double EndTime,
		int32 TopN, const FString& SortBy,
		const FString& PackageNameFilter, int32 MaxPackagesPerRequest) const;

	/**
	 * Compute a single-shot summary of memory-channel content.
	 * Requires HasMemoryData()==true; otherwise returns a zero-initialised struct.
	 */
	FMemoryOverview GetMemoryOverview() const;

	/**
	 * Read the chosen memory timeline into Times/Values arrays in trace order.
	 * @return true if memory data was available and values were emitted; false otherwise.
	 */
	bool GetMemoryTimeline(EMemoryTimelineMetric Metric,
		TArray<double>& OutTimes, TArray<double>& OutValues) const;

	/**
	 * Tag-scoped variant of GetMemoryTimeline. The provider's precomputed timelines
	 * aggregate the whole heap, so the tagged series is recomputed from an allocation
	 * query over the same bucket grid: each bucket's value is the running total of
	 * matching allocations at that bucket boundary (bytes for MaxTotalBytes, live
	 * allocation count for MaxLiveAllocs). Bucket-boundary totals, not intra-bucket
	 * maxima, so a filtered value never exceeds the unfiltered one at the same time.
	 * Counts only the allocation kinds in Kinds; the unfiltered timeline counts regular
	 * allocations only, so for any other kinds this is the way to get a series (pass an
	 * empty TagFilter).
	 *
	 * @param TagFilter Substring filter on tag full path (case-insensitive), identical
	 *                  to RunMemoryGrowthQuery's TagFilter and the CLI -memtag. Empty
	 *                  matches every tag.
	 * @param Kinds     Allocation kinds to count (EMemoryAllocKinds::Allocs for regular
	 *                  allocations only).
	 * @param OutError  Set only when the underlying allocation query stops early (timeout,
	 *                  or the client cancelled the MCP request);
	 *                  empty on the no-data false returns.
	 * @return true if the query completed and a series was emitted (possibly all-zero
	 *         when nothing matches); false when memory data is unavailable or OutError
	 *         is set.
	 */
	bool GetMemoryTimelineForTag(EMemoryTimelineMetric Metric, const FString& TagFilter, EMemoryAllocKinds Kinds,
		TArray<double>& OutTimes, TArray<double>& OutValues, FString& OutError) const;

	/**
	 * Resolve a callstack id to per-frame strings.
	 * - If a frame's symbol is resolved, the string is the symbol name from
	 *   FCallstack::Name(depth) (resolved by FSymslibResolver/FDbgHelpResolver).
	 * - If the symbol is still pending or its module's debug info was not found,
	 *   the string is "0x<addr>".
	 * - Returns an empty array when ICallstacksProvider is absent or the id is unknown.
	 */
	TArray<FString> ResolveCallstack(uint32 CallstackId) const;

	/**
	 * Run an allocation query and aggregate the matching allocations by LLM tag.
	 * Only the allocation kinds in Kinds are counted (see EMemoryAllocKinds).
	 * Tags are sorted by bytes desc and truncated to TopTagsN; within each surviving
	 * tag the largest TopCallstacksPerTagN allocations are kept and their callstacks
	 * resolved via ResolveCallstack().
	 *
	 * @param Rule        Query rule name from IAllocationsProvider::EQueryRule's
	 *                    LexToString form. Empty defaults to "AaBf" (growth: allocations
	 *                    made in [TimeA, TimeB] still alive at TimeB); an unrecognized
	 *                    non-empty value is rejected with an error (typos do not silently
	 *                    fall back to growth).
	 *                    Other useful rules: "AaBCf" (leaks: alive at B, freed after C),
	 *                    "AfB" (frees in [A,B]), "AaB" (allocs in [A,B]),
	 *                    "AafB"/"aABf" (short/long-living), "AaBCfD" (specific lifetime).
	 *                    The lowercase 'a'/'f' between markers denote alloc/free times;
	 *                    uppercase A/B/C/D are the time markers below.
	 * @param TimeA,TimeB,TimeC,TimeD  Time markers. TimeA must be < TimeB; all clamped
	 *                                 to [0, trace_duration_seconds]. TimeC/TimeD are only
	 *                                 consulted by rules that name them; marker ordering
	 *                                 for multi-marker rules is the caller's responsibility.
	 * @param TagFilter                Optional substring filter on tag full path.
	 * @param Kinds                    Allocation kinds to count (EMemoryAllocKinds::Allocs for
	 *                                 regular allocations only, as Insights does by default).
	 * @param TopTagsN                 Max tags to return (default 20 when <= 0).
	 * @param TopCallstacksPerTagN     Max per-tag top allocations (default 5 when <= 0).
	 * @param TimeoutMs                Hard timeout for the async query (default 30000 when <= 0).
	 */
	FMemoryGrowthResult RunMemoryGrowthQuery(const FString& Rule,
		double TimeA, double TimeB, double TimeC, double TimeD,
		const FString& TagFilter, EMemoryAllocKinds Kinds,
		int32 TopTagsN, int32 TopCallstacksPerTagN, int32 TimeoutMs) const;

	/**
	 * Per-package resident memory at a point in time, matching Unreal Insights' Memory
	 * "Asset (Package)" view: live allocations at TimeA (rule aAf), heap/swap excluded,
	 * grouped by each allocation's innermost Asset-metadata Package.
	 *
	 * Unlike the LLM-tag tools this attributes bytes to content paths, so plugin-scoped
	 * memory (everything under /PluginName/...) can be summed with a PackageFilter.
	 * Requires the trace to carry the assetmetadata channel.
	 *
	 * @param TimeA         Time in seconds ("active allocations at A").
	 * @param PackageFilter Optional case-sensitive substring; only packages whose
	 *                      path contains it are summed (empty = all packages).
	 * @param TopN          Max packages to return (default 50 when <= 0).
	 * @param TimeoutMs     Hard timeout for the async query (default 60000 when <= 0).
	 */
	FPackageMemoryResult RunPackageMemoryQuery(double TimeA, const FString& PackageFilter, int32 TopN, int32 TimeoutMs) const;

	/**
	 * The same per-package residency measurement as RunPackageMemoryQuery, evaluated at
	 * every time in Params.Times in a single call.
	 *
	 * Lifetime mode does not repeat the residency scan per sample. It reads
	 * each allocation's [StartTime, EndTime] once -- rule aAf at the first sample for what
	 * is already resident, then rule AaB for everything born inside the range -- and adds
	 * its size to every sample the interval covers. The two sets are disjoint (aAf takes
	 * StartTime <= T <= EndTime, AaB takes StartTime >= A, so only StartTime == Times[0]
	 * is in both, and the AaB pass drops it), and the covered samples are found with
	 * "first Times[i] >= StartTime" / "last Times[i] <= EndTime", which is aAf's predicate
	 * evaluated exactly. So every sample equals the RunPackageMemoryQuery value at that
	 * time, while the cost stops depending on how many samples were asked for: a 0.1s grid
	 * over a whole trace costs the same as a 1s one. Sampled mode runs the per-sample scans
	 * instead, both to check that claim on a real trace and because it is genuinely cheaper
	 * for a short grid -- the lifetime pass has to walk the whole range whether it was asked
	 * for six samples or six thousand. Auto reads the trace's timeline counters and picks,
	 * and Result.Mode reports what ran. When running that comparison, compare the series,
	 * the totals and the peaks: ScannedAllocCount and MatchedAllocCount count visits rather
	 * than allocations, so they diverge between the modes by design.
	 *
	 * Both modes resolve each allocation's Asset metadata through one shared
	 * (AllocThreadId, MetadataId) cache. Metadata scopes recur across allocations and
	 * across samples, and the EnumerateMetadata walk plus definition-string lookup is the
	 * dominant per-allocation cost, so this is most of why one batched call beats N calls
	 * even in Sampled mode.
	 */
	FPackageMemorySeriesResult RunPackageMemorySeriesQuery(const FPackageMemorySeriesParams& Params) const;

	/**
	 * First and last sample time of the memory timeline, i.e. the range over which
	 * RunPackageMemorySeriesQuery can be asked for samples. False if there is no memory data.
	 */
	bool GetMemoryTimeRange(double& OutStart, double& OutEnd) const;

	/** The official analysis session; non-null only when memory, asset-loading, or net mode is enabled. */
	const TraceServices::IAnalysisSession* GetAnalysisSession() const
	{
		return AnalysisSession.Get();
	}

	/** Session metadata populated from the Diagnostics::Session2 event. */
	const FSessionMetadata& GetSessionMetadata() const
	{
		return SessionMetadata;
	}

	/** Frame start times grouped by frame type (0=Game, 1=Render). */
	const FFrameData& GetFrameData() const
	{
		return FrameData;
	}

	/** Timer info (id -> name) discovered during CPU profiler analysis. */
	const TMap<uint32, FTimerInfo>& GetTimerInfoMap() const
	{
		return TimerInfoMap;
	}

	/** Scope events grouped by resolved timer id. */
	const TMap<uint32, TArray<FScopeEvent>>& GetScopeEvents() const
	{
		return ScopeEvents;
	}

	/** True iff LoadTrace was called with bIncludeGpu=true. */
	bool IsGpuModeEnabled() const
	{
		return bGpuModeEnabled;
	}

	/** GPU queues and work intervals from the GPU profiler analyzer. Empty unless GPU mode is enabled. */
	const FGpuData& GetGpuData() const
	{
		return GpuData;
	}

	/** True iff GPU mode is enabled AND the GPU profiler analyzer found at least one GPU queue. Populated during LoadTrace. */
	bool HasGpuData() const
	{
		return !GpuData.Queues.IsEmpty();
	}

	/** Counter info (id -> name/group/type) from Counters and Stats channels. */
	const TMap<uint16, FCounterInfo>& GetCounterInfoMap() const
	{
		return CounterInfoMap;
	}

	/** Counter samples grouped by counter id, in trace order. */
	const TMap<uint16, TArray<FCounterSample>>& GetCounterSamples() const
	{
		return CounterSamples;
	}

	/** Log messages captured from the Logging channel, in trace order. */
	const TArray<FLogEntry>& GetLogMessages() const
	{
		return LogMessages;
	}

	/**
	 * Trace regions (named time spans) routed through the shared FRegionAnalyzer during
	 * pass-1 analysis, in region-lane enumeration order (the CLI's emit order). An
	 * unterminated region carries EndTime -1.0.
	 */
	const TArray<FRegionRecord>& GetRegions() const
	{
		return Regions;
	}

	/**
	 * Time-ordered (time_s, csv_frame) pairs decoded from the "Frame" timer's CBOR
	 * breadcrumb by the provider's shared decoder during pass-1 analysis -- per frame,
	 * no scope key: the CLI csv_frame_number record's exact shape. Populated only when
	 * LoadTrace ran with bIncludeCsvFrames=true.
	 */
	const TArray<TPair<double, int64>>& GetCsvFrameNumbers() const
	{
		return CsvFrameNumbers;
	}

	/**
	 * Return top-N timers aggregated over the whole trace.
	 *
	 * @param TopN       Maximum timers to return. 0 or negative means no limit.
	 * @param SortBy     One of total_inclusive (default), total_exclusive,
	 *                   max_inclusive, avg_inclusive, count.
	 * @param NameFilter Optional substring filter applied to timer name.
	 * @return Aggregations sorted by SortBy (descending), truncated to TopN.
	 */
	TArray<FTimerAggregation> GetTimerAggregations(int32 TopN, const FString& SortBy, const FString& NameFilter) const;

	/**
	 * Compute frame-time statistics for one frame type over the whole trace.
	 *
	 * @param FrameType        0 = Game, 1 = Render.
	 * @param HitchThresholdMs Frame time above which a frame counts as a hitch.
	 * @return Populated FFrameStats, or zeroed FFrameStats when the frame type
	 *         has fewer than 2 start times.
	 */
	FFrameStats GetFrameStats(uint8 FrameType, double HitchThresholdMs) const;

	/** The number of frames of the type (0 = Game, 1 = Render): one less than its frame start times; 0 without them. */
	int32 GetFrameCount(uint8 FrameType) const;

	/**
	 * Resolve a [StartFrame, EndFrame] inclusive frame-index range to a
	 * [StartTime, EndTime) time window in seconds.
	 *
	 * @param FrameType    0 = Game, 1 = Render.
	 * @param StartFrame   Inclusive start frame index, 0 or greater.
	 * @param EndFrame     Inclusive end frame index, from StartFrame to GetFrameCount() - 1.
	 * @param OutStartTime Start of the resolved window.
	 * @param OutEndTime   End of the resolved window (next frame's start time).
	 * @return True on success; false when no frame data is available for the type or the
	 *         range is not within its frames (nothing is clamped: the caller validates and
	 *         reports the range).
	 */
	bool GetFrameTimeWindow(uint8 FrameType, int32 StartFrame, int32 EndFrame,
		double& OutStartTime, double& OutEndTime) const;

	/**
	 * Aggregate timers whose scope events fall within [WindowStart, WindowEnd)
	 * and return the top-N sorted by total inclusive time.
	 *
	 * @param WindowStart Inclusive lower bound in seconds.
	 * @param WindowEnd   Exclusive upper bound in seconds.
	 * @param TopN        Maximum timers to return. 0 or negative means no limit.
	 * @return Windowed aggregations sorted by total_inclusive descending.
	 */
	TArray<FTimerAggregation> GetTimerAggregationsInWindow(
		double WindowStart, double WindowEnd, int32 TopN) const;

	/**
	 * Exact-match timer lookup by name. Matching is case-insensitive because
	 * FString comparison is.
	 *
	 * @param TimerName  Full timer name.
	 * @param OutTimerId Receives the matching TimerId on success; left alone on failure.
	 * @return true when a timer with this name exists. Success cannot be encoded in the
	 *         id itself: 0 is the first-registered timer's valid TimerId.
	 */
	bool FindTimerIdByName(const FString& TimerName, uint32& OutTimerId) const;

private:
	/** Fills OutError and returns false unless Verse mode is on and the official pass decoded Verse samples. */
	bool IsVerseAnalysisAvailable(FString& OutError) const;

	bool bIsLoaded = false;
	bool bMemoryModeEnabled = false;
	bool bHasMemoryData = false;
	bool bAssetLoadingModeEnabled = false;
	bool bHasAssetLoadingData = false;
	bool bNetModeEnabled = false;
	bool bHasNetData = false;
	bool bCsvFramesModeEnabled = false;
	bool bVerseModeEnabled = false;
	uint64 VerseSampleCount = 0;
	uint64 VerseSamplesInTrace = 0;
	bool bGpuModeEnabled = false;
	bool bObjectsModeEnabled = false;
	FObjectSnapshotOverview ObjectOverview;
	TArray<FObjectClassAggregate> ObjectClassAggregates;
	TArray<FObjectInstance> ObjectInstances;
	TSharedPtr<const TraceServices::IAnalysisSession> AnalysisSession;
	FString LoadedFilePath;
	TArray<FAnalysisMessage> AnalysisMessages;

	FSessionMetadata SessionMetadata;
	FFrameData FrameData;
	TMap<uint32, FTimerInfo> TimerInfoMap;
	TMap<uint32, TArray<FScopeEvent>> ScopeEvents;
	FGpuData GpuData;
	TMap<uint16, FCounterInfo> CounterInfoMap;
	TMap<uint16, TArray<FCounterSample>> CounterSamples;
	TArray<FLogEntry> LogMessages;
	TArray<FRegionRecord> Regions;
	TArray<TPair<double, int64>> CsvFrameNumbers;
};
