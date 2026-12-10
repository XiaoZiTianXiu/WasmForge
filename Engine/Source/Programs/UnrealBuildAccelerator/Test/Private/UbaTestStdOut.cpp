// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaNetworkBackendTcp.h"
#include "UbaApplicationRules.h"
#include "UbaProcessStartInfo.h"
#include "UbaSessionServer.h"
#include "UbaStorageServer.h"
#include "UbaTest.h"

#if PLATFORM_WINDOWS
UBA_DEFINE_TEST_GROUP(StdOut, 100)

namespace uba
{
	void GetTestAppPath(LoggerWithWriter& logger, StringBufferBase& out);

	struct ExpectedStdOutLine
	{
		const tchar* text;
		LogEntryType type;
	};

	struct StdOutTestOptions
	{
		bool detour = true;
		bool cancel = false;
		bool holdWriter = false;
		const ApplicationRules* rules = nullptr;
	};

	bool TestStdOut(LoggerWithWriter& logger, const StringBufferBase& testRootDir, bool remote, const tchar* app = nullptr, const tchar* arg = nullptr, const ExpectedStdOutLine* expectedLines = nullptr, u32 expectedLineCount = 0, u32 expectedExitCode = 0, const StdOutTestOptions& options = {})
	{
		bool detour = options.detour;
		bool cancel = options.cancel;
		LogWriter& logWriter = logger.m_writer;
		NetworkBackendTcp networkBackend(logWriter);

		bool ctorSuccess = true;
		NetworkServer networkServer(ctorSuccess, { logWriter });

		StringBuffer<> rootDir;
		rootDir.Append(testRootDir).Append(TCV("Uba"));
		CHECK_TRUE(DeleteAllFiles(logger, rootDir.data));

		StorageServerCreateInfo storageServerInfo(networkServer, rootDir.data, logWriter);
		storageServerInfo.casCapacityBytes = 1024ull * 1024 * 1024;
		StorageServer storageServer(storageServerInfo);

		SessionServerCreateInfo sessionServerInfo(storageServer, networkServer, logWriter);
		sessionServerInfo.rootDir = rootDir.data;
		sessionServerInfo.traceEnabled = true;
		//sessionServerInfo.remoteLogEnabled = true;
		SessionServer sessionServer(sessionServerInfo);

		auto sg = MakeGuard([&]() { networkServer.DisconnectClients(); });

		StringBuffer<> workingDir;
		workingDir.Append(testRootDir).Append(TCV("WorkingDir"));
		CHECK_TRUE(DeleteAllFiles(logger, workingDir.data));
		CHECK_TRUE(storageServer.CreateDirectory(workingDir.data));
		CHECK_TRUE(DeleteAllFiles(logger, workingDir.data, false));
		workingDir.EnsureEndsWithSlash();

		CHECK_TRUEF(networkServer.StartListen(networkBackend), TC("Failed to listen"));

		StringBuffer<> testApp;
		if (!app)
		{
			GetTestAppPath(logger, testApp);
			app = testApp.data;
		}
		ExpectedStdOutLine defaultExpectedLine{ TC("rootprocess"), LogEntryType_Info };
		if (!arg)
		{
			arg = TC("-stdout=rootprocess");
			expectedLines = &defaultExpectedLine;
			expectedLineCount = 1;
		}

		ProcessStartInfo pi;
		pi.application = app;
		pi.arguments = arg;
		pi.workingDir = workingDir.data;
		pi.description = TC("StdOutDesc");
		pi.logFile = TC("Log");
		pi.rules = options.rules;

		HANDLE ready = nullptr;
		HANDLE gate = nullptr;
		auto closeReady = MakeGuard([&]()
		{
			if (gate) { SetEvent(gate); CloseHandle(gate); }
			if (ready) CloseHandle(ready);
		});
		StringBuffer<> waitArgs;
		if (cancel || options.holdWriter)
		{
			Guid guid;
			CHECK_TRUE(CreateGuid(guid));
			StringBuffer<> name(TC("Local\\UbaStdOutTest-"));
			name.Append(GuidToString(guid).str);
			ready = CreateEventW(nullptr, TRUE, FALSE, name.data);
			CHECK_TRUE(ready != nullptr);
			waitArgs.Append(options.holdWriter ? TC("-stdout=leave-writer-") : TC("-stdout=wait-")).Append(name);
			name.Append(TC("-gate"));
			gate = CreateEventW(nullptr, TRUE, FALSE, name.data);
			CHECK_TRUE(gate != nullptr);
			pi.arguments = waitArgs.data;
		}
		auto ph = remote ? sessionServer.RunProcessRemote(pi) : sessionServer.RunProcess(pi, true, detour);
		if (cancel)
		{
			CHECK_TRUE(WaitForSingleObject(ready, 5000) == WAIT_OBJECT_0);
			ph.Cancel();
		}
		CHECK_TRUEF(ph.WaitForExit(5000), TC("Timed out waiting for process"));
		CHECK_TRUEF(ph.GetExitCode() == expectedExitCode, TC("Process exited with error code %u but expected %u"), ph.GetExitCode(), expectedExitCode);

		networkBackend.StopListen();
		networkServer.DisconnectClients();
		sessionServer.WaitOnAllTasks();

		auto& logLines = ph.GetLogLines();
		CHECK_TRUEF(logLines.size() == expectedLineCount, TC("Application %s produced %u log line(s) but expected %u"), app, u32(logLines.size()), expectedLineCount);
		u32 nextExpected[2] = {};
		for (u32 i = 0; i != expectedLineCount; ++i)
		{
			u32 expected = i;
			if (!detour)
			{
				// Independent native pipes promise order within each stream, not across streams.
				CHECK_TRUE(logLines[i].type == LogEntryType_Info || logLines[i].type == LogEntryType_Error);
				u32& next = nextExpected[logLines[i].type == LogEntryType_Error];
				while (next < expectedLineCount && expectedLines[next].type != logLines[i].type)
					++next;
				CHECK_TRUE(next < expectedLineCount);
				expected = next++;
			}
			CHECK_TRUEF(Equals(logLines[i].text.c_str(), expectedLines[expected].text), TC("Application %s produced non-matching log line %u: %s"), app, i, logLines[i].text.c_str());
			CHECK_TRUEF(logLines[i].type == expectedLines[expected].type, TC("Application %s produced log line %u with type %u but expected %u"), app, i, u32(logLines[i].type), u32(expectedLines[expected].type));
		}

		return true;
	}

