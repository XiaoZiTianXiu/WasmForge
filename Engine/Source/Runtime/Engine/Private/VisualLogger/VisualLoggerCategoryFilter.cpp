// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "VisualLogger/VisualLoggerCategoryFilter.h"

#if UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED

#include "AutoRTFM.h"
#include "Logging/LogCategory.h"
#include "Misc/ScopeRWLock.h"
#include "VisualLogger/VisualLogger.h"

namespace UE::VisualLogger
{

FName ResolveCategoryName(const FLogCategoryBase& Category)
{
	return Category.GetCategoryName();
}

ELogVerbosity::Type FCategoryFilterRegistry::GetLogCategoryVerbosity(const FLogCategoryBase& Category)
{
	return Category.GetVerbosity();
}

FCategoryFilterRegistry& FCategoryFilterRegistry::Get()
{
	static FCategoryFilterRegistry Instance;
	return Instance;
}

uint32 FCategoryFilterRegistry::ExpandFieldMaskToPackedStateMask(const uint16 FieldMask)
{
	uint32 PackedStateMask = 0;
	if (FieldMask & static_cast<uint16>(EFilterField::RecordingMaxVerbosity))
	{
		PackedStateMask |= FCategoryFilterPackedState::RecordingMaxVerbosityMask;
	}
	if (FieldMask & static_cast<uint16>(EFilterField::RenderingMaxVerbosity))
	{
		PackedStateMask |= FCategoryFilterPackedState::RenderingMaxVerbosityMask;
	}
	if (FieldMask & static_cast<uint16>(EFilterField::ShouldRecord))
	{
		PackedStateMask |= FCategoryFilterPackedState::ShouldRecordBit;
	}
	if (FieldMask & static_cast<uint16>(EFilterField::ShouldRender))
	{
		PackedStateMask |= FCategoryFilterPackedState::ShouldRenderBit;
	}
	if (FieldMask & static_cast<uint16>(EFilterField::RecordLabel))
	{
		PackedStateMask |= FCategoryFilterPackedState::RecordLabelBit;
	}
	if (FieldMask & static_cast<uint16>(EFilterField::RenderLabel))
	{
		PackedStateMask |= FCategoryFilterPackedState::RenderLabelBit;
	}
	return PackedStateMask;
}

uint32 FCategoryFilterRegistry::ApplyPackedState(FCategoryFilter& Filter, const uint32 NewPackedState, const uint16 FieldMask)
{
	const uint32 PackedStateMask = ExpandFieldMaskToPackedStateMask(FieldMask);
	uint32 Expected = Filter.PackedState.load(std::memory_order_relaxed);
	while (true)
	{
		const uint32 Desired = (Expected & ~PackedStateMask) | (NewPackedState & PackedStateMask);
		if (Desired == Expected)
		{
			// No-op: the masked fields already match.
			// Return the snapshot the relaxed load observed - no CAS happened on this path,
			// so this is NOT the contention-safe "displaced value" the CAS branch below provides.
			// Callers that care about that distinction (e.g. detecting an interleaved concurrent write) must rely on the CAS branch's return value.
			return Expected;
		}
		if (Filter.PackedState.compare_exchange_weak(Expected, Desired, std::memory_order_relaxed))
		{
			// CAS succeeded. compare_exchange_weak left Expected at the value that was actually
			// stored before this thread's write - the true displaced value, accounting for any
			// concurrent writers that bumped the state between our initial load and the successful CAS.
			return Expected;
		}
		// compare_exchange_weak failed and updated Expected with the current state. Loop.
	}
}

const FCategoryFilter* FCategoryFilterRegistry::ResolveOrRegisterFilter(const FName CategoryName, const ELogVerbosity::Type SeedVerbosity)
{
	{
		TReadScopeLock ReadLock(Lock);
		UE_MT_SCOPED_READ_ACCESS(AccessDetector);
		if (const int32* ExistingIndex = NameToIndex.Find(CategoryName))
		{
			return &Storage[*ExistingIndex];
		}
	}

	TWriteScopeLock WriteLock(Lock);
	UE_MT_SCOPED_WRITE_ACCESS(AccessDetector);
	if (const int32* ExistingIndex = NameToIndex.Find(CategoryName))
	{
		return &Storage[*ExistingIndex];
	}

	// Seed the new entry's recording and rendering verbosity caps from SeedVerbosity
	// (typically the LogCategory's runtime verbosity when called from the FLogCategoryBase overload).
	// All other bits remain at their defaults.
	// This makes the new VLog filter inherit whatever the user has already tuned via "Log <Category> <Verbosity>".
	FCategoryFilterPackedState SeededState;
	SeededState.SetRecordingMaxVerbosity(SeedVerbosity);
	SeededState.SetRenderingMaxVerbosity(SeedVerbosity);

	const int32 NewIndex = Storage.Emplace(CategoryName, SeededState.Word);
	NameToIndex.Add(CategoryName, NewIndex);
	return &Storage[NewIndex];
}

uint32 FCategoryFilterRegistry::ApplyPerCategory(const FName CategoryName, const uint32 NewPackedState, const uint16 FieldMask)
{
	const FCategoryFilter* Filter = ResolveOrRegisterFilter(CategoryName);
	check(Filter != nullptr);

	// const_cast is safe: ResolveOrRegisterFilter returns 'const' only to signal "don't mutate the registry structure" (Storage layout, NameToIndex), not to mark the slot as logically const.
	// The underlying object lives in a non-const TChunkedArray, and PackedState is std::atomic, so the CAS below performs a lock-free per-field mutation without touching the registry structure.
	FCategoryFilter& MutableFilter = const_cast<FCategoryFilter&>(*Filter);

	// Return the value displaced by the CAS, not a pre-CAS snapshot.
	// A pre-CAS load can be stale if a concurrent writer mutated the state between the load and the successful exchange;
	// the CAS itself reports the true previous value via its Expected out-parameter on success.
	return ApplyPackedState(MutableFilter, NewPackedState, FieldMask);
}

void FCategoryFilterRegistry::ApplyToAllCategories(const uint32 NewPackedState, const uint16 FieldMask)
{
	TReadScopeLock ReadLock(Lock);
	UE_MT_SCOPED_READ_ACCESS(AccessDetector);
	const int32 Count = Storage.Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		ApplyPackedState(Storage[Index], NewPackedState, FieldMask);
	}
}

