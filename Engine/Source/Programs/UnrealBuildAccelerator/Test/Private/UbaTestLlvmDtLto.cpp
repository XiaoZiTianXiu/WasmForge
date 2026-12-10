// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaTest.h"
#include "UbaConfig.h"
#include "UbaDirectoryIterator.h"
#include "UbaLlvmDtLto.h"
#include "UbaProcessUtils.h"
#include "UbaFileAccessor.h"
#include "UbaScheduler.h"
#include "UbaSessionServer.h"

#if PLATFORM_WINDOWS
#include <shellapi.h>
#include "UbaProcess.h"
#pragma comment(lib, "shell32.lib")
#endif

UBA_DEFINE_TEST_GROUP(LlvmDtLto, 145)

namespace uba
{
#if PLATFORM_WINDOWS
	// Keep in sync with the mock inputs written by UbaTestAppLlvmDtLto.cpp.
	constexpr u32 DtltoInputSize = 64 * 1024;
	struct DtltoIndex
	{
		wchar_t module[1024];
		wchar_t import[1024];
	};

	static void AppendDtLtoJsonString(TString& json, const tchar* value)
	{
		json += '"';
		for (; *value; ++value)
		{
			if (*value == '\\' || *value == '"')
				json += '\\';
			json += *value;
		}
		json += '"';
	}

	static bool WaitForDtLtoTestProcess(LoggerWithWriter& logger, const ProcessHandle& process)
	{
		CHECK_TRUE(process.IsValid());
		CHECK_TRUE(process.WaitForExit(~0u));
		if (process.GetExitCode() == 0)
			return true;
		for (auto& line : process.GetLogLines())
			logger.Error(line.text.c_str());
		return logger.Error(TC("DTLTO test process failed (%u): %s"), process.GetExitCode(), process.GetStartInfo().arguments);
	}

	static bool RunDtLtoOverlayTest(LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction& runBackend, uintptr_t remote)
	{
		StringBuffer<> app;
		GetTestAppPath(logger, app);
		Vector<TString> registered;
		auto cleanup = MakeGuard([&]()
			{
				for (auto& file : registered)
					session.DeleteVirtualFile(file.c_str(), false);
			});
		bool distributed = false;
		session.RegisterCustomService([&](Process& producer, const void* recv, u32 recvSize, void* send, u32 sendCapacity)
			{
				auto distribute = [&]() -> bool
					{
						CHECK_TRUE(!distributed && recvSize >= sizeof(tchar) && recvSize % sizeof(tchar) == 0);
						TString temp((const tchar*)recv, recvSize / sizeof(tchar));
						CHECK_TRUE(temp.back() == 0);
						temp.resize(temp.size() - 1);
						CHECK_TRUE(temp == static_cast<ProcessImpl&>(producer).m_shared.m_tempPath);
						CHECK_TRUE(ToView(temp).StartsWith(session.GetTempPath()));
						u32 mainSize = session.GetDirectoryTableSize(nullptr).main;
						// Register content independently of visibility. The logical paths deliberately do
						// not exist on disk, so even a loopback helper must use the virtual-file mapping.
						for (u32 i = 0; i != 5; ++i)
						{
							u32 index = i < 3 ? i : i - 3;
							const tchar* suffix = i < 3 ? TC(".obj") : TC(".thinlto.bc");
							StringBuffer<> source(temp), logical(temp);
							source.Append(TCV("dtlto-source")).AppendValue(index).Append(suffix);
							logical.Append(TCV("dtlto-module")).AppendValue(index).Append(suffix);
							CHECK_TRUE(GetFileAttributesW(logical.data) == INVALID_FILE_ATTRIBUTES);
							u64 expectedSize = i < 3 ? DtltoInputSize : sizeof(DtltoIndex);
							CHECK_TRUE(session.RegisterVirtualFile(logical.data, source.data, 0, expectedSize, false));
							registered.emplace_back(logical.data);
						}
						CHECK_TRUE(session.GetDirectoryTableSize(nullptr).main == mainSize);
						auto start = [&](const tchar* mode, u32 job, const tchar* overlay)
							{
								TString args(mode);
								AppendLlvmDtLtoArgument(args, temp.c_str(), temp.size());
								args += job ? TC(" 1 ") : TC(" 0 ");
								args += remote ? TC("remote") : TC("local");
								ProcessStartInfo si;
								si.application = app.data;
								si.workingDir = workingDir;
								si.arguments = args.c_str();
								si.overlayFiles = overlay;
								return runBackend(si);
							};
						CHECK_TRUE(WaitForDtLtoTestProcess(logger, start(TC("-dtltoHidden"), 0, TC(""))));
						ProcessHandle backends[2];
						auto join = MakeGuard([&]()
							{
								for (auto& backend : backends)
									if (backend.IsValid() && !backend.HasExited())
									{
										backend.Cancel();
										backend.WaitForExit(~0u);
									}
							});
						for (u32 i = 0; i != 2; ++i)
						{
							// Each job sees its own module/index and the shared import, but not its sibling's module.
							StringBuffer<> overlay;
							overlay.Append(registered[i]).Append(';').Append(registered[2]).Append(';').Append(registered[i + 3]);
							backends[i] = start(TC("-dtltoBackend"), i, overlay.data);
						}
						for (auto& backend : backends)
						{
							CHECK_TRUE(WaitForDtLtoTestProcess(logger, backend));
							CHECK_TRUE(backend.IsRemote() == bool(remote));
						}
						CHECK_TRUE(WaitForDtLtoTestProcess(logger, start(TC("-dtltoHidden"), 0, TC(""))));
						MemoryBlock memory(TC("DtLtoMainTable"));
						DirectoryTable mainTable(memory);
						mainTable.Init(session.GetDirectoryTableMemory(), 0, session.GetDirectoryTableSize(nullptr).main);
						for (auto& file : registered)
							CHECK_TRUE(mainTable.EntryExists(ToView(file)) != DirectoryTable::Exists_Yes);
						return true;
					};
				distributed = distribute();
				if (!sendCapacity)
					return 0u;
				*(u8*)send = distributed ? 1 : 0;
				return 1u;
			});
		auto resetService = MakeGuard([&]() { session.RegisterCustomService({}); });
		ProcessStartInfo linker;
		linker.application = app.data;
		linker.workingDir = workingDir;
		linker.arguments = TC("-dtltoLinker");
		CHECK_TRUE(WaitForDtLtoTestProcess(logger, session.RunProcess(linker)));
		CHECK_TRUE(distributed);
		return true;
	}

