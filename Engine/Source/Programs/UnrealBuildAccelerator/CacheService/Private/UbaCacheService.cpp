// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaCacheServer.h"
#include "UbaApplication.h"
#include "UbaCompactTables.h"
#include "UbaConfig.h"
#include "UbaCrypto.h"
#include "UbaDirectoryIterator.h"
#include "UbaFile.h"
#include "UbaFileAccessor.h"
#include "UbaHttpServer.h"
#include "UbaCacheServiceWeb.h"
#include "UbaNetworkBackendTcp.h"
#include "UbaNetworkServer.h"
#include "UbaPlatform.h"
#include "UbaProtocol.h"
#include "UbaStorageServer.h"
#include "UbaTrace.h"
#include "UbaVersion.h"

#if PLATFORM_WINDOWS
#include <dbghelp.h>
#include <io.h>
#pragma comment (lib, "Dbghelp.lib")
#elif PLATFORM_LINUX
#include <sys/prctl.h>
#include <sys/statvfs.h>
#endif

namespace uba
{
	const tchar*	Version = GetVersionString();
	u32				DefaultCapacityGb = 500;
	u32				DefaultExpiration = 3*24*60*60;
	u32				DefaultReportIntervalSeconds = 5*60; // Five minutes
	const tchar*	DefaultRootDir = []() {
		static tchar buf[256];
		if constexpr (IsWindows)
			ExpandEnvironmentStringsW(TC("%ProgramData%\\Epic\\" UE_APP_NAME), buf, sizeof(buf));
		else
			GetFullPathNameW(TC("~/" UE_APP_NAME), sizeof_array(buf), buf, nullptr);
		return buf;
		}();
	u32				DefaultWorkerCount = []() { return GetLogicalProcessorCount()*10; }();

	// Wraps the log writer chain and keeps the last N warnings/errors in memory for the web ui (/api/errors)
	class LogHistoryWriter : public LogWriter
	{
	public:
		LogHistoryWriter(LogWriter& inner) : m_inner(inner) {}

		virtual void BeginScope() override { m_inner.BeginScope(); }
		virtual void EndScope() override { m_inner.EndScope(); }

		virtual void Log(LogEntryType type, const tchar* str, u32 strLen, const tchar* prefix = nullptr, u32 prefixLen = 0) override
		{
			m_inner.Log(type, str, strLen, prefix, prefixLen);
			if (type > LogEntryType_Warning)
				return;
			StringBuffer<512> buf;
			if (prefix && prefixLen)
				buf.Append(prefix, Min(u64(prefixLen), u64(64))).Append(TCV(" - "));
			buf.Append(str, Min(u64(strLen), u64(480 - buf.count)));
			char utf8[sizeof(Entry::text)];
			if (!buf.Parse(utf8, sizeof_array(utf8)))
				utf8[0] = 0;
			SCOPED_FUTEX(m_lock, lock);
			Entry& e = m_entries[m_count++ % HistorySize];
			e.time = GetTime();
			e.isError = type == LogEntryType_Error;
			memcpy(e.text, utf8, strlen(utf8) + 1);
		}

		void WriteJson(Vector<char>& out, u32 maxCount)
		{
			auto append = [&](const char* s) { out.insert(out.end(), s, s + strlen(s)); };
			char buf[64];
			append("{\"errors\":[");
			u64 now = GetTime();
			SCOPED_FUTEX(m_lock, lock);
			u64 count = Min(Min(m_count, u64(HistorySize)), u64(maxCount));
			for (u64 i = 0; i != count; ++i)
			{
				Entry& e = m_entries[(m_count - 1 - i) % HistorySize];
				snprintf(buf, sizeof(buf), "%s{\"agoMs\":%llu,\"error\":%s,\"text\":\"", i ? "," : "", (unsigned long long)TimeToMs(now - e.time), e.isError ? "true" : "false");
				append(buf);
				for (const char* it = e.text; *it; ++it)
				{
					char c = *it;
					if (c == '"' || c == '\\')
					{
						out.push_back('\\');
						out.push_back(c);
					}
					else if (u8(c) < 0x20)
					{
						snprintf(buf, sizeof(buf), "\\u%04x", u32(u8(c)));
						append(buf);
					}
					else
						out.push_back(c);
				}
				append("\"}");
			}
			append("]}");
		}

		void Clear()
		{
			SCOPED_FUTEX(m_lock, lock);
			m_count = 0;
		}

	private:
		static constexpr u32 HistorySize = 100;
		struct Entry { u64 time = 0; bool isError = false; char text[1536] = { 0 }; };
		LogWriter& m_inner;
		Futex m_lock;
		Entry m_entries[HistorySize];
		u64 m_count = 0;
	};

