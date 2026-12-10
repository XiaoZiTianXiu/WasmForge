// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Misc/EnumClassFlags.h"
#include "VisualLogger/VisualLoggerDefines.h"

namespace UE::VisualLogger
{

/**
 * Per-bit dirty mask used by remote-control commands to specify which fields of a FCategoryFilter payload are authoritative.
 * Bits map 1:1 to FCategoryFilterPackedState's individual fields (RecordingMaxVerbosity, RenderingMaxVerbosity, ShouldRecord, ShouldRender, RecordLabel, RenderLabel).
 * FCategoryFilterRegistry::ExpandFieldMaskToPackedStateMask translates these field bits into the raw PackedState bit positions used by the CAS apply path.
 *
 * Defined unconditionally (outside the UE_DEBUG_RECORDING_ENABLED / UE_DEBUG_RENDERING_ENABLED gate) so wire-type headers like RewindDebuggerVLogRuntimeTypes.h
 * can name EFilterField::All in shipping builds where both flags are 0 and the rest of this header is preprocessed out.
 */
enum class EFilterField : uint16
{
	None = 0,
	RecordingMaxVerbosity = 1u << 0,
	RenderingMaxVerbosity = 1u << 1,
	ShouldRecord = 1u << 2,
	ShouldRender = 1u << 3,
	RecordLabel = 1u << 4,
	RenderLabel = 1u << 5,
	All = RecordingMaxVerbosity | RenderingMaxVerbosity | ShouldRecord | ShouldRender | RecordLabel | RenderLabel
};
ENUM_CLASS_FLAGS(EFilterField);
static_assert(static_cast<uint16>(EFilterField::All) == 0x3Fu, "EFilterField::All must equal the OR of every individual field; update this when adding a new field.");

} // namespace UE::VisualLogger

#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED

#include "AutoRTFM.h"
#include "Containers/ChunkedArray.h"
#include "Containers/Map.h"
#include "Logging/LogVerbosity.h"
#include "Misc/MTTransactionallySafeAccessDetector.h"
#include "Misc/TransactionallySafeRWLock.h"
#include "UObject/NameTypes.h"

#include <atomic>

#define UE_API ENGINE_API

struct FLogCategoryBase;

namespace UE::VisualLogger
{

/**
 * Typed view over a 32-bit FCategoryFilter::PackedState snapshot.
 *
 * Owns the bit-layout constants (mask / shift / single-bit) and offers getters and
 * setters for every field so call sites read and edit named fields instead of
 * duplicating the (Word & Mask) >> Shift / (Word | Bit) idioms. Pure value type;
 * the atomic storage lives on FCategoryFilter, and FCategoryFilter::LoadState()
 * returns a relaxed snapshot.
 *
 * Bit layout:
 *   bits 0..3   RecordingMaxVerbosity (ELogVerbosity::Type, max 15)
 *   bits 4..7   RenderingMaxVerbosity
 *   bit  8      bShouldRecord
 *   bit  9      bShouldRender
 *   bit  10     bRecordLabel
 *   bit  11     bRenderLabel
 *   bits 12..31 reserved
 */
struct FCategoryFilterPackedState
{
	uint32 Word;

	static constexpr uint32 RecordingMaxVerbosityShift = 0;
	static constexpr uint32 RecordingMaxVerbosityMask = 0xFu << RecordingMaxVerbosityShift;
	static constexpr uint32 RenderingMaxVerbosityShift = 4;
	static constexpr uint32 RenderingMaxVerbosityMask = 0xFu << RenderingMaxVerbosityShift;
	static constexpr uint32 ShouldRecordBit = 1u << 8;
	static constexpr uint32 ShouldRenderBit = 1u << 9;
	static constexpr uint32 RecordLabelBit = 1u << 10;
	static constexpr uint32 RenderLabelBit = 1u << 11;

	/**
	 * Default applied at registration when no settings row matches: recording on, rendering OFF.
	 *
	 * Render defaults off because RewindDebugger sessions hold immediate render globally on
	 * (FRewindDebuggerVLogRuntime::RecordingStarted) - a render-on default would draw every brand-new category the instant
	 * it first fires. Off also matches the "missing entry => not rendering" rule of
	 * UVisualLoggerUserSettings::DisplayCategoryStates that the filter UI reads, keeping the UI and the live gate in sync.
	 * Per-user / project entries still override this per category.
	 */
	static constexpr uint32 DefaultWord =
		(static_cast<uint32>(ELogVerbosity::All) << RecordingMaxVerbosityShift)
		| (static_cast<uint32>(ELogVerbosity::All) << RenderingMaxVerbosityShift)
		| ShouldRecordBit
		| RecordLabelBit;