	static bool RunDtLtoVfsModuleIdentityTest(LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t remote)
	{
		StringBuffer<> app;
		GetTestAppPath(logger, app);
		StringBuffer<> localRoot(workingDir);
		localRoot.Resize(localRoot.count - 1);
		StackBinaryWriter<4096> roots;
		roots.WriteByte(0);
		roots.WriteString(TC("Z:/UEVFS/Lyra"));
		roots.WriteString(localRoot);
		RootsHandle rootsHandle = session.RegisterRoots(roots.GetData(), roots.GetPosition());
		CHECK_TRUE(rootsHandle);

		// ThinLTO indexes refer to modules by their exact input path, even when a physical alias opens the same file.
		DtltoIndex index {};
		wcscpy_s(index.module, L"Z:/UEVFS/Lyra/module.obj");
		wcscpy_s(index.import, L"Z:/UEVFS/Lyra/import.obj");
		StringBuffer<> indexPath(workingDir);
		indexPath.Append(TCV("module.thinlto.bc"));
		FileAccessor indexFile(logger, indexPath.data);
		CHECK_TRUE(indexFile.CreateWrite() && indexFile.Write(&index, sizeof(index)) && indexFile.Close());
		for (u32 i : {0u, 2u})
		{
			StringBuffer<> path(workingDir);
			path.Append(i ? TC("import.obj") : TC("module.obj"));
			Vector<char> data(DtltoInputSize, char('A' + i));
			FileAccessor file(logger, path.data);
			CHECK_TRUE(file.CreateWrite() && file.Write(data.data(), data.size()) && file.Close());
		}

		TString json = TC("{\"common\":{\"args\":[");
		AppendDtLtoJsonString(json, app.data);
		json += TC(",\"-dtltoModuleIdentity\",\"-fthinlto-index=Z:/UEVFS/Lyra/module.thinlto.bc\"]},\"jobs\":[{\"args\":[\"Z:/UEVFS/Lyra/module.obj\",\"-o\",\"Z:/UEVFS/Lyra/backend.obj\",");
		AppendDtLtoJsonString(json, remote ? TC("remote") : TC("local"));
		json += TC("]}]}");
		Vector<char> utf8;
		utf8.resize(WideCharToMultiByte(CP_UTF8, 0, json.c_str(), int(json.size()), nullptr, 0, nullptr, nullptr));
		CHECK_TRUE(WideCharToMultiByte(CP_UTF8, 0, json.c_str(), int(json.size()), utf8.data(), int(utf8.size()), nullptr, nullptr));
		StringBuffer<> filename(workingDir);
		filename.Append(TCV("identity.json"));
		FileAccessor manifest(logger, filename.data);
		CHECK_TRUE(manifest.CreateWrite() && manifest.Write(utf8.data(), utf8.size()) && manifest.Close());

		SchedulerCreateInfo info(session);
		info.maxLocalProcessors = remote ? 0 : 1;
		info.forceRemote = remote != 0;
		Scheduler scheduler(info);
		scheduler.Start();
		auto stop = MakeGuard([&]() { scheduler.Stop(); });
		CHECK_TRUE(RunLlvmDtLtoJobs(scheduler, TC("Z:/UEVFS/Lyra/identity.json"), TC("Z:/UEVFS/Lyra/"), TC("DTLTO module identity"), rootsHandle));
		u32 succeeded, failed, skipped;
		scheduler.GetResults(succeeded, failed, skipped);
		CHECK_TRUE(succeeded == 1 && failed == 0 && skipped == 0);
		StringBuffer<> outputPath(workingDir);
		outputPath.Append(TCV("backend.obj"));
		FileAccessor output(logger, outputPath.data);
		CHECK_TRUE(output.OpenMemoryRead());
		CHECK_TRUE(output.GetSize() == 2 && memcmp(output.GetData(), "AC", 2) == 0);
		return true;
	}