void FCategoryFilterRegistry::ResetAllToDefault()
{
	TReadScopeLock ReadLock(Lock);
	UE_MT_SCOPED_READ_ACCESS(AccessDetector);
	const int32 Count = Storage.Num();
	for (int32 Index = 0; Index < Count; ++Index)
	{
		Storage[Index].PackedState.store(FCategoryFilterPackedState::DefaultWord, std::memory_order_relaxed);
	}
}

void FCategoryFilterRegistry::Snapshot(TArray<TPair<FName, uint32>>& OutSnapshot) const
{
	TReadScopeLock ReadLock(Lock);
	UE_MT_SCOPED_READ_ACCESS(AccessDetector);
	const int32 Count = Storage.Num();
	OutSnapshot.Reset(Count);
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const FCategoryFilter& Filter = Storage[Index];
		OutSnapshot.Emplace(Filter.CategoryName, Filter.PackedState.load(std::memory_order_relaxed));
	}
}

int32 FCategoryFilterRegistry::Num() const
{
	TReadScopeLock ReadLock(Lock);
	UE_MT_SCOPED_READ_ACCESS(AccessDetector);
	return Storage.Num();
}

bool FCategoryFilterRegistry::ReadPackedState(FName CategoryName, uint32& OutPackedState) const
{
	TReadScopeLock ReadLock(Lock);
	UE_MT_SCOPED_READ_ACCESS(AccessDetector);
	if (const int32* Index = NameToIndex.Find(CategoryName))
	{
		OutPackedState = Storage[*Index].PackedState.load(std::memory_order_relaxed);
		return true;
	}
	return false;
}

} // namespace UE::VisualLogger

