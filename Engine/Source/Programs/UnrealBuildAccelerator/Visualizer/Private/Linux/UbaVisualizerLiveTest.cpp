// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaVisualizerLiveTest.h"
#include "UbaVisualizer.h"
#include "UbaTrace.h"
#include "UbaTraceChannel.h"
#include "UbaLogger.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

namespace uba
{
	namespace
	{
		constexpr u64 TestCapacity = 256ull * 1024 * 1024;
		bool WritePipe(int fd, const char* data, size_t size)
		{
			while (size)
			{
				ssize_t n = write(fd, data, size);
				if (n < 0 && errno == EINTR) continue;
				if (n <= 0) return false;
				data += n; size -= size_t(n);
			}
			return true;
		}
		bool ReadLine(int fd, std::string& line)
		{
			line.clear();
			while (line.size() < 256)
			{
				char c;
				ssize_t n = read(fd, &c, 1);
				if (n < 0 && errno == EINTR) continue;
				if (n <= 0) return false;
				if (c == '\n') return true;
				line += c;
			}
			return false;
		}
		struct Producer
		{
			pid_t pid = -1;
			int input = -1, output = -1;
			std::string name;
			~Producer() { Stop(); }
			void Stop()
			{
				if (input >= 0) { close(input); input = -1; }
				if (output >= 0) { close(output); output = -1; }
				if (pid > 0)
				{
					int status = 0;
					pid_t reaped;
					do { reaped = waitpid(pid, &status, 0); } while (reaped < 0 && errno == EINTR);
					if (reaped > 0 && (!WIFEXITED(status) || WEXITSTATUS(status) != 0))
						std::fprintf(stderr, "Producer %d exited with wait status %d\n", int(pid), status);
					pid = -1;
				}
			}
			bool Start(const std::string& channel)
			{
				int commands[2], replies[2];
				if (pipe2(commands, O_CLOEXEC) != 0) return false;
				if (pipe2(replies, O_CLOEXEC) != 0) { close(commands[0]); close(commands[1]); return false; }
				pid = fork();
				if (pid == 0)
				{
					// EGL may have worker threads. Only async-signal-safe operations
					// are allowed between fork and exec; no inherited renderer use.
					if (dup2(commands[0], STDIN_FILENO) < 0 || dup2(replies[1], STDOUT_FILENO) < 0) _exit(126);
					execl("/proc/self/exe", "UbaVisualizer", "-live-test-producer", channel.c_str(), static_cast<char*>(nullptr));
					_exit(127);
				}
				close(commands[0]); close(replies[1]);
				if (pid < 0) { close(commands[1]); close(replies[0]); return false; }
				input = commands[1]; output = replies[0];
				std::string reply;
				return ReadLine(output, reply) && reply == "READY";
			}
			bool Command(char command)
			{
				if (!WritePipe(input, &command, 1)) return false;
				if (command == 'X') { Stop(); return true; }
				std::string reply;
				if (!ReadLine(output, reply) || reply.rfind("OK ", 0) != 0)
				{
					std::fprintf(stderr, "Producer %d command %c failed: %s\n", int(pid), command, reply.c_str());
					return false;
				}
				if (command == 'N' || command == 'H') name = reply.substr(3);
				return true;
			}
			TString Key() const { TString key = TC("named:"); key += name.c_str(); return key; }
		};
		u32 ProcessCount(const TraceView& view, bool activeOnly)
		{
			u32 count = 0;
			for (auto& session : view.sessions)
				for (auto& lane : session.processors)
					for (auto& process : lane.processes)
						if (!activeOnly || process.stop == ~u64(0)) ++count;
			return count;
		}
		u32 LiveCount(const Visualizer& view)
		{
			u32 count = 0;
			for (auto& tab : view.m_traceTabs) if (tab.live) ++count;
			return count;
		}
	}

	int RunLinuxTraceProducer(const char* channelName)
	{
		Trace trace(g_consoleLogWriter);
		bool populated = false;
		auto populate = [&]()
		{
			trace.SessionAdded(0, 0, TCV("Linux shared-memory live regression coordinator"), TCV("live-regression-machine"));
			trace.ProcessAdded(0, 101,
				TCV("Compile LinuxLiveRegression.cpp - the producer is still running and this record must refresh without opening any trace file"),
				{}, TCV("clang++"));
			trace.ProgressUpdate(1, 0, 0);
			populated = true;
		};
		if (!WritePipe(STDOUT_FILENO, "READY\n", 6)) return 1;
		for (;;)
		{
			char command;
			ssize_t n = read(STDIN_FILENO, &command, 1);
			if (n < 0 && errno == EINTR) continue;
			if (n <= 0) break;
			if (command == 'X') _exit(0); // Deliberate producer crash, no summary.
			bool ok = true;
			if (command == 'N' || command == 'H')
			{
				ok = !trace.IsWriting() && trace.StartWrite(TC("LinuxLiveRegression"), TestCapacity, channelName);
				populated = false;
				if (ok && command == 'N') populate();
			}
			else if (command == 'A' && trace.IsWriting() && !populated) populate();
			else if (command == 'G' && populated)
			{
				trace.ProcessAdded(0, 102, TCV("Compile second-live-process.cpp"), {}, TCV("clang++"));
				trace.ProcessExited(101, 0);
				trace.ProgressUpdate(2, 1, 0);
			}
			else if (command == 'S' || command == 'D')
			{
				TString old = trace.GetNamedTrace();
				ok = trace.StopWrite(nullptr);
				// Also verify channel publication reports success. This caught the
				// POSIX SetEndOfFile success path incorrectly returning false.
				if (ok && command == 'D') ok = trace.GetChannel().Write(old.c_str());
			}
			else ok = false;
			if (!ok) std::fprintf(stderr, "Producer command %c rejected (errno %d)\n", command, errno);
			if (!ok || !WritePipe(STDOUT_FILENO, "OK ", 3) ||
				!WritePipe(STDOUT_FILENO, trace.GetNamedTrace().c_str(), size_t(trace.GetNamedTrace().size())) ||
				!WritePipe(STDOUT_FILENO, "\n", 1)) break;
		}
		trace.StopWrite(nullptr);
		return 0;
	}