	static bool RunDtLtoManifestTest(LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t remote)
	{
		StringBuffer<> app;
		GetTestAppPath(logger, app);
		SchedulerCreateInfo info(session);
		info.maxLocalProcessors = 2;
		info.forceRemote = remote != 0;
		Scheduler scheduler(info);
		scheduler.Start();
		auto stop = MakeGuard([&]() { scheduler.Stop(); });
		bool distributed = false;
		session.RegisterCustomService([&](Process& producer, const void* recv, u32 recvSize, void* send, u32 sendCapacity)
			{
				auto distribute = [&]() -> bool
					{
						CHECK_TRUE(recvSize >= sizeof(tchar) && recvSize % sizeof(tchar) == 0);
						TString temp((const tchar*)recv, recvSize / sizeof(tchar) - 1);
						CHECK_TRUE(temp == static_cast<ProcessImpl&>(producer).m_shared.m_tempPath);
						TString files[5];
						for (u32 i = 0; i != 5; ++i)
						{
							StringBuffer<> path(temp);
							path.Append(TCV("dtlto-module")).AppendValue(i < 3 ? i : i - 3).Append(i < 3 ? TC(".obj") : TC(".thinlto.bc"));
							files[i] = path.data;
						}
						// Match LLVM's schema, including a common import and duplicate input references.
						// All files are still owned by the suspended linker; no test-side registration occurs.
						TString json = TC("{\"common\":{\"args\":[");
						AppendDtLtoJsonString(json, app.data);
						json += TC(",\"-dtltoBackend\",");
						AppendDtLtoJsonString(json, temp.c_str());
						json += TC("],\"inputs\":[");
						AppendDtLtoJsonString(json, files[2].c_str());
						json += TC("]},\"jobs\":[");
						for (u32 i = 0; i != 2; ++i)
						{
							if (i)
								json += ',';
							json += TC("{\"inputs\":[");
							AppendDtLtoJsonString(json, files[i].c_str());
							json += ',';
							AppendDtLtoJsonString(json, files[i + 3].c_str());
							json += ',';
							AppendDtLtoJsonString(json, files[2].c_str());
							json += TC("],\"args\":[");
							AppendDtLtoJsonString(json, i ? TC("1") : TC("0"));
							json += ',';
							AppendDtLtoJsonString(json, remote ? TC("remote") : TC("local"));
							json += TC("]}");
						}
						json += TC("]}");
						Vector<char> utf8;
						utf8.resize(WideCharToMultiByte(CP_UTF8, 0, json.c_str(), int(json.size()), nullptr, 0, nullptr, nullptr));
						CHECK_TRUE(WideCharToMultiByte(CP_UTF8, 0, json.c_str(), int(json.size()), utf8.data(), int(utf8.size()), nullptr, nullptr));
						StringBuffer<> filename(workingDir);
						filename.Append(TCV("dtlto.dist-file.json"));
						FileAccessor manifest(logger, filename.data);
						CHECK_TRUE(manifest.CreateWrite());
						CHECK_TRUE(manifest.Write(utf8.data(), utf8.size()));
						CHECK_TRUE(manifest.Close());
						// Reusing the manifest also verifies temporary registrations are released after the jobs finish.
						for (u32 run = 0; run != 2; ++run)
							CHECK_TRUE(RunLlvmDtLto(session, static_cast<ProcessImpl&>(producer), filename.data, workingDir));
						u32 succeeded, failed, skipped;
						scheduler.GetResults(succeeded, failed, skipped);
						CHECK_TRUE(succeeded == 4 && failed == 0 && skipped == 0);
						MemoryBlock memory(TC("DtLtoManifestMain"));
						DirectoryTable mainTable(memory);
						mainTable.Init(session.GetDirectoryTableMemory(), 0, session.GetDirectoryTableSize(nullptr).main);
						for (auto& file : files)
							CHECK_TRUE(mainTable.EntryExists(ToView(file)) != DirectoryTable::Exists_Yes);
						return true;
					};
				distributed = distribute();
				if (!sendCapacity)
					return 0u;
				*(u8*)send = distributed ? 1 : 0;
				return 1u;
			});
		auto resetService = MakeGuard([&]() { session.RegisterCustomService({}); });
		ProcessStartInfo linker;
		linker.application = app.data;
		linker.workingDir = workingDir;
		linker.arguments = TC("-dtltoLinkerJobs");
#if UBA_DEBUG
		StringBuffer<> linkerLog(workingDir);
		linkerLog.EnsureEndsWithSlash().Append(TCV("dtlto-linker.log"));
		if (!remote)
			linker.logFile = linkerLog.data;
#endif
		CHECK_TRUE(WaitForDtLtoTestProcess(logger, session.RunProcess(linker)));
#if UBA_DEBUG
		if (!remote)
		{
			// Both submissions by the same linker must produce distinct, nonempty backend logs.
			u32 logCount = 0;
			CHECK_TRUE(TraverseDir(logger, ToView(workingDir), [&](const DirectoryEntry& entry)
				{
					if (ToView(entry.name).StartsWith(TCV("dtlto-linker_DTLTO")) && entry.size)
						++logCount;
				}, true));
			CHECK_TRUE(logCount == 4);
		}
#endif
		return distributed;
	}
#endif

	UBA_TEST_IF(LlvmDtLto, VfsModuleIdentity, IsWindows)
	{
#if PLATFORM_WINDOWS
		return RunLocal(logger, testRootDir, RunDtLtoVfsModuleIdentityTest);
#else
		return true;
#endif
	}

	UBA_TEST_IF(LlvmDtLto, VfsModuleIdentityRemote, IsWindows)
	{
#if PLATFORM_WINDOWS
		return RunRemote(logger, testRootDir, Config(), RunDtLtoVfsModuleIdentityTest, 1);
#else
		return true;
#endif
	}

	UBA_TEST_IF(LlvmDtLto, ManifestOverlayInputs, IsWindows)
	{
#if PLATFORM_WINDOWS
		return RunLocal(logger, testRootDir, RunDtLtoManifestTest);
#else
		return true;
#endif
	}

	UBA_TEST_IF(LlvmDtLto, ManifestOverlayInputsRemote, IsWindows)
	{
#if PLATFORM_WINDOWS
		return RunRemote(logger, testRootDir, Config(), RunDtLtoManifestTest, 1);
#else
		return true;
#endif
	}

	UBA_TEST_IF(LlvmDtLto, OverlayInputs, IsWindows)
	{
#if PLATFORM_WINDOWS
		return RunLocal(logger, testRootDir, RunDtLtoOverlayTest);
#else
		return true;
#endif
	}

	UBA_TEST_IF(LlvmDtLto, OverlayInputsRemote, IsWindows)
	{
#if PLATFORM_WINDOWS
		return RunRemote(logger, testRootDir, Config(), RunDtLtoOverlayTest, 1);
#else
		return true;
#endif
	}

