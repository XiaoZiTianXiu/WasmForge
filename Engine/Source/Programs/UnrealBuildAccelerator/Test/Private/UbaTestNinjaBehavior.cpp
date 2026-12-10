// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaFileAccessor.h"
#include "UbaBinaryReaderWriter.h"
#include "UbaHash.h"
#include "UbaProcess.h"
#include "UbaSessionServer.h"

#if PLATFORM_LINUX
#include <sys/stat.h>
#include <fcntl.h>

UBA_DEFINE_TEST_GROUP(NinjaBehavior, 177)

namespace uba
{
	struct NinjaFixture
	{
		LoggerWithWriter& logger;
		SessionServer& session;
		StringView dir;
		TString output;

		bool Write(const char* name, StringView text)
		{
			StringBuffer<MaxPath> path(dir);
			path.Append(name);
			// Create the fixture one component at a time; the shared recursive
			// directory helper has a separate 512-character scratch limit.
			for (u32 i = dir.count; i < path.count; ++i)
				if (path[i] == '/')
				{
					path[i] = 0;
					CHECK_TRUE(mkdir(path.data, 0755) == 0 || errno == EEXIST);
					path[i] = '/';
				}
			FileAccessor file(logger, path.data);
			CHECK_TRUE(file.CreateWrite(false, DefaultAttributes(), text.count));
			CHECK_TRUE(file.Write(text.data, text.count, 0, true));
			return file.Close();
		}

		bool Read(const char* name, TString& text)
		{
			StringBuffer<MaxPath> path(dir);
			path.Append(name);
			FileAccessor file(logger, path.data);
			CHECK_TRUE(file.OpenMemoryRead());
			text.assign((const char*)file.GetData(), file.GetSize());
			return true;
		}

