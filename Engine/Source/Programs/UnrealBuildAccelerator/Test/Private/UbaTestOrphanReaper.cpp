// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "UbaOrphanReaperPosix.h"
#include "UbaTest.h"
#include "UbaEnvironment.h"

UBA_DEFINE_TEST_GROUP(OrphanReaper, 135)

#if PLATFORM_LINUX
#include <errno.h>
#include <fcntl.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace uba
{
	static bool TestOrphanReaperFds(LoggerWithWriter& logger, bool forceFallback)
	{
		int pipeFds[2];
		CHECK_TRUE(pipe(pipeFds) == 0);
		auto closePipe = MakeGuard([&]() { close(pipeFds[0]); if (pipeFds[1] >= 0) close(pipeFds[1]); });
		int control[2];
		CHECK_TRUE(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, control) == 0);
		auto closeControl = MakeGuard([&]() { close(control[0]); if (control[1] >= 0) close(control[1]); });
		pid_t owner = fork();
		CHECK_TRUE(owner >= 0);
		if (owner == 0)
		{
			close(control[0]);
			close(pipeFds[0]);
			if (setsid() < 0) _exit(10); // isolate the test's process groups
			if (forceFallback)
			{
				// Test-only ENOSYS for close_range, inherited by this owner's watchdog.
				sock_filter filter[] = {
					BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
					BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, 436, 0, 1),
					BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | ENOSYS),
					BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
				};
				sock_fprog program { u16(sizeof_array(filter)), filter };
				if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program)) _exit(11);
			}
			for (int fd = 0; fd != 3; ++fd)
				if (dup2(pipeFds[1], fd) < 0) _exit(12);
			rlimit limit;
			if (getrlimit(RLIMIT_NOFILE, &limit) != 0) _exit(13);
			int high = fcntl(pipeFds[1], F_DUPFD, limit.rlim_cur > 4096 ? 4096 : 256);
			if (high < 0) _exit(14);
			SetupOrphanReaper(true);
			char path[96], children[64] = {};
			snprintf(path, sizeof(path), "/proc/self/task/%d/children", int(getpid()));
			int fd = open(path, O_RDONLY);
			if (fd < 0 || read(fd, children, sizeof(children) - 1) <= 0) _exit(15);
			close(fd);
			pid_t watcher = pid_t(strtol(children, nullptr, 10));
			if (watcher <= 1) _exit(16);
			close(pipeFds[1]);
			close(high);
			for (int stdFd = 0; stdFd != 3; ++stdFd) close(stdFd);
			if (send(control[1], &watcher, sizeof(watcher), MSG_NOSIGNAL) != sizeof(watcher)) _exit(17);
			pollfd done {control[1], POLLIN, 0};
			poll(&done, 1, 5000);
			// Keep the owner alive until the parent has checked EOF, then reap its watchdog.
			kill(-watcher, SIGKILL);
			kill(watcher, SIGKILL);
			while (waitpid(watcher, nullptr, 0) < 0 && errno == EINTR) {}
			_exit(0);
		}
		close(control[1]); control[1] = -1;
		close(pipeFds[1]); pipeFds[1] = -1;
		auto stopOwner = MakeGuard([&]()
		{
			send(control[0], "x", 1, MSG_NOSIGNAL);
			while (waitpid(owner, nullptr, 0) < 0 && errno == EINTR) {}
		});
		pollfd ready {control[0], POLLIN, 0};
		CHECK_TRUE(poll(&ready, 1, 3000) == 1);
		pid_t watcher = 0;
		CHECK_TRUE(recv(control[0], &watcher, sizeof(watcher), 0) == sizeof(watcher) && watcher > 1);
		pollfd output {pipeFds[0], POLLIN, 0};
		CHECK_TRUEF(poll(&output, 1, 3000) == 1 && (output.revents & POLLHUP), TC("Watchdog retained inherited pipe descriptors (fallback=%u)"), u32(forceFallback));
		char byte;
		CHECK_TRUE(read(pipeFds[0], &byte, 1) == 0);
		CHECK_TRUE(kill(owner, 0) == 0);
		char path[64], executable[512];
		snprintf(path, sizeof(path), "/proc/%d/exe", int(watcher));
		CHECK_TRUE(readlink(path, executable, sizeof(executable)) > 0); // live watchdog, not a zombie
		return true;
	}

	UBA_TEST(OrphanReaper, CloseInheritedFds)
	{
		return TestOrphanReaperFds(logger, false);
	}

	UBA_TEST(OrphanReaper, CloseInheritedFdsFallback)
	{
		return TestOrphanReaperFds(logger, true);
	}

	static bool TestOrphanReaperWait(LoggerWithWriter& logger, int deniedSyscall, bool nativeCleanup = false, int deniedError = ENOSYS, bool nativeWait = true, bool noRandom = false)
	{
		StringBuffer<> testApp;
		GetTestAppPath(logger, testApp);
		// Adopt and reap only this test's orphaned children; restore the caller's policy.
		int wasSubreaper = 0;
		CHECK_TRUE(prctl(PR_GET_CHILD_SUBREAPER, &wasSubreaper) == 0);
		CHECK_TRUE(prctl(PR_SET_CHILD_SUBREAPER, 1) == 0);
		auto restoreSubreaper = MakeGuard([&]() { prctl(PR_SET_CHILD_SUBREAPER, wasSubreaper); });
		int control[2];
		CHECK_TRUE(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, control) == 0);
		auto closeControl = MakeGuard([&]() { close(control[0]); if (control[1] >= 0) close(control[1]); });
		pid_t owner = fork();
		CHECK_TRUE(owner >= 0);
		struct Children { pid_t watcher; pid_t worker; char tag[96]; } children {};
		if (owner == 0)
		{
			close(control[0]);
			if (setsid() < 0) _exit(20);
			if (nativeCleanup || !nativeWait)
			{
				// This fork owns no cgroup. Select the /proc fallback even on delegated test hosts.
				const_cast<char*>(GetOrphanReaperCgroup())[0] = 0;
				sock_filter filter[] = {
					BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
					BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_execve, 0, 1),
					BPF_STMT(BPF_RET | BPF_K, nativeWait ? SECCOMP_RET_ERRNO | EPERM : SECCOMP_RET_ALLOW),
					BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_execveat, 0, 1),
					BPF_STMT(BPF_RET | BPF_K, nativeWait ? SECCOMP_RET_ERRNO | EPERM : SECCOMP_RET_ALLOW),
					#ifdef SYS_mkdir
					BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_mkdir, 0, 1),
					BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
					#endif
					BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, SYS_mkdirat, 0, 1),
					BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | EPERM),
					BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
				};
				sock_fprog program { u16(sizeof_array(filter)), filter };
				if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program)) _exit(28);
			}
			if (deniedSyscall)
			{
				sock_filter filter[] = {
					BPF_STMT(BPF_LD | BPF_W | BPF_ABS, 0),
					BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, u32(deniedSyscall), 0, 1),
					BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ERRNO | u32(deniedError)),
					BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
				};
				sock_fprog program { u16(sizeof_array(filter)), filter };
				if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) || prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &program)) _exit(21);
			}
			if (*GetOrphanReaperTag()) _exit(29); // A fork must not reuse its parent's owner tag.
			rlimit originalLimit {};
			if (noRandom)
			{
				if (getrlimit(RLIMIT_NOFILE, &originalLimit)) _exit(32);
				rlimit limit = originalLimit; limit.rlim_cur = 0;
				if (setrlimit(RLIMIT_NOFILE, &limit)) _exit(33);
			}
			SetupOrphanReaper(nativeWait);
			if (noRandom && setrlimit(RLIMIT_NOFILE, &originalLimit)) _exit(34);
			snprintf(children.tag, sizeof(children.tag), "%s", GetOrphanReaperTag());
			char path[96], pids[64] = {};
			snprintf(path, sizeof(path), "/proc/self/task/%d/children", int(getpid()));
			int fd = open(path, O_RDONLY);
			if (fd < 0 || read(fd, pids, sizeof(pids) - 1) <= 0) _exit(22);
			close(fd);
			children.watcher = pid_t(strtol(pids, nullptr, 10));
			if (children.watcher <= 1) _exit(23);
			children.worker = fork();
			if (children.worker < 0) _exit(24);
			if (children.worker == 0)
			{
				close(control[1]);
				if (!nativeWait && nativeCleanup)
				{
					// Exercise shell tag cleanup independently of its existing group-kill syntax.
					char tag[128];
					snprintf(tag, sizeof(tag), "UBA_SESSION_PROCESS=%s", children.tag);
					char* args[] = {testApp.data, (char*)"-orphanwait", nullptr};
					char* env[] = {tag, nullptr};
					execve(testApp.data, args, env);
					_exit(35);
				}
				for (;;) pause(); // same owner group, to exercise existing cleanup after the wait
			}
			if (const char* cgroup = GetOrphanReaperCgroup(); *cgroup)
			{
				char cgroupFile[544], workerPid[16];
				snprintf(cgroupFile, sizeof(cgroupFile), "%s/cgroup.procs", cgroup);
				int length = snprintf(workerPid, sizeof(workerPid), "%d", int(children.worker));
				int groupFd = open(cgroupFile, O_WRONLY);
				if (groupFd < 0 || write(groupFd, workerPid, length) != length) _exit(26);
				close(groupFd);
			}
			if (send(control[1], &children, sizeof(children), MSG_NOSIGNAL) != sizeof(children)) _exit(25);
			// Avoid libc poll: on ARM64 it can use the ppoll syscall denied by one case.
			timeval timeout {10, 0};
			if (setsockopt(control[1], SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) != 0) _exit(27);
			char done;
			recv(control[1], &done, 1, 0);
			_exit(0);
		}
		close(control[1]); control[1] = -1;
		auto stopChildren = MakeGuard([&]()
		{
			kill(-owner, SIGKILL);
			kill(owner, SIGKILL);
			if (children.watcher > 1) { kill(-children.watcher, SIGKILL); kill(children.watcher, SIGKILL); }
			if (children.worker > 1) kill(children.worker, SIGKILL);
			while (waitpid(owner, nullptr, 0) < 0 && errno == EINTR) {}
			for (pid_t pid : {children.worker, children.watcher})
				if (pid > 1) while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
			// A baseline shell may have a sleep child in the watcher's process group.
			if (children.watcher > 1)
				while (waitpid(-children.watcher, nullptr, 0) > 0 || errno == EINTR) {}
		});
		pid_t tagged[2] {}, unrelated[4] {};
		auto stopTagged = MakeGuard([&]()
		{
			for (pid_t pid : {tagged[0], tagged[1], unrelated[0], unrelated[1], unrelated[2], unrelated[3]})
				if (pid > 1)
				{
					kill(pid, SIGKILL);
					while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {}
				}
		});
		pollfd ready {control[0], POLLIN, 0};
		CHECK_TRUE(poll(&ready, 1, 3000) == 1);
		CHECK_TRUE(recv(control[0], &children, sizeof(children), MSG_WAITALL) == sizeof(children));
		CHECK_TRUE(children.watcher > 1 && children.worker > 1);
		char* suffix = nullptr;
		CHECK_TRUE(strtol(children.tag, &suffix, 10) == owner && *suffix == ':' && suffix[1]);
		if (noRandom)
			for (const char* p = suffix + 1; *p; ++p) CHECK_TRUE(*p >= '0' && *p <= '9');
		if (nativeCleanup)
		{
			// Procfs exposes the exec environment, not later setenv calls. Put the large
			// fixture's tag beyond 8KiB and across a 4KiB read boundary.
			char padding[32760];
			memset(padding, 'x', sizeof(padding));
			padding[0] = 'P'; padding[1] = '='; padding[sizeof(padding) - 1] = 0;
			for (u32 i = 0; i != 6; ++i)
			{
				char tag[160];
				if (i == 3 || i == 4)
					snprintf(tag, sizeof(tag), "UBA_SESSION_PROCESS=%d%s", int(owner), i == 3 ? ":other" : "");
				else
					snprintf(tag, sizeof(tag), "%sUBA_SESSION_PROCESS=%s%s", i == 2 ? "X" : "", children.tag, i == 5 ? "0" : "");
				pid_t& pid = i < 2 ? tagged[i] : unrelated[i - 2];
				pid = fork();
				CHECK_TRUE(pid >= 0);
				if (!pid)
				{
					close(control[0]);
					if (setsid() < 0) _exit(30);
					char* args[] = {testApp.data, (char*)"-orphanwait", nullptr};
					char* env[] = {i == 1 ? padding : tag, i == 1 ? tag : nullptr, nullptr};
					execve(testApp.data, args, env);
					_exit(31);
				}
				// Require exec and setsid to finish before allowing owner exit.
				bool started = false;
				for (u32 attempt = 0; attempt != 300; ++attempt)
				{
					char path[64], executable[1024] {};
					snprintf(path, sizeof(path), "/proc/%d/exe", int(pid));
					if (readlink(path, executable, sizeof(executable) - 1) > 0 && strcmp(executable, testApp.data) == 0 && getsid(pid) == pid)
					{ started = true; break; }
					Sleep(10);
				}
				CHECK_TRUE(started);
			}
		}
		Sleep(300); // Give the watchdog time to start before checking its executable.
		char path[96], selfExe[512] = {}, watcherExe[512] = {};
		CHECK_TRUE(readlink("/proc/self/exe", selfExe, sizeof(selfExe) - 1) > 0);
		snprintf(path, sizeof(path), "/proc/%d/exe", int(children.watcher));
		CHECK_TRUE(readlink(path, watcherExe, sizeof(watcherExe) - 1) > 0);
		CHECK_TRUE((strcmp(selfExe, watcherExe) == 0) == nativeWait);
		snprintf(path, sizeof(path), "/proc/%d/task/%d/children", int(children.watcher), int(children.watcher));
		int fd = open(path, O_RDONLY);
		CHECK_TRUE(fd >= 0);
		char byte;
		ssize_t bytes = read(fd, &byte, 1);
		close(fd);
		if (nativeWait) CHECK_TRUE(bytes == 0);
		CHECK_TRUE(send(control[0], "x", 1, MSG_NOSIGNAL) == 1);
		// Leave the owner unreaped: the pidfd and getppid fallback must both notice exit.
		bool ownerExited = false;
		for (u32 i = 0; i != 300; ++i)
		{
			siginfo_t info {};
			CHECK_TRUE(waitid(P_PID, owner, &info, WEXITED | WNOHANG | WNOWAIT) == 0);
			if (info.si_pid == owner) { ownerExited = true; break; }
			Sleep(10);
		}
		CHECK_TRUE(ownerExited);
		// The embedded shell's existing kill -0 wait requires the owner to be reaped.
		if (!nativeWait) CHECK_TRUE(waitpid(owner, nullptr, 0) == owner);
		pid_t watcherPid = children.watcher;
		for (u32 i = 0; i != 1500 && (children.worker || children.watcher || tagged[0] || tagged[1]); ++i)
		{
			int status;
			if (children.worker && waitpid(children.worker, &status, WNOHANG) == children.worker)
			{
				children.worker = 0;
				CHECK_TRUE(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
			}
			if (children.watcher && waitpid(children.watcher, &status, WNOHANG) == children.watcher)
			{
				children.watcher = 0;
				CHECK_TRUE(WIFEXITED(status) && (!nativeCleanup || WEXITSTATUS(status) == 0));
			}
			for (pid_t& pid : tagged)
				if (pid && waitpid(pid, &status, WNOHANG) == pid)
				{
					pid = 0;
					CHECK_TRUE(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
				}
			if (children.worker || children.watcher || tagged[0] || tagged[1]) Sleep(10);
		}
		CHECK_TRUE(!tagged[0] && !tagged[1]);
		for (pid_t pid : unrelated)
			if (pid > 1)
			{
				int status;
				CHECK_TRUE(waitpid(pid, &status, WNOHANG) == 0);
			}
		CHECK_TRUEF(!children.worker && !children.watcher, TC("Watchdog %d did not finish owner cleanup (denied syscall=%d)"), int(watcherPid), deniedSyscall);
		return true;
	}

	UBA_TEST(OrphanReaper, NativeWait)
	{
		return TestOrphanReaperWait(logger, 0);
	}

	UBA_TEST(OrphanReaper, NativeWaitNoPidfd)
	{
		return TestOrphanReaperWait(logger, 434 /* pidfd_open */);
	}

	UBA_TEST(OrphanReaper, NativeWaitNoPoll)
	{
		return TestOrphanReaperWait(logger, SYS_ppoll);
	}

	UBA_TEST(OrphanReaper, NativeCleanup)
	{
		return TestOrphanReaperWait(logger, 0, true);
	}

	UBA_TEST(OrphanReaper, NativeCleanupNoPidfd)
	{
		return TestOrphanReaperWait(logger, 434 /* pidfd_open */, true);
	}

	UBA_TEST(OrphanReaper, NativeCleanupNoPidfdSignal)
	{
		return TestOrphanReaperWait(logger, 424 /* pidfd_send_signal */, true);
	}

	UBA_TEST(OrphanReaper, NativeCleanupFilteredPidfdSignal)
	{
		return TestOrphanReaperWait(logger, 424 /* pidfd_send_signal */, true, EPERM);
	}

	UBA_TEST(OrphanReaper, ShellCleanup)
	{
		return TestOrphanReaperWait(logger, 0, true, ENOSYS, false);
	}

	UBA_TEST(OrphanReaper, ShellGroupCleanup)
	{
		// No cgroup or tagged worker: cleanup must use the owner's process group.
		return TestOrphanReaperWait(logger, 0, false, ENOSYS, false);
	}

	UBA_TEST(OrphanReaper, LifetimeTagNoRandom)
	{
		// Deny all new FDs during setup, including /dev/urandom and pidfd_open.
		return TestOrphanReaperWait(logger, 0, false, ENOSYS, true, true);
	}

	UBA_TEST(OrphanReaper, CancelLifetimeTag)
	{
		int wasSubreaper = 0;
		CHECK_TRUE(prctl(PR_GET_CHILD_SUBREAPER, &wasSubreaper) == 0);
		CHECK_TRUE(prctl(PR_SET_CHILD_SUBREAPER, 1) == 0);
		auto restore = MakeGuard([&]() { prctl(PR_SET_CHILD_SUBREAPER, wasSubreaper); });
		StringBuffer<> app;
		GetTestAppPath(logger, app);
		int control[2];
		CHECK_TRUE(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, control) == 0);
		auto closeControl = MakeGuard([&]() { close(control[0]); close(control[1]); });
		pid_t children[2] {};
		char tag[128];
		snprintf(tag, sizeof(tag), "UBA_SESSION_PROCESS=%s", GetOrphanReaperTag());
		pid_t leader = fork();
		CHECK_TRUE(leader >= 0);
		if (!leader)
		{
			// Keep the leader in our group so kill(-leader) cannot mask the tag walk.
			for (u32 i = 0; i != 2; ++i)
			{
				children[i] = fork();
				if (children[i] < 0) _exit(40);
				if (!children[i])
				{
					if (setsid() < 0) _exit(41);
					char* args[] = {app.data, (char*)"-orphanwait", nullptr};
					char* env[] = {i ? (char*)"UBA_SESSION_PROCESS=1:unrelated" : tag, nullptr};
					execve(app.data, args, env);
					_exit(42);
				}
			}
			if (send(control[1], children, sizeof(children), MSG_NOSIGNAL) != sizeof(children)) _exit(43);
			for (;;) pause();
		}
		auto cleanup = MakeGuard([&]()
		{
			if (leader > 1) { kill(leader, SIGKILL); while (waitpid(leader, nullptr, 0) < 0 && errno == EINTR) {} }
			for (pid_t pid : children)
				if (pid > 1) { kill(pid, SIGKILL); while (waitpid(pid, nullptr, 0) < 0 && errno == EINTR) {} }
		});
		pollfd ready {control[0], POLLIN, 0};
		CHECK_TRUE(poll(&ready, 1, 3000) == 1);
		CHECK_TRUE(recv(control[0], children, sizeof(children), MSG_WAITALL) == sizeof(children));
		for (pid_t pid : children)
		{
			CHECK_TRUE(pid > 1);
			bool started = false;
			for (u32 i = 0; i != 300; ++i)
			{
				char path[64], executable[1024] {};
				snprintf(path, sizeof(path), "/proc/%d/exe", int(pid));
				if (readlink(path, executable, sizeof(executable) - 1) > 0 && strcmp(executable, app.data) == 0 && getsid(pid) == pid)
				{ started = true; break; }
				Sleep(10);
			}
			CHECK_TRUE(started);
		}
		CancelProcessTree(leader);
		CHECK_TRUE(waitpid(leader, nullptr, 0) == leader);
		leader = 0;
		bool killed = false;
		for (u32 i = 0; i != 300; ++i)
		{
			int status;
			if (waitpid(children[0], &status, WNOHANG) == children[0])
			{ children[0] = 0; killed = WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL; break; }
			Sleep(10);
		}
		CHECK_TRUE(killed);
		CHECK_TRUE(waitpid(children[1], nullptr, WNOHANG) == 0);
		return true;
	}

}
#endif