	UBA_TEST_IF(LlvmDtLto, DistributorResult, IsWindows)
	{
#if PLATFORM_WINDOWS
		return RunLocal(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
			{
				StringBuffer<> app;
				GetTestAppPath(logger, app);
				SchedulerCreateInfo info(session);
				info.forceNative = true;
				info.maxLocalProcessors = 2;
				Scheduler scheduler(info);
				scheduler.Start();
				auto stop = MakeGuard([&]() { scheduler.Stop(); });
				// UbaCli is intercepted when the mock linker calls CreateProcess; no actual CLI is needed.
				StringBuffer<> distributor(workingDir);
				distributor.EnsureEndsWithSlash().Append(TCV("UbaCli.exe"));
				for (u32 result : {0u, 7u, 8u, 9u, 10u, 11u, 12u})
				{
					TString json = TC("{\"common\":{\"args\":[");
					AppendDtLtoJsonString(json, app.data);
					json += TC(",\"-dtltoBackendResult\"]},\"jobs\":[{\"args\":[\"");
					json += StringBuffer<>().AppendValue(result).data;
					json += TC("\"]}]}");
					if (result == 9)
						json = TC("{"); // Setup failures must also reach the linker.
					Vector<char> utf8;
					utf8.resize(WideCharToMultiByte(CP_UTF8, 0, json.c_str(), int(json.size()), nullptr, 0, nullptr, nullptr));
					CHECK_TRUE(WideCharToMultiByte(CP_UTF8, 0, json.c_str(), int(json.size()), utf8.data(), int(utf8.size()), nullptr, nullptr));
					StringBuffer<> filename(workingDir);
					filename.EnsureEndsWithSlash().Append(TCV("result-")).AppendValue(result).Append(TCV(".json"));
					FileAccessor manifest(logger, filename.data);
					CHECK_TRUE(manifest.CreateWrite() && manifest.Write(utf8.data(), utf8.size()) && manifest.Close());
					TString args = TC("-dtltoDistributor");
					CHECK_TRUE(AppendLlvmDtLtoArgument(args, distributor.data, distributor.count));
					CHECK_TRUE(AppendLlvmDtLtoArgument(args, filename.data, filename.count));
					ProcessStartInfo si;
					si.application = app.data;
					si.workingDir = workingDir;
					si.arguments = args.c_str();
					ProcessHandle linker = session.RunProcess(si);
					CHECK_TRUE(linker.IsValid() && linker.WaitForExit(~0u));
					const bool backendFailed = result != 0 && result < 10;
					CHECK_TRUE(linker.GetExitCode() == (backendFailed ? 1u : 0u));
					const tchar* expected = result == 7 ? TC("DTLTO test backend error")
						: result == 8 ? TC("LLVM DTLTO backend failed (exit code 8") : TC("Failed to parse distributor job file");
					bool foundError = false;
					bool foundWarning = false;
					bool foundNote = false;
					bool foundSoftError = false;
					bool softErrorAsError = false;
					for (const auto& line : linker.GetLogLines())
					{
						if (line.type == LogEntryType_Error && Contains(line.text.c_str(), expected))
							foundError = true;
						if (line.type == LogEntryType_Warning && Contains(line.text.c_str(), TC("DTLTO test backend warning")))
							foundWarning = true;
						if (line.type == LogEntryType_Info && Contains(line.text.c_str(), TC("DTLTO test backend note")))
							foundNote = true;
						if (Contains(line.text.c_str(), TC("DTLTO test backend error on success")))
						{
							foundSoftError |= line.type == LogEntryType_Warning;
							softErrorAsError |= line.type == LogEntryType_Error;
						}
					}
					CHECK_TRUE(foundError == backendFailed);
					CHECK_TRUE(foundWarning == (result == 10));
					CHECK_TRUE(foundNote == (result == 11));
					CHECK_TRUE(foundSoftError == (result == 12));
					CHECK_TRUE(!softErrorAsError);
				}
				return true;
			});
#else
		return true;
#endif
	}

	UBA_TEST_IF(LlvmDtLto, CancelledOutput, IsWindows)
	{
#if PLATFORM_WINDOWS
		struct CancellationLogWriter : LogWriter
		{
			LogWriter& writer;
			Atomic<u32> processMessages = 0;
			CancellationLogWriter(LogWriter& w) : writer(w) {}
			void BeginScope() override { writer.BeginScope(); }
			void EndScope() override { writer.EndScope(); }
			void Log(LogEntryType type, const tchar* str, u32 len, const tchar* prefix, u32 prefixLen) override
			{
				StringView line(str, len);
				if (line.Contains(TC("DTLTO cancellation probe")) || line.Contains(TC("LLVM DTLTO backend failed")) || line.Equals(TCV("Skipped")))
					++processMessages;
				writer.Log(type, str, len, prefix, prefixLen);
			}
		} writer(logger.m_writer);
		LoggerWithWriter testLogger(writer);
		CHECK_TRUE(RunLocal(testLogger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
			{
				StringBuffer<> app;
				GetTestAppPath(logger, app);
				SchedulerCreateInfo info(session);
				info.maxLocalProcessors = 1;
				Scheduler scheduler(info);
				scheduler.Start();
				auto stop = MakeGuard([&]() { scheduler.Stop(); });
				Atomic<bool> cancelled = false;
				session.RegisterCustomService([&](Process&, const void*, u32, void*, u32)
					{
						// The first backend has emitted output. Cancel it, the waiting linker, and queued jobs.
						cancelled = true;
						scheduler.Cancel();
						return 0u;
					});
				auto resetService = MakeGuard([&]() { session.RegisterCustomService({}); });
				TString json = TC("{\"common\":{\"args\":[");
				AppendDtLtoJsonString(json, app.data);
				json += TC(",\"-dtltoCancel\"]},\"jobs\":[");
				for (u32 i = 0; i != 16; ++i)
					json += i ? TC(",{\"args\":[]}") : TC("{\"args\":[]}");
				json += TC("]}");
				Vector<char> utf8;
				utf8.resize(WideCharToMultiByte(CP_UTF8, 0, json.c_str(), int(json.size()), nullptr, 0, nullptr, nullptr));
				CHECK_TRUE(WideCharToMultiByte(CP_UTF8, 0, json.c_str(), int(json.size()), utf8.data(), int(utf8.size()), nullptr, nullptr));
				StringBuffer<> filename(workingDir);
				filename.EnsureEndsWithSlash().Append(TCV("cancel.json"));
				FileAccessor manifest(logger, filename.data);
				CHECK_TRUE(manifest.CreateWrite() && manifest.Write(utf8.data(), utf8.size()) && manifest.Close());
				StringBuffer<> distributor(workingDir);
				distributor.EnsureEndsWithSlash().Append(TCV("UbaCli.exe"));
				TString args = TC("-dtltoDistributor");
				CHECK_TRUE(AppendLlvmDtLtoArgument(args, distributor.data, distributor.count));
				CHECK_TRUE(AppendLlvmDtLtoArgument(args, filename.data, filename.count));
				ProcessStartInfo si;
				si.application = app.data;
				si.workingDir = workingDir;
				si.arguments = args.c_str();
				ProcessHandle linker = session.RunProcess(si);
				CHECK_TRUE(linker.IsValid() && linker.WaitForExit(~0u));
				CHECK_TRUE(cancelled && linker.GetExitCode() == ProcessCancelExitCode);
				u32 succeeded, failed, skipped;
				scheduler.GetResults(succeeded, failed, skipped);
				CHECK_TRUE(succeeded == 0 && failed + skipped == 16 && skipped != 0);
				return true;
			}));
		CHECK_TRUE(writer.processMessages == 0);
#endif
		return true;
	}

