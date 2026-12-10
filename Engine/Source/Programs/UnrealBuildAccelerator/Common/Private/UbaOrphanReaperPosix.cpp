// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaOrphanReaperPosix.h"

#if !PLATFORM_WINDOWS
#include "UbaLogger.h"
#include "UbaPlatform.h"
#include "UbaStringBuffer.h"
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <unistd.h>

extern char** environ;
#endif

#if PLATFORM_LINUX
#include "UbaLinuxRawSyscall.h"
#include "UbaTimer.h"
#include "UbaHash.h"
#include <dirent.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#ifndef __NR_pidfd_open
#define __NR_pidfd_open 434
#endif
#elif PLATFORM_MAC
#include <libproc.h>
#endif

namespace uba
{
	#if PLATFORM_LINUX
	// This process will become the parent of a process if it becomes orphaned
	void SetSubReaper() { static bool subreaper = []() { prctl(PR_SET_CHILD_SUBREAPER, 1, 0, 0, 0); return true; }(); }
	#endif

	#if PLATFORM_LINUX
	static char g_orphanReaperCgroup[512];
	static char g_orphanReaperTag[96];
	static pid_t g_orphanReaperOwner;

	void AddProcessToOrphanReaper(int processId)
	{
		// Add wrapper to session cgroup so the host-exit watchdog's cgroup.kill reaches every descendant atomically.
		if (const char* cgroup = GetOrphanReaperCgroup(); cgroup && *cgroup)
		{
			char path[700];
			int n = snprintf(path, sizeof(path), "%s/cgroup.procs", cgroup);
			if (n > 0 && n < (int)sizeof(path))
			{
				int fd = ::open(path, O_WRONLY | O_CLOEXEC);
				if (fd >= 0)
				{
					char buf[16];
					int m = snprintf(buf, sizeof(buf), "%d\n", processId);
					if (m > 0) (void)::write(fd, buf, size_t(m));
					::close(fd);
				}
			}
		}
	}

	const char* GetOrphanReaperCgroup() { return g_orphanReaperCgroup; }
	const char* GetOrphanReaperTag() { return g_orphanReaperOwner == getpid() ? g_orphanReaperTag : ""; }

	static bool TaskHasSessionTag(pid_t p, const char* tag, size_t tagLen)
	{
		char path[64];
		int n = snprintf(path, sizeof(path), "/proc/%d/environ", (int)p);
		if (n <= 0 || (u32)n >= sizeof(path)) return false;
		int fd = ::open(path, O_RDONLY | O_CLOEXEC);
		if (fd < 0) return false;
		char buf[8192];
		ssize_t r = ::read(fd, buf, sizeof(buf) - 1);
		::close(fd);
		if (r <= 0) return false;
		for (ssize_t i = 0; i < r; )
		{
			const char* entry = buf + i;
			ssize_t entryLen = 0;
			while (i + entryLen < r && buf[i + entryLen]) ++entryLen;
			if (entryLen > 20 && strncmp(entry, "UBA_SESSION_PROCESS=", 20) == 0)
				return entryLen == (ssize_t)(20 + tagLen) && strncmp(entry + 20, tag, tagLen) == 0;
			i += entryLen + 1;
		}
		return false;
	}

