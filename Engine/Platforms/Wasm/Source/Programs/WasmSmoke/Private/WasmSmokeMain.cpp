// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// UE's Core on WebAssembly. One line per check, then WEBSMOKE PASS or
// WEBSMOKE FAIL <name> (harness markers). Runs in Node (OPFS and fetch checks skipped) and in headless Chrome.

#include "CoreMinimal.h"
#include "RequiredProgramMainCPPInclude.h"
#include "Async/ParallelFor.h"
#include "Async/TaskGraphInterfaces.h"
#include "Tasks/Task.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Crc.h"
#include "HAL/RunnableThread.h"
#include "HAL/Runnable.h"
#include "HAL/Event.h"
#include "Misc/ScopeRWLock.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Math/Matrix.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/GarbageCollection.h"
#include "UObject/GCObject.h"
#include <atomic>

#if PLATFORM_WASM
#include "WasmStartup.h"
#endif

// WasmSmokeHighHeap.Target.cs: every address above 2 GB, and the checks of CheckHighHeap
#ifndef WASMSMOKE_HIGH_HEAP
#define WASMSMOKE_HIGH_HEAP 0
#endif

#if PLATFORM_WASM && WASMSMOKE_HIGH_HEAP
#include <emscripten.h>
#include <pthread.h>
#include <time.h>

// JS that reaches the heap the way a library or EM_JS writes it: with 2 GB heap addressing on, emscripten unsigns the index of a
// heap view access; an Atomics index is written unsigned by hand
EM_JS(int, WasmSmoke_ReadInt32, (double Address), { return HEAP32[Address >> 2]; });
EM_JS(int, WasmSmoke_AtomicIncrement, (double Address), { Atomics.add(HEAP32, Address >>> 2, 1); return Atomics.load(HEAP32, Address >>> 2); });
EM_JS(int, WasmSmoke_Utf8RoundTrip, (double Source, double Dest, int DestBytes), { return stringToUTF8(UTF8ToString(Source) + "!", Dest, DestBytes); });