	UBA_TEST(StdOut, Local)
	{
		return TestStdOut(logger, testRootDir, false);
	}

	UBA_TEST_DISABLED(StdOut, Remote, "depends on a running UbaAgent")
	{
		return TestStdOut(logger, testRootDir, true);
	}

	UBA_TEST(StdOut, ViaCmd)
	{
		StringBuffer<> args;
		args.Append(TCV("/c \""));
		GetTestAppPath(logger, args);
		args.Append(TCV(" -stdout=foo\""));
		ExpectedStdOutLine expectedLines[] = { { TC("foo"), LogEntryType_Info } };
		return TestStdOut(logger, testRootDir, false, TC("c:\\windows\\system32\\cmd.exe"), args.data, expectedLines, sizeof_array(expectedLines));
	}

	UBA_TEST(StdOut, InterleavedStreams)
	{
		ExpectedStdOutLine expectedLines[] =
		{
			{ TC("err"), LogEntryType_Error },
			{ TC("output"), LogEntryType_Info },
		};
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=interleaved"), expectedLines, sizeof_array(expectedLines));
	}

	UBA_TEST(StdOut, ConsoleInterleavedStreams)
	{
		ExpectedStdOutLine expectedLines[] =
		{
			{ TC("err"), LogEntryType_Error },
			{ TC("output"), LogEntryType_Info },
		};
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=console-interleaved"), expectedLines, sizeof_array(expectedLines));
	}

	UBA_TEST(StdOut, Unterminated)
	{
		ExpectedStdOutLine expectedLines[] = { { TC("unterminated"), LogEntryType_Info } };
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=unterminated"), expectedLines, sizeof_array(expectedLines));
	}

	UBA_TEST(StdOut, Wide)
	{
		ExpectedStdOutLine expectedLines[] = { { TC("wide text"), LogEntryType_Info } };
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=wide"), expectedLines, sizeof_array(expectedLines));
	}

	UBA_TEST(StdOut, WideStdErr)
	{
		ExpectedStdOutLine expectedLines[] = { { TC("wide error"), LogEntryType_Error } };
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=wide-stderr"), expectedLines, sizeof_array(expectedLines));
	}

	UBA_TEST(StdOut, CrtStdErr)
	{
		ExpectedStdOutLine expectedLines[] = { { TC("crt error"), LogEntryType_Error } };
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=crt-stderr"), expectedLines, sizeof_array(expectedLines));
	}

	UBA_TEST(StdOut, InheritedConsoleStreams)
	{
		ExpectedStdOutLine expected[] = { { TC("err"), LogEntryType_Error }, { TC("output"), LogEntryType_Info } };
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=inherit-console-interleaved"), expected, sizeof_array(expected));
	}

	UBA_TEST(StdOut, InheritedWideStdErr)
	{
		ExpectedStdOutLine expected[] = { { TC("wide error"), LogEntryType_Error } };
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=inherit-wide-stderr"), expected, sizeof_array(expected));
	}

	UBA_TEST(StdOut, SetInheritedStdHandles)
	{
		ExpectedStdOutLine expected[] = { { TC("err"), LogEntryType_Error }, { TC("output"), LogEntryType_Info } };
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=inherit-set-console-interleaved"), expected, sizeof_array(expected));
	}