	// Two passes catch fork()s racing with the walk. Caller handles the leader.
	static void KillDescendantsViaProc(pid_t rootPid)
	{
		char legacyTag[16];
		const char* hostTag = GetOrphanReaperTag();
		if (!*hostTag)
		{
			snprintf(legacyTag, sizeof(legacyTag), "%d", int(getpid()));
			hostTag = legacyTag;
		}
		size_t hostTagLen = strlen(hostTag);

		pid_t stack[1024];
		u32 stackSize = 0;
		stack[stackSize++] = rootPid;

		for (int pass = 0; pass < 2; ++pass)
		{
			u32 cursor = 0;
			if (pass) stack[stackSize++] = rootPid;

			while (cursor < stackSize && stackSize < sizeof(stack)/sizeof(stack[0]) - 64)
			{
				pid_t p = stack[cursor++];

				char taskDir[64];
				int n = snprintf(taskDir, sizeof(taskDir), "/proc/%d/task", (int)p);
				if (n <= 0 || (u32)n >= sizeof(taskDir)) continue;
				DIR* d = ::opendir(taskDir);
				if (!d) continue;
				while (struct dirent* e = ::readdir(d))
				{
					if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
					char childrenPath[128];
					n = snprintf(childrenPath, sizeof(childrenPath), "%s/%s/children", taskDir, e->d_name);
					if (n <= 0 || (u32)n >= sizeof(childrenPath)) continue;
					int fd = ::open(childrenPath, O_RDONLY | O_CLOEXEC);
					if (fd < 0) continue;
					char buf[4096];
					ssize_t r = ::read(fd, buf, sizeof(buf) - 1);
					::close(fd);
					if (r <= 0) continue;
					buf[r] = 0;
					char* tok = buf;
					while (*tok)
					{
						while (*tok && (*tok < '0' || *tok > '9')) ++tok;
						if (!*tok) break;
						pid_t cp = 0;
						while (*tok >= '0' && *tok <= '9') { cp = cp * 10 + (*tok - '0'); ++tok; }
						if (cp <= 1 || cp == rootPid) continue;
						if (hostTagLen && !TaskHasSessionTag(cp, hostTag, hostTagLen)) continue;
						::kill(cp, SIGKILL);
						if (stackSize < sizeof(stack)/sizeof(stack[0]))
							stack[stackSize++] = cp;
					}
				}
				::closedir(d);
			}
		}
	}
	#endif

	#if PLATFORM_MAC
	// No environ-via-/proc on macOS; can't filter by UBA_SESSION_PROCESS like the Linux variant.
	static void KillDescendantsViaProc(pid_t rootPid)
	{
		pid_t stack[1024];
		u32 stackSize = 0;
		stack[stackSize++] = rootPid;

		for (int pass = 0; pass < 2; ++pass)
		{
			u32 cursor = 0;
			if (pass) stack[stackSize++] = rootPid;

			while (cursor < stackSize && stackSize < sizeof(stack)/sizeof(stack[0]) - 64)
			{
				pid_t p = stack[cursor++];
				pid_t kids[256];
				int n = proc_listpids(PROC_PPID_ONLY, (uint32_t)p, kids, (int)sizeof(kids));
				if (n <= 0) continue;
				int count = n / (int)sizeof(pid_t);
				for (int i = 0; i < count; ++i)
				{
					pid_t cp = kids[i];
					if (cp <= 1 || cp == rootPid) continue;
					::kill(cp, SIGKILL);
					if (stackSize < sizeof(stack)/sizeof(stack[0]))
						stack[stackSize++] = cp;
				}
			}
		}
	}
	#endif

	#if PLATFORM_LINUX || PLATFORM_MAC
	void CancelProcessTree(int leaderPid)
	{
		if (leaderPid <= 1) return;
		::kill(-leaderPid, SIGKILL);
		KillDescendantsViaProc((pid_t)leaderPid);
		::kill((pid_t)leaderPid, SIGKILL);
	}
	#endif

	#if PLATFORM_LINUX