// The program's own glue, read back from its script file (the test runs in Node only): every shift by 1, 2 or 3 in a heap view
// index, in an index argument of a heap view's set, subarray, copyWithin, fill or slice, or in an Atomics index argument must be
// unsigned, and the glue must carry emscripten's 2 GB heap addressing (its string readers' "idx >>>= 0", "idx>>>=0" in a
// whitespace-minified glue). Returns 0 when it does; otherwise the number of signed or unparsed sites, -1 when the glue cannot
// be read (not Node), -2 when it finds fewer than 50 heap index sites (the check would then no longer recognize how the glue
// reaches the heap, and would pass with nothing checked), or -3 when the glue has no 2 GB heap addressing.
// The body has no backslash: emscripten reads each \\ of an EM_JS string back as \ (extract_metadata.py, data_to_string), so the
// quote characters come from String.fromCharCode and the patterns use character classes instead of escapes.
EM_JS(int, WasmSmoke_SignedHeapIndexSites, (), {
	var Text = null;
	try {
		if (typeof require === "function" && typeof __filename === "string") {
			Text = require("fs").readFileSync(__filename, "utf8");
		}
	} catch (Failure) {
		Text = null;
	}
	if (!Text) {
		return -1;
	}
	var DoubleQuote = String.fromCharCode(34);
	var Quote = String.fromCharCode(39);
	var Backslash = String.fromCharCode(92);
	var Backtick = String.fromCharCode(96);
	var Closers = { "(": ")", "[": "]", "{": "}" };
	var findClose = function (Open) {
		var Expected = [];
		for (var Index = Open; Index < Text.length; ++Index) {
			var Char = Text[Index];
			if (Char === DoubleQuote || Char === Backtick || Char === Quote) {
				for (++Index; Index < Text.length && Text[Index] !== Char; ++Index) {
					if (Text[Index] === Backslash) {
						++Index;
					}
				}
			} else if (Closers[Char]) {
				Expected.push(Closers[Char]);
			} else if (Char === ")" || Char === "]" || Char === "}") {
				if (Expected.pop() !== Char) {
					return -1;
				}
				if (!Expected.length) {
					return Index;
				}
			}
		}
		return -1;
	};
	var splitArguments = function (Inner) {
		var Parts = [];
		var Depth = 0;
		var Start = 0;
		for (var Index = 0; Index < Inner.length; ++Index) {
			var Char = Inner[Index];
			if (Char === "(" || Char === "[" || Char === "{") {
				++Depth;
			} else if (Char === ")" || Char === "]" || Char === "}") {
				--Depth;
			} else if (Char === "," && !Depth) {
				Parts.push(Inner.slice(Start, Index));
				Start = Index + 1;
			}
		}
		Parts.push(Inner.slice(Start));
		return Parts;
	};
	var View = "HE" + "AP";
	var NotAfterName = "(?<![A-Za-z0-9_$])";
	var Space = "[" + String.fromCharCode(32, 9, 10, 13) + "]*";
	var Sites = new RegExp(NotAfterName + View + "(?:8|16|32|64|U8|U16|U32|U64|F32|F64)[)]?([[]|[.](set|subarray|copyWithin|fill|slice)[(])|" + NotAfterName + "Atomics[.][A-Za-z]+[(]", "g");
	var SignedShift = new RegExp("(^|[^>])>>" + Space + "[123](?![0-9])");
	var MethodIndexArguments = { set: [1], subarray: [0, 1], copyWithin: [0, 1, 2], fill: [1, 2], slice: [0, 1] };
	var MinimumSites = 50;
	var Checked = 0;
	var Signed = 0;
	var Unparsed = 0;
	for (var Match = Sites.exec(Text); Match; Match = Sites.exec(Text)) {
		var Open = Match.index + Match[0].length - 1;
		var Close = findClose(Open);
		if (Close < 0) {
			if (Unparsed++ < 3) {
				out("WEBSMOKE high-heap unparsed site: " + Text.slice(Match.index, Match.index + 160));
			}
			continue;
		}
		var Inner = Text.slice(Open + 1, Close);
		var Indices = [];
		if (Match[1] === "[") {
			Indices = [Inner];
		} else if (Match[2]) {
			var Arguments = splitArguments(Inner);
			Indices = MethodIndexArguments[Match[2]].map(function (Position) { return Arguments[Position] || ""; });
		} else {
			var AtomicsArguments = splitArguments(Inner);
			Indices = AtomicsArguments.length > 1 && AtomicsArguments[0].indexOf(View) >= 0 ? [AtomicsArguments[1]] : [];
		}
		for (var Position = 0; Position < Indices.length; ++Position) {
			++Checked;
			if (SignedShift.test(Indices[Position])) {
				if (Signed++ < 3) {
					out("WEBSMOKE high-heap signed site: " + Text.slice(Match.index, Close + 1).slice(0, 160));
				}
			}
		}
	}
	var Markers = (Text.match(new RegExp(NotAfterName + "(idx|ptr|outIdx|outPtr)" + Space + ">>>=" + Space + "0", "g")) || []).length;
	out("WEBSMOKE high-heap glue: " + Checked + " heap index sites, " + Signed + " signed, " + Unparsed + " unparsed, " + Markers + " string-reader >>>= 0 lines");
	var Failed = Signed + Unparsed;
	if (Failed) {
		return Failed;
	}
	if (Checked < MinimumSites) {
		out("WEBSMOKE high-heap glue: fewer than " + MinimumSites + " heap index sites, so the check no longer recognizes how this glue reaches the heap");
		return -2;
	}
	return Markers ? 0 : -3;
});
#endif

DEFINE_LOG_CATEGORY_STATIC(LogWasmSmoke, Log, All);

IMPLEMENT_APPLICATION(WasmSmoke, "WasmSmoke");

namespace
{
	int32 GFailures = 0;
	FString GFirstFailure;

	void Report(const TCHAR* Name, bool bPassed, const FString& Detail)
	{
		const FString Line = FString::Printf(TEXT("WEBSMOKE %s %s %s"), bPassed ? TEXT("check-pass") : TEXT("check-fail"), Name, *Detail);
		UE_LOGF(LogWasmSmoke, Display, "%ls", *Line);
		FPlatformMisc::LocalPrint(*Line);
		if (!bPassed && GFailures++ == 0)
		{
			GFirstFailure = Name;
		}
	}

