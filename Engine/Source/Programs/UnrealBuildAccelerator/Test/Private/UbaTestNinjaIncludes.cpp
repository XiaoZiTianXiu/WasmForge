// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaFileAccessor.h"
#include "UbaProcess.h"
#include "UbaSessionServer.h"

#if PLATFORM_LINUX
#include <sys/stat.h>

UBA_DEFINE_TEST_GROUP(NinjaIncludes, 175)

namespace uba
{
	UBA_TEST(NinjaIncludes, ParsingAndErrors)
	{
		return RunLocal(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
		{
			StringBuffer<> ninja;
			CHECK_TRUE(GetDirectoryOfCurrentModule(logger, ninja));
			ninja.EnsureEndsWithSlash().Append(TCV("UbaNinja"));
			CHECK_TRUE(FileExists(logger, ninja.data));
			struct Manifest { TString name; TString text; };
			const char* leaf = "rule write\n  command = printf ok > result\nbuild result: write\nbuild all: phony result\n";

			auto check = [&](const TString& name, const Vector<Manifest>& files, bool success = true, bool hasResult = true)
			{
				StringBuffer<> directory(workingDir);
				directory.Append(name).EnsureEndsWithSlash();
				CHECK_TRUE(DirectoryCache().CreateDirectory(logger, directory.data));
				for (const auto& file : files)
					CHECK_TRUE(CreateTestFile(logger, directory, file.name, file.text));

				const char deps[] = "# ninjadeps\n\x04\0\0\0";
				StringBuffer<> depsPath(directory);
				depsPath.Append(TCV(".ninja_deps"));
				struct stat before = {};
				if (!success)
				{
					CHECK_TRUE(CreateTestFile(logger, directory, TCV(".ninja_deps"), StringView(deps, sizeof(deps) - 1)));
					CHECK_TRUE(stat(depsPath.data, &before) == 0);
				}
				const char* modes[] = { "-dry-run", "-stop-on-error", "-clean" };
				for (u32 i = 0; i != (success ? 2u : 3u); ++i)
				{
					StringBuffer<> args(TCV("-C \""));
					args.Append(directory).Append(TCV("\" ")).Append(modes[i]).Append(TCV(" all"));
					ProcessStartInfo info;
					info.application = ninja.data;
					info.arguments = args.data;
					info.workingDir = directory.data;
					ProcessHandle process = session.RunProcess(info, true, false);
					CHECK_TRUE(process.IsValid());
					auto cancel = MakeGuard([&]() { if (!process.HasExited()) { process.Cancel(); process.WaitForExit(30'000); } });
					CHECK_TRUEF(process.WaitForExit(30'000), TC("Ninja case %s %s timed out"), name.c_str(), modes[i]);
					bool falseSuccess = false;
					for (const auto& line : process.GetLogLines())
						falseSuccess |= ToView(line.text).Contains(TCV("Build successful!"));
					if ((process.GetExitCode() == 0) != success || (!success && falseSuccess))
					{
						for (const auto& line : process.GetLogLines())
							logger.Info(TC("%s"), line.text.c_str());
						return logger.Error(TC("Ninja case %s %s exited %u"), name.c_str(), modes[i], process.GetExitCode());
					}
					if (!success)
					{
						FileAccessor data(logger, depsPath.data);
						CHECK_TRUE(data.OpenMemoryRead());
						CHECK_TRUE(data.GetSize() == sizeof(deps) - 1 && !memcmp(data.GetData(), deps, sizeof(deps) - 1));
						struct stat after;
						CHECK_TRUE(stat(depsPath.data, &after) == 0);
						CHECK_TRUE(before.st_mtim.tv_sec == after.st_mtim.tv_sec && before.st_mtim.tv_nsec == after.st_mtim.tv_nsec);
					}
				}
				if (success && hasResult)
				{
					StringBuffer<> result(directory);
					result.Append(TCV("result"));
					FileAccessor data(logger, result.data);
					CHECK_TRUE(data.OpenMemoryRead());
					CHECK_TRUE(data.GetSize() == 2 && !memcmp(data.GetData(), "ok", 2));
				}
				logger.Info(TC("Ninja include case %s passed"), name.c_str());
				return true;
			};

			struct Form { const char* label; const char* path; const char* bindings; const char* target; };
			Form forms[] = {
				{ "literal", "leaf.ninja", "", "leaf.ninja" },
				{ "bare", "$part.ninja", "part = leaf\n", "leaf.ninja" },
				{ "braced", "${part}.ninja", "part = leaf\n", "leaf.ninja" },
				{ "recursive", "$part", "base = leaf\npart = ${base}.ninja\n", "leaf.ninja" },
				{ "escaped", "leaf$ space$$dollar$:colon.ninja", "", "leaf space$dollar:colon.ninja" },
				{ "single-char", "x", "", "x" },
			};
			for (const char* directive : { "include", "subninja" })
			{
				for (const auto& form : forms)
					CHECK_TRUE(check(TString(directive) + "-" + form.label, {
						{ "build.ninja", TString(form.bindings) + directive + " " + form.path + "\n" }, { form.target, leaf } }));
				CHECK_TRUE(check(TString(directive) + "-nested-root", {
					{ "build.ninja", "base = leaf\nsubninja nested/parent.ninja\n" },
					{ "nested/parent.ninja", TString("part = ${base}.ninja\n") + directive + " $part\n" }, { "leaf.ninja", leaf } }));
				TString name = TString(directive) + "-absolute";
				TString target = TString(workingDir) + name + "/leaf.ninja";
				TString escaped;
				for (char c : target) { if (c == '$' || c == ' ' || c == ':') escaped += '$'; escaped += c; }
				CHECK_TRUE(check(name, {
					{ "build.ninja", "part = " + escaped + "\n" + directive + " $part\n" }, { "leaf.ninja", leaf } }));
			}
			CHECK_TRUE(check("shared-scope", {
				{ "build.ninja", "include vars.ninja\nsubninja $part\n" }, { "vars.ninja", "part = leaf.ninja\n" }, { "leaf.ninja", leaf } }));

			CHECK_TRUE(check("root-reassignment", {
				{ "build.ninja", "part = leaf.ninja\nsubninja child.ninja\npart = missing.ninja\n" },
				{ "child.ninja", "include $part\n" }, { "leaf.ninja", leaf } }));
			CHECK_TRUE(check("parent-reassignment", {
				{ "build.ninja", "subninja parent.ninja\n" },
				{ "parent.ninja", "part = leaf.ninja\nsubninja child.ninja\npart = missing.ninja\n" },
				{ "child.ninja", "include $part\n" }, { "leaf.ninja", leaf } }));
			CHECK_TRUE(check("caller-reassignment", {
				{ "build.ninja", "part = leaf.ninja\ninclude container.ninja\npart = missing.ninja\n" },
				{ "container.ninja", "subninja child.ninja\n" },
				{ "child.ninja", "include $part\n" }, { "leaf.ninja", leaf } }));
			CHECK_TRUE(check("include-reassignment", {
				{ "build.ninja", "part = leaf.ninja\nsubninja child.ninja\ninclude later.ninja\n" },
				{ "later.ninja", "part = missing.ninja\n" },
				{ "child.ninja", "include $part\n" }, { "leaf.ninja", leaf } }));
			CHECK_TRUE(check("nested-caller-reassignment", {
				{ "build.ninja", "subninja parent.ninja\n" },
				{ "parent.ninja", "part = leaf.ninja\ninclude container.ninja\npart = missing.ninja\n" },
				{ "container.ninja", "subninja child.ninja\n" },
				{ "child.ninja", "include $part\n" }, { "leaf.ninja", leaf } }));
			CHECK_TRUE(check("command-still-late-bound", {
				{ "build.ninja", "value = old\nsubninja child.ninja\nvalue = ok\n" },
				{ "child.ninja", "rule write\n  command = printf $value > result\nbuild result: write\nbuild all: phony result\n" } }));
			CHECK_TRUE(check("future-binding-not-visible", {
				{ "build.ninja", "subninja child.ninja\npart = leaf.ninja\n" },
				{ "child.ninja", "include $part\n" }, { "leaf.ninja", leaf } }, false));

			Vector<Manifest> parallel;
			TString root, outputs;
			for (u32 i = 0; i != 64; ++i)
			{
				StringBuffer<16> number;
				number.AppendValue(i);
				TString n = number.ToString();
				root += "subninja scope" + n + ".ninja\n";
				outputs += " out" + n;
				parallel.push_back({ "scope" + n + ".ninja", "part = leaf" + n + "\nsubninja $part.ninja\n" });
				parallel.push_back({ "leaf" + n + ".ninja", "build out" + n + ": phony\n" });
			}
			parallel.push_back({ "build.ninja", root + "build all: phony" + outputs + "\n" });
			CHECK_TRUE(check("parallel-scopes", parallel, true, false));

			for (const char* directive : { "include", "subninja" })
			{
				CHECK_TRUE(check(TString("missing-") + directive, { { "build.ninja", TString(directive) + " missing.ninja\n" } }, false));
				CHECK_TRUE(check(TString("empty-") + directive, { { "build.ninja", TString(directive) + " $undefined\n" } }, false));
			}
			CHECK_TRUE(check("nested-missing", {
				{ "build.ninja", "subninja parent.ninja\n" }, { "parent.ninja", "subninja missing.ninja\n" } }, false));
			CHECK_TRUE(check("parent-fails", {
				{ "build.ninja", "part = leaf.ninja\nsubninja parent.ninja\n" },
				{ "parent.ninja", "subninja child.ninja\ninclude missing.ninja\n" },
				{ "child.ninja", "include $part\n" }, { "leaf.ninja", leaf } }, false));
			TString missing;
			for (u32 i = 0; i != 96; ++i)
			{
				StringBuffer<16> number;
				number.AppendValue(i);
				missing += "subninja missing" + number.ToString() + ".ninja\n";
			}
			CHECK_TRUE(check("many-missing", { { "build.ninja", missing } }, false));
			return true;
		});
	}
}
#endif