	// Build /sys/fs/cgroup<rel>/uba-<pid>/ from /proc/self/cgroup's v2 line `0::<rel>` and mkdir.
	// Failure (EACCES/EROFS/no cgroupv2/no delegation) leaves the path empty; watchdog falls back
	// to /proc-walk by UBA_SESSION_PROCESS env-var match — same correctness, just not kernel-atomic.
	static void TryCreateSessionCgroup()
	{
		int fd = ::open("/proc/self/cgroup", O_RDONLY | O_CLOEXEC);
		if (fd >= 0)
		{
			char buf[1024];
			ssize_t n = ::read(fd, buf, sizeof(buf) - 1);
			::close(fd);
			if (n > 0)
			{
				buf[n] = 0;
				const char* line = buf;
				while (line && *line)
				{
					if (line[0] == '0' && line[1] == ':' && line[2] == ':')
					{
						const char* path = line + 3;
						const char* eol = path;
						while (*eol && *eol != '\n') ++eol;
						const char base[] = "/sys/fs/cgroup";
						constexpr u32 baseLen = sizeof(base) - 1;
						u32 rel = u32(eol - path);
						if (baseLen + rel + 32 < sizeof(g_orphanReaperCgroup))
						{
							char tmp[sizeof(g_orphanReaperCgroup)];
							int len = snprintf(tmp, sizeof(tmp), "%s%.*s/uba-%d", base, (int)rel, path, (int)::getpid());
							if (len > 0 && ::mkdir(tmp, 0755) == 0)
								memcpy(g_orphanReaperCgroup, tmp, size_t(len) + 1);
						}
						break;
					}
					while (*line && *line != '\n') ++line;
					if (*line == '\n') ++line;
				}
			}
		}

		// UBA_VERBOSE_ORPHAN_REAPER=1 prints how to enable cgroup v2 delegation (Delegate=yes in user@.service.d).
		if (!g_orphanReaperCgroup[0])
		{
			const char* v = getenv("UBA_VERBOSE_ORPHAN_REAPER");
			if (v && *v && *v != '0')
			{
				LoggerWithWriter logger(g_consoleLogWriter);
				logger.Info(TC("Orphan reaper using /proc-walk fallback (cgroup v2 delegation unavailable). "
					"For kernel-atomic cgroup.kill: "
					"sudo mkdir -p /etc/systemd/system/user@.service.d && "
					"echo -e '[Service]\\nDelegate=yes' | sudo tee /etc/systemd/system/user@.service.d/delegate.conf && "
					"sudo systemctl daemon-reexec, then log out and back in."));
			}
		}
	}

	// Args: $1=host_pid  $2=cgroup_path  $3=host_pgid (empty when shared)  $4=owner_tag.
	// /proc walk catches setsid/nsjail descendants that kill(-pgid) misses; three passes catch grandchildren.
	static const char kWatchdogScript[] =
		"while kill -0 \"$1\" 2>/dev/null; do sleep 0.2; done; "
		"if [ -n \"$2\" ] && [ -d \"$2\" ]; then "
		"  printf 1 > \"$2/cgroup.kill\" 2>/dev/null; "
		"  rmdir \"$2\" 2>/dev/null; "
		"else "
		"  if [ -n \"$3\" ]; then kill -s KILL -- -\"$3\" 2>/dev/null; fi; "
		"  self=$$; pass=0; "
		"  while [ $pass -lt 3 ]; do "
		"    killed=0; "
		"    for d in /proc/[0-9]*; do "
		"      p=${d#/proc/}; "
		"      [ \"$p\" = \"$self\" ] && continue; "
		// Wrap pipe in (...) 2>/dev/null so the shell's own redirect-failure message is suppressed too.
		"      if ( tr '\\0' '\\n' < \"$d/environ\" | grep -Fqx \"UBA_SESSION_PROCESS=$4\" ) 2>/dev/null; then "
		"        kill -KILL \"$p\" 2>/dev/null && killed=1; "
		"      fi; "
		"    done; "
		"    [ $killed -eq 0 ] && break; "
		"    sleep 0.1; pass=$((pass+1)); "
		"  done; "
		"fi";

	// Post-fork helpers use raw syscalls and stack storage, avoiding inherited libc locks.
	static bool WatchHasTag(u32 pid, const char* tag, size_t tagLen)
	{
		char path[64];
		char* out = path;
		for (const char* p = "/proc/"; *p;) *out++ = *p++;
		char digits[10];
		u32 count = 0;
		do { digits[count++] = char('0' + pid % 10); pid /= 10; } while (pid);
		while (count) *out++ = digits[--count];
		for (const char* p = "/environ"; (*out++ = *p++);) {}
		long fd = RawSyscallDirect(SYS_openat, AT_FDCWD, (long)path, O_RDONLY | O_CLOEXEC).r1;
		if (fd < 0) return false;
		constexpr char prefix[] = "UBA_SESSION_PROCESS=";
		constexpr size_t prefixLen = sizeof(prefix) - 1;
		char buffer[4096];
		size_t position = 0;
		bool matches = true, found = false;
		for (;;)
		{
			long bytes = RawSyscallDirect(SYS_read, fd, (long)buffer, sizeof(buffer)).r1;
			if (bytes == -EINTR) continue;
			if (bytes <= 0) break;
			for (long i = 0; i < bytes; ++i)
			{
				char c = buffer[i];
				if (!c)
				{
					if (matches && position == prefixLen + tagLen) { found = true; break; }
					position = 0; matches = true;
					continue;
				}
				char expected = position < prefixLen ? prefix[position] :
					(position < prefixLen + tagLen ? tag[position - prefixLen] : 0);
				matches &= c == expected;
				++position;
			}
			if (found) break;
		}
		RawSyscallDirect(SYS_close, fd, 0, 0);
		return found;
	}