	bool IsNode()
	{
#if PLATFORM_WASM
		return FWasmStartup::IsNode();
#else
		return true;
#endif
	}

	// 1. logging and time
	void CheckTime()
	{
		const double Start = FPlatformTime::Seconds();
		double Smallest = 1.0;
		double Previous = Start;
		bool bMonotonic = true;
		for (int32 Index = 0; Index < 200000; ++Index)
		{
			const double Now = FPlatformTime::Seconds();
			if (Now < Previous)
			{
				bMonotonic = false;
			}
			if (Now > Previous)
			{
				Smallest = FMath::Min(Smallest, Now - Previous);
			}
			Previous = Now;
		}
		Report(TEXT("time"), bMonotonic && Smallest <= 20e-6, FString::Printf(TEXT("monotonic=%d resolution=%.1fus"), bMonotonic, Smallest * 1e6));
	}

	// 2. threads, events, locks, 64-bit atomics
	class FCounterRunnable : public FRunnable
	{
	public:
		FCounterRunnable(std::atomic<uint64>& InCounter, FEvent* InGo, FCriticalSection& InSection, FRWLock& InLock, uint64& InShared, uint64& InSharedRW)
			: Counter(InCounter), Go(InGo), Section(InSection), Lock(InLock), Shared(InShared), SharedRW(InSharedRW) {}

		virtual uint32 Run() override
		{
			Go->Wait();
			for (uint64 Index = 1; Index <= 100000; ++Index)
			{
				Counter.fetch_add(Index, std::memory_order_relaxed);
				if ((Index & 1023) == 0)
				{
					FScopeLock ScopeLock(&Section);
					++Shared;
				}
				if ((Index & 4095) == 0)
				{
					FWriteScopeLock WriteLock(Lock);
					++SharedRW;
				}
			}
			return 0;
		}

	private:
		std::atomic<uint64>& Counter;
		FEvent* Go;
		FCriticalSection& Section;
		FRWLock& Lock;
		uint64& Shared;
		uint64& SharedRW;
	};

	void CheckThreads()
	{
		constexpr int32 NumThreads = 16;
		std::atomic<uint64> Counter{0};
		FCriticalSection Section;
		FRWLock Lock;
		uint64 Shared = 0;
		uint64 SharedRW = 0;
		FEvent* Go = FPlatformProcess::GetSynchEventFromPool(true);
		TArray<TUniquePtr<FCounterRunnable>> Runnables;
		TArray<FRunnableThread*> Threads;
		for (int32 Index = 0; Index < NumThreads; ++Index)
		{
			Runnables.Add(MakeUnique<FCounterRunnable>(Counter, Go, Section, Lock, Shared, SharedRW));
			Threads.Add(FRunnableThread::Create(Runnables.Last().Get(), *FString::Printf(TEXT("SmokeThread%d"), Index)));
		}
		Go->Trigger();
		int32 Created = 0;
		for (FRunnableThread* Thread : Threads)
		{
			if (Thread)
			{
				++Created;
				Thread->WaitForCompletion();
				delete Thread;
			}
		}
		FPlatformProcess::ReturnSynchEventToPool(Go);
		const uint64 Expected = uint64(NumThreads) * (100000ull * 100001ull / 2);
		const uint64 ExpectedShared = uint64(NumThreads) * (100000 / 1024);
		const uint64 ExpectedRW = uint64(NumThreads) * (100000 / 4096);
		Report(TEXT("threads"), Created == NumThreads && Counter.load() == Expected && Shared == ExpectedShared && SharedRW == ExpectedRW,
			FString::Printf(TEXT("threads=%d sum=%llu/%llu mutex=%llu/%llu rwlock=%llu/%llu"), Created, Counter.load(), Expected, Shared, ExpectedShared, SharedRW, ExpectedRW));
	}