// FVisualLogger filter API: per-call resolve + per-category and bulk setters that bridge to the registry.
//
// Open-code contract: every function below except ResolveAndCheckFilter must be called from open (non-transactional) code.
// Concrete callers today are the vislog.filter.* console commands and the FRewindDebuggerVLogRuntime message-bus handlers
// (whose bodies run inside UE_AUTORTFM_ONCOMMIT and so execute uninstrumented at commit / immediately when invoked from open).
// The registry's FTransactionallySafeRWLock is acquired without an open escape on those paths because no transaction is in flight when the lock is taken.
//
// ResolveAndCheckFilter is the only entry reachable from closed code (UE_VLOG_* macros via Verse / VerseVM into UObjects),
// and it keeps an explicit UE_AUTORTFM_OPEN around the registry lookup + atomic load to escape transactional context for the duration of those hazardous reads.
bool FVisualLogger::ResolveAndCheckFilter(const FName& CategoryName, const ELogVerbosity::Type Verbosity, UE::VisualLogger::FEmitFlags& OutFlags, const ELogVerbosity::Type SeedVerbosity)
{
	using namespace UE::VisualLogger;

	OutFlags = FEmitFlags{};
	bool bShouldEmit = false;
	// OutFlags and bShouldEmit are written from inside UE_AUTORTFM_OPEN so the relaxed atomic loads and the registry read lock execute uninstrumented (transactionally invisible).
	// Side effect: writes from open code survive a closed-code transaction abort. That is intentionally fine here because the gate is read-only with respect to transactional data
	// (it only reflects filter state observed at the moment of the gate check), and the macro hot path discards the result if it ultimately decides not to emit.
	// Callers MUST NOT cache OutFlags into transactional state and rely on rollback to undo it
	// - a rolled-back outer transaction will leave the stale gate decision in memory the AutoRTFM runtime cannot revert.
	UE_AUTORTFM_OPEN
	{
		const FCategoryFilter* Filter = FCategoryFilterRegistry::Get().ResolveOrRegisterFilter(CategoryName, SeedVerbosity);

		// Primary verbosity-filter toggles: when off, each output bypasses its per-category MaxVerbosity cap.
		// Defaults are false (legacy "record everything" semantics); turning them on activates the seeded per-category caps.
#if UE_DEBUG_RECORDING_ENABLED
		const bool bApplyRecordingVerbosity = FVisualLogger::IsUsingVerbosityFilterWhenRecording();
#else
		constexpr bool bApplyRecordingVerbosity = false;
#endif
#if UE_DEBUG_RENDERING_ENABLED
		const bool bApplyRenderingVerbosity = FVisualLogger::IsUsingVerbosityFilterWhenRendering();
#else
		constexpr bool bApplyRenderingVerbosity = false;
#endif
		ShouldEmit(*Filter, Verbosity, OutFlags, bApplyRecordingVerbosity, bApplyRenderingVerbosity);

		// AND with global state.
		// Per-category filter says "this category allows the output"; global state says "the output is currently active". Both must hold.
		OutFlags.bRecord = OutFlags.bRecord && IsRecording();
		OutFlags.bRender = OutFlags.bRender && IsImmediateRenderEnabled();

		// AND with the legacy block-all + allow-list (BlockAllCategories / AddCategoryToAllowList).
		// PassesCategoryFilter returns false when the category is blocked AND not in the allow list.
		// Folding it here means the immediate-render dispatch honors the legacy state too.
		// Both BlockAllCategories and the allow-list edits are cold-path operations;
		// the read here is a single bool + array lookup and dwarfed by the registry hit on the same call.
		// PassesCategoryFilter is only available in the USING_VLOG=1 build (full pipeline); trace-only or render-only builds short-circuit to true.
#if UE_DEBUG_RECORDING_USING_VLOG
		const bool bPassesLegacyFilter = Get().PassesCategoryFilter(CategoryName);
		OutFlags.bRecord = OutFlags.bRecord && bPassesLegacyFilter;
		OutFlags.bRender = OutFlags.bRender && bPassesLegacyFilter;
#endif // UE_DEBUG_RECORDING_USING_VLOG

		OutFlags.bRecordLabel = OutFlags.bRecordLabel && OutFlags.bRecord;
		OutFlags.bRenderLabel = OutFlags.bRenderLabel && OutFlags.bRender;
		bShouldEmit = OutFlags.ShouldEmit();
	};
	return bShouldEmit;
}

void FVisualLogger::SetCategoryShouldRecord(const FName CategoryName, const bool bShouldRecord)
{
	using namespace UE::VisualLogger;

	FCategoryFilterPackedState NewState(0);
	NewState.SetShouldRecord(bShouldRecord);
	FCategoryFilterRegistry::Get().ApplyPerCategory(CategoryName, NewState.Word, static_cast<uint16>(EFilterField::ShouldRecord));
}