	template<typename Func>
	static void WatchVisitNumeric(const char* path, const Func& visit)
	{
		long scanFd = RawSyscallDirect(SYS_openat, AT_FDCWD, (long)path, O_RDONLY | O_DIRECTORY | O_CLOEXEC).r1;
		if (scanFd < 0) return;
		char buffer[8192] = {}; // getdents64 fills it through a raw syscall the analyzer cannot see
		for (;;)
		{
			long bytes = RawSyscallDirect(SYS_getdents64, scanFd, (long)buffer, sizeof(buffer)).r1;
			if (bytes == -EINTR) continue;
			if (bytes <= 0) break;
			for (long offset = 0; offset + 20 <= bytes;)
			{
				// Linux dirent64: reclen at16, name at19.
				u16 length;
				memcpy(&length, buffer + offset + 16, sizeof(length));
				if (length < 20 || offset + length > bytes) break;
				const char* name = buffer + offset + 19;
				u32 value = 0;
				bool valid = false;
				for (u32 i = 0; i < u32(length - 19); ++i)
				{
					if (!name[i]) { valid = i != 0; break; }
					if (name[i] < '0' || name[i] > '9' || value > 214748364u) break;
					value = value * 10 + u32(name[i] - '0');
					if (value > 0x7fffffff) break;
				}
				if (valid) visit(value, int(scanFd));
				offset += length;
			}
		}
		RawSyscallDirect(SYS_close, scanFd, 0, 0);
	}

	static void WatchCloseInheritedFds(int keep)
	{
		long low = keep > 0 ? RawSyscallDirect(436 /* close_range */, 0, keep - 1, 0).r1 : 0;
		long high = RawSyscallDirect(436, keep < 0 ? 0 : long(keep) + 1, 0xffffffffu, 0).r1;
		if (low == 0 && high == 0)
			return;
		// Leave room for the /proc scan even if the inherited descriptor table was full.
		for (int fd = 0; fd != 3; ++fd)
			if (fd != keep) RawSyscallDirect(SYS_close, fd, 0, 0);
		WatchVisitNumeric("/proc/self/fd", [keep](u32 fd, int scanFd)
		{
			if (int(fd) != keep && int(fd) != scanFd) RawSyscallDirect(SYS_close, fd, 0, 0);
		});
	}

	static void WatchSleep(u32 milliseconds)
	{
		timespec delay {long(milliseconds / 1000), long(milliseconds % 1000) * 1000000};
		while (RawSyscallDirect(SYS_nanosleep, (long)&delay, (long)&delay, 0).r1 == -EINTR) {}
	}

	static bool WatchKillCgroup()
	{
		if (!g_orphanReaperCgroup[0]) return false;
		char path[sizeof(g_orphanReaperCgroup) + 16];
		char* out = path;
		for (const char* p = g_orphanReaperCgroup; *p;) *out++ = *p++;
		for (const char* p = "/cgroup.kill"; (*out++ = *p++);) {}
		long fd = RawSyscallDirect(SYS_openat, AT_FDCWD, (long)path, O_WRONLY | O_CLOEXEC).r1;
		if (fd < 0) return false;
		long result;
		do { result = RawSyscallDirect(SYS_write, fd, (long)"1", 1).r1; } while (result == -EINTR);
		RawSyscallDirect(SYS_close, fd, 0, 0);
		if (result != 1) return false;
		for (u32 i = 0; i != 5; ++i)
		{
			if (RawSyscallDirect(SYS_unlinkat, AT_FDCWD, (long)g_orphanReaperCgroup, AT_REMOVEDIR).r1 == 0) break;
			WatchSleep(20);
		}
		return true;
	}