	// 3. task graph, UE::Tasks, ParallelFor
	void CheckTasks()
	{
		constexpr int32 Count = 1000000;
		std::atomic<uint64> Sum{0};
		ParallelFor(Count, [&Sum](int32 Index) { Sum.fetch_add(uint64(Index), std::memory_order_relaxed); });
		const uint64 Expected = uint64(Count - 1) * uint64(Count) / 2;

		std::atomic<int32> TaskSum{0};
		TArray<UE::Tasks::FTask> Tasks;
		for (int32 Index = 0; Index < 256; ++Index)
		{
			Tasks.Add(UE::Tasks::Launch(UE_SOURCE_LOCATION, [&TaskSum, Index] { TaskSum.fetch_add(Index); }));
		}
		UE::Tasks::Wait(Tasks);

		std::atomic<int32> GraphRan{0};
		FGraphEventRef Event = FFunctionGraphTask::CreateAndDispatchWhenReady([&GraphRan] { GraphRan.fetch_add(1); }, TStatId(), nullptr, ENamedThreads::AnyThread);
		FTaskGraphInterface::Get().WaitUntilTaskCompletes(Event);

		Report(TEXT("tasks"), Sum.load() == Expected && TaskSum.load() == 255 * 256 / 2 && GraphRan.load() == 1,
			FString::Printf(TEXT("parallelfor=%llu/%llu tasks=%d graph=%d workers=%d"), Sum.load(), Expected, TaskSum.load(), GraphRan.load(), FTaskGraphInterface::Get().GetNumWorkerThreads()));
	}

	// 4. memory: heap growth and many small allocations from 8 threads
	void CheckMemory()
	{
		const SIZE_T BlockSize = SIZE_T(64) << 20;
		TArray<uint8*> Blocks;
		bool bTouched = true;
		// 1.5 GB; 768 MB when the first 2 GB hold no heap (WASMSMOKE_HIGH_HEAP)
		const int32 BlockCount = WASMSMOKE_HIGH_HEAP ? 12 : 24;
		for (int32 Index = 0; Index < BlockCount; ++Index)
		{
			uint8* Block = static_cast<uint8*>(FMemory::Malloc(BlockSize));
			if (!Block)
			{
				bTouched = false;
				break;
			}
			for (SIZE_T Offset = 0; Offset < BlockSize; Offset += 65536)
			{
				Block[Offset] = uint8(Index);
			}
			Blocks.Add(Block);
		}
		const int32 BigBlocks = Blocks.Num();
		for (int32 Index = 0; Index < Blocks.Num(); ++Index)
		{
			bTouched &= Blocks[Index][BlockSize - 65536] == uint8(Index);
			FMemory::Free(Blocks[Index]);
		}

		std::atomic<int32> SmallOk{0};
		ParallelFor(8, [&SmallOk](int32 Thread)
		{
			TArray<void*> Pointers;
			Pointers.Reserve(125000);
			for (int32 Index = 0; Index < 125000; ++Index)
			{
				Pointers.Add(FMemory::Malloc(16 + (Index % 200)));
			}
			bool bAll = true;
			for (void* Pointer : Pointers)
			{
				bAll &= Pointer != nullptr;
				FMemory::Free(Pointer);
			}
			if (bAll)
			{
				SmallOk.fetch_add(1);
			}
		}, EParallelForFlags::Unbalanced);
		const FPlatformMemoryStats Stats = FPlatformMemory::GetStats();
		Report(TEXT("memory"), BigBlocks == BlockCount && bTouched && SmallOk.load() == 8,
			FString::Printf(TEXT("big=%d/%d touched=%d small=%d/8 heap=%.0fMB"), BigBlocks, BlockCount, bTouched, SmallOk.load(), double(Stats.UsedVirtual) / 1048576.0));
	}