	struct LinuxLiveTraceTest::Impl
	{
		std::string channel;
		Producer a, b;
		u32 stage = 0;
		explicit Impl(const char* c) : channel(c) {}
	};
	LinuxLiveTraceTest::LinuxLiveTraceTest(const char* channel) : m_impl(new Impl(channel)) {}
	LinuxLiveTraceTest::~LinuxLiveTraceTest() = default;
	bool LinuxLiveTraceTest::Tick(Visualizer& view, Logger& logger, bool& finished)
	{
		auto& t = *m_impl;
		auto check = [&](bool ok, const char* description)
		{
			if (!ok) logger.Error(TC("Live regression stage %u: %s"), t.stage, description);
			return ok;
		};
		auto selected = [&](const Producer& producer) { return view.m_currentTraceKey == producer.Key(); };
		switch (t.stage)
		{
		case 0:
			if (!check(t.a.Start(t.channel) && t.b.Start(t.channel), "start independent producers") ||
				!check(t.a.Command('H'), "publish header-only trace")) return false;
			break;
		case 1:
			if (!check(LiveCount(view) == 1 && view.m_currentTraceKey.empty(), "discover an initializing trace without prematurely switching") ||
				!check(t.a.Command('A'), "publish initial live records")) return false;
			break;
		case 2:
			if (!check(selected(t.a) && ProcessCount(view.m_traceView, true) == 1, "automatically attach when initial records arrive")) return false;
			if (!check(view.m_trace.RetainData(true)->capacity == TestCapacity, "map the producer's real capacity, not a fixed 128 MiB")) return false;
			if (!check(t.a.Command('G'), "append and finish processes")) return false;
			break;
		case 3:
			if (!check(ProcessCount(view.m_traceView, false) == 2 && ProcessCount(view.m_traceView, true) == 1, "refresh live process additions and exits") ||
				!check(t.b.Command('N'), "start overlapping producer")) return false;
			break;
		case 4:
			if (!check(selected(t.b) && LiveCount(view) == 2, "show overlapping traces and automatically select the new build") ||
				!check(view.ActivateTraceTab(t.a.Key()) && view.ToggleTracePin(t.a.Key()), "switch to and pin the other live trace") ||
				!check(t.b.Command('S') && t.b.Command('N'), "restart the other producer")) return false;
			break;
		case 5:
			if (!check(selected(t.a) && LiveCount(view) == 2, "new builds must not steal a pinned trace") ||
				!check(view.ToggleTracePin(t.a.Key()), "unpin and return to following live builds")) return false;
			break;
		case 6:
			if (!check(selected(t.b), "follow the pending new trace after unpin") ||
				!check(t.a.Command('S') && t.b.Command('S'), "finish both builds")) return false;
			break;
		case 7:
			if (!check(LiveCount(view) == 0 && view.m_traceView.finished, "finish the selected trace while continuing to listen") ||
				!check(t.a.Command('N'), "start another build after the channel was empty")) return false;
			break;
		case 8:
			if (!check(selected(t.a) && !view.m_traceView.finished, "automatically resume after an idle channel") ||
				!check(t.b.Command('N') && t.b.Command('D'), "publish a mapping that closes before attachment")) return false;
			break;
		case 9:
			if (!check(selected(t.a) && !view.m_traceView.finished, "ignore a vanished mapping without crashing or replacing the active trace") ||
				!check(t.a.Command('X') && t.b.Command('X'), "simulate abrupt producer exits")) return false;
			break;
		case 10:
			if (!check(LiveCount(view) == 0 && view.m_traceView.finished && ProcessCount(view.m_traceView, true) == 0,
				"prune dead producers and stop their active processes") ||
				!check(t.a.Start(t.channel) && t.a.Command('N'), "start a fresh producer after crashes")) return false;
			break;
		case 11:
			if (!check(selected(t.a) && !view.m_traceView.finished && LiveCount(view) == 1, "recover and display a fresh live build")) return false;
			finished = true;
			logger.Info(TC("PASS: live mappings, delayed startup, active updates, overlapping traces, pin/unpin, completion, new builds, stale mappings and producer crashes"));
			break;
		default: break;
		}
		++t.stage;
		return true;
	}
}