	static void WatchKillTagged(const char* tag, size_t tagLen)
	{
		u32 self = u32(RawSyscallDirect(SYS_getpid, 0, 0, 0).r1);
		for (u32 pass = 0; pass != 3; ++pass)
		{
			bool killed = false;
			WatchVisitNumeric("/proc", [&](u32 pid, int)
			{
				if (pid <= 1 || pid == self) return;
				// Pin the target before reading its tag. Never signal a reused PID after ESRCH.
				long handle = RawSyscallDirect(__NR_pidfd_open, pid, 0, 0).r1;
				if (handle == -ESRCH) return;
				if (WatchHasTag(pid, tag, tagLen))
				{
					long result = handle >= 0 ? RawSyscallDirect(424 /* pidfd_send_signal */, handle, SIGKILL, 0, 0).r1 :
						RawSyscallDirect(SYS_kill, pid, SIGKILL, 0).r1;
					// Some filters permit pidfd_open but deny signalling. Recheck before using
					// the same numeric-kill fallback required on kernels without pidfds.
					if (handle >= 0 && (result == -ENOSYS || result == -EPERM) && WatchHasTag(pid, tag, tagLen))
						result = RawSyscallDirect(SYS_kill, pid, SIGKILL, 0).r1;
					killed |= result == 0;
				}
				if (handle >= 0) RawSyscallDirect(SYS_close, handle, 0, 0);
			});
			if (!killed) break;
			WatchSleep(100);
		}
	}

	static void WatchWaitForParent(int parentFd, pid_t parentPid)
	{
		bool exited = false;
		if (parentFd >= 0)
		{
			pollfd descriptor {parentFd, POLLIN, 0};
			long result;
			do { result = RawSyscallDirect(SYS_ppoll, (long)&descriptor, 1, 0, 0, 0).r1; } while (result == -EINTR);
			exited = result > 0 && (descriptor.revents & (POLLIN | POLLHUP));
			RawSyscallDirect(SYS_close, parentFd, 0, 0);
		}
		// Old or filtered kernels: no helpers or process scans while the owner lives.
		while (!exited && RawSyscallDirect(SYS_getppid, 0, 0, 0).r1 == parentPid)
		{
			timespec delay {0, 200000000};
			RawSyscallDirect(SYS_nanosleep, (long)&delay, 0, 0);
		}
	}

	// True when we are the foreground process group of our controlling terminal, and so the target of its
	// ctrl-c. /dev/tty resolves the terminal even when stdin and stdout are redirected to files.
	static bool IsTerminalForegroundGroup()
	{
		int fd = ::open("/dev/tty", O_RDONLY | O_CLOEXEC);
		if (fd == -1)
			return false;
		pid_t foreground = tcgetpgrp(fd);
		::close(fd);
		return foreground != -1 && foreground == getpgrp();
	}