	// 5. strings, names, containers, double math
	void CheckCoreTypes()
	{
		TMap<FName, FString> Map;
		for (int32 Index = 0; Index < 1000; ++Index)
		{
			Map.Add(FName(*FString::Printf(TEXT("Name_%d"), Index)), FString::Printf(TEXT("%d:%.3f"), Index, Index * 0.5));
		}
		const bool bMap = Map.Num() == 1000 && Map[FName(TEXT("Name_777"))] == TEXT("777:388.500");
		const FMatrix Rotation = FRotationMatrix(FRotator(10.0, 20.0, 30.0)) * FTranslationMatrix(FVector(1.0, 2.0, 3.0));
		const FMatrix Identity = Rotation * Rotation.Inverse();
		const bool bMatrix = Identity.Equals(FMatrix::Identity, 1e-9);
		const FVector Cross = FVector::CrossProduct(FVector(1, 0, 0), FVector(0, 1, 0));
		const VectorRegister4Double V = VectorLoad(&Cross.X);
		const bool bVector = Cross.Equals(FVector(0, 0, 1)) && VectorGetComponent(V, 2) == 1.0;
		Report(TEXT("coretypes"), bMap && bMatrix && bVector, FString::Printf(TEXT("map=%d matrix=%d vector=%d"), bMap, bMatrix, bVector));
	}

	// 6. files: memory directory, OPFS (/<project>/Saved), a fetch-backed file
	bool FileRoundTrip(const FString& Directory, FString& OutDetail)
	{
		IPlatformFile& File = FPlatformFileManager::Get().GetPlatformFile();
		const FString Path = Directory / TEXT("smoke/roundtrip.bin");
		TArray<uint8> Data;
		for (int32 Index = 0; Index < 300000; ++Index)
		{
			Data.Add(uint8(Index * 7));
		}
		File.CreateDirectoryTree(*(Directory / TEXT("smoke")));
		const bool bSaved = FFileHelper::SaveArrayToFile(Data, *Path);
		TArray<uint8> ReadBack;
		const bool bLoaded = FFileHelper::LoadFileToArray(ReadBack, *Path);
		const int64 Size = File.FileSize(*Path);
		const bool bDeleted = File.DeleteFile(*Path);
		const bool bGone = !File.FileExists(*Path);
		OutDetail = FString::Printf(TEXT("%s save=%d load=%d size=%lld equal=%d delete=%d"), *Directory, bSaved, bLoaded, Size, ReadBack == Data, bDeleted && bGone);
		return bSaved && bLoaded && Size == Data.Num() && ReadBack == Data && bDeleted && bGone;
	}

	void CheckFiles()
	{
		FString Detail;
		Report(TEXT("files-memory"), FileRoundTrip(TEXT("/tmp/websmoke"), Detail), Detail);

		if (IsNode())
		{
			Report(TEXT("files-opfs"), true, TEXT("skipped: node"));
			Report(TEXT("files-fetch"), true, TEXT("skipped: node"));
			return;
		}
		Report(TEXT("files-opfs"), FileRoundTrip(TEXT("/WasmSmoke/Saved"), Detail), Detail);

		// test.bin: 8 MiB, byte i = (i * 31 + 7) mod 251, served with the stage
		IPlatformFile& File = FPlatformFileManager::Get().GetPlatformFile();
		const TCHAR* FetchPath = TEXT("/WasmSmoke/Content/Paks/test.bin");
		TUniquePtr<IFileHandle> Handle(File.OpenRead(FetchPath));
		bool bFetch = Handle.IsValid();
		FString FetchDetail = FString::Printf(TEXT("open=%d"), bFetch);
		const int64 Offsets[] = { 0, 3 * 1048576 + 12345, 8 * 1048576 - 4096 };
		for (int64 Offset : Offsets)
		{
			if (!bFetch)
			{
				break;
			}
			uint8 Buffer[4096];
			bFetch &= Handle->Seek(Offset) && Handle->Read(Buffer, sizeof(Buffer));
			for (int32 Index = 0; bFetch && Index < 4096; ++Index)
			{
				bFetch &= Buffer[Index] == uint8(((Offset + Index) * 31 + 7) % 251);
			}
			FetchDetail += FString::Printf(TEXT(" @%lld=%d"), Offset, bFetch);
		}
		if (Handle.IsValid())
		{
			FetchDetail += FString::Printf(TEXT(" size=%lld"), Handle->Size());
		}
		Report(TEXT("files-fetch"), bFetch, FetchDetail);

		// -FetchProbe=<path>[+<path>...] reads each named manifest file whole (a staged game's files under /Engine and
		// /<Project>, mounted under one fetch backend per root)
		FString Probes;
		if (FParse::Value(FCommandLine::Get(), TEXT("-FetchProbe="), Probes, false))
		{
			TArray<FString> Paths;
			Probes.ParseIntoArray(Paths, TEXT("+"));
			for (const FString& ProbePath : Paths)
			{
				TArray<uint8> Bytes;
				const bool bRead = FFileHelper::LoadFileToArray(Bytes, *ProbePath) && Bytes.Num() > 0;
				// crc32 as zlib computes it, to compare with the file on disk
				Report(TEXT("files-probe"), bRead, FString::Printf(TEXT("%s bytes=%d crc32=%08x"), *ProbePath, Bytes.Num(), FCrc::MemCrc32(Bytes.GetData(), Bytes.Num())));
			}
		}
	}