	constexpr FCategoryFilterPackedState()
		: Word(DefaultWord)
	{
	}

	constexpr explicit FCategoryFilterPackedState(const uint32 InWord)
		: Word(InWord)
	{
	}

	//~ Getters
	constexpr ELogVerbosity::Type GetRecordingMaxVerbosity() const
	{
		return static_cast<ELogVerbosity::Type>((Word & RecordingMaxVerbosityMask) >> RecordingMaxVerbosityShift);
	}

	constexpr ELogVerbosity::Type GetRenderingMaxVerbosity() const
	{
		return static_cast<ELogVerbosity::Type>((Word & RenderingMaxVerbosityMask) >> RenderingMaxVerbosityShift);
	}

	constexpr bool ShouldRecord() const
	{
		return (Word & ShouldRecordBit) != 0;
	}

	constexpr bool ShouldRender() const
	{
		return (Word & ShouldRenderBit) != 0;
	}

	constexpr bool ShouldRecordLabel() const
	{
		return (Word & RecordLabelBit) != 0;
	}

	constexpr bool ShouldRenderLabel() const
	{
		return (Word & RenderLabelBit) != 0;
	}

	//~ Mutators (in place)
	void SetRecordingMaxVerbosity(const ELogVerbosity::Type Verbosity)
	{
		const uint32 Clamped = static_cast<uint32>(Verbosity) & ELogVerbosity::VerbosityMask;
		Word = (Word & ~RecordingMaxVerbosityMask) | (Clamped << RecordingMaxVerbosityShift);
	}

	void SetRenderingMaxVerbosity(const ELogVerbosity::Type Verbosity)
	{
		const uint32 Clamped = static_cast<uint32>(Verbosity) & ELogVerbosity::VerbosityMask;
		Word = (Word & ~RenderingMaxVerbosityMask) | (Clamped << RenderingMaxVerbosityShift);
	}

	void SetShouldRecord(const bool bShouldRecord)
	{
		Word = bShouldRecord ? (Word | ShouldRecordBit) : (Word & ~ShouldRecordBit);
	}

	void SetShouldRender(const bool bShouldRender)
	{
		Word = bShouldRender ? (Word | ShouldRenderBit) : (Word & ~ShouldRenderBit);
	}

	void SetShouldRecordLabel(const bool bShouldRecordLabel)
	{
		Word = bShouldRecordLabel ? (Word | RecordLabelBit) : (Word & ~RecordLabelBit);
	}

	void SetShouldRenderLabel(const bool bShouldRenderLabel)
	{
		Word = bShouldRenderLabel ? (Word | RenderLabelBit) : (Word & ~RenderLabelBit);
	}
};

// Guard the defaults above against a silent re-flip: a render-on default regressed the filter (see DefaultWord).
static_assert(FCategoryFilterPackedState{}.ShouldRecord(), "Recording must default on.");
static_assert(!FCategoryFilterPackedState{}.ShouldRender(), "Rendering must default off - see DefaultWord.");
static_assert(!FCategoryFilterPackedState{}.ShouldRenderLabel(), "Render label must default off while render defaults off.");

/**
 * Per-category filter row driving the dedicated VLog filtering layer.
 *
 * Decouples VLog filtering from FLogCategoryBase verbosity so a category can be silenced for VLog recording / immediate rendering without affecting regular UE_LOG.
 * Holds independent enable bits and verbosity caps for recording and immediate rendering, plus per-output label suppression.
 * See FCategoryFilterPackedState for the bit layout, default value, and typed accessors.
 *
 * The packed state is std::atomic<uint32> so the message endpoint thread can mutate it concurrently with worker threads reading it on the VLog macro hot path.
 *
 * Pointer stability is part of the contract:
 * registry storage uses TChunkedArray so a pointer obtained from FCategoryFilterRegistry::ResolveOrRegisterFilter remains valid for the registry's lifetime (process lifetime).
 */
struct FCategoryFilter
{
	std::atomic<uint32> PackedState;

	FName CategoryName;

	FCategoryFilter()
		: PackedState(FCategoryFilterPackedState::DefaultWord)
	{
	}

	explicit FCategoryFilter(const FName InCategoryName, const uint32 InPackedState = FCategoryFilterPackedState::DefaultWord)
		: PackedState(InPackedState)
		, CategoryName(InCategoryName)
	{
	}