	bool PrintHelp(const tchar* message)
	{
		LoggerWithWriter logger(g_consoleLogWriter, TC(""));
		if (*message)
		{
			logger.Info(TC(""));
			logger.Error(TC("%s"), message);
		}
		logger.Info(TC(""));
		logger.Info(TC("--------------------------------------------------------------"));
		logger.Info(TC("  UbaCacheService v%s (%u)%s"), Version, CacheNetworkVersion, UBA_USE_MIMALLOC?TC(" (MiMalloc)"):TC(""));
		logger.Info(TC("--------------------------------------------------------------"));
		logger.Info(TC(""));
		logger.Info(TC("  -dir=<rootdir>          The directory used to store data. Defaults to \"%s\""), DefaultRootDir);
		logger.Info(TC("  -port=[<host>:]<port>   The ip/name and port (default: %u) to listen for clients on"), DefaultCachePort);
		logger.Info(TC("  -capacity=<gigaby>      Capacity of local store. Defaults to %u gigabytes"), DefaultCapacityGb);
		logger.Info(TC("  -expiration=<seconds>   Time until unused cache entries get deleted. Defaults to %s (%u seconds)"), TimeToText(MsToTime(DefaultExpiration*1000)).str, DefaultExpiration);
		logger.Info(TC("  -config=<file>          Config file that contains options for various systems"));
		logger.Info(TC("  -http=<port>            If set, a http server will be started and listen on <port>. Serves the status web page and addcrypto/addsession"));
		logger.Info(TC("  -httpcrypto=<crypto>    If set, all provided keys will be decrypted using this key. Also forces crypto on cache connections"));
		logger.Info(TC("  -fullmaintenance        Force a full maintenance"));
		logger.Info(TC("  -nomaintenance          Skip all maintenance"));
		logger.Info(TC("  -crash                  Force a crash (for testing)"));
		logger.Info(TC("  -nosignalhandler        Will not hook up signal handler"));
		logger.Info(TC("  -notips                 Disable printing of tips at startup"));
		logger.Info(TC("  -maxworkers=<number>    Max number of workers used by cache server. Defaults to \"%u\""), DefaultWorkerCount);
		logger.Info(TC("  -threadedsend[=<bytes>] Move network sends to a thread per connection. Provide bytes to free workers at enqueue (data copied, max bytes queued per connection)"));
		logger.Info(TC("  -threadedsendtotal=<b>  Cap on total send bytes queued over all connections. Lets per-connection bytes be large enough to absorb bursts while memory stays bounded. Defaults to unlimited"));
		logger.Info(TC("  -reportinterval=<sec>   How often the service should report status. Defaults to \"%s\""), TimeToText(MsToTime(DefaultReportIntervalSeconds*1000)).str);
		logger.Info(TC("  -trace                  Create a trace file that is written out when cache service exits"));
#if PLATFORM_LINUX
		logger.Info(TC("  -fork                   Will handle segfaults and restart"));
#elif PLATFORM_WINDOWS
		logger.Info(TC("  -useIocp[=workerCount]  Enable/Disable iocp for tcp. Defaults to 4 workers is not set"));
#endif
		logger.Info(TC(" Example of how to register crypto key to cache server (when -http=80 is provided)"));
		logger.Info(TC("   curl http://localhost/addcrypto?3f58aa57466db9999213456789123445"));
		logger.Info(TC("   curl http://localhost/addsession?crypto=3f58aa57466db9999213456789123445,readonly=true,expiration=60"));
		logger.Info(TC(""));
		return false;
	}

	ReaderWriterLock* g_exitLock = new ReaderWriterLock();
	LoggerWithWriter* g_logger;
	Atomic<bool> g_shouldExit = false;

	bool ShouldExit()
	{
		return g_shouldExit || IsEscapePressed();
	}
	
	void CtrlBreakPressed()
	{
		g_shouldExit = true;

		g_exitLock->Enter();
		if (g_logger)
			g_logger->Info(TC("  Exiting..."));
		g_exitLock->Leave();
	}

	#if PLATFORM_WINDOWS
	BOOL ConsoleHandler(DWORD signal)
	{
		CtrlBreakPressed();
		return TRUE;
	}
	#else
	void ConsoleHandler(int sig)
	{
		CtrlBreakPressed();
	}
	#endif
	
	StringBuffer<> g_rootDir(DefaultRootDir);