	UBA_TEST(LlvmDtLto, RunJobs)
	{
		return RunLocal(logger, testRootDir, [](LoggerWithWriter& logger, SessionServer& session, const tchar* workingDir, const RunProcessFunction&, uintptr_t)
			{
				SchedulerCreateInfo info(session);
				info.forceNative = true;
				info.maxLocalProcessors = 4;
				Scheduler scheduler(info);
				scheduler.Start();
				auto stop = MakeGuard([&]() { scheduler.Stop(); });
				StringBuffer<> filename(workingDir);
				filename.EnsureEndsWithSlash().Append(TCV("dtlto.json"));
				for (bool fail : {false, true})
				{
#if PLATFORM_WINDOWS
					const char* json = fail
						? R"({"common":{"args":["C:/Windows/System32/cmd.exe","/d","/c","exit"]},"jobs":[{"args":["0"]},{"args":["7"]}]})"
						: R"({"common":{"args":["C:/Windows/System32/cmd.exe","/d","/c","exit"]},"jobs":[{"args":["0"]},{"args":["0"]}]})";
#else
					const char* json = fail
						? R"({"common":{"args":["/bin/sh","-c"]},"jobs":[{"args":["exit 0"]},{"args":["exit 7"]}]})"
						: R"({"common":{"args":["/bin/sh","-c"]},"jobs":[{"args":["exit 0"]},{"args":["exit 0"]}]})";
#endif
					FileAccessor file(logger, filename.data);
					CHECK_TRUE(file.CreateMemoryWrite(false, DefaultAttributes(), strlen(json)));
					memcpy(file.GetData(), json, strlen(json));
					CHECK_TRUE(file.Close());
					CHECK_TRUE(RunLlvmDtLtoJobs(scheduler, filename.data, workingDir, TC("DTLTO test"), 0) == !fail);
				}
				u32 succeeded, failed, skipped;
				scheduler.GetResults(succeeded, failed, skipped);
				CHECK_TRUE(succeeded == 3 && failed == 1 && skipped == 0);
				return true;
			}, 0, false);
	}

	UBA_TEST(LlvmDtLto, JsonStructure)
	{
		const char* invalid[] = {
			R"({"common":{"args":["clang" "-c"]}})",
			R"({"common":{"args":["clang",17]}})",
			R"({"common":{"args":["clang"]},"jobs":[{"args":{}}]})",
			R"({"command":""})",
			R"({"common":{"args":["clang"]}} trailing)",
		};
		for (const char* json : invalid)
		{
			Vector<LlvmDtLtoCommand> commands;
			Vector<TString> common;
			Vector<Vector<TString>> jobs;
			CHECK_TRUE(!ParseLlvmDtLtoJson(json, strlen(json), commands, common, jobs));
		}
		const char reordered[] = R"({"jobs":[{"args":["input.bc"]}],"common":{"args":["clang","-c"]},"metadata":{"args":["ignored"]}})";
		Vector<LlvmDtLtoCommand> commands;
		Vector<TString> common;
		Vector<Vector<TString>> jobs;
		CHECK_TRUE(ParseLlvmDtLtoJson(reordered, sizeof(reordered) - 1, commands, common, jobs));
		CHECK_TRUE(commands.empty() && common.size() == 2 && jobs.size() == 1 && jobs[0].size() == 1);
		return true;
	}