		bool Run(const char* options, bool success = true)
		{
			StringBuffer<> ninja;
			CHECK_TRUE(GetDirectoryOfCurrentModule(logger, ninja));
			ninja.EnsureEndsWithSlash().Append(TCV("UbaNinja"));
			StringBuffer<4096> args(TCV("-c '\""));
			args.Append(ninja).Append(TCV("\" -C \"")).Append(dir).Append(TCV("\" ")).Append(options);
			args.Append(TCV(" all > \"")).Append(dir).Append(TCV("run.log\" 2>&1'"));
			ProcessStartInfo info;
			info.application = TC("/bin/sh");
			info.arguments = args.data;
			info.workingDir = dir.data;
			ProcessHandle process = session.RunProcess(info, true, false);
			CHECK_TRUE(process.IsValid());
			auto cancel = MakeGuard([&]() { if (!process.HasExited()) { process.Cancel(); process.WaitForExit(30'000); } });
			CHECK_TRUE(process.WaitForExit(30'000));
			CHECK_TRUE(Read("run.log", output));
			CHECK_TRUEF((process.GetExitCode() == 0) == success, TC("Ninja %s exited %u: %s"), options, process.GetExitCode(), output.c_str());
			CHECK_TRUE(success || !ToView(output).Contains(TCV("Build successful!")));
			return true;
		}
	};

	static bool TestNinjaMode(LoggerWithWriter& logger, const StringBufferBase& testRootDir, const char* options, bool commands)
	{
		return RunLocal(logger, testRootDir, [=](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			NinjaFixture f{logger, session, ToView(workingDir), {}};
			CHECK_TRUE(f.Write("build.ninja", TCV("rule write\n  command = printf mode-sentinel > result\nbuild result: write\nbuild all: phony result\n")));
			CHECK_TRUE(f.Run("-stop-on-error"));
			TString log, deps;
			CHECK_TRUE(f.Read(".ninja_log", log) && f.Read(".ninja_deps", deps));
			StringBuffer<> result(f.dir);
			result.Append(TCV("result"));
			struct stat before, after;
			CHECK_TRUE(stat(result.data, &before) == 0);
			CHECK_TRUE(f.Run(options));
			CHECK_TRUEF(ToView(f.output).Contains(TCV("printf mode-sentinel")) == commands, TC("Unexpected command selection: %s"), f.output.c_str());
			CHECK_TRUE(stat(result.data, &after) == 0);
			CHECK_TRUE(before.st_mtim.tv_sec == after.st_mtim.tv_sec && before.st_mtim.tv_nsec == after.st_mtim.tv_nsec);
			TString nextLog, nextDeps;
			CHECK_TRUE(f.Read(".ninja_log", nextLog) && f.Read(".ninja_deps", nextDeps));
			CHECK_TRUE(log == nextLog && deps == nextDeps);
			return true;
		});
	}

	UBA_TEST(NinjaBehavior, DryRunClean) { return TestNinjaMode(logger, testRootDir, "-dry-run -v", false); }
	UBA_TEST(NinjaBehavior, DryRunAlias) { return TestNinjaMode(logger, testRootDir, "-n -v", false); }
	UBA_TEST(NinjaBehavior, DryRebuild) { return TestNinjaMode(logger, testRootDir, "-dry-run -rebuild -v", true); }
	UBA_TEST(NinjaBehavior, Commands) { return TestNinjaMode(logger, testRootDir, "-t commands", true); }

	UBA_TEST(NinjaBehavior, Explain)
	{
		return RunLocal(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			NinjaFixture f{logger, session, ToView(workingDir), {}};
			CHECK_TRUE(f.Write("build.ninja", TCV("rule write\n  command = printf ok > result\nbuild result: write\nbuild all: phony result\n")));
			CHECK_TRUE(f.Run(""));
			CHECK_TRUE(DeleteFileW(StringBuffer<>(f.dir).Append(TCV("result")).data));
			CHECK_TRUE(f.Run("-n -d explain"));
			CHECK_TRUE(ToView(f.output).Contains(TCV("UTD[missing-out]: result")));
			CHECK_TRUE(f.Run("-d", false));
			CHECK_TRUE(f.Run("-d unknown", false));
			return true;
		});
	}

	static bool TestNinjaBadLog(LoggerWithWriter& logger, const StringBufferBase& testRootDir, const char* name, StringView contents)
	{
		return RunLocal(logger, testRootDir, [=](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			NinjaFixture f{logger, session, ToView(workingDir), {}};
			CHECK_TRUE(f.Write("build.ninja", TCV("rule write\n  command = printf changed > result\nbuild result: write\nbuild all: phony result\n")));
			CHECK_TRUE(f.Write("result", TCV("preserve")));
			CHECK_TRUE(f.Write(name, contents));
			for (const char* mode : { "-stop-on-error", "-dry-run", "-clean", "-rebuild" })
			{
				CHECK_TRUE(f.Run(mode, false));
				TString bytes;
				CHECK_TRUE(f.Read(name, bytes));
				CHECK_TRUE(bytes.size() == contents.count && !memcmp(bytes.data(), contents.data, contents.count));
				CHECK_TRUE(f.Read("result", bytes) && bytes == "preserve");
			}
			return true;
		});
	}

	UBA_TEST(NinjaBehavior, BadLog) { return TestNinjaBadLog(logger, testRootDir, ".ninja_log", TCV("not a ninja log\n")); }
	UBA_TEST(NinjaBehavior, BadDeps) { return TestNinjaBadLog(logger, testRootDir, ".ninja_deps", TCV("not ninja deps\n")); }
	UBA_TEST(NinjaBehavior, TruncatedDeps)
	{
		const char bytes[] = "# ninjadeps\n\x04\0\0\0\x10\0\0\x80\0";
		return TestNinjaBadLog(logger, testRootDir, ".ninja_deps", StringView(bytes, sizeof(bytes) - 1));
	}

	static bool TestNinjaSaveFailure(LoggerWithWriter& logger, const StringBufferBase& testRootDir, const char* name)
	{
		return RunLocal(logger, testRootDir, [=](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			NinjaFixture f{logger, session, ToView(workingDir), {}};
			TString manifest = TString("rule write\n  command = printf ok > result && mkdir ") + name + "\nbuild result: write\nbuild all: phony result\n";
			CHECK_TRUE(f.Write("build.ninja", ToView(manifest)));
			CHECK_TRUE(f.Run("-stop-on-error", false));
			CHECK_TRUE(ToView(f.output).Contains(TCV("Failed to create")));
			// The next invocation must also reject a log that cannot be read.
			CHECK_TRUE(f.Run("-dry-run", false));
			return true;
		});
	}
	UBA_TEST(NinjaBehavior, SaveDepsFailure) { return TestNinjaSaveFailure(logger, testRootDir, ".ninja_deps"); }
	UBA_TEST(NinjaBehavior, SaveLogFailure) { return TestNinjaSaveFailure(logger, testRootDir, ".ninja_log"); }

	UBA_TEST(NinjaBehavior, LongLogPaths)
	{
		return RunLocal(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			NinjaFixture f{logger, session, ToView(workingDir), {}};
			TString prefix;
			for (u32 i = 0; i != 12; ++i) prefix += TString(60, 'a') + "/";
			TString source = prefix + "source", result = prefix + "result";
			CHECK_TRUE(f.Write(source.c_str(), TCV("input")) && f.Write(result.c_str(), TCV("output")));
			const char* command = "printf long-path-sentinel";
			TString manifest = TString("rule write\n  command = ") + command + "\nbuild " + result + ": write\nbuild all: phony " + result + "\n";
			CHECK_TRUE(f.Write("build.ninja", ToView(manifest)));
			// Seed standard Ninja logs without executing through the separate
			// shared detours path limits; exercise loading and dirty selection.
			StringBuffer<MaxPath> fullResult(f.dir), fullSource(f.dir);
			fullResult.Append(result); fullSource.Append(source);
			struct stat outputStat;
			CHECK_TRUE(stat(fullResult.data, &outputStat) == 0);
			u64 mtime = u64(outputStat.st_mtim.tv_sec) * 10'000'000 + u64(outputStat.st_mtim.tv_nsec / 100);
			StringBuffer<4096> log;
			log.Appendf(TC("# ninja log v5\n0\t0\t%llu\t%s\t%llx\n"), mtime, result.c_str(), ToStringKeyNoCheck(command, TStrlen(command)).a);
			CHECK_TRUE(f.Write(".ninja_log", log));
			u8 data[4096];
			BinaryWriter writer(data, 0, sizeof(data));
			writer.WriteBytes("# ninjadeps\n", 12); writer.WriteU32(4);
			u32 id = 0;
			for (const TString* path : { &result, &source })
			{
				u32 len = u32(path->size()), padded = (len + 3) & ~3u;
				writer.WriteU32(padded + 4); writer.WriteBytes(path->data(), len);
				for (u32 i = len; i < padded; ++i) writer.WriteByte(0);
				writer.WriteU32(~id++);
			}
			writer.WriteU32(0x80000010); writer.WriteU32(0);
			writer.WriteU32(u32(mtime)); writer.WriteU32(u32(mtime >> 32)); writer.WriteU32(1);
			CHECK_TRUE(f.Write(".ninja_deps", StringView((const char*)data, u32(writer.GetPosition()))));
			CHECK_TRUE(f.Run("-dry-run -v"));
			CHECK_TRUE(!ToView(f.output).Contains(TCV("printf long-path-sentinel")));
			timespec changed[] = {outputStat.st_mtim, outputStat.st_mtim};
			changed[1].tv_sec += 10;
			CHECK_TRUE(utimensat(AT_FDCWD, fullSource.data, changed, 0) == 0);
			CHECK_TRUE(f.Run("-dry-run -v"));
			CHECK_TRUE(ToView(f.output).Contains(TCV("printf long-path-sentinel")));
			return true;
		});
	}


	static bool CheckNinjaContents(NinjaFixture& f, const char* name, const char* expected)
	{
		auto& logger = f.logger;
		TString text;
		CHECK_TRUE(f.Read(name, text));
		CHECK_TRUEF(text == expected, TC("Unexpected contents of %s: %s"), name, text.c_str());
		return true;
	}

	static bool CheckNinjaNoop(NinjaFixture& f)
	{
		auto& logger = f.logger;
		CHECK_TRUE(f.Run("-stop-on-error"));
		CHECK_TRUEF(ToView(f.output).Contains(TCV("Total processed: 0 ")), TC("Expected no work: %s"), f.output.c_str());
		return true;
	}

	UBA_TEST(NinjaBehavior, GeneratedOrderOnly)
	{
		return RunLocal(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			NinjaFixture f{logger, session, ToView(workingDir), {}};
			CHECK_TRUE(f.Write("input", TCV("first")));
			CHECK_TRUE(f.Write("build.ninja", TCV(
				"rule generate\n  command = cat input > generated.h\n"
				"rule consume\n  command = cat generated.h > output\n"
				"build generated.h: generate input\nbuild output: consume || generated.h\nbuild all: phony output\n")));
			CHECK_TRUE(f.Run("-stop-on-error") && CheckNinjaContents(f, "output", "first"));
			CHECK_TRUE(CheckNinjaNoop(f));
			CHECK_TRUE(f.Write("input", TCV("second")));
			TString oldLog, oldDeps, nextLog, nextDeps;
			CHECK_TRUE(f.Read(".ninja_log", oldLog) && f.Read(".ninja_deps", oldDeps));
			CHECK_TRUE(f.Run("-n -v"));
			CHECK_TRUE(ToView(f.output).Contains(TCV("cat input")) && ToView(f.output).Contains(TCV("cat generated.h")));
			CHECK_TRUE(f.Read(".ninja_log", nextLog) && f.Read(".ninja_deps", nextDeps));
			CHECK_TRUE(oldLog == nextLog && oldDeps == nextDeps && CheckNinjaContents(f, "output", "first"));
			CHECK_TRUE(f.Run("-stop-on-error") && CheckNinjaContents(f, "output", "second"));
			CHECK_TRUE(CheckNinjaNoop(f));
			CHECK_TRUE(DeleteFileW(StringBuffer<>(f.dir).Append(TCV("generated.h")).data));
			CHECK_TRUE(f.Run("-stop-on-error") && CheckNinjaContents(f, "generated.h", "second"));
			CHECK_TRUE(ToView(f.output).Contains(TCV("Total processed: 2 ")));
			CHECK_TRUE(CheckNinjaNoop(f));
			return true;
		});
	}

	UBA_TEST(NinjaBehavior, GeneratedChain)
	{
		return RunLocal(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			NinjaFixture f{logger, session, ToView(workingDir), {}};
			CHECK_TRUE(f.Write("input", TCV("first")));
			auto manifest = [&](bool bootstrap, bool cycle)
			{
				TString text = "rule generate\n  command = sleep 0.1; cat input > generated.h && touch stamp\nrule middle\n  command = cat \"";
				text += f.dir.data;
				text += "./generated.h\" > middle.h\nrule consume\n  command = cat ./middle.h > $out\nbuild stamp | generated.h: generate input";
				if (cycle) text += " output0";
				text += "\nbuild middle.h: middle";
				if (bootstrap) text += " || generated.h";
				for (u32 i = 0; i != 8; ++i)
				{
					StringBuffer<> edge;
					edge.Appendf(TC("\nbuild output%u: consume%s"), i, bootstrap ? " || middle.h" : "");
					text += edge.data;
				}
				text += "\nbuild all: phony output0 output1 output2 output3 output4 output5 output6 output7\n";
				return f.Write("build.ninja", ToView(text));
			};
			auto check = [&](const char* expected)
			{
				CHECK_TRUE(CheckNinjaContents(f, "generated.h", expected) && CheckNinjaContents(f, "middle.h", expected));
				for (u32 i = 0; i != 8; ++i)
				{
					StringBuffer<> name;
					name.Appendf(TC("output%u"), i);
					CHECK_TRUE(CheckNinjaContents(f, name.data, expected));
				}
				return true;
			};
			CHECK_TRUE(manifest(true, false) && f.Run("-stop-on-error") && check("first"));
			CHECK_TRUE(manifest(false, false) && CheckNinjaNoop(f));
			CHECK_TRUE(f.Write("input", TCV("second")));
			CHECK_TRUE(f.Run("-stop-on-error") && check("second") && CheckNinjaNoop(f));
			CHECK_TRUE(DeleteFileW(StringBuffer<>(f.dir).Append(TCV("generated.h")).data));
			CHECK_TRUE(f.Write("input", TCV("third")));
			CHECK_TRUE(f.Run("-stop-on-error") && check("third") && CheckNinjaNoop(f));
			TString log, deps, nextLog, nextDeps;
			CHECK_TRUE(f.Read(".ninja_log", log) && f.Read(".ninja_deps", deps));
			CHECK_TRUE(manifest(false, true) && f.Run("-stop-on-error", false));
			CHECK_TRUE(ToView(f.output).Contains(TCV("Dependency cycle")) && check("third"));
			CHECK_TRUE(f.Run("-rebuild -stop-on-error", false));
			CHECK_TRUE(ToView(f.output).Contains(TCV("Dependency cycle")) && check("third"));
			CHECK_TRUE(f.Read(".ninja_log", nextLog) && f.Read(".ninja_deps", nextDeps));
			CHECK_TRUE(log == nextLog && deps == nextDeps);
			return true;
		});
	}

	// Seed standard Ninja v4 records to cover imported logs and multiple records
	// for an edge's outputs, independently of which outputs UBA records itself.
	static bool WriteNinjaDeps(NinjaFixture& f, const Vector<TString>& paths, const Vector<Vector<u32>>& records)
	{
		u8 data[4096];
		BinaryWriter writer(data, 0, sizeof(data));
		writer.WriteBytes("# ninjadeps\n", 12); writer.WriteU32(4);
		for (u32 id = 0; id != paths.size(); ++id)
		{
			const auto& path = paths[id];
			u32 len = u32(path.size()), padded = (len + 3) & ~3u;
			writer.WriteU32(padded + 4); writer.WriteBytes(path.data(), len);
			for (u32 i = len; i < padded; ++i) writer.WriteByte(0);
			writer.WriteU32(~id);
		}
		for (const auto& ids : records)
		{
			writer.WriteU32(0x80000000 | (8 + u32(ids.size()) * 4));
			writer.WriteU32(ids[0]); writer.WriteU64(0);
			for (u32 i = 1; i != ids.size(); ++i) writer.WriteU32(ids[i]);
		}
		return f.Write(".ninja_deps", StringView((const char*)data, u32(writer.GetPosition())));
	}

	static bool TestNinjaImportedDeps(LoggerWithWriter& logger, const StringBufferBase& testRootDir, u32 scenario)
	{
		return RunLocal(logger, testRootDir, [=](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			NinjaFixture f{logger, session, ToView(workingDir), {}};
			const char* manifest =
				"rule first\n  command = printf first > first\nrule second\n  command = printf second > second\n"
				"rule consume\n  command = cat first second > left && cp left right\n"
				"build first: first\nbuild second: second\nbuild left | right: consume\nbuild all: phony left\n";
			Vector<TString> paths = {"left", "right", "first", "second"};
			Vector<Vector<u32>> records = {{0, 2}, {1, 3}};
			if (scenario == 1) records = {{0, 2, 2, 0, 1, 3}}; // duplicates and own outputs
			if (scenario == 2)
			{
				paths[0] = TString(f.dir.data) + "./left";
				paths[2] = "./first";
				paths[3] = TString(f.dir.data) + "second";
			}
			if (scenario == 3) records = {{0, 2}, {2, 0}}; // selected discovered cycle
			if (scenario == 4)
			{
				manifest = "rule write\n  command = printf independent > result\nbuild first: write\nbuild second: write\nbuild result: write\nbuild all: phony result\n";
				records = {{2, 3}, {3, 2}}; // cycle outside the requested target
			}
			if (scenario == 5 || scenario == 6)
			{
				manifest = scenario == 5 ?
					"target = first\nrule first\n  command = printf first > first\nrule second\n  command = printf second > second\nrule consume\n  command = cat first second > left && cp left right\nbuild $target: first\nbuild second: second\nbuild left | right: consume\nbuild all: phony left\n" :
					"rule first\n  command = printf first > 'first$$keep'\nrule second\n  command = printf second > second\nrule consume\n  command = cat 'first$$keep' second > left && cp left right\nbuild first$$keep: first\nbuild second: second\nbuild left | right: consume\nbuild all: phony left\n";
				if (scenario == 6) paths[2] = "first$keep";
			}
			CHECK_TRUE(f.Write("build.ninja", ToView(manifest)) && WriteNinjaDeps(f, paths, records));
			CHECK_TRUE(f.Run("-n -no-up-to-date -v", scenario != 3));
			if (scenario == 3) CHECK_TRUE(ToView(f.output).Contains(TCV("Dependency cycle")));
			else if (scenario == 4) CHECK_TRUE(ToView(f.output).Contains(TCV("printf independent")));
			else
			{
				CHECK_TRUEF(ToView(f.output).Contains(TCV("printf first")) && ToView(f.output).Contains(TCV("printf second")), TC("Missing discovered producer: %s"), f.output.c_str());
				CHECK_TRUE(f.Run("-stop-on-error -no-up-to-date"));
				CHECK_TRUE(CheckNinjaContents(f, "left", "firstsecond") && CheckNinjaContents(f, "right", "firstsecond"));
			}
			return true;
		});
	}

	UBA_TEST(NinjaBehavior, GeneratedMultiOutput) { return TestNinjaImportedDeps(logger, testRootDir, 0); }
	UBA_TEST(NinjaBehavior, GeneratedDuplicateSelf) { return TestNinjaImportedDeps(logger, testRootDir, 1); }
	UBA_TEST(NinjaBehavior, GeneratedAliases) { return TestNinjaImportedDeps(logger, testRootDir, 2); }
	UBA_TEST(NinjaBehavior, GeneratedCycle) { return TestNinjaImportedDeps(logger, testRootDir, 3); }
	UBA_TEST(NinjaBehavior, GeneratedUnselectedCycle) { return TestNinjaImportedDeps(logger, testRootDir, 4); }
	UBA_TEST(NinjaBehavior, GeneratedVariables) { return TestNinjaImportedDeps(logger, testRootDir, 5); }
	UBA_TEST(NinjaBehavior, GeneratedLiteralDollar) { return TestNinjaImportedDeps(logger, testRootDir, 6); }
}
#endif