	void SetupOrphanReaper(bool nativeWait)
	{
		pid_t parentPid = getpid();
		if (g_orphanReaperOwner != parentPid)
		{
			// Initialize before launching work; a forked host starts its own lifetime.
			Guid nonce;
			if (CreateGuid(nonce))
				snprintf(g_orphanReaperTag, sizeof(g_orphanReaperTag), "%d:%s", int(parentPid), GuidToString(nonce).str);
			else
				snprintf(g_orphanReaperTag, sizeof(g_orphanReaperTag), "%d:%llu", int(parentPid), (unsigned long long)GetTime());
			g_orphanReaperOwner = parentPid;
			g_orphanReaperCgroup[0] = 0; // Do not retain a fork parent's cgroup if creation fails.
		}

		// Leaving the terminal's process group would break ctrl-c, so a foreground build forgoes the
		// group kill and relies on cgroup.kill or the /proc walk instead.
		bool isForeground = IsTerminalForegroundGroup();
		if (!isForeground)
			if (setpgid(0, 0) != 0 && errno != EPERM) {}

		TryCreateSessionCgroup();

		pid_t parentPgid = isForeground ? 0 : getpgrp();
		char hostStr[16];
		snprintf(hostStr, sizeof(hostStr), "%d", int(parentPid));
		size_t tagLen = strlen(g_orphanReaperTag);

		// Acquire before fork so the handle identifies this owner even if it exits immediately.
		int parentFd = nativeWait ? int(RawSyscallDirect(__NR_pidfd_open, parentPid, 0, 0).r1) : -1;
		pid_t watcher = fork();
		if (watcher != 0)
		{
			if (parentFd >= 0) ::close(parentFd);
			return;
		}
		if (watcher == 0)
		{
			RawSyscallDirect(SYS_setpgid, 0, 0, 0); // leave the host's group before cleanup
			RawSyscallDirect(SYS_prctl, PR_SET_NAME, (long)"uba-orphankill", 0);
			WatchCloseInheritedFds(parentFd);
			if (nativeWait)
			{
				WatchWaitForParent(parentFd, parentPid);
				if (!WatchKillCgroup())
				{
					if (parentPgid) RawSyscallDirect(SYS_kill, -parentPgid, SIGKILL, 0);
					WatchKillTagged(g_orphanReaperTag, tagLen);
				}
				RawSyscallDirect(SYS_exit_group, 0, 0, 0);
				__builtin_unreachable();
			}

			char pgidStr[16];
			// An empty pgid disables the group kill; "0" would mean the watchdog's own group.
			if (parentPgid)
				snprintf(pgidStr, sizeof(pgidStr), "%d", (int)parentPgid);
			else
				pgidStr[0] = 0;
			const char* cgroupArg = g_orphanReaperCgroup[0] ? g_orphanReaperCgroup : "";
			char* argv[] = { (char*)"uba-orphankill", (char*)"-c", (char*)kWatchdogScript, (char*)"uba-orphankill", hostStr, (char*)cgroupArg, pgidStr, g_orphanReaperTag, nullptr };
			execve("/bin/sh", argv, ::environ);
			_exit(127);
		}
	}
	#endif // PLATFORM_LINUX (SetupOrphanReaper)

	#if PLATFORM_MAC
	// `ps -E -ww -ax` prints env after command; awk match is anywhere on the line.
	static const char kMacWatchdogScript[] =
		"while kill -0 \"$1\" 2>/dev/null; do sleep 0.2; done; "
		"self=$$; pass=0; "
		"while [ $pass -lt 3 ]; do "
		"  killed=0; "
		"  for p in $(ps -E -ww -ax -o pid=,command= 2>/dev/null | "
		"             awk -v t=\"UBA_SESSION_PROCESS=$1\" -v me=\"$self\" "
		"                 '$0 ~ t && $1 != me { print $1 }'); do "
		"    kill -KILL \"$p\" 2>/dev/null && killed=1; "
		"  done; "
		"  [ $killed -eq 0 ] && break; "
		"  sleep 0.1; pass=$((pass+1)); "
		"done";

	void SetupOrphanReaper(bool /*nativeWait*/)
	{
		pid_t parentPid = getpid();

		pid_t watcher = fork();
		if (watcher < 0)
			return;
		if (watcher == 0)
		{
			setsid(); // detach so host's session-end signals don't kill us

			char hostStr[16];
			snprintf(hostStr, sizeof(hostStr), "%d", (int)parentPid);
			char* argv[] = { (char*)"uba-orphankill", (char*)"-c", (char*)kMacWatchdogScript, (char*)"uba-orphankill", hostStr, nullptr };
			execve("/bin/sh", argv, ::environ);
			_exit(127);
		}
	}
	#endif // PLATFORM_MAC

	#if !PLATFORM_WINDOWS
	void AppendOrphanReaperEnvironment(StringBufferBase& out)
	{
		out.Append("UBA_SESSION_PROCESS=");
		#if PLATFORM_LINUX
		const char* sessionTag = GetOrphanReaperTag();
		if (*sessionTag) out.Append(sessionTag);
		else out.AppendValue(getpid());
		#else
		out.AppendValue(getpid());
		#endif
	}
	#endif
}