	UBA_TEST(LlvmDtLto, JsonInputs)
	{
		const char json[] = R"({"jobs":[{"inputs":["module.obj","index.bc"],"args":["module.obj"]},{"args":["other.obj"]}],"common":{"inputs":["import.obj"],"args":["clang","-c"]}})";
		Vector<LlvmDtLtoCommand> commands;
		Vector<TString> common;
		Vector<Vector<TString>> jobs;
		LlvmDtLtoInputs inputs;
		CHECK_TRUE(ParseLlvmDtLtoJson(json, sizeof(json) - 1, commands, common, jobs, &inputs));
		CHECK_TRUE(inputs.common.size() == 1 && inputs.common[0] == TC("import.obj"));
		CHECK_TRUE(inputs.jobs.size() == 2 && inputs.jobs[0].size() == 2 && inputs.jobs[1].empty());
		CHECK_TRUE(inputs.jobs[0][0] == TC("module.obj") && inputs.jobs[0][1] == TC("index.bc"));
		for (const char* invalid : {
			R"({"common":{"inputs":{},"args":["clang"]}})",
			R"({"common":{"inputs":[],"inputs":[],"args":["clang"]}})",
			R"({"jobs":[{"args":["x"],"inputs":[12]}]})",
			R"({"jobs":[{"args":["x"],"inputs":[],"inputs":[]}]})" })
			CHECK_TRUE(!ParseLlvmDtLtoJson(invalid, strlen(invalid), commands, common, jobs, &inputs));
		return true;
	}

	UBA_TEST(LlvmDtLto, JsonArguments)
	{
		// Upstream DTLTO layout with every json escape the linker's writer can produce
		const char dtlto[] = R"({
			"common": { "linker_output": "t.exe", "args": ["C:\\tools\\clang-cl.exe", "-c", "-D\"quoted\"", "tab\there", "nl\nx", "e\u00e9", "s\/x", "pair\ud83d\ude00"], "inputs": [] },
			"jobs": [
				{ "args": ["a.obj", "-fthinlto-index=a.thinlto.bc", "-o", "a.native.o"], "inputs": ["a.obj"], "outputs": ["a.native.o"] },
				{ "args": ["dir with space\\b.obj", "-o", "b.native.o"], "inputs": [], "outputs": [] }
			]
		})";
		Vector<LlvmDtLtoCommand> commands;
		Vector<TString> common;
		Vector<Vector<TString>> jobs;
		CHECK_TRUEF(ParseLlvmDtLtoJson(dtlto, sizeof(dtlto) - 1, commands, common, jobs), TC("ParseLlvmDtLtoJson failed on dtlto json"));
		CHECK_TRUEF(commands.empty(), TC("dtlto json produced %llu command entries"), u64(commands.size()));
		CHECK_TRUEF(common.size() == 8, TC("dtlto common args: %llu"), u64(common.size()));
		CHECK_TRUEF(Equals(common[0].c_str(), TC("C:\\tools\\clang-cl.exe")), TC("common[0]: %s"), common[0].c_str());
		CHECK_TRUEF(Equals(common[2].c_str(), TC("-D\"quoted\"")), TC("common[2]: %s"), common[2].c_str());
		CHECK_TRUEF(Equals(common[3].c_str(), TC("tab\there")), TC("common[3]: %s"), common[3].c_str());
		CHECK_TRUEF(Equals(common[4].c_str(), TC("nl\nx")), TC("common[4]: %s"), common[4].c_str());
#if PLATFORM_WINDOWS
		CHECK_TRUEF(common[5].size() == 2 && common[5][0] == 'e' && u16(common[5][1]) == 0xE9, TC("common[5] escape decode (utf-16)"));
#else
		CHECK_TRUEF(common[5].size() == 3 && common[5][0] == 'e' && u8(common[5][1]) == 0xC3 && u8(common[5][2]) == 0xA9, TC("common[5] escape decode (utf-8)"));
#endif
		CHECK_TRUEF(Equals(common[6].c_str(), TC("s/x")), TC("common[6]: %s"), common[6].c_str());
		CHECK_TRUEF(common[7].size() == (sizeof(tchar) == 2 ? 6 : 8), TC("common[7] surrogate pair decode: %llu"), u64(common[7].size()));
		CHECK_TRUEF(jobs.size() == 2 && jobs[0].size() == 4 && jobs[1].size() == 3, TC("dtlto jobs shape"));
		CHECK_TRUEF(Equals(jobs[0][1].c_str(), TC("-fthinlto-index=a.thinlto.bc")), TC("jobs[0][1]: %s"), jobs[0][1].c_str());
		CHECK_TRUEF(Equals(jobs[1][0].c_str(), TC("dir with space\\b.obj")), TC("jobs[1][0]: %s"), jobs[1][0].c_str());

		TString escapedUtf8 = common[5];

		// "command" layout: the json string is decoded, tokenized, and the arguments re-quoted for the platform. The
		// application path follows the platform since ParseArguments treats unquoted backslashes as escapes on posix.
#if PLATFORM_WINDOWS
		const char cmd[] = R"({ "commands": [ { "command": "\\\\server\\share\\app.exe -flag \"a b\" value" } ] })";
		const tchar* expectedApp = TC("\\\\server\\share\\app.exe");
		const tchar* expectedArgs = TC("-flag \"a b\" value");
#else
		const char cmd[] = R"({ "commands": [ { "command": "/srv/share/app.exe -flag \"a b\" value" } ] })";
		const tchar* expectedApp = TC("/srv/share/app.exe");
		const tchar* expectedArgs = TC("-flag 'a b' value");