void FVisualLogger::SetCategoryShouldRender(const FName CategoryName, const bool bShouldRender)
{
	using namespace UE::VisualLogger;

	FCategoryFilterPackedState NewState(0);
	NewState.SetShouldRender(bShouldRender);
	FCategoryFilterRegistry::Get().ApplyPerCategory(CategoryName, NewState.Word, static_cast<uint16>(EFilterField::ShouldRender));
}

void FVisualLogger::SetCategoryRecordingVerbosity(const FName CategoryName, const ELogVerbosity::Type MaxVerbosity)
{
	using namespace UE::VisualLogger;

	FCategoryFilterPackedState NewState(0);
	NewState.SetRecordingMaxVerbosity(MaxVerbosity);
	FCategoryFilterRegistry::Get().ApplyPerCategory(CategoryName, NewState.Word, static_cast<uint16>(EFilterField::RecordingMaxVerbosity));
}

void FVisualLogger::SetCategoryRenderingVerbosity(const FName CategoryName, const ELogVerbosity::Type MaxVerbosity)
{
	using namespace UE::VisualLogger;

	FCategoryFilterPackedState NewState(0);
	NewState.SetRenderingMaxVerbosity(MaxVerbosity);
	FCategoryFilterRegistry::Get().ApplyPerCategory(CategoryName, NewState.Word, static_cast<uint16>(EFilterField::RenderingMaxVerbosity));
}

void FVisualLogger::SetCategoryRecordLabel(const FName CategoryName, const bool bRecordLabel)
{
	using namespace UE::VisualLogger;

	FCategoryFilterPackedState NewState(0);
	NewState.SetShouldRecordLabel(bRecordLabel);
	FCategoryFilterRegistry::Get().ApplyPerCategory(CategoryName, NewState.Word, static_cast<uint16>(EFilterField::RecordLabel));
}

void FVisualLogger::SetCategoryRenderLabel(const FName CategoryName, const bool bRenderLabel)
{
	using namespace UE::VisualLogger;

	FCategoryFilterPackedState NewState(0);
	NewState.SetShouldRenderLabel(bRenderLabel);
	FCategoryFilterRegistry::Get().ApplyPerCategory(CategoryName, NewState.Word, static_cast<uint16>(EFilterField::RenderLabel));
}

void FVisualLogger::SetAllCategoriesRecordingVerbosity(const ELogVerbosity::Type MaxVerbosity)
{
	using namespace UE::VisualLogger;

	FCategoryFilterPackedState NewState(0);
	NewState.SetRecordingMaxVerbosity(MaxVerbosity);
	FCategoryFilterRegistry::Get().ApplyToAllCategories(NewState.Word, static_cast<uint16>(EFilterField::RecordingMaxVerbosity));
}

void FVisualLogger::SetAllCategoriesRenderingVerbosity(const ELogVerbosity::Type MaxVerbosity)
{
	using namespace UE::VisualLogger;

	FCategoryFilterPackedState NewState(0);
	NewState.SetRenderingMaxVerbosity(MaxVerbosity);
	FCategoryFilterRegistry::Get().ApplyToAllCategories(NewState.Word, static_cast<uint16>(EFilterField::RenderingMaxVerbosity));
}

void FVisualLogger::ResetAllCategoryFiltersToDefault()
{
	UE::VisualLogger::FCategoryFilterRegistry::Get().ResetAllToDefault();
}

void FVisualLogger::ApplyFilterToCategory(const FName CategoryName, const uint32 NewPackedState, const uint16 FieldMask)
{
	UE::VisualLogger::FCategoryFilterRegistry::Get().ApplyPerCategory(CategoryName, NewPackedState, FieldMask);
}

void FVisualLogger::ApplyFilterToAllCategories(const uint32 NewPackedState, const uint16 FieldMask)
{
	UE::VisualLogger::FCategoryFilterRegistry::Get().ApplyToAllCategories(NewPackedState, FieldMask);
}

void FVisualLogger::SnapshotCategoryFilters(TArray<TPair<FName, uint32>>& OutSnapshot)
{
	UE::VisualLogger::FCategoryFilterRegistry::Get().Snapshot(OutSnapshot);
}

bool FVisualLogger::ReadCategoryFilterPackedState(const FName CategoryName, uint32& OutPackedState)
{
	return UE::VisualLogger::FCategoryFilterRegistry::Get().ReadPackedState(CategoryName, OutPackedState);
}

#endif // UE_DEBUG_RECORDING_ENABLED || UE_DEBUG_RENDERING_ENABLED