	UBA_TEST(StdOut, NullStdInProducesEof)
	{
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=spawn-null-stdin"), nullptr, 0);
	}

	UBA_TEST(StdOut, InvalidStdInProducesEof)
	{
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=spawn-invalid-stdin"), nullptr, 0);
	}

	UBA_TEST(StdOut, ValidStdInIsForwarded)
	{
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=spawn-pipe-stdin"), nullptr, 0);
	}


	UBA_TEST(StdOut, SuspendedChildNativeProcessHandle)
	{
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=suspended-child"));
	}

	UBA_TEST(StdOut, SuspendedChildMultipleWaitStdOut)
	{
		ExpectedStdOutLine expected[] = { { TC("child-output"), LogEntryType_Info } };
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=suspended-child-multiple"), expected, sizeof_array(expected));
	}
	
	UBA_TEST(StdOut, NativeBurst)
	{
		Vector<ExpectedStdOutLine> expected;
		for (u32 i = 0; i != 8192; ++i)
		{
			expected.push_back({ TC("out"), LogEntryType_Info });
			expected.push_back({ TC("err"), LogEntryType_Error });
		}
		expected.push_back({ TC("out-tail"), LogEntryType_Info });
		expected.push_back({ TC("err-tail"), LogEntryType_Error });
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=burst"), expected.data(), u32(expected.size()), 0, { .detour = false });
	}

	UBA_TEST(StdOut, InheritedMergedStreams)
	{
		ExpectedStdOutLine expected[] = { { TC("outerr"), LogEntryType_Info }, { TC("put"), LogEntryType_Info } };
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=inherit-merge-console-interleaved"), expected, sizeof_array(expected));
	}

	UBA_TEST(StdOut, ConcurrentSetStdHandle)
	{
		Vector<ExpectedStdOutLine> expected(4096, { TC("probe"), LogEntryType_Info });
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=stdhandle-race"), expected.data(), u32(expected.size()));
	}

	UBA_TEST(StdOut, ConcurrentSetStdHandleConsole)
	{
		Vector<ExpectedStdOutLine> expected(4096, { TC("probe"), LogEntryType_Info });
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=stdhandle-race-console"), expected.data(), u32(expected.size()));
	}

	UBA_TEST(StdOut, NativeIdleCancellation)
	{
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=wait"), nullptr, 0, ProcessCancelExitCode, { .detour = false, .cancel = true });
	}

	UBA_TEST(StdOut, DetouredIdleCancellation)
	{
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=wait"), nullptr, 0, ProcessCancelExitCode, { .cancel = true });
	}

	UBA_TEST(StdOut, NativeChildNoVisibleConsole)
	{
		struct DetachedRules : ApplicationRules { bool AllowDetach() const override { return true; } } rules;
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=default-child-no-visible-console"), nullptr, 0, 0, { .detour = false, .rules = &rules });
	}

	UBA_TEST(StdOut, DetachedChildNoConsole)
	{
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=inherit-no-console"), nullptr, 0);
	}

	UBA_TEST(StdOut, QueryStdHandleName)
	{
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=query-std-name"), nullptr, 0);
	}

	UBA_TEST(StdOut, DetachedChildQueryStdHandleName)
	{
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=detached-child-query-std-name"), nullptr, 0);
	}

	UBA_TEST(StdOut, ExitWithInheritedWriter)
	{
		ExpectedStdOutLine expected[] = { { TC("out-tail"), LogEntryType_Info } };
		// The untracked native child keeps both write handles until this test returns.
		// Waiting for pipe EOF during process shutdown would deadlock.
		return TestStdOut(logger, testRootDir, false, nullptr, TC("-stdout=leave-writer"), expected, sizeof_array(expected), 0, { .detour = false, .holdWriter = true });
	}

#if 0 // Test is dependent on radlink existing and output not changing
	UBA_TEST(StdOut, RadLinkStdErr)
	{
		StringBuffer<> radLink;
		GetTestAppPath(logger, radLink);
		radLink.Resize(radLink.Last(PathSeparator) - radLink.data).Append(TCV("\\..\\..\\RadDebugger\\x64\\radlink.exe")).FixPathSeparators();
		if (!FileExists(logger, radLink.data))
			return true;

		StringBuffer<> expected;
		expected.Append(TCV("Error(023): unable to find file \"")).Append(testRootDir).Append(TCV("WorkingDir\\missing.obj\"")).FixPathSeparators();
		ExpectedStdOutLine expectedLines[] = { { expected.data, LogEntryType_Error } };
		return TestStdOut(logger, testRootDir, false, radLink.data, TC("/NOLOGO /OUT:missing.exe missing.obj"), expectedLines, sizeof_array(expectedLines), 23);
	}
#endif
}
#endif // PLATFORM_WINDOWS