	/** Relaxed-load snapshot of PackedState in a typed view. */
	FCategoryFilterPackedState LoadState() const
	{
		return FCategoryFilterPackedState(PackedState.load(std::memory_order_relaxed));
	}
};

/**
 * Returns the FName key used to look up or register the filter row for a given log category.
 * Both the FLogCategoryBase and FName entry points resolve to the same registry row.
 */
UE_API FName ResolveCategoryName(const FLogCategoryBase& Category);

/**
 * Per-call set of gates produced by ShouldEmit and consumed by the *LogfImpl bodies.
 * Carries the four independent decisions the dedicated filter produces:
 *   - bRecord: should recording fire (build an FVisualLogEntry, dispatch to FVisualLogDevices)?
 *   - bRender: should immediate rendering fire (dispatch to IVisualLoggerImmediateRenderSink instances)?
 *   - bRecordLabel: should the recorded entry carry the formatted label string?
 *   - bRenderLabel: should the rendered shape carry the formatted label string?
 *
 * Passing one struct instead of four bool parameters keeps *LogfImpl signatures readable, makes the "either output fires" check an explicit ShouldEmit() call,
 * and lets us add more outputs later (e.g. trace) without churn.
 */
struct FEmitFlags
{
	bool bRecord = false;
	bool bRender = false;
	bool bRecordLabel = false;
	bool bRenderLabel = false;

	bool ShouldEmit() const
	{
		return bRecord || bRender;
	}
};

/**
 * Decodes the four flags from a filter PackedState and a verbosity.
 * Returns true if either recording or rendering is enabled.
 *
 * bApplyRecordingVerbosityCap / bApplyRenderingVerbosityCap mirror FVisualLogger::bUseVerbosityFilterWhenRecording / bUseVerbosityFilterWhenRendering:
 * when false, the corresponding per-category verbosity cap is bypassed (every verbosity passes the V<=Max test) so the gate reduces to bShouldRecord/bShouldRender.
 * This preserves the legacy "record everything" semantic when the user hasn't opted into per-category verbosity filtering.
 */
FORCEINLINE bool ShouldEmit(const FCategoryFilter& Filter, const ELogVerbosity::Type Verbosity, FEmitFlags& OutFlags, const bool bApplyRecordingVerbosityCap = true, const bool bApplyRenderingVerbosityCap = true)
{
	const FCategoryFilterPackedState State = Filter.LoadState();
	const uint32 VerbosityValue = static_cast<uint32>(Verbosity & ELogVerbosity::VerbosityMask);

	// When the corresponding global toggle is off, force the cap to All so every verbosity passes the V<=Max test.
	const uint32 RecordingMaxVerbosity = bApplyRecordingVerbosityCap
		? static_cast<uint32>(State.GetRecordingMaxVerbosity())
		: static_cast<uint32>(ELogVerbosity::All);

	const uint32 RenderingMaxVerbosity = bApplyRenderingVerbosityCap
		? static_cast<uint32>(State.GetRenderingMaxVerbosity())
		: static_cast<uint32>(ELogVerbosity::All);

	OutFlags.bRecord = State.ShouldRecord() && VerbosityValue <= RecordingMaxVerbosity;
	OutFlags.bRender = State.ShouldRender() && VerbosityValue <= RenderingMaxVerbosity;
	OutFlags.bRecordLabel = OutFlags.bRecord && State.ShouldRecordLabel();
	OutFlags.bRenderLabel = OutFlags.bRender && State.ShouldRenderLabel();

	return OutFlags.ShouldEmit();
}

/**
 * Process-global registry of per-category filter rows.
 *
 * Storage uses TChunkedArray for pointer stability across appends, and a TMap<FName, int32> for first-touch lookup.
 * Mutations take an exclusive FTransactionallySafeRWLock;
 * reads (after first touch) go through the cached pointer returned by ResolveOrRegisterFilter
 * and only re-read the std::atomic PackedState on the filter row, never the registry containers.
 */
class FCategoryFilterRegistry
{
public:
	UE_API static FCategoryFilterRegistry& Get();

	/**
	 * Look up the filter row for a category, registering one on first touch.
	 *
	 * On first touch, SeedVerbosity is written to BOTH the recording and rendering verbosity caps.
	 * The FLogCategoryBase overload below passes Category.GetVerbosity() so newly-registered categories
	 * inherit whatever runtime verbosity the user has tuned via "Log <Cat> <Verb>" or PostInitProperties,
	 * matching the legacy bUseVerbosityFilterWhenRecording=true per-category semantics.
	 * The FName overload defaults to ELogVerbosity::All since no LogCategory state is available.
	 *
	 * Subsequent calls are no-ops on SeedVerbosity (PackedState stays at whatever the user / message bus set).
	 *
	 * @return a pointer that remains valid for the registry's lifetime.
	 */
	UE_API const FCategoryFilter* ResolveOrRegisterFilter(FName CategoryName, ELogVerbosity::Type SeedVerbosity = ELogVerbosity::All);