#endif
		CHECK_TRUEF(ParseLlvmDtLtoJson(cmd, sizeof(cmd) - 1, commands, common, jobs), TC("ParseLlvmDtLtoJson failed on command json"));
		CHECK_TRUEF(commands.size() == 1 && common.empty() && jobs.empty(), TC("command json shape"));
		CHECK_TRUEF(Equals(commands[0].application.c_str(), expectedApp), TC("command application: %s"), commands[0].application.c_str());
		CHECK_TRUEF(Equals(commands[0].arguments.c_str(), expectedArgs), TC("command arguments: %s"), commands[0].arguments.c_str());
		CHECK_TRUEF(commands[0].application.size() == TStrlen(expectedApp) && commands[0].arguments.size() == TStrlen(expectedArgs), TC("command strings carry embedded terminators (%llu, %llu)"), u64(commands[0].application.size()), u64(commands[0].arguments.size()));

		// Malformed json is reported, not asserted
		const char bad[] = R"({ "common": { "args": ["unterminated )";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(bad, sizeof(bad) - 1, commands, common, jobs), TC("malformed json accepted"));
		// A job argument equal to a key name is a value, not a key
		const char keyLike[] = R"({ "common": { "args": ["clang"] }, "jobs": [ { "args": ["-o", "command"], "inputs": ["a.obj"] } ] })";
		CHECK_TRUEF(ParseLlvmDtLtoJson(keyLike, sizeof(keyLike) - 1, commands, common, jobs), TC("ParseLlvmDtLtoJson failed on key-like value"));
		CHECK_TRUEF(commands.empty() && common.size() == 1 && jobs.size() == 1 && jobs[0].size() == 2, TC("key-like value changed the parse shape"));
		CHECK_TRUEF(Equals(jobs[0][1].c_str(), TC("command")), TC("key-like value: %s"), jobs[0][1].c_str());

		// Malformed escapes and unbalanced braces are rejected
		const char badEscape[] = R"({ "common": { "args": ["\u12GZ"] } })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(badEscape, sizeof(badEscape) - 1, commands, common, jobs), TC("malformed escape accepted"));
		const char badBraces[] = R"({ "common": { "args": ["x"] } }} {)";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(badBraces, sizeof(badBraces) - 1, commands, common, jobs), TC("unbalanced braces accepted"));
		const char badEscape2[] = R"({ "common": { "args": ["\q"] } })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(badEscape2, sizeof(badEscape2) - 1, commands, common, jobs), TC("unknown escape accepted"));
		const char badBracket[] = R"({ "common": { "args": ["x"] } }])";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(badBracket, sizeof(badBracket) - 1, commands, common, jobs), TC("unbalanced closing bracket accepted"));
		const char openBracket[] = R"({ "common": { "args": ["x" } })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(openBracket, sizeof(openBracket) - 1, commands, common, jobs), TC("unclosed array accepted"));
		// An empty quoted argument in a command string is rejected rather than silently dropped by the tokenizer
		const char emptyArg[] = R"({ "commands": [ { "command": "clang \"\" -o x" } ] })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(emptyArg, sizeof(emptyArg) - 1, commands, common, jobs), TC("empty command argument accepted"));
		const char adjacentQuotes[] = R"({ "commands": [ { "command": "clang \"a\"\"b\" -o x" } ] })";
		CHECK_TRUEF(ParseLlvmDtLtoJson(adjacentQuotes, sizeof(adjacentQuotes) - 1, commands, common, jobs) && commands.size() == 1 && Equals(commands[0].arguments.c_str(), TC("ab -o x")), TC("adjacent quoted parts: %s"), commands.empty() ? TC("(none)") : commands[0].arguments.c_str());
		// Empty quotes inside a quoted argument are content, and newlines are token boundaries
		const char innerEmpty[] = R"({ "commands": [ { "command": "clang \"a \"\" b\" -o x" } ] })";
#if PLATFORM_WINDOWS
		const tchar* innerExpected = TC("\"a  b\" -o x");
#else
		const tchar* innerExpected = TC("'a  b' -o x");
#endif
		CHECK_TRUEF(ParseLlvmDtLtoJson(innerEmpty, sizeof(innerEmpty) - 1, commands, common, jobs) && commands.size() == 1 && Equals(commands[0].arguments.c_str(), innerExpected), TC("inner empty quotes: %s"), commands.empty() ? TC("(rejected)") : commands[0].arguments.c_str());
		const char newlineEmpty[] = R"({ "commands": [ { "command": "clang\n\"\"\n-o x" } ] })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(newlineEmpty, sizeof(newlineEmpty) - 1, commands, common, jobs), TC("newline-delimited empty argument accepted"));
#if PLATFORM_WINDOWS
		// A trailing backslash does not escape the separating space on Windows, so the following empty argument is still empty
		const char backslashEmpty[] = R"({ "commands": [ { "command": "clang C:\\dir\\ \"\" -o x" } ] })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(backslashEmpty, sizeof(backslashEmpty) - 1, commands, common, jobs), TC("empty argument after a trailing backslash accepted"));
#endif
#if !PLATFORM_WINDOWS
		// posix: a backslash keeps a following space in the token but not a tab, so the empty argument after the tab is still empty
		const char tabEmpty[] = R"({ "commands": [ { "command": "clang path\\\t\"\"\t-o x" } ] })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(tabEmpty, sizeof(tabEmpty) - 1, commands, common, jobs), TC("empty argument after backslash-tab accepted"));
		const char spaceKept[] = R"({ "commands": [ { "command": "clang a\\ \"\" -o x" } ] })";
		CHECK_TRUEF(ParseLlvmDtLtoJson(spaceKept, sizeof(spaceKept) - 1, commands, common, jobs) && commands.size() == 1 && Equals(commands[0].arguments.c_str(), TC("'a ' -o x")), TC("backslash-space token: %s"), commands.empty() ? TC("(rejected)") : commands[0].arguments.c_str());