	bool WrappedMain(int argc, tchar* argv[])
	{
		using namespace uba;

		float storageCapacityGb = float(DefaultCapacityGb);
		StringBuffer<256> workDir;
		StringBuffer<128> listenIp;
		Vector<CryptoKey> httpCryptos;
		u16 port = DefaultCachePort;
		u16 httpPort = 0;
		bool quiet = false;
		bool storeCompressed = true;
		bool fullMaintenance = false;
		bool maintenanceEnabled = true;
		bool allowSave = true;
		bool signalHandlerEnabled = true;
		bool shouldCrash = false;
		bool requiresCrypto = false;
		bool writeTrace = false;
		bool printTips = true;
		bool threadedSend = false;
		u64 threadedSendBufferSize = 0;
		u64 threadedSendTotalBytes = 0;
		u32 expirationTimeSeconds = DefaultExpiration;
		u32 maxWorkerCount = DefaultWorkerCount;
		u32 reportIntervalSeconds = DefaultReportIntervalSeconds;
		TString configFile;
		u32 iocpWorkerCount = 0;

		u8 permanentCrypto[16];
		bool hasPermanentCrypto = false;

		#if PLATFORM_LINUX
		bool forkProcess = false;
		#endif

		for (int i=1; i!=argc; ++i)
		{
			StringBuffer<> name;
			StringBuffer<> value;

			if (const tchar* equals = TStrchr(argv[i],'='))
			{
				name.Append(argv[i], equals - argv[i]);
				value.Append(equals+1);
			}
			else
			{
				name.Append(argv[i]);
			}

			if (name.Equals(TCV("-port")))
			{
				if (const tchar* portIndex = value.First(':'))
				{
					StringBuffer<> portStr(portIndex + 1);
					if (!portStr.Parse(port))
						return PrintHelp(TC("Invalid value for port in -port"));
					listenIp.Append(value.data, portIndex - value.data);
				}
				else
				{
					if (!value.Parse(port))
						return PrintHelp(TC("Invalid value for -port"));
				}
			}
			else if (name.Equals(TCV("-dir")))
			{
				if (value.IsEmpty())
					return PrintHelp(TC("-dir needs a value"));
				if ((g_rootDir.count = GetFullPathNameW(value.Replace('/', PathSeparator).data, g_rootDir.capacity, g_rootDir.data, nullptr)) == 0)
					return PrintHelp(StringBuffer<>().Appendf(TC("-dir has invalid path %s"), g_rootDir.data).data);
			}
			else if (name.Equals(TCV("-capacity")))
			{
				if (!value.Parse(storageCapacityGb))
					return PrintHelp(TC("Invalid value for -capacity"));
			}
			else if (name.Equals(TCV("-expiration")))
			{
				if (!value.Parse(expirationTimeSeconds))
					return PrintHelp(TC("Invalid value for -expire"));
			}
			else if (name.Equals(TCV("-http")))
			{
				if (!value.Parse(httpPort))
					httpPort = 80;
			}
			else if (name.Equals(TCV("-httpcrypto")))
			{
				requiresCrypto = true; // http is used to add crypto keys, so connections must present them
				if (value.count != 32)
					return PrintHelp(TC("Invalid number of characters in crypto string. Should be 32"));
				u8 crypto[16];
				((u64*)crypto)[0] = StringToValue(value.data, 16);
				((u64*)crypto)[1] = StringToValue(value.data + 16, 16);
				LoggerWithWriter tempLogger(g_consoleLogWriter, TC(""));
				CryptoKey key = Crypto::CreateKey(tempLogger, crypto);
				if (key == InvalidCryptoKey)
					return PrintHelp(TC("Failed to create http crypto key"));
				httpCryptos.emplace_back(key);
			}
			else if (name.Equals(TCV("-fullmaintenance")))
			{
				fullMaintenance = true;
			}
			else if (name.Equals(TCV("-crypto")))
			{
				if (value.count)
				{
					if (value.count != 32)
						return PrintHelp(TC("Invalid number of characters in crypto string. Should be 32"));
					((u64*)permanentCrypto)[0] = StringToValue(value.data, 16);
					((u64*)permanentCrypto)[1] = StringToValue(value.data + 16, 16);
					hasPermanentCrypto = true;
				}
				requiresCrypto = true;
			}
			else if (name.Equals(TCV("-crash")))
			{
				shouldCrash = true;
			}
			else if (name.Equals(TCV("-trace")))
			{
				writeTrace = true;
			}
			else if (name.Equals(TCV("-nosignalhandler")))
			{
				signalHandlerEnabled = false;
			}
			#if PLATFORM_LINUX
			else if (name.Equals(TCV("-fork")))
			{
				forkProcess = true;
			}
			#elif PLATFORM_WINDOWS
			else if (name.Equals(TCV("-useIocp")))
			{
				iocpWorkerCount = 4;
				if (!value.IsEmpty() && !value.Parse(iocpWorkerCount))
					return false;
			}
			#endif
			else if (name.Equals(TCV("-maxworkers")))
			{
				if (!value.Parse(maxWorkerCount))
					return PrintHelp(TC("Invalid value for -maxworkers"));
			}
			else if (name.Equals(TCV("-threadedsend")))
			{
				threadedSend = true;
				if (!value.IsEmpty() && !value.ParseBytes(threadedSendBufferSize))
					return PrintHelp(TC("Invalid value for -threadedsend"));
			}
			else if (name.Equals(TCV("-threadedsendtotal")))
			{
				if (!value.ParseBytes(threadedSendTotalBytes))
					return PrintHelp(TC("Invalid value for -threadedsendtotal"));
			}
			else if (name.Equals(TCV("-reportinterval")))
			{
				if (!value.Parse(reportIntervalSeconds))
					return PrintHelp(TC("Invalid value for -reportinterval"));
			}
			else if (name.Equals(TCV("-nomaintenance")))
			{
				maintenanceEnabled = false;
			}
			else if (name.Equals(TCV("-notips")))
			{
				printTips = false;
			}
			else if (name.Equals(TCV("-nosave")))
			{
				allowSave = false;
			}
			else if (name.Equals(TCV("-config")))
			{
				if (value.IsEmpty())
					return PrintHelp(TC("-config needs a value"));
				if (!ExpandEnvironmentVariables(value, PrintHelp))
					return false;
				configFile = value.data;
			}
			else if (name.Equals(TCV("-?")))
			{
				return PrintHelp(TC(""));
			}
			else
			{
				StringBuffer<> msg;
				msg.Appendf(TC("Unknown argument '%s'"), name.data);
				return PrintHelp(msg.data);
			}
		}

		FilteredLogWriter filteredLogWriter(g_consoleLogWriter, quiet ? LogEntryType_Info : LogEntryType_Detail);
		LogHistoryWriter logWriter(filteredLogWriter); // feeds the web ui warning/error table; forwards everything unchanged
		LoggerWithWriter logger(logWriter, TC(""));

		g_exitLock->Enter();
		g_logger = &logger;
		g_exitLock->Leave();
		auto glg = MakeGuard([]() { g_exitLock->Enter(); g_logger = nullptr; g_exitLock->Leave(); });

		Config config;
		if (!configFile.empty())
			config.LoadFromFile(logger, configFile.data());

		u64 storageCapacity = u64(storageCapacityGb*1000.0f)*1000*1000;

		const tchar* dbgStr = TC("");
		#if UBA_DEBUG
		dbgStr = TC(" (DEBUG)");
		#endif
		logger.Info(TC("UbaCacheService v%s(%u)%s (Workers: %u, Rootdir: \"%s\", Crypto: %s, StoreCapacity: %s, Expiration: %s)"), Version, CacheNetworkVersion, dbgStr, maxWorkerCount,
			g_rootDir.data, (requiresCrypto ? TC("on") : TC("off")), BytesToText(storageCapacity).str, TimeToText(MsToTime(expirationTimeSeconds)*1000, true).str);

		u64 maintenanceReserveSizeMb = 196;

		if (SupportsHugePages())
		{
			u64 hugePageCount = GetHugePageCount();
			u64 recommendedHugePageCount = (maintenanceReserveSizeMb*GetLogicalProcessorCount())/2;
			if (hugePageCount < recommendedHugePageCount && printTips)
				logger.Info(TC("  TIP: Improve maintenance performance by enabling %llu huge pages on system (%llu enabled)"), recommendedHugePageCount, hugePageCount);
		}

		if (!NetworkBackendTcp::CheckEnvironment(logger, printTips))
			return false;

		StringBuffer<512> currentDir;
		GetCurrentDirectoryW(currentDir);

		if (workDir.IsEmpty())
			workDir.Append(currentDir);

		#if PLATFORM_LINUX
		if (forkProcess)
		{
			if (prctl(PR_GET_DUMPABLE) == 0)
			{
				prctl(PR_SET_DUMPABLE, 1);
				if (prctl(PR_GET_DUMPABLE) == 0)
					logger.Info(TC("  prctl(PR_SET_DUMPABLE, 1) failed to set dumpable."));
				else
					logger.Info(TC("  Made process dumpable"));
			}

			auto ReadFirstLine = [](StringBufferBase& out, const char* cmd)
				{
					FILE* f = popen(cmd, "r");
					if (!f)
						return false;
					bool success = fgets(out.data, out.capacity, f) == out.data;
					pclose(f);
					if (!success)
						return false;
					out.count = TStrlen(out.data);
					out.data[--out.count] = 0;
					return true;
				};

			StringBuffer<256> temp;
			TString crashDumpDir;
			TString crashDumpPattern;
			if (ReadFirstLine(temp, "ulimit -c"))
			{
				if (temp.Equals(TCV("0")))
					logger.Info(TC("  Crash dumps disabled. Enable with \"ulimit -c unlimited\""));
				else if (ReadFirstLine(temp, "cat /proc/sys/kernel/core_pattern"))
				{
					if (temp[0] == '|')
						logger.Info(TC("  Crash dumps enabled but piped so can't wait (%s). use 'sudo echo \"/<path>/dump.%t\" | sudo tee /proc/sys/kernel/core_pattern > /dev/null' to write to file"), temp.data);
					else
					{
						//if (ReadFirstLine(temp.Clear(), "cat /proc/sys/fs/suid_dumpable"))
						//{
						//}


						logger.Info(TC("  Crash dumps enabled and written to file: %s (Write no other files in the same dir)"), temp.data);
						crashDumpDir = StringView(temp).GetPath().ToString();
						crashDumpPattern = StringView(temp).GetFileName().ToString();
					}
				}
			}

			Set<StringKey> existingFiles;
			if (!crashDumpPattern.empty())
				TraverseDir(logger, crashDumpDir, [&](const DirectoryEntry& e) { existingFiles.insert(ToStringKey(e.name, e.nameLen)); });

			static bool shouldExit = false;
			static pid_t actualChild = 0;
			auto SigHandler = [](int sig) { shouldExit = true; if (actualChild && sig == SIGTERM) kill(actualChild, sig); };

			logger.Info(TC("  Starting cache server fork"));
			while (true)
			{
				pid_t childPid = fork();
				if (childPid < 0)
					return logger.Error(TC("Failed to fork process. (%s)"), strerror(errno));
				if (childPid == 0)
					break;

				// Parent

				actualChild = childPid;
				signal(SIGINT, SigHandler);
				signal(SIGTERM, SigHandler);

				int status;
				if (waitpid(childPid, &status, 0) == -1)
					return logger.Error(TC("waitpid failed. (%s)"), strerror(errno));
				actualChild = 0;
				if (!shouldExit)
					logger.Info(TC("  Fork exited with . (%u)"), status);

				if (WIFSIGNALED(status) && WCOREDUMP(status))
				{
					// Wait for new file to appear
					TString crashDumpFile;
					u32 retryCount = 5;
					while (retryCount--)
					{
						TraverseDir(logger, crashDumpDir, [&](const DirectoryEntry& e) { if (existingFiles.find(ToStringKey(e.name, e.nameLen)) == existingFiles.end()) crashDumpFile = e.name; });
						if (!crashDumpFile.empty())
							break;
						Sleep(1000);
					}
					if (crashDumpFile.empty())
						logger.Info(TC("  No core dump found after 10 seconds"));
					else
					{
						existingFiles.insert(ToStringKey(crashDumpFile));
						TString crashDumpPath = crashDumpDir + '/' + crashDumpFile;
						logger.Info(TC("  Found new core dump %s"), crashDumpPath.c_str());

						temp.Clear().Appendf("/proc/%u", childPid);
						retryCount = 10*60;
						bool firstCall = true;
						while (retryCount--)
						{
							if (access(temp.data, F_OK) != 0)
								break;
							if (firstCall)
								logger.Info(TC("  Waiting (up to 10 minutes) for pid %u to be cleaned up"), childPid);
							firstCall = false;
							Sleep(1000);
							continue;
						}
					}
				}
				else
				{
					shouldExit = true;
				}

				u32 retryCount = 40;
				while (!shouldExit && --retryCount)
					Sleep(100);
				if (shouldExit)
					exit(0);
				logger.Info(TC("  Restarting cache server fork"));
			}
		}
		#endif

		logger.Info(TC(""));

		InitMemory();

		if (signalHandlerEnabled)
			AddExceptionHandler();

		if (shouldCrash)
		{
			#ifndef __clang_analyzer__
			int* ptr = nullptr;
			*ptr = 0;
			#endif
		}

		// TODO: Change workdir to make it full

		#if PLATFORM_WINDOWS
		SetConsoleCtrlHandler(ConsoleHandler, TRUE);
		#else
		signal(SIGINT, ConsoleHandler);
		signal(SIGTERM, ConsoleHandler);
		#endif

		NetworkBackendTcpCreateInfo nbtci(logWriter);
		nbtci.iocpWorkerCount = iocpWorkerCount;
		nbtci.Apply(config);
		NetworkBackendTcp networkBackend(nbtci);

		NetworkServerCreateInfo nsci(logWriter);
		nsci.Apply(config);
		if (threadedSend)
		{
			nsci.useThreadedSend = threadedSend;
			nsci.threadedSendHandoffMaxBytes = threadedSendBufferSize;
			nsci.threadedSendHandoffMaxTotalBytes = threadedSendTotalBytes;
		}
		nsci.workerCount = maxWorkerCount;
		nsci.logConnections = false; // Let the cache server report instead
		nsci.receiveTimeoutSeconds = 2*60*60; // Two hours timeout
		//nsci.useKeepAlive = true; // Probe idle clients; the inbound keepalives also keep clients' own recv timeouts from firing (cacheproxy died at exactly 10min without this)
		nsci.useMessagePriority = true;
		bool ctorSuccess = true;
		NetworkServer networkServer(ctorSuccess, nsci);
		if (!ctorSuccess)
			return false;

		StorageServerCreateInfo storageInfo(networkServer, g_rootDir.data, logWriter);
		storageInfo.Apply(config);
		storageInfo.casCapacityBytes = storageCapacity;
		storageInfo.storeCompressed = storeCompressed;
		storageInfo.allowHintAsFallback = false;
		storageInfo.writeReceivedCasFilesToDisk = true;
		storageInfo.allowDeleteVerified = true;
		storageInfo.allowDeferredDeletes = false;
		storageInfo.manuallyHandleOverflow = true; // Cache server maintenance handles capacity (eviction broadcast); with refcounts the runtime eviction can only ever hit in-flight uploads
		StorageServer storageServer(storageInfo);

		Trace trace(logger.m_writer);
		Thread traceThread;
		Event traceLoop;

		if (writeTrace)
		{
			u64 traceReserveSize = 128ull*1024*1024;
			trace.StartWrite(nullptr, traceReserveSize);
			trace.SessionAdded(0, 0, TCV("CacheServer"), {});
			trace.ProcessAdded(0, 0, TCV("Running"), {}, {});
			networkServer.SetWorkTracker(&trace);
			traceLoop.Create(EventResetType_Manual);
			traceThread.Start([&]()
				{
					while (!traceLoop.IsSet(500))
					{
						trace.SessionUpdate(0, networkServer.GetConnectionCount(), networkServer.GetTotalSentBytes(), networkServer.GetTotalRecvBytes(), 0, 0, 0, 0, 0, 0, 0, 0);
					}
					return 0;
				}, TC("UbaCaTrc"));
		}
		auto endTrace = MakeGuard([&]()
			{
				if (!writeTrace)
					return;
				traceLoop.Set();
				traceThread.Wait();
				networkServer.SetWorkTracker(nullptr);
				trace.ProcessExited(0, 0);
				trace.WriteSessionSummary([&](Logger& logger)
					{
						storageServer.PrintSummary(logger);
						networkServer.PrintSummary(logger);
						KernelStats::GetGlobal().Print(logger, true);
						PrintContentionSummary(logger);
					});
				StringBuffer<> traceFile(g_rootDir.data);
				traceFile.EnsureEndsWithSlash().Append(TCV("UbaCacheServer.uba"));
				trace.StopWrite(traceFile.data);
			});


		bool wasTerminated = false;
		if (!storageServer.LoadCasTable(true, true, &wasTerminated))
			return false;

		CacheServerCreateInfo cacheInfo(storageServer, g_rootDir.data, logWriter);
		cacheInfo.Apply(config);
		cacheInfo.expirationTimeSeconds = expirationTimeSeconds;
		cacheInfo.maintenanceReserveSize = maintenanceReserveSizeMb * 1024 * 1024;
		CacheServer cacheServer(cacheInfo);

		if (!cacheServer.Load(wasTerminated))
			return false;

		if (fullMaintenance)
			cacheServer.SetForceFullMaintenance();

		if (maintenanceEnabled)
			if (!cacheServer.RunMaintenance(true, allowSave, ShouldExit))
				return false;


		if (hasPermanentCrypto)
		{
			logger.Info(TC("Adding permanent crypto. crypto now required"));
			networkServer.RegisterCryptoKey(permanentCrypto, ~0llu, 0);
		}

		char settingsUtf8[8192] = { 0 };
		{
			StringBuffer<8192> json;
			json.Append(TCV("{\"settings\":["));
			bool isFirst = true;
			auto add = [&](const tchar* name, const tchar* value, const tchar* desc)
				{
					json.Appendf(TC("%s{\"name\":\"%s\",\"value\":\"%s\",\"desc\":\"%s\"}"), isFirst ? TC("") : TC(","), name, value, desc);
					isFirst = false;
				};
			auto onOff = [](bool b) { return b ? TC("enabled") : TC("disabled"); };
			StringBuffer<256> v;

			StringBuffer<MaxPath> rootForward(g_rootDir);
			rootForward.Replace('\\', '/'); // keep json escaping out of the picture
			add(TC("Root dir"), rootForward.data, TC("Directory holding cachedb, buckets and cas storage"));
			add(TC("Port"), v.Clear().Appendf(TC("%s%s%u"), listenIp.data, listenIp.count ? TC(":") : TC(""), port).data, TC("Address cache clients connect to"));
			add(TC("Http port"), httpPort ? v.Clear().AppendValue(httpPort).data : TC("disabled"), TC("Port serving this web page and addcrypto/addsession"));
			add(TC("Capacity"), v.Clear().Appendf(TC("%.1f gb"), storageCapacityGb).data, TC("Max cas storage size. Overflow is deleted by maintenance"));
			add(TC("Expiration"), expirationTimeSeconds ? TimeToText(MsToTime(u64(expirationTimeSeconds)*1000), true).str : TC("never"), TC("Cache entries unused longer than this are deleted by maintenance"));
			add(TC("Bucket maintenance interval"), TimeToText(MsToTime(cacheInfo.bucketMaintenanceIntervalSeconds*1000), true).str, TC("Rate limit for expiration-triggered maintenance of idle buckets. Modified buckets always run maintenance when reaching zero clients"));
			StringBuffer<512> tableDesc;
			tableDesc.Appendf(TC("When a bucket's cas key table reaches this, maintenance reduces that bucket's expiration until the table shrinks (see Expiration column in buckets table). The hard limit is the absolute size the table cannot grow past (path table hard limit is %s)"), BytesToText(PathTableMaxSize).str);
			add(TC("Bucket key table max"), v.Clear().Appendf(TC("%s (hard limit %s)"), BytesToText(cacheInfo.bucketCasTableMaxSize).str, BytesToText(CasKeyTableMaxSize).str).data, tableDesc.data);
			add(TC("Max metadata"), v.Clear().AppendValue(cacheInfo.maxMetadataCount).data, TC("Max number of server-wide key/value metadata entries; least recently used entries are dropped past this"));
			add(TC("Bucket max metadata"), v.Clear().AppendValue(cacheInfo.bucketMaxMetadataCount).data, TC("Max number of metadata strings kept per bucket; oldest is dropped when a new one is added past this"));
			add(TC("Store compressed"), onOff(storeCompressed), TC("Cas files are stored compressed on disk"));
			add(TC("Maintenance"), onOff(maintenanceEnabled), TC("Periodic maintenance: expiration, overflow handling and save"));
			add(TC("Full maintenance"), onOff(fullMaintenance), TC("Force all maintenance steps (delete pass and table compaction) on the initial maintenance run at startup"));
			add(TC("Save"), onOff(allowSave), TC("Persist database to disk during maintenance and on shutdown"));
			add(TC("Requires crypto"), onOff(requiresCrypto), TC("Clients must present a registered crypto key to connect"));
			add(TC("Max workers"), v.Clear().AppendValue(maxWorkerCount).data, TC("Worker threads serving client messages"));
			add(TC("Threaded send"), !nsci.useThreadedSend ? TC("disabled") : (nsci.threadedSendHandoffMaxBytes ? v.Clear().Appendf(TC("enabled (handoff %s)"), BytesToText(nsci.threadedSendHandoffMaxBytes).str).data : TC("enabled")), TC("Network sends on a thread per connection. With handoff, send data is copied and workers freed at enqueue; the byte value caps queued data per connection"));
			if (nsci.useThreadedSend && nsci.threadedSendHandoffMaxBytes)
				add(TC("Threaded send total"), nsci.threadedSendHandoffMaxTotalBytes ? v.Clear().Append(BytesToText(nsci.threadedSendHandoffMaxTotalBytes).str).data : TC("unlimited"), TC("Cap on the sum of all connections' handoff queues. Senders block when the total is exceeded, bounding worst-case memory"));
			add(TC("Report interval"), v.Clear().Appendf(TC("%us"), reportIntervalSeconds).data, TC("How often status is written to the log"));
			add(TC("Trace"), onOff(writeTrace), TC("Write a trace file when the service exits"));

			json.Append(TCV("],\"environment\":["));
			isFirst = true;

			u64 memAvail = 0, memTotal = 0;
			if (GetMemoryInfo(logger, memAvail, memTotal))
				add(TC("Memory"), v.Clear().Appendf(TC("%s (%s available)"), BytesToText(memTotal, true).str, BytesToText(memAvail, true).str).data, TC("Physical ram on the machine"));
			add(TC("Processors"), v.Clear().AppendValue(GetLogicalProcessorCount()).data, TC("Logical processor count"));

			if (SupportsHugePages())
			{
				u64 hugePageCount = GetHugePageCount();
				u64 recommendedHugePageCount = (maintenanceReserveSizeMb*GetLogicalProcessorCount())/2;
				StringBuffer<256> hugeDesc;
				hugeDesc.Appendf(TC("2MB huge pages available to maintenance working memory - big speedup for table compaction. Recommended %llu (sysctl -w vm.nr_hugepages=%llu)"), recommendedHugePageCount, recommendedHugePageCount);
				add(TC("Huge pages"), hugePageCount ? v.Clear().Appendf(TC("%llu (%s)"), hugePageCount, BytesToText(hugePageCount*2*1024*1024, true).str).data : TC("disabled"), hugeDesc.data);
			}

			u32 maxMtu = GetMaxNicMtu();
			if (maxMtu)
				add(TC("Jumbo frames"), maxMtu >= 9000 ? v.Clear().Appendf(TC("enabled (mtu %u)"), maxMtu).data : v.Clear().Appendf(TC("disabled (mtu %u)"), maxMtu).data, TC("Nic mtu. Jumbo (>=9000) sends far fewer packets per byte - avoids hitting packet-rate limits"));
			bool paws = false;
			if (GetTcpTimestampsEnabled(paws))
				add(TC("TCP timestamps"), onOff(paws), TC("RFC 1323 timestamps. Enables PAWS and better rtt estimation"));

			NetworkBackendTcp::TcpTuningInfo tcp;
			NetworkBackendTcp::GetTcpTuningInfo(tcp);
			if (tcp.hasCongestion)
			{
				v.Clear();
				for (const char* p = tcp.congestion; *p; ++p) // ascii algo name; congestion is char[] but tchar may be wide
					v.Append(tchar(*p));
				add(TC("Congestion control"), v.data, IsLinux ? TC("Tcp congestion algorithm. bbr (with fq qdisc) is best for a busy cache server") : TC("Tcp congestion algorithm"));
			}
			if (tcp.hasAutoTuning)
			{
				add(TC("TCP read window max"), v.Clear().Append(BytesToText(tcp.readMax, true).str).data, TC("Receive window auto-tuning ceiling. 4-16 MiB recommended for high-throughput links"));
				add(TC("TCP write window max"), v.Clear().Append(BytesToText(tcp.writeMax, true).str).data, TC("Send window auto-tuning ceiling. 4-16 MiB recommended for high-throughput links"));
			}

			u64 mapCount = 0, mapMax = 0;
			if (GetMemoryMapCounts(mapCount, mapMax) && mapMax)
			{
				v.Clear().AppendValue(mapMax);
				add(TC("Max memory maps"), v.data, TC("vm.max_map_count. Every mapped cas file consumes one mapping and mmap fails with out-of-memory at the limit regardless of free ram. Raise with sysctl -w vm.max_map_count=1048576 (persist in /etc/sysctl.d)"));
			}
			json.Append(TCV("]}"));

			if (!json.Parse(settingsUtf8, sizeof(settingsUtf8)))
				settingsUtf8[0] = 0;
		}

		auto webRequestHandler = [&cacheServer, &storageServer, &logger, &logWriter, settingsUtf8](const char* path, const char* query, HttpServer::Response& response)
			{
				auto findCasFile = [&](StringBufferBase& outFile) // tries the key as pasted, then with flipped compression flag
					{
						StringBuffer<64> keyStr;
						keyStr.Append(query);
						if (keyStr.count != 40)
							return false;
						CasKey casKey = CasKeyFromString(keyStr.data);
						storageServer.GetCasFileName(outFile, casKey);
						if (FileExists(logger, outFile.data))
							return true;
						casKey = AsCompressed(casKey, !IsCompressed(casKey));
						storageServer.GetCasFileName(outFile.Clear(), casKey);
						return FileExists(logger, outFile.data);
					};
				if (strcmp(path, "/") == 0 || strcmp(path, "/index.html") == 0)
				{
					response.SetContentType("text/html");
					response.SetBody(g_cacheServiceWebPage);
					return;
				}
				if (strcmp(path, "/api/stats") == 0)
				{
					response.SetContentType("application/json");
					cacheServer.WriteStatusJson(response.body, strstr(query, "stalls") != nullptr); // stall sampling active only while its table shows
					return;
				}
				#if UBA_FIND_MEM_LEAK
				if (strcmp(path, "/api/memory") == 0)
				{
					response.SetContentType("application/json");
					cacheServer.WriteMemoryLeakJson(response.body);
					return;
				}
				if (strcmp(path, "/api/memory/collect") == 0)
				{
					u64 generation = cacheServer.RequestMemoryLeakCollection();
					char body[96];
					snprintf(body, sizeof(body), "{\"ok\":true,\"generation\":%llu}", (unsigned long long)generation);
					response.SetContentType("application/json");
					response.SetBody(body);
					return;
				}
				#endif
				if (strcmp(path, "/api/clients") == 0)
				{
					u32 maxHistory = 10;
					if (*query)
						maxHistory = Min(200u, u32(strtoul(query, nullptr, 10))); // 0 = active clients only
					response.SetContentType("application/json");
					cacheServer.WriteClientsJson(response.body, maxHistory);
					return;
				}
				if (strcmp(path, "/api/buckets") == 0)
				{
					u32 maxCount = 0; // 0 = all
					int dir = 1;
					char sortKey[32] = "lastUsedMs";
					const char* s;
					if ((s = strstr(query, "count=")) != nullptr)
						maxCount = u32(strtoul(s + 6, nullptr, 10));
					if ((s = strstr(query, "dir=")) != nullptr)
						dir = atoi(s + 4);
					if ((s = strstr(query, "sort=")) != nullptr)
					{
						s += 5;
						size_t n = Min(strcspn(s, "&"), sizeof(sortKey) - 1);
						memcpy(sortKey, s, n);
						sortKey[n] = 0;
					}
					bool problemsOnly = strstr(query, "problems=1") != nullptr;
					response.SetContentType("application/json");
					cacheServer.WriteBucketsJson(response.body, maxCount, sortKey, dir < 0, problemsOnly);
					return;
				}
				if (strcmp(path, "/api/maintenance") == 0)
				{
					u32 maxCount = 10;
					if (*query)
						maxCount = Max(1u, Min(100u, u32(strtoul(query, nullptr, 10))));
					response.SetContentType("application/json");
					cacheServer.WriteMaintenanceJson(response.body, maxCount);
					return;
				}
				if (strcmp(path, "/api/client/disconnect") == 0)
				{
					cacheServer.DisconnectClient(u32(strtoul(query, nullptr, 10)));
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/client/remove") == 0)
				{
					cacheServer.RemoveClientHistory(u32(strtoul(query, nullptr, 10)));
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/settings") == 0)
				{
					response.SetContentType("application/json");
					response.SetBody(settingsUtf8);
					return;
				}
				if (strcmp(path, "/api/errors") == 0)
				{
					u32 maxCount = 100;
					if (*query)
						maxCount = Max(1u, Min(100u, u32(strtoul(query, nullptr, 10))));
					response.SetContentType("application/json");
					logWriter.WriteJson(response.body, maxCount);
					return;
				}
				if (strcmp(path, "/api/errors/clear") == 0)
				{
					logWriter.Clear();
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/maintenance/run") == 0)
				{
					cacheServer.RequestMaintenance();
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/cas/validate") == 0)
				{
					cacheServer.RequestCasValidation();
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/cas/download") == 0)
				{
					StringBuffer<MaxPath> file;
					if (!findCasFile(file))
					{
						response.statusCode = 404;
						response.SetBody("Cas entry not found (tried both compression flags)");
						return;
					}
					FileAccessor casFile(logger, file.data);
					if (!casFile.OpenMemoryRead(0, false))
					{
						response.statusCode = 404;
						response.SetBody("Failed to open cas file");
						return;
					}
					response.SetContentType("application/octet-stream");
					response.AppendBody((const char*)casFile.GetData(), casFile.GetSize());
					return;
				}
				if (strcmp(path, "/api/cas/delete") == 0)
				{
					StringBuffer<MaxPath> file;
					if (!findCasFile(file))
					{
						response.statusCode = 404;
						response.SetBody("Cas entry not found (tried both compression flags)");
						return;
					}
					if (!DeleteFileW(file.data))
					{
						response.statusCode = 500;
						response.SetBody("Failed to delete cas file");
						return;
					}
					logger.Info(TC("Deleted cas file %s requested from web"), file.data);
					cacheServer.RequestMaintenance(); // clean up entries referencing the deleted cas
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/cas/deletebad") == 0)
				{
					cacheServer.RequestBadCasDelete();
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/bucket/download") == 0)
				{
					u64 id = strtoull(query, nullptr, 10);
					StringBuffer<MaxPath> file(g_rootDir);
					file.EnsureEndsWithSlash().Append(TCV("buckets")).EnsureEndsWithSlash().AppendValue(id);
					FileAccessor bucketFile(logger, file.data);
					if (!id || !bucketFile.OpenMemoryRead(0, false))
					{
						response.statusCode = 404;
						response.SetBody("Bucket file not found (not saved yet or deleted)");
						return;
					}
					response.SetContentType("application/octet-stream");
					response.AppendBody((const char*)bucketFile.GetData(), bucketFile.GetSize());
					return;
				}
				if (strcmp(path, "/api/bucket/metadata") == 0)
				{
					u64 id = strtoull(query, nullptr, 10);
					Vector<TString> metadata;
					if (!id || !cacheServer.GetBucketMetadata(id, metadata))
					{
						response.statusCode = 404;
						response.SetBody("Bucket not found");
						return;
					}
					response.SetContentType("text/plain");
					char lineUtf8[4096];
					for (auto& str : metadata)
					{
						StringBuffer<2048> line;
						line.Append(str.c_str(), Min<u64>(str.size(), 2047));
						u32 lineLen = line.Parse(lineUtf8, sizeof(lineUtf8));
						if (lineLen)
							response.AppendBody(lineUtf8, lineLen - 1); // -1 drops the Parse() null terminator
						response.AppendBody("\n", 1);
					}
					return;
				}
				if (strcmp(path, "/api/bucket/metadata/clear") == 0)
				{
					u64 id = strtoull(query, nullptr, 10);
					if (!id || !cacheServer.ClearBucketMetadata(id))
					{
						response.statusCode = 404;
						response.SetBody("Bucket not found");
						return;
					}
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/metadata") == 0)
				{
					Vector<char> json;
					cacheServer.WriteMetadataJson(json);
					json.push_back(0);
					response.SetContentType("application/json");
					response.SetBody(json.data());
					return;
				}
				if (strcmp(path, "/api/metadata/delete") == 0)
				{
					StringBuffer<512> keyBuf;
					keyBuf.Append(query);
					if (!keyBuf.count || !cacheServer.DeleteMetadata(keyBuf.data))
					{
						response.statusCode = 404;
						response.SetBody("Key not found");
						return;
					}
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/bucket/delete") == 0)
				{
					const char* it = query; // comma-separated bucket ids
					while (*it)
					{
						char* end;
						if (u64 id = strtoull(it, &end, 10))
							cacheServer.RequestBucketDelete(id);
						if (end == it)
							break;
						it = (*end == ',') ? end + 1 : end;
					}
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				if (strcmp(path, "/api/bucket/maintenance") == 0)
				{
					const char* it = query; // comma-separated bucket ids
					while (*it)
					{
						char* end;
						if (u64 id = strtoull(it, &end, 10))
							cacheServer.RequestBucketMaintenance(id);
						if (end == it)
							break;
						it = (*end == ',') ? end + 1 : end;
					}
					response.SetContentType("application/json");
					response.SetBody("{\"ok\":true}");
					return;
				}
				response.statusCode = 404;
				response.SetBody("Not found");
			};
		cacheServer.SetWebRequestHandler(webRequestHandler); // Serves UbaCli cacheproxy regardless of -http
		cacheServer.SetVersionInfo(Version);

		HttpServer httpServer(logWriter, networkBackend);

		if (httpPort)
		{
			auto commandHandler = [&](StringView command, StringBufferBase& arguments) -> const char*
				{
					u8 crypto128Data[16];
					u64 expirationSeconds = 60;
					u64 userData = 0;
					auto registerCrypto = [&]()
						{
							u64 expirationTime = GetTime() + MsToTime(expirationSeconds*1000);
							if (httpCryptos.empty())
								networkServer.RegisterCryptoKey(crypto128Data, expirationTime, userData);
							else
							{
								for (auto& crypto : httpCryptos)
								{
									u8 decryptedKey[16];
									memcpy(decryptedKey, crypto128Data, 16);
									Guid initVector;
									if (!Crypto::Decrypt(logger, crypto, decryptedKey, 16, initVector))
										return "Failed to decrypt key from http addcrypto";
									networkServer.RegisterCryptoKey(decryptedKey, expirationTime, userData);
								}
							}
							return (const char*)nullptr;
						};


					if (command.Equals(TCV("addcrypto")))
					{
						if (tchar* comma  = TStrchr(arguments.data, ','))
						{
							*comma = 0;
							if (!Parse(expirationSeconds, comma+1, TStrlen(comma+1)))
								return "Failed to parse expiration seconds";
						}
						if (!CryptoFromString(crypto128Data, 16, arguments.data))
							return "Failed to read crypto argument (Needs to be 32 characters long)";
						return registerCrypto();
					}
					if (command.Equals(TCV("addsession")))
					{
						tchar* argument = arguments.data;
						while (true)
						{
							tchar* comma = TStrchr(argument, ',');
							if (comma)
								*comma = 0;

							tchar* equalSign = TStrchr(argument, '=');
							if (!equalSign)
								return "Bad argument format";
							*equalSign = 0;
							tchar* value = equalSign + 1;

							if (Equals(argument, TC("crypto")))
							{
								if (!CryptoFromString(crypto128Data, 16, value))
									return "Failed to read crypto argument (Needs to be 32 characters long)";
							}
							else if (Equals(argument, TC("readonly")))
							{
								userData = (!Equals(value, TC("false")) && !Equals(value, TC("0"))) ? 1 : 0;
							}
							else if (Equals(argument, TC("expiration")))
							{
								if (!Parse(expirationSeconds, value, TStrlen(value+1)))
									return "Failed to parse expiration seconds";
							}
							else
							{
								return "Unknown argument to addsession. (supports crypto,readonly and expiration)";
							}

							if (!comma)
								break;
							argument = comma + 1;
						}
						return registerCrypto();
					}
	
					return "Unknown command (existing commands: addcrypto, addsession)";
				};

			httpServer.SetRequestHandler([commandHandler, webRequestHandler](const char* path, const char* query, HttpServer::Response& response)
				{
					StringBuffer<128> command;
					command.Append(path + 1);
					if (command.Equals(TCV("addcrypto")) || command.Equals(TCV("addsession")))
					{
						StringBuffer<512> arguments;
						arguments.Append(query);
						if (const char* error = commandHandler(command, arguments))
						{
							response.statusCode = 404;
							response.SetBody(error);
						}
						return;
					}
					webRequestHandler(path, query, response);
				});
			httpServer.StartListen(httpPort);
		}

		{
			auto stopListen = MakeGuard([&]() { networkBackend.StopListen(); });
			auto stopServer = MakeGuard([&]() { networkServer.DisconnectClients(); });

			if (!networkServer.StartListen(networkBackend, port, listenIp.data, requiresCrypto))
				return false;

			u64 lastUpdateTime = GetTime();

			while (!ShouldExit() && !cacheServer.ShouldShutdown())
			{
				Sleep(1000);

				bool force = false;
				StringBuffer<> statusInfo;

				#if PLATFORM_LINUX
				struct statvfs stat;
				if (statvfs(g_rootDir.data, &stat) == 0)
				{
					u64 available = stat.f_bsize * stat.f_bavail;
					statusInfo.Append(TC(" FreeDisk: ")).Append(BytesToText(available).str);
					if (available < 1024ull * 1024 * 1024)
					{
						logger.Warning(TC("Running low on disk space. Only %s available. Will force maintenance"), BytesToText(available).str);
						force = true;
					}
				}
				#endif

				u64 currentTime = GetTime();
				if (TimeToMs(currentTime - lastUpdateTime) > reportIntervalSeconds*1000)
				{
					lastUpdateTime = currentTime;
					cacheServer.PrintStatusLine(statusInfo.data);
				}

				if (maintenanceEnabled)
					if (!cacheServer.RunMaintenance(force, allowSave, ShouldExit))
						break;
			}
		}

		if (maintenanceEnabled)
			cacheServer.RunMaintenance(true, allowSave, {}); // forced: runs all bucket maintenances and saves everything before shutdown

		storageServer.DeleteIsRunningFile();

		return true;
	}
}

#if PLATFORM_WINDOWS
int wmain(int argc, wchar_t* argv[])
{
	int res = uba::WrappedMain(argc, argv) ? 0 : 1;
	return res;
}
#else
int main(int argc, char* argv[])
{
	return uba::WrappedMain(argc, argv) ? 0 : 1;
}
#endif
