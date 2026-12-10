// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaBinaryReaderWriter.h"
#include "UbaDirectoryTableHolder.h"
#include "UbaEvent.h"
#include "UbaFileAccessor.h"
#include "UbaProcess.h"
#include "UbaScheduler.h"
#include "UbaSessionServer.h"

UBA_DEFINE_TEST_GROUP(OwnedInputs, 172)

namespace uba
{
	extern u32 GetTimeoutTime();

	// The test app verbs compare narrow bytes, while CreateTestFile writes tchar content (UTF-16 on Windows)
	static bool CreateNarrowTestFile(LoggerWithWriter& logger, const tchar* wd, const tchar* fileName, const char* content)
	{
		StringBuffer<> path;
		path.Append(wd).EnsureEndsWithSlash().Append(fileName);
		FileAccessor file(logger, path.data);
		u64 size = strlen(content);
		CHECK_TRUEF(file.CreateWrite(false, DefaultAttributes(), size), TC("Failed to create file %s for write"), path.data);
		CHECK_TRUE(file.Write(content, size, 0, true));
		return file.Close();
	}

	static bool CheckInputs(LoggerWithWriter& logger, const Vector<u8>& data, StringView workingDir, std::initializer_list<const tchar*> present, std::initializer_list<const tchar*> absent)
	{
		Vector<TString> paths;
		BinaryReader reader(data);
		StringBuffer<MaxPath> path;
		while (reader.GetLeft())
		{
			CHECK_TRUE(reader.TryReadString(path.Clear()));
			paths.push_back(path.ToString());
		}
		auto contains = [&](const tchar* name)
		{
			path.Clear().Append(workingDir).EnsureEndsWithSlash().Append(name);
			for (auto& input : paths)
				if (ToView(input).Equals(path, CaseInsensitiveFs))
					return true;
			return false;
		};
		for (auto name : present)
			CHECK_TRUEF(contains(name), TC("Missing tracked input: %s"), name);
		for (auto name : absent)
			CHECK_TRUEF(!contains(name), TC("Unexpected tracked input: %s"), name);
		return true;
	}