#endif
		// An unterminated quoted argument is rejected rather than dropped by the tokenizer
		const char unterminated[] = R"({ "commands": [ { "command": "clang \"unterminated" } ] })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(unterminated, sizeof(unterminated) - 1, commands, common, jobs), TC("unterminated quoted argument accepted"));
		// An escaped quote outside quotes opens a quoted region in ParseArguments; unterminated, the define is dropped, so reject
		const char escapedQuote[] = R"({ "commands": [ { "command": "clang /DEND=foo\\\"" } ] })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(escapedQuote, sizeof(escapedQuote) - 1, commands, common, jobs), TC("dropped escaped-quote define accepted"));
		// Embedded NULs would truncate arguments at every consumer, so both layouts reject them
		const char nulCommand[] = R"({ "commands": [ { "command": "clang -DFOO\u0000 -o x" } ] })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(nulCommand, sizeof(nulCommand) - 1, commands, common, jobs), TC("NUL in command string accepted"));
		const char nulArg[] = R"({ "common": { "args": ["clang", "-DFOO\u0000"] } })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(nulArg, sizeof(nulArg) - 1, commands, common, jobs), TC("NUL in dtlto argument accepted"));
		// Raw utf-8 is validated: an overlong NUL (C0 80), a truncated sequence and a stray continuation byte are rejected, a valid sequence decodes
		const char overlongNul[] = "{ \"common\": { \"args\": [\"a\xC0\x80" "b\"] } }";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(overlongNul, sizeof(overlongNul) - 1, commands, common, jobs), TC("overlong utf-8 NUL accepted"));
		const char truncatedUtf8[] = "{ \"common\": { \"args\": [\"a\xE2\x82\"] } }";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(truncatedUtf8, sizeof(truncatedUtf8) - 1, commands, common, jobs), TC("truncated utf-8 sequence accepted"));
		const char strayContinuation[] = "{ \"common\": { \"args\": [\"a\x80" "b\"] } }";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(strayContinuation, sizeof(strayContinuation) - 1, commands, common, jobs), TC("stray utf-8 continuation byte accepted"));
		const char rawUtf8[] = "{ \"common\": { \"args\": [\"e\xC3\xA9\"] } }";
		CHECK_TRUEF(ParseLlvmDtLtoJson(rawUtf8, sizeof(rawUtf8) - 1, commands, common, jobs) && common.size() == 1 && common[0] == escapedUtf8, TC("raw utf-8 did not decode like the escape"));
		// Surrogate escapes must form a valid pair
		const char loneHigh[] = R"({ "common": { "args": ["a\ud800x"] } })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(loneHigh, sizeof(loneHigh) - 1, commands, common, jobs), TC("unpaired high surrogate accepted"));
		const char loneLow[] = R"({ "common": { "args": ["a\udc00"] } })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(loneLow, sizeof(loneLow) - 1, commands, common, jobs), TC("isolated low surrogate accepted"));
		const char crossed[] = R"({ "common": { "args": ["x" } ] } })";
		CHECK_TRUEF(!ParseLlvmDtLtoJson(crossed, sizeof(crossed) - 1, commands, common, jobs), TC("crossed nesting accepted"));
		return true;
	}

	UBA_TEST(LlvmDtLto, AppendCommandLineArgument)
	{
		const tchar* cases[] =
		{
			TC("plain"),
			TC("a b"),
			TC("-DSTR=\"a b\""),
			TC("x\"y"),
			TC("C:\\dir with space\\"),
			TC("a\\\\\"b"),
			TC("it's here"),
			TC("tab\there"),
			TC("cr\r"),
			TC("\\\\"),
			TC("trail\\"),
			TC("-fthinlto-index=D:\\out\\x.thinlto.bc"),
			TC("x\\\"y"),
			TC("it's \"a\\b\" 'quoted'"),
			TC("'leading and trailing'"),
#if PLATFORM_WINDOWS
			TC(""),
#endif
		};
		for (const tchar* arg : cases)
		{
			TString cmd;
			AppendLlvmDtLtoArgument(cmd, TC("first"), 5);
			CHECK_TRUEF(AppendLlvmDtLtoArgument(cmd, arg, TStrlen(arg)), TC("Argument %s reported as not representable"), arg);
			AppendLlvmDtLtoArgument(cmd, TC("last"), 4);

			Vector<TString> parsed;
#if PLATFORM_WINDOWS
			int argc = 0;
			LPWSTR* argv = CommandLineToArgvW(cmd.c_str(), &argc);
			for (int j = 0; j != argc; ++j)
				parsed.push_back(TString(argv[j]));
			LocalFree(argv);
#else
			ParseArguments(cmd.c_str(), [&](const tchar* a, u32 len) { parsed.push_back(TString(a, len)); });
#endif
			CHECK_TRUEF(parsed.size() == 3, TC("Argument %s did not round trip: %llu arguments from %s"), arg, u64(parsed.size()), cmd.c_str());
			CHECK_TRUEF(Equals(parsed[1].c_str(), arg), TC("Argument %s round tripped as %s from %s"), arg, parsed[1].c_str(), cmd.c_str());
			CHECK_TRUEF(Equals(parsed[2].c_str(), TC("last")), TC("Argument %s swallowed the next argument: %s"), arg, cmd.c_str());
		}
#if !PLATFORM_WINDOWS
		{
			TString cmd;
			CHECK_TRUEF(!AppendLlvmDtLtoArgument(cmd, TC(""), 0), TC("Empty argument must be reported as not representable"));
		}
#endif
		// ParseArguments strips a trailing carriage return from an unquoted final argument, so the CR case must also be tested last on the line
		{
			TString cmd;
			AppendLlvmDtLtoArgument(cmd, TC("first"), 5);
			AppendLlvmDtLtoArgument(cmd, TC("cr\r"), 3);
			Vector<TString> parsed;
#if PLATFORM_WINDOWS
			int argc = 0;
			LPWSTR* argv = CommandLineToArgvW(cmd.c_str(), &argc);
			for (int j = 0; j != argc; ++j)
				parsed.push_back(TString(argv[j]));
			LocalFree(argv);
#else
			ParseArguments(cmd.c_str(), [&](const tchar* a, u32 len) { parsed.push_back(TString(a, len)); });
#endif
			CHECK_TRUEF(parsed.size() == 2 && Equals(parsed[1].c_str(), TC("cr\r")), TC("Final argument with trailing CR did not round trip: %s"), cmd.c_str());
		}
		return true;
	}

}