	/** Convenience overload that seeds the new entry's verbosity caps from the LogCategory's runtime verbosity. */
	const FCategoryFilter* ResolveOrRegisterFilter(const FLogCategoryBase& Category)
	{
		return ResolveOrRegisterFilter(ResolveCategoryName(Category), GetLogCategoryVerbosity(Category));
	}

	//~ Begin: AutoRTFM open-code-only API.
	//~ The methods below acquire FTransactionallySafeRWLock in non-trivial paths and mutate registry state that the AutoRTFM runtime cannot roll back.
	//~ AUTORTFM_DISABLE is applied per-declaration because AUTORTFM_DISABLE_BEGIN expands to a clang pragma that cannot appear inside a class body.
	//~ ResolveOrRegisterFilter is deliberately NOT annotated - the macro hot path reaches it from closed code via a UE_AUTORTFM_OPEN escape in FVisualLogger::ResolveAndCheckFilter, which is the supported entry.

	/**
	 * Apply per-bit changes to a single category.
	 * Bits in FieldMask select which fields of NewPackedState are authoritative; other bits are preserved.
	 * The category is registered with defaults if not present.
	 * @return the previous PackedState value.
	 */
	AUTORTFM_DISABLE UE_API uint32 ApplyPerCategory(FName CategoryName, uint32 NewPackedState, uint16 FieldMask);

	/**
	 * Apply per-bit changes to every registered category.
	 *
	 * Holds the read lock for the full iteration, so this call sees a consistent snapshot of the registry contents at entry.
	 * Any concurrent ResolveOrRegisterFilter first-touch arriving during the iteration blocks on the write lock and completes AFTER this call returns;
	 * the late-arriving entry boots with FCategoryFilterPackedState::DefaultWord (bShouldRecord + bRecordLabel on, bShouldRender + bRenderLabel off) rather than the values applied here.
	 * This ordering is deterministic, not a race - the late entry is simply "fresh registration baseline" as designed.
	 */
	AUTORTFM_DISABLE UE_API void ApplyToAllCategories(uint32 NewPackedState, uint16 FieldMask);

	/**
	 * Reset every category to default. Same iteration-snapshot semantics as ApplyToAllCategories.
	 */
	AUTORTFM_DISABLE UE_API void ResetAllToDefault();

	/**
	 * Snapshot every category's name + PackedState.
	 * Used by the message bus to reply to a registry-snapshot query from a remote tool.
	 * The snapshot is taken under the read lock; PackedState values reflect the state at the time of the read but may change immediately afterward.
	 */
	AUTORTFM_DISABLE UE_API void Snapshot(TArray<TPair<FName, uint32>>& OutSnapshot) const;

	/**
	 * Read the PackedState of a single category.
	 * @return false (and leaves OutPackedState untouched) if the category has not yet been registered.
	 */
	AUTORTFM_DISABLE UE_API bool ReadPackedState(FName CategoryName, uint32& OutPackedState) const;

	/**
	 * Number of registered categories. Used for diagnostics / dump commands.
	 */
	AUTORTFM_DISABLE UE_API int32 Num() const;
	//~ End: AutoRTFM open-code-only API.

private:
	FCategoryFilterRegistry() = default;
	FCategoryFilterRegistry(const FCategoryFilterRegistry&) = delete;
	FCategoryFilterRegistry& operator=(const FCategoryFilterRegistry&) = delete;

	/**
	 * Apply NewPackedState under FieldMask to the existing PackedState, atomically (Compare-And-Swap loop).
	 * @return the value that was actually displaced by the successful exchange (or the current value if no field bits would change).
	 * @note the returned value is contention-safe: it reflects the state the successful CAS saw, not a stale pre-loop snapshot.
	 */
	uint32 ApplyPackedState(FCategoryFilter& Filter, uint32 NewPackedState, uint16 FieldMask);

	/** Build the bit mask in PackedState layout that corresponds to a given EFilterField mask. */
	static uint32 ExpandFieldMaskToPackedStateMask(uint16 FieldMask);

	/** Free function defined out-of-line so the header does not pull LogCategory.h. */
	UE_API static ELogVerbosity::Type GetLogCategoryVerbosity(const FLogCategoryBase& Category);

	mutable FTransactionallySafeRWLock Lock;
	UE_MT_DECLARE_TS_RW_ACCESS_DETECTOR(AccessDetector);

	TChunkedArray<FCategoryFilter> Storage;
	TMap<FName, int32> NameToIndex;
};

} // namespace UE::VisualLogger

#undef UE_API

#endif // UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