	static bool RunOwnedInputs(LoggerWithWriter& logger, const tchar* wd, const RunProcessFunction& runProcess, const tchar* verbs, std::initializer_list<const tchar*> present, std::initializer_list<const tchar*> absent, SessionServer* suppliedSession = nullptr)
	{
		CHECK_TRUE(CreateNarrowTestFile(logger, wd, TC("external"), "source"));
		CHECK_TRUE(CreateNarrowTestFile(logger, wd, TC("early-parent-input"), "x"));
		StringBuffer<> app;
		GetTestAppPath(logger, app);
		ProcessStartInfo info;
		info.application = app.data;
		info.workingDir = wd;
		info.arguments = verbs;
		info.trackInputs = true;
		StringBuffer<> suppliedInput(wd);
		suppliedInput.EnsureEndsWithSlash().Append(TCV("external"));
		bool supplied = suppliedSession != nullptr;
		if constexpr (IsWindows) // Windows overlay files are served from the file mapping table, posix reads them from disk
			if (supplied)
				CHECK_TRUE(suppliedSession->RegisterVirtualFile(suppliedInput.data, suppliedInput.data, 0, 6, false));
		info.overlayFiles = supplied ? suppliedInput.data : TC("");
		info.overlayDirs = supplied ? wd : TC("");
		ProcessHandle process = runProcess(info);
		CHECK_TRUE(process.IsValid() && process.WaitForExit(GetTimeoutTime()));
		if (process.GetExitCode())
			for (auto& line : process.GetLogLines())
				logger.Error(line.text.c_str());
		CHECK_TRUE(process.GetExitCode() == 0);
		return CheckInputs(logger, process.GetTrackedInputs(), ToView(wd), present, absent);
	}

	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, DeletedScratch)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("spawn=write=scratch,own spawn=read=scratch,own spawn=unlink=scratch read=external,source"), {TC("external")}, {TC("scratch")});
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, ReadThenWrite)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("read=external,source write=external,own read=external,own"), {TC("external")}, {});
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, TruncateThenRead)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("write=external,own spawn=read=external,own"), {}, {TC("external")});
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, RenamedScratch)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("spawn=write=scratch,own spawn=read=scratch,own rename=scratch,moved spawn=read=moved,own unlink=moved read=external,source"), {TC("external")}, {TC("scratch"), TC("moved")});
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, ExternalRename)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("rename=external,moved spawn=read=moved,source"), {TC("moved")}, {});
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, SuppliedInput)(LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("spawn=read=external,source"), {TC("external")}, {}, &session);
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, ReuseScratchName)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("write=scratch,own unlink=scratch rename=external,scratch spawn=read=scratch,source"), {TC("scratch")}, {});
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, OtherAction)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		CHECK_TRUE(RunOwnedInputs(logger, wd, run, TC("write=generated,own"), {}, {}));
		return RunOwnedInputs(logger, wd, run, TC("read=generated,own read=external,source"), {TC("generated"), TC("external")}, {});
	}

	#if PLATFORM_LINUX
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, SuppliedAppend)(LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("append=external,X spawn=read=external,sourceX"), {TC("external")}, {}, &session);
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, ReadWhileOpenForWrite)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("writeopenread=scratch,own"), {}, {TC("scratch")});
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, ParentExitsFirst)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("read=external,source parentexitflush=fork"), {TC("external"), TC("early-parent-input")}, {TC("late-child-output")});
	}
	UBA_TEST_LOCAL_AND_REMOTE(OwnedInputs, ParentExitsBeforeExecChild)(LoggerWithWriter& logger, SessionServer&, const tchar* wd, const RunProcessFunction& run, uintptr_t)
	{
		return RunOwnedInputs(logger, wd, run, TC("read=external,source parentexitflush=exec"), {TC("external"), TC("early-parent-input")}, {TC("late-child-output")});
	}
	#endif

	static bool RunOwnedReuse(LoggerWithWriter& logger, SessionServer& session, const tchar* wd, bool remote)
	{
		CHECK_TRUE(CreateNarrowTestFile(logger, wd, TC("external"), "source"));
		SchedulerCreateInfo schedulerInfo(session);
		schedulerInfo.enableProcessReuse = true;
		schedulerInfo.maxLocalProcessors = remote ? 0 : 1;
		Scheduler scheduler(schedulerInfo);
		Event done(EventResetType_Manual);
		Atomic<u32> finished = 0;
		Atomic<bool> failed = false;
		scheduler.SetProcessFinishedCallback([&](u32, const ProcessHandle& process)
		{
			u32 stage = finished;
			bool ok = process.GetExitCode() == 0;
			if (ok && stage == 0)
				ok = CheckInputs(logger, process.GetTrackedInputs(), ToView(wd), {TC("external")}, {TC("reused")});
			if (ok && stage == 1)
				ok = CheckInputs(logger, process.GetTrackedInputs(), ToView(wd), {TC("reused")}, {TC("scratch")});
			if (ok && stage == 2)
				ok = CheckInputs(logger, process.GetTrackedInputs(), ToView(wd), {TC("external")}, {TC("last")});
			if (!ok)
			{
				failed = true;
				for (auto& line : process.GetLogLines())
					logger.Error(line.text.c_str());
			}
			if (++finished == 3 || failed)
				done.Set();
		});
		StringBuffer<> app, inherited(wd);
		GetTestAppPath(logger, app);
		inherited.EnsureEndsWithSlash().Append(TCV("reused"));
		ProcessStartInfo info;
		info.application = app.data;
		info.workingDir = wd;
		info.trackInputs = true;
		info.processReuseKey = 1;
		const tchar* args[] = {
			TC("-visibilityReuse=0;spawn=write=reused,own;spawn=read=reused,own;read=external,source"),
			TC("-visibilityReuse=1;spawn=read=reused,own;spawn=write=scratch,own;spawn=read=scratch,own;unlink=scratch"),
			TC("-visibilityReuse=2;spawn=write=last,own;spawn=read=last,own;unlink=last;read=external,source")
		};
		u32 previous = 0;
		for (u32 i = 0; i != 3; ++i)
		{
			info.arguments = args[i];
			info.overlayFiles = i == 1 ? inherited.data : TC("");
			EnqueueProcessInfo enqueue(info);
			enqueue.canExecuteRemotely = remote;
			enqueue.dependencies = i ? &previous : nullptr;
			enqueue.dependencyCount = i ? 1 : 0;
			previous = scheduler.EnqueueProcess(enqueue);
		}
		scheduler.Start();
		if (!done.IsSet(30'000) || failed)
		{
			scheduler.Cancel();
			return logger.Error(TC("Owned input reuse failed after %u actions"), u32(finished));
		}
		scheduler.Stop();
		CHECK_TRUE(finished == 3);
		return true;
	}

	#define OWNED_REUSE_TEST(Name, Remote) \
		UBA_TEST(OwnedInputs, Name) { \
			auto run = [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t) { return RunOwnedReuse(logger, session, wd, Remote); }; \
			return Remote ? RunRemote(logger, testRootDir, run) : RunLocal(logger, testRootDir, run); \
		}
	OWNED_REUSE_TEST(Reuse, false)
	OWNED_REUSE_TEST(ReuseRemote, true)
	#undef OWNED_REUSE_TEST

	// When the scheduler refuses an action's next-process request (process reuse disabled, or a keyless process), the
	// action completes when its process exits and must still report the inputs it read.
	static bool RunOwnedRefusedReuse(LoggerWithWriter& logger, SessionServer& session, const tchar* wd, bool remote, bool keyless)
	{
		CHECK_TRUE(CreateNarrowTestFile(logger, wd, TC("external"), "source"));
		SchedulerCreateInfo schedulerInfo(session);
		schedulerInfo.enableProcessReuse = keyless; // A keyless process is refused even with reuse enabled
		schedulerInfo.maxLocalProcessors = remote ? 0 : 1;
		Scheduler scheduler(schedulerInfo);
		Event done(EventResetType_Manual);
		Atomic<bool> ok = false;
		scheduler.SetProcessFinishedCallback([&](u32, const ProcessHandle& process)
		{
			ok = process.GetExitCode() == 0 && CheckInputs(logger, process.GetTrackedInputs(), ToView(wd), {TC("external")}, {TC("scratch")});
			if (!ok)
			{
				logger.Error(TC("Refused reuse action exited with %u"), process.GetExitCode());
				for (auto& line : process.GetLogLines())
					logger.Error(line.text.c_str());
			}
			done.Set();
		});
		StringBuffer<> app;
		GetTestAppPath(logger, app);
		ProcessStartInfo info;
		info.application = app.data;
		info.workingDir = wd;
		info.trackInputs = true;
		info.processReuseKey = keyless ? 0 : 1;
		info.arguments = TC("-requestNextOnce=read=external,source;spawn=write=scratch,own;spawn=read=scratch,own;unlink=scratch");
		EnqueueProcessInfo enqueue(info);
		enqueue.canExecuteRemotely = remote;
		scheduler.EnqueueProcess(enqueue);
		scheduler.Start();
		if (!done.IsSet(30'000))
		{
			scheduler.Cancel();
			return logger.Error(TC("Refused reuse action did not finish"));
		}
		scheduler.Stop();
		return ok;
	}

	#define OWNED_REFUSED_REUSE_TEST(Name, Remote, Keyless) \
		UBA_TEST(OwnedInputs, Name) { \
			auto run = [](LoggerWithWriter& logger, SessionServer& session, const tchar* wd, const RunProcessFunction&, uintptr_t) { return RunOwnedRefusedReuse(logger, session, wd, Remote, Keyless); }; \
			return Remote ? RunRemote(logger, testRootDir, run) : RunLocal(logger, testRootDir, run); \
		}
	OWNED_REFUSED_REUSE_TEST(ReuseDisabled, false, false)
	OWNED_REFUSED_REUSE_TEST(ReuseDisabledRemote, true, false)
	OWNED_REFUSED_REUSE_TEST(KeylessReuse, false, true)
	OWNED_REFUSED_REUSE_TEST(KeylessReuseRemote, true, true)
	#undef OWNED_REFUSED_REUSE_TEST
	UBA_TEST(OwnedInputs, OverlayEntryTracking)
	{
		DirectoryTableHolder holder(logger.m_writer, TC(""), true);
		DirectoryTableOverlay overlay;
		holder.CreateOverlay(overlay);
		auto cleanup = MakeGuard([&]() { holder.DestroyOverlay(overlay); });
		MemoryBlock memory(TC("TrackingTest"));
		DirectoryTable table(memory);
		table.InitOverlay(overlay.memory, overlay.size);
		StringBuffer<> file(testRootDir);
		file.EnsureEndsWithSlash().Append(TCV("input"));
		auto key = CaseInsensitiveFs ? ToStringKeyLower(file) : ToStringKey(file);
		CHECK_TRUE(holder.PopulateOverlayFile(overlay, file, [](FileInformation& info, StringKey, StringView)
		{
			info.attributes = DefaultAttributes();
			info.size = 8;
			return true;
		}));
		Vector<u8> supplied(overlay.memory, overlay.memory + overlay.size);
		auto check = [&](bool written, u64 size)
		{
			table.ParseDirectoryTable(holder.GetDirectoryTableSize(&overlay));
			DirTableOffset offset;
			if (table.EntryExists(file, false, &offset) != DirectoryTable::Exists_Yes || !IsOverlayOffset(offset) || IsWrittenFile(offset) != written)
				return false;
			DirectoryTable::EntryInformation info;
			table.GetEntryInformation(info, offset);
			return info.size == size;
		};
		CHECK_TRUE(check(false, 8));
		{
			OverlayEditScope scope(overlay);
			DirTableOffset offset;
			CHECK_TRUE(holder.AddOverlayFile(offset, scope, file));
		}
		CHECK_TRUE(check(true, InvalidValue));
		{
			OverlayEditScope scope(overlay);
			CHECK_TRUE(holder.RegisterOverlayCreateOrWrite(scope, key, file, 12, 20, DefaultAttributes()));
		}
		CHECK_TRUE(check(true, 12));
		{
			OverlayEditScope scope(overlay);
			CHECK_TRUE(holder.RegisterOverlayDelete(scope, key, file));
		}
		CHECK_TRUE(check(true, 0));
		// Reuse receives newly supplied inputs, not the previous action's output classification.
		table.DeinitOverlay();
		{
			OverlayEditScope scope(overlay);
			holder.ResetOverlay(overlay, supplied.data(), supplied.size());
		}
		table.InitOverlay(overlay.memory, overlay.size);
		CHECK_TRUE(check(false, 8));
		return true;
	}
}