	// 7. UObjects and garbage collection without the engine
	void CheckUObjects()
	{
		FGCObject::StaticInit(); // the engine does this during start-up; a program creates the referencer before any GC
		UPackage* Package = CreatePackage(TEXT("/Temp/WebSmoke"));
		int32 Created = 0;
		for (int32 Index = 0; Index < 1000; ++Index)
		{
			UPackage* Object = NewObject<UPackage>(nullptr, *FString::Printf(TEXT("/Temp/WebSmoke_%d"), Index), RF_Transient);
			Created += IsValid(Object) ? 1 : 0;
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
		int32 Left = 0;
		for (int32 Index = 0; Index < 1000; ++Index)
		{
			if (FindObject<UPackage>(nullptr, *FString::Printf(TEXT("/Temp/WebSmoke_%d"), Index)))
			{
				++Left;
			}
		}
		Report(TEXT("uobjects"), Package != nullptr && Created == 1000 && Left == 0, FString::Printf(TEXT("created=%d left_after_gc=%d"), Created, Left));
	}

#if PLATFORM_WASM && WASMSMOKE_HIGH_HEAP
	// 8. above 2 GB: emscripten's JS reading and writing the heap at addresses of 2 GB or more (a lowered Memory64 link)
	void CheckHighHeap()
	{
		static int32 StaticValue = 0;
		int32* HeapValues = new int32[4]{ 0, 0, 0, 12345 };
		int32 StackValue = 0;
		const uint64 Lowest = FMath::Min3(uint64(UPTRINT(&StaticValue)), uint64(UPTRINT(HeapValues)), uint64(UPTRINT(&StackValue)));
		Report(TEXT("high-heap-addresses"), Lowest >= 0x80000000ull, FString::Printf(TEXT("static=0x%llx heap=0x%llx stack=0x%llx"),
			(unsigned long long)UPTRINT(&StaticValue), (unsigned long long)UPTRINT(HeapValues), (unsigned long long)UPTRINT(&StackValue)));

		const int32 Read = WasmSmoke_ReadInt32(double(UPTRINT(&HeapValues[3])));
		Report(TEXT("high-heap-em-js-read"), Read == 12345, FString::Printf(TEXT("read=%d"), Read));

		// a struct tm above 2 GB: emscripten's JS writes it (gmtime_r, _gmtime_js) and reads it back (timegm, _timegm_js);
		// strftime is musl C, so it reads the struct on the C side only
		const time_t Time = 86400 * 400;
		struct tm TimeParts = {};
		gmtime_r(&Time, &TimeParts);
		const time_t RoundTrip = timegm(&TimeParts);
		char Year[16] = {};
		const SIZE_T YearLength = strftime(Year, sizeof(Year), "%Y", &TimeParts);
		Report(TEXT("high-heap-struct-tm"), TimeParts.tm_year == 71 && RoundTrip == Time && YearLength == 4
			&& FCStringAnsi::Strcmp(Year, "1971") == 0,
			FString::Printf(TEXT("tm_year=%d timegm=%lld strftime=%hs"), TimeParts.tm_year, (long long)RoundTrip, Year));

		// a pthread that emscripten's JS starts (its struct and stack above 2 GB)
		int32 ThreadValue = 1;
		pthread_t Thread;
		const int Created = pthread_create(&Thread, nullptr, [](void* Value) -> void* { *static_cast<int32*>(Value) += 41; return nullptr; }, &ThreadValue);
		if (Created == 0)
		{
			pthread_join(Thread, nullptr);
		}
		Report(TEXT("high-heap-pthread"), Created == 0 && ThreadValue == 42, FString::Printf(TEXT("created=%d value=%d"), Created, ThreadValue));

		// a call proxied to the main thread, its arguments passed through the heap
		const int Proxied = MAIN_THREAD_EM_ASM_INT({ return $0 + $1 * 2 + $2; }, 1000, 20, 3);
		Report(TEXT("high-heap-proxied-call"), Proxied == 1043, FString::Printf(TEXT("result=%d"), Proxied));

		// UTF-8 strings through UTF8ToString and stringToUTF8
		static const char Source[] = "above two gigabytes";
		char Dest[64] = {};
		const int32 Written = WasmSmoke_Utf8RoundTrip(double(UPTRINT(Source)), double(UPTRINT(Dest)), int32(sizeof(Dest)));
		Report(TEXT("high-heap-utf8"), Written == 20 && FCStringAnsi::Strcmp(Dest, "above two gigabytes!") == 0,
			FString::Printf(TEXT("written=%d text=%hs"), Written, Dest));

		// Atomics on a static int above 2 GB
		const int32 Incremented = WasmSmoke_AtomicIncrement(double(UPTRINT(&StaticValue)));
		Report(TEXT("high-heap-atomics"), Incremented == 1 && StaticValue == 1, FString::Printf(TEXT("result=%d value=%d"), Incremented, StaticValue));

		// the glue's heap index sites
		const int32 SignedSites = WasmSmoke_SignedHeapIndexSites();
		const TCHAR* Meaning = SignedSites == 0 ? TEXT("every heap index unsigned")
			: SignedSites == -1 ? TEXT("glue not readable, Node only")
			: SignedSites == -2 ? TEXT("too few heap index sites recognized")
			: SignedSites == -3 ? TEXT("no 2 GB heap addressing in the glue")
			: TEXT("signed or unparsed sites");
		Report(TEXT("high-heap-glue-sites"), SignedSites == 0, FString::Printf(TEXT("result=%d (%s)"), SignedSites, Meaning));

		delete[] HeapValues;
	}
#endif
}

INT32_MAIN_INT32_ARGC_TCHAR_ARGV()
{
#if PLATFORM_WASM
	FWasmStartup::MountFileSystems("WasmSmoke");
#endif
	FTaskTagScope Scope(ETaskTag::EGameThread);
	ON_SCOPE_EXIT
	{
		RequestEngineExit(TEXT("Exiting"));
		FEngineLoop::AppPreExit();
		FModuleManager::Get().UnloadModulesAtShutdown();
		FEngineLoop::AppExit();
	};

	if (int32 Ret = GEngineLoop.PreInit(ArgC, ArgV))
	{
		FPlatformMisc::LocalPrint(TEXT("WEBSMOKE FAIL preinit"));
		return Ret;
	}
	UE_LOGF(LogWasmSmoke, Display, "WasmSmoke: PreInit done, %d cores", FPlatformMisc::NumberOfCoresIncludingHyperthreads());

	CheckTime();
	CheckThreads();
	CheckTasks();
	CheckMemory();
	CheckCoreTypes();
	CheckFiles();
	if (!FParse::Param(FCommandLine::Get(), TEXT("SkipUObjects")))
	{
		CheckUObjects();
	}
#if PLATFORM_WASM && WASMSMOKE_HIGH_HEAP
	CheckHighHeap();
#endif

	const FString Result = GFailures == 0 ? FString(TEXT("WEBSMOKE PASS")) : FString::Printf(TEXT("WEBSMOKE FAIL %s"), *GFirstFailure);
	FPlatformMisc::LocalPrint(*Result);
	GLog->Flush();
#if PLATFORM_WASM
	FWasmStartup::ExitProcess(GFailures == 0 ? 0 : 1);
#else
	return GFailures == 0 ? 0 : 1;
#endif
}
