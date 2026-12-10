// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaFileAccessor.h"
#include "UbaProcess.h"
#include "UbaSessionServer.h"

#if PLATFORM_LINUX
#include <sys/stat.h>

UBA_DEFINE_TEST_GROUP(NinjaLogPaths, 176)

namespace uba
{
	static bool TestNinjaLogPaths(LoggerWithWriter& logger, const StringBufferBase& testRootDir, bool withC, bool nested)
	{
		return RunLocal(logger, testRootDir, [=](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			StringBuffer<> ninja;
			CHECK_TRUE(GetDirectoryOfCurrentModule(logger, ninja));
			ninja.EnsureEndsWithSlash().Append(TCV("UbaNinja"));
			StringBuffer<> work(workingDir);
			work.Append(TCV("work/"));
			const char* manifest = nested ? "out/build.ninja" : "build.ninja";
			CHECK_TRUE(DirectoryCache().CreateDirectory(logger, work.data));
			CHECK_TRUE(CreateTestFile(logger, work, ToView(manifest), TCV(
				"rule copy\n  command = cat source.txt > out/result.txt\n"
				"build out/result.txt: copy source.txt\nbuild all: phony out/result.txt\n")));
			StringBuffer<> output(work);
			output.Append(TCV("out/result.txt"));
			CHECK_TRUE(DirectoryCache().CreateDirectory(logger, StringBuffer<>(work).Append(TCV("out/")).data));
			StringBuffer<> logDir(work);
			if (nested) logDir.Append(TCV("out/"));
			// Native UBA launches inherit cwd; enter the fixture directory explicitly.
			StringBuffer<> args(TCV("-c 'cd \""));
			args.Append(withC ? workingDir : work.data).Append(TCV("\" && exec \"")).Append(ninja).Append(TCV("\" "));
			if (withC) args.Append(TCV("-C work "));
			args.Append(TCV("-f ")).Append(manifest).Append(TCV(" -stop-on-error all'"));

			auto run = [&]()
			{
				ProcessStartInfo info;
				info.application = TC("/bin/sh");
				info.arguments = args.data;
				info.workingDir = withC ? workingDir : work.data;
				ProcessHandle process = session.RunProcess(info, true, false);
				CHECK_TRUE(process.IsValid());
				auto cancel = MakeGuard([&]() { if (!process.HasExited()) { process.Cancel(); process.WaitForExit(30'000); } });
				CHECK_TRUE(process.WaitForExit(30'000));
				for (const auto& line : process.GetLogLines())
					logger.Info(TC("%s"), line.text.c_str());
				CHECK_TRUEF(process.GetExitCode() == 0, TC("Ninja exited %u"), process.GetExitCode());
				return true;
			};
			auto read = [&](const tchar* name, Vector<u8>& bytes)
			{
				StringBuffer<> path(logDir);
				path.Append(name);
				FileAccessor file(logger, path.data);
				CHECK_TRUE(file.OpenMemoryRead());
				bytes.resize(file.GetSize());
				memcpy(bytes.data(), file.GetData(), bytes.size());
				return true;
			};

			for (const char* content : { "first\n", "second\n" })
			{
				CHECK_TRUE(CreateTestFile(logger, work, TCV("source.txt"), ToView(content)));
				CHECK_TRUE(run());
				{
					FileAccessor file(logger, output.data);
					CHECK_TRUE(file.OpenMemoryRead());
					CHECK_TRUE(file.GetSize() == strlen(content) && !memcmp(file.GetData(), content, file.GetSize()));
				}
				Vector<u8> log, deps;
				CHECK_TRUE(read(TC(".ninja_log"), log));
				CHECK_TRUE(read(TC(".ninja_deps"), deps));
				TString text((const char*)log.data(), log.size());
				CHECK_TRUEF(ToView(text).Contains(TCV("\tout/result.txt\t")), TC("Output must be recorded relative to build cwd: %s"), text.c_str());
				struct stat before, after;
				CHECK_TRUE(stat(output.data, &before) == 0);
				CHECK_TRUE(run());
				CHECK_TRUE(stat(output.data, &after) == 0);
				CHECK_TRUE(before.st_mtim.tv_sec == after.st_mtim.tv_sec && before.st_mtim.tv_nsec == after.st_mtim.tv_nsec);
				Vector<u8> nextLog, nextDeps;
				CHECK_TRUE(read(TC(".ninja_log"), nextLog));
				CHECK_TRUE(read(TC(".ninja_deps"), nextDeps));
				CHECK_TRUE(log == nextLog && deps == nextDeps);
			}
			return true;
		});
	}

	UBA_TEST(NinjaLogPaths, NestedCwd) { return TestNinjaLogPaths(logger, testRootDir, false, true); }
	UBA_TEST(NinjaLogPaths, NestedWithC) { return TestNinjaLogPaths(logger, testRootDir, true, true); }
	UBA_TEST(NinjaLogPaths, RootCwd) { return TestNinjaLogPaths(logger, testRootDir, false, false); }
	UBA_TEST(NinjaLogPaths, RootWithC) { return TestNinjaLogPaths(logger, testRootDir, true, false); }
}
#endif
