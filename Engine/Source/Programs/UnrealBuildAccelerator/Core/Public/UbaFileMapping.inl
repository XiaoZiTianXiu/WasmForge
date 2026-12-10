// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

// No includes in this file!

////////////////////////////////////////////////////////////////////////////////////////////////////

#if 0
#define WRITE_DEBUG(format, ...) \
do { \
    char str[1024]; \
    int len = snprintf(str, sizeof(str), format "\n", ##__VA_ARGS__); \
	ssize_t ignored_result = write(STDERR_FILENO, str, (size_t)len); \
} while (0)
#endif

#if PLATFORM_WINDOWS
Bottleneck& g_createFileHandleBottleneck = *new Bottleneck(8); // Allocated and leaked just to prevent shutdown asserts in debug

HANDLE InternalCreateFileMappingW(Logger& logger, HANDLE hFile, DWORD flProtect, DWORD dwMaximumSizeHigh, DWORD dwMaximumSizeLow, LPCWSTR lpName, const tchar* hint)
{
	HANDLE res;
	if (flProtect == PAGE_READWRITE)
	{
		// Experiment to try to prevent lock happening on AWS servers when lots of helpers are sending back obj files.
		Timer timer;
		BottleneckScope bs(g_createFileHandleBottleneck, timer);
		res = ::CreateFileMappingW(hFile, NULL, flProtect, dwMaximumSizeHigh, dwMaximumSizeLow, lpName);
	}
	else
		res = ::CreateFileMappingW(hFile, NULL, flProtect, dwMaximumSizeHigh, dwMaximumSizeLow, lpName);

#if UBA_DEBUG_FILE_MAPPING
	if (res)
	{
		SCOPED_FUTEX(g_fileMappingsLock, lock);
		UBA_FOR_ASSERT(auto insres =) g_fileMappings.try_emplace(res, hint);
		UBA_ASSERT(insres.second);
		//logger.Info(TC("FILEMAPPING CREAT: %s %llu (%llu)"), hint, u64(res), g_fileMappings.size());
	}
#endif

	return res;
}
static void InternalDiscard(Logger& logger, u8* mem, u64 size, const tchar* from, const tchar* hint)
{
#if PLATFORM_WINDOWS
	u64 stepSize = 16ull*1024*1024*1024; // Extremely large.. here to test if it is faster to do multiple calls
	u64 left = size;
	while (left)
	{
		u64 toDiscard = Min(left, stepSize);
		DWORD res = DiscardVirtualMemory(mem, AlignUp(toDiscard, 4*1024));
		if (res != ERROR_SUCCESS)
			logger.Warning(TC("%s - Failed to discard memory (%s) (%u)"), from, hint, res);
		mem += toDiscard;
		left -= toDiscard;
	}
#endif
}
#else  // !PLATFORM_WINDOWS

#if !UBA_STUB_BUILD
// Live-mapping registry: the low 32 bits of a posix mapping handle are a monotonic id, never a raw
// fd number — a raw fd would let a close-then-recycle of that fd number serve the wrong file to a
// live fetch. The creator registers the fd under a fresh id at FileMapping_Create and unregisters
// at FileMapping_Close; the fd server resolves (and dups, under the lock) id->fd. A stale handle
// is EBADF. Ids are never reused within a process lifetime (u32 wrap is ~4G creates).
// Open-addressed table, backward-shift deletion, grown under the lock. pthread/malloc are fine here:
// this block is compiled out of the static stub, and every other TU links libc.
inline pthread_mutex_t g_fmLiveMappingsLock = PTHREAD_MUTEX_INITIALIZER;
inline u64* g_fmLiveMappings = nullptr; // slot = id<<32 | u32(fd+1); 0 = empty
inline u32 g_fmLiveMappingsCapacity = 0; // power of two
inline u32 g_fmLiveMappingsCount = 0;
inline u32 g_fmMappingIdSeq = 0; // guarded by g_fmLiveMappingsLock

inline void FmLiveInsertNoLock(u64* slots, u32 capacity, u32 id, int fd)
{
	u32 i = (id * 2654435761u) & (capacity - 1);
	while (slots[i])
		i = (i + 1) & (capacity - 1);
	slots[i] = (u64(id) << 32) | u32(fd + 1);
}

inline u32 FmRegisterMappingFd(int fd) // returns the id to bake into handle.internal's low 32 bits
{
	pthread_mutex_lock(&g_fmLiveMappingsLock);
	if ((g_fmLiveMappingsCount + 1) * 4 >= g_fmLiveMappingsCapacity * 3) // grow at 75% load
	{
		u32 newCapacity = g_fmLiveMappingsCapacity ? g_fmLiveMappingsCapacity * 2 : 1024;
		u64* newSlots = (u64*)calloc(newCapacity, sizeof(u64));
		for (u32 i = 0; i != g_fmLiveMappingsCapacity; ++i)
			if (u64 s = g_fmLiveMappings[i])
				FmLiveInsertNoLock(newSlots, newCapacity, u32(s >> 32), int(u32(s)) - 1);
		free(g_fmLiveMappings);
		g_fmLiveMappings = newSlots;
		g_fmLiveMappingsCapacity = newCapacity;
	}
	u32 id = ++g_fmMappingIdSeq;
	if (!id) // 0 means "empty slot"; skip it on wrap
		id = ++g_fmMappingIdSeq;
	FmLiveInsertNoLock(g_fmLiveMappings, g_fmLiveMappingsCapacity, id, fd);
	++g_fmLiveMappingsCount;
	pthread_mutex_unlock(&g_fmLiveMappingsLock);
	return id;
}

inline int FmLookupMappingFdNoLock(u32 id) // -1 when the id is not (or no longer) registered
{
	if (u32 capacity = g_fmLiveMappingsCapacity)
		for (u32 i = (id * 2654435761u) & (capacity - 1); g_fmLiveMappings[i]; i = (i + 1) & (capacity - 1))
			if (u32(g_fmLiveMappings[i] >> 32) == id)
				return int(u32(g_fmLiveMappings[i])) - 1;
	return -1;
}

inline int FmLookupMappingFd(u32 id)
{
	pthread_mutex_lock(&g_fmLiveMappingsLock);
	int fd = FmLookupMappingFdNoLock(id);
	pthread_mutex_unlock(&g_fmLiveMappingsLock);
	return fd;
}

// expectedFd guards against a duplicated handle (same id, different local fd) unregistering the
// creator's live entry — only the creator's own close may remove it.
inline void FmUnregisterMappingFd(u32 id, int expectedFd)
{
	pthread_mutex_lock(&g_fmLiveMappingsLock);
	if (u32 capacity = g_fmLiveMappingsCapacity)
		for (u32 i = (id * 2654435761u) & (capacity - 1); g_fmLiveMappings[i]; i = (i + 1) & (capacity - 1))
			if (u32(g_fmLiveMappings[i] >> 32) == id)
			{
				if (int(u32(g_fmLiveMappings[i])) - 1 != expectedFd)
					break;
				// backward-shift deletion keeps probe chains intact without tombstones
				u32 j = i;
				while (true)
				{
					g_fmLiveMappings[j] = 0;
					u32 k = j;
					while (true)
					{
						k = (k + 1) & (capacity - 1);
						if (!g_fmLiveMappings[k])
							break;
						u32 home = (u32(g_fmLiveMappings[k] >> 32) * 2654435761u) & (capacity - 1);
						bool between = j <= k ? (home <= j || home > k) : (home <= j && home > k);
						if (between)
							break;
					}
					if (!g_fmLiveMappings[k])
						break;
					g_fmLiveMappings[j] = g_fmLiveMappings[k];
					j = k;
				}
				--g_fmLiveMappingsCount;
				break;
			}
	pthread_mutex_unlock(&g_fmLiveMappingsLock);
}
#endif // !UBA_STUB_BUILD

#if PLATFORM_LINUX
	// Linux syscall UAPI constants — the attach side must run in the static stub blob (no libc,
	// no librt), so everything a detoured process touches uses raw syscalls.
	// macOS uses libc (no raw-syscall path exists for darwin, and mac has no static stub).
	#if defined(__x86_64__)
		#define UBA_NR_CLOSE        3
		#define UBA_NR_MMAP         9
		#define UBA_NR_MUNMAP       11
		#define UBA_NR_GETPID       39
		#define UBA_NR_FORK         57
		#define UBA_NR_WAIT4        61
		#define UBA_NR_EXIT_GROUP   231
		#define UBA_NR_MEMFD_CREATE 319
		#define UBA_NR_GETUID       102
		#define UBA_NR_SOCKET       41
		#define UBA_NR_CONNECT      42
		#define UBA_NR_BIND         49
		#define UBA_NR_LISTEN       50
		#define UBA_NR_ACCEPT4      288
		#define UBA_NR_SENDMSG      46
		#define UBA_NR_RECVMSG      47
		#define UBA_NR_SETSOCKOPT   54
		#define UBA_NR_GETSOCKOPT   55
		#define UBA_NR_NANOSLEEP    35
		#define UBA_NR_DUP          32
		#define UBA_NR_FCNTL        72
	#elif defined(__aarch64__)
		#define UBA_NR_CLOSE        57
		#define UBA_NR_CLONE        220
		#define UBA_NR_WAIT4        260
		#define UBA_NR_EXIT_GROUP   94
		#define UBA_NR_GETPID       172
		#define UBA_NR_MUNMAP       215
		#define UBA_NR_MMAP         222
		#define UBA_NR_MEMFD_CREATE 279
		#define UBA_NR_GETUID       174
		#define UBA_NR_SOCKET       198
		#define UBA_NR_CONNECT      203
		#define UBA_NR_BIND         200
		#define UBA_NR_LISTEN       201
		#define UBA_NR_ACCEPT4      242
		#define UBA_NR_SENDMSG      211
		#define UBA_NR_RECVMSG      212
		#define UBA_NR_SETSOCKOPT   208
		#define UBA_NR_GETSOCKOPT   209
		#define UBA_NR_NANOSLEEP    101
		#define UBA_NR_DUP          23
		#define UBA_NR_FCNTL        25
	#else
		#error "UbaFileMapping.inl: unsupported Linux architecture"
	#endif
	#define UBA_MFD_CLOEXEC          0x0001U
	#define UBA_PROT_NONE            0x0
	#define UBA_PROT_READ            0x1
	#define UBA_PROT_WRITE           0x2
	#define UBA_MAP_SHARED           0x01
	#define UBA_MAP_PRIVATE          0x02
	#define UBA_MAP_FIXED            0x10
	#define UBA_MAP_ANONYMOUS        0x20
	#define UBA_MAP_FIXED_NOREPLACE  0x100000
	#define UBA_AF_UNIX              1
	#define UBA_SOCK_STREAM          1
	#define UBA_SOCK_CLOEXEC         0x80000
	#define UBA_SOL_SOCKET           1
	#define UBA_SCM_RIGHTS           1
	#define UBA_SO_PEERCRED          17
	#define UBA_SO_RCVTIMEO          20
	#define UBA_SO_SNDTIMEO          21
	#define UBA_MSG_CMSG_CLOEXEC     0x40000000
	#define UBA_MSG_CTRUNC            0x00000008
	#define UBA_EINTR                4
	#define UBA_EPROTO               71
	// mmap-style return: r1 in [-4095, -1] is -errno, anything else is the mapped address.
	inline bool UbaSyscallIsErr(long r) { return (unsigned long)r > (unsigned long)-4096L; }

	// Kernel UAPI layouts, hand-rolled — no includes in this file, and the stub has no libc headers.
	struct UbaSockaddrUn { unsigned short family; char path[108]; };
	struct UbaIovec { void* base; unsigned long len; };
	struct UbaMsghdr { void* name; unsigned int namelen; UbaIovec* iov; unsigned long iovlen; void* control; unsigned long controllen; unsigned int flags; };
	struct UbaCmsghdr { unsigned long len; int level; int type; }; // fd payload follows, 8-aligned total

	inline long FmRawSendAll(int fd, const void* data, unsigned long size)
	{
		const u8* pos = (const u8*)data;
		while (size)
		{
			UbaIovec iov { (void*)pos, size };
			UbaMsghdr mh = {}; mh.iov = &iov; mh.iovlen = 1;
			long written;
			do { written = RawSyscallDirect(UBA_NR_SENDMSG, fd, (long)&mh, 0).r1; } while (written == -UBA_EINTR);
			if (UbaSyscallIsErr(written))
				return written;
			if (!written)
				return -UBA_EPROTO;
			pos += written;
			size -= (unsigned long)written;
		}
		return 0;
	}

	inline long FmRawRecvAll(int fd, void* data, unsigned long size)
	{
		u8* pos = (u8*)data;
		while (size)
		{
			UbaIovec iov { pos, size };
			UbaMsghdr mh = {}; mh.iov = &iov; mh.iovlen = 1;
			long received;
			do { received = RawSyscallDirect(UBA_NR_RECVMSG, fd, (long)&mh, 0).r1; } while (received == -UBA_EINTR);
			if (UbaSyscallIsErr(received))
				return received;
			if (!received)
				return -UBA_EPROTO;
			pos += received;
			size -= (unsigned long)received;
		}
		return 0;
	}

	inline long FmRawReceiveFdReply(int fd)
	{
		u64 status = 0;
		unsigned long received = 0;
		int receivedFd = -1;
		bool badControl = false;
		while (received != sizeof(status))
		{
			UbaIovec iov { (u8*)&status + received, sizeof(status) - received };
			alignas(8) char ctrl[sizeof(UbaCmsghdr) + 8] = {};
			UbaMsghdr mh = {}; mh.iov = &iov; mh.iovlen = 1; mh.control = ctrl; mh.controllen = sizeof(ctrl);
			long rr;
			do { rr = RawSyscallDirect(UBA_NR_RECVMSG, fd, (long)&mh, UBA_MSG_CMSG_CLOEXEC).r1; } while (rr == -UBA_EINTR);
			if (UbaSyscallIsErr(rr) || !rr)
			{
				if (receivedFd != -1)
					RawSyscallDirect(UBA_NR_CLOSE, receivedFd, 0, 0);
				return rr ? rr : -UBA_EPROTO;
			}

			if (mh.flags & UBA_MSG_CTRUNC)
				badControl = true;
			if (mh.controllen >= sizeof(UbaCmsghdr))
			{
				auto* cm = (const UbaCmsghdr*)ctrl;
				if (cm->level == UBA_SOL_SOCKET && cm->type == UBA_SCM_RIGHTS && cm->len >= sizeof(UbaCmsghdr) + sizeof(int))
				{
					unsigned long controlLen = cm->len < mh.controllen ? cm->len : mh.controllen;
					unsigned long fdCount = (controlLen - sizeof(UbaCmsghdr)) / sizeof(int);
					const int* fds = (const int*)(cm + 1);
					for (unsigned long i = 0; i != fdCount; ++i)
					{
						if (receivedFd == -1)
							receivedFd = fds[i];
						else
							RawSyscallDirect(UBA_NR_CLOSE, fds[i], 0, 0);
					}
				}
			}
			received += (unsigned long)rr;
		}

		if (status != 0 || receivedFd == -1 || badControl)
		{
			if (receivedFd != -1)
				RawSyscallDirect(UBA_NR_CLOSE, receivedFd, 0, 0);
			return status ? -(long)status : -UBA_EPROTO;
		}
		return receivedFd;
	}

	// The memfd fd-transfer socket: the creator listens on abstract AF_UNIX "\0uba-fm-<pid>" and hands
	// out its mapping fds via SCM_RIGHTS. The address derives from the creatorPid baked into every
	// memfd handle, so no env var or wire-protocol change is needed.
	inline int FmFillFdSockAddr(UbaSockaddrUn& sa, u32 creatorPid) // returns addrlen for bind/connect
	{
		sa.family = UBA_AF_UNIX;
		sa.path[0] = 0; // abstract namespace — vanishes with the creator
		int i = 1;
		for (const char* p = "uba-fm-"; *p;) sa.path[i++] = *p++;
		char digits[10]; int n = 0;
		do { digits[n++] = char('0' + creatorPid % 10); creatorPid /= 10; } while (creatorPid);
		while (n) sa.path[i++] = digits[--n];
		return 2 /*family*/ + i;
	}

	// Fetch the fd behind a memfd-tagged handle. Wire: 8-byte handle.internal request; reply 8-byte
	// status (0 ok, else errno) + SCM_RIGHTS fd. Raw syscalls only (stub/wine safe). Returns fd or -errno.
	inline long FmFetchFdViaSocket(u64 handleInternal)
	{
		u32 creatorPid = u32((handleInternal & ~FileMappingMemfdFlag) >> 32);
		long res = -UBA_EINTR;
		for (int attempt = 0; attempt < 2 && res == -UBA_EINTR; ++attempt) // one retry if a signal lands mid-exchange
		{
			auto rs = RawSyscallDirect(UBA_NR_SOCKET, UBA_AF_UNIX, UBA_SOCK_STREAM | UBA_SOCK_CLOEXEC, 0);
			if (UbaSyscallIsErr(rs.r1))
				return rs.r1;
			int s = (int)rs.r1;
			// Bounded IO both directions — a dead or wedged fd server must surface as an error to the
			// caller, never leave a detoured process blocked in recvmsg forever.
			struct { long sec; long usec; } tv { 10, 0 };
			RawSyscallDirect(UBA_NR_SETSOCKOPT, s, UBA_SOL_SOCKET, UBA_SO_RCVTIMEO, (long)&tv, sizeof(tv));
			RawSyscallDirect(UBA_NR_SETSOCKOPT, s, UBA_SOL_SOCKET, UBA_SO_SNDTIMEO, (long)&tv, sizeof(tv));
			UbaSockaddrUn sa;
			int saLen = FmFillFdSockAddr(sa, creatorPid);
			res = RawSyscallDirect(UBA_NR_CONNECT, s, (long)&sa, saLen).r1;
			if (!UbaSyscallIsErr(res))
			{
				res = FmRawSendAll(s, &handleInternal, sizeof(handleInternal));
				if (!res)
					res = FmRawReceiveFdReply(s);
			}
			RawSyscallDirect(UBA_NR_CLOSE, s, 0, 0);
		}
		return res;
	}

	// UBA_FILE_MAPPING_DIR => disk-backed mapping fds under it; else memfd (RAM). Creation-side only —
	// attach never touches env, it dispatches on the handle tag. Once ResolveBacking has run its choice
	// is cached here; a getenv on every call would race ResolveBacking's setenv (environ can be
	// reallocated mid-walk). Mappings created before resolve (their creators inherit the var) use getenv.
#if !UBA_STUB_BUILD
	inline bool g_fmBackingResolved = false;
	inline char g_fmResolvedBackingDir[1024] = { 0 };
	inline const char* FmBackingDir()
	{
		if (g_fmBackingResolved)
			return *g_fmResolvedBackingDir ? g_fmResolvedBackingDir : nullptr;
		const char* d = getenv("UBA_FILE_MAPPING_DIR");
		return (d && *d) ? d : nullptr;
	}
#endif
#if !UBA_STUB_BUILD
	inline long FmRawFork() // arm64 has no fork; clone(SIGCHLD) is the equivalent
	{
	#if defined(__x86_64__)
		return RawSyscallDirect(UBA_NR_FORK, 0, 0, 0).r1;
	#else
		return RawSyscallDirect(UBA_NR_CLONE, 17 /*SIGCHLD*/, 0, 0, 0, 0).r1;
	#endif
	}
	inline int g_fmFdServerListen = -1; // creator-side SCM_RIGHTS server listen fd

	inline void* FmFdServerThread(void*)
	{
		long myUid = RawSyscallDirect(UBA_NR_GETUID, 0, 0, 0).r1;
		long myPid = RawSyscallDirect(UBA_NR_GETPID, 0, 0, 0).r1;
		while (true)
		{
			auto ra = RawSyscallDirect(UBA_NR_ACCEPT4, g_fmFdServerListen, 0, 0, UBA_SOCK_CLOEXEC);
			if (UbaSyscallIsErr(ra.r1))
			{
				// Exit only when the listen fd itself is dead (process teardown). Everything else —
				// ECONNABORTED from a client that died mid-connect, transient EMFILE/ENFILE — must not
				// kill the server: it is the only fd source for every detoured process in the session.
				long err = -ra.r1;
				if (err == 9 /*EBADF*/ || err == 22 /*EINVAL*/ || err == 88 /*ENOTSOCK*/)
					return nullptr;
				if (err == 23 /*ENFILE*/ || err == 24 /*EMFILE*/)
				{
					struct { long sec; long nsec; } ts { 0, 10*1000*1000 };
					RawSyscallDirect(UBA_NR_NANOSLEEP, (long)&ts, 0, 0);
				}
				continue;
			}
			int c = (int)ra.r1;
			struct { long sec; long usec; } tv { 5, 0 }; // bounded IO so a wedged client can't stall the server
			RawSyscallDirect(UBA_NR_SETSOCKOPT, c, UBA_SOL_SOCKET, UBA_SO_RCVTIMEO, (long)&tv, sizeof(tv));
			RawSyscallDirect(UBA_NR_SETSOCKOPT, c, UBA_SOL_SOCKET, UBA_SO_SNDTIMEO, (long)&tv, sizeof(tv));

			u64 req = 0;
			long rr = FmRawRecvAll(c, &req, sizeof(req));

			// Only serve fds that are (a) requested by the same uid, (b) tagged as ours, (c) registered
			// live mapping ids — the low 32 bits are an id resolved through g_fmLiveMappings, never a
			// raw fd number, so a closed mapping (or recycled fd number) is EBADF instead of the wrong file.
			u64 status = rr ? u64(-rr) : 1; // framing error, otherwise EPERM
			struct { int pid; unsigned uid; unsigned gid; } cred = { 0, ~0u, ~0u };
			int credLen = sizeof(cred);
			RawSyscallDirect(UBA_NR_GETSOCKOPT, c, UBA_SOL_SOCKET, UBA_SO_PEERCRED, (long)&cred, (long)&credLen);
			int reqFd = -1;
			if (!rr && cred.uid == (unsigned)myUid && (req & FileMappingMemfdFlag) && u32((req & ~FileMappingMemfdFlag) >> 32) == u32(myPid))
			{
				// Dup under the registry lock — the creator may close (and something else recycle)
				// the registered fd between lookup and sendmsg; the dup pins the right object.
				pthread_mutex_lock(&g_fmLiveMappingsLock);
				int liveFd = FmLookupMappingFdNoLock(u32(req & 0xffffffffu));
				// F_DUPFD_CLOEXEC is atomic; dup()+F_SETFD can leak this transient fd if the
				// multithreaded host forks between the two syscalls.
				long dupRes = liveFd == -1 ? -9L /*EBADF — closed or never registered*/ : RawSyscallDirect(UBA_NR_FCNTL, liveFd, 1030 /*F_DUPFD_CLOEXEC*/, 0).r1;
				pthread_mutex_unlock(&g_fmLiveMappingsLock);
				if (UbaSyscallIsErr(dupRes))
					status = u64(-dupRes);
				else
				{
					reqFd = (int)dupRes;
					status = 0;
				}
			}

			UbaIovec riov { &status, sizeof(status) };
			UbaMsghdr rmh = {}; rmh.iov = &riov; rmh.iovlen = 1;
			alignas(8) char ctrl[sizeof(UbaCmsghdr) + 8] = {};
			if (status == 0)
			{
				auto* cm = (UbaCmsghdr*)ctrl;
				cm->len = sizeof(UbaCmsghdr) + sizeof(int);
				cm->level = UBA_SOL_SOCKET;
				cm->type = UBA_SCM_RIGHTS;
				*(int*)(cm + 1) = reqFd;
				rmh.control = ctrl;
				rmh.controllen = sizeof(ctrl);
			}
			long sr;
			do { sr = RawSyscallDirect(UBA_NR_SENDMSG, c, (long)&rmh, 0).r1; } while (sr == -UBA_EINTR);
			if (sr > 0 && sr < (long)sizeof(status))
				FmRawSendAll(c, (u8*)&status + sr, sizeof(status) - (unsigned long)sr);
			if (reqFd != -1)
				RawSyscallDirect(UBA_NR_CLOSE, reqFd, 0, 0); // our dup; the receiver got its own copy at sendmsg
			RawSyscallDirect(UBA_NR_CLOSE, c, 0, 0);
		}
	}

	inline bool FmStartFdServer() // idempotent; serialized by the caller (Storage backing lock)
	{
		if (g_fmFdServerListen != -1)
			return true;
		auto rs = RawSyscallDirect(UBA_NR_SOCKET, UBA_AF_UNIX, UBA_SOCK_STREAM | UBA_SOCK_CLOEXEC, 0);
		if (UbaSyscallIsErr(rs.r1))
			return false;
		int fd = (int)rs.r1;
		UbaSockaddrUn sa;
		int saLen = FmFillFdSockAddr(sa, u32(RawSyscallDirect(UBA_NR_GETPID, 0, 0, 0).r1));
		if (UbaSyscallIsErr(RawSyscallDirect(UBA_NR_BIND, fd, (long)&sa, saLen).r1) ||
			UbaSyscallIsErr(RawSyscallDirect(UBA_NR_LISTEN, fd, 128, 0).r1))
		{
			RawSyscallDirect(UBA_NR_CLOSE, fd, 0, 0);
			return false;
		}
		g_fmFdServerListen = fd;
		pthread_t t;
		if (pthread_create(&t, nullptr, FmFdServerThread, nullptr) != 0)
		{
			g_fmFdServerListen = -1;
			RawSyscallDirect(UBA_NR_CLOSE, fd, 0, 0);
			return false;
		}
		pthread_detach(t);
		return true;
	}

	// memfd works only if a child can fetch fds over the socket — fork a child that does exactly
	// what detoured processes do at attach. Server must be listening. outWhy gets step+errno on false.
	inline bool FmFdSockProbe(char* outWhy, int whyCap)
	{
		long probeFd = RawSyscallDirect(UBA_NR_MEMFD_CREATE, (long)"ubaprobe", UBA_MFD_CLOEXEC, 0).r1;
		if (UbaSyscallIsErr(probeFd)) { snprintf(outWhy, whyCap, "memfd_create errno=%ld", -probeFd); return false; }
		u32 probeId = FmRegisterMappingFd((int)probeFd); // the server resolves ids, not fd numbers
		long myPid = RawSyscallDirect(UBA_NR_GETPID, 0, 0, 0).r1;
		long child = FmRawFork();
		if (child == 0)
		{ // child: raw syscalls only — glibc/wine state is unsafe after a raw fork. Exit code carries the errno.
			long got = FmFetchFdViaSocket(FileMappingMemfdFlag | (u64(u32(myPid)) << 32) | u64(probeId));
			RawSyscallDirect(UBA_NR_EXIT_GROUP, got < 0 ? 128 + (-got & 0x7f) : 0, 0, 0);
			__builtin_unreachable();
		}
		if (child < 0) { FmUnregisterMappingFd(probeId, (int)probeFd); RawSyscallDirect(UBA_NR_CLOSE, probeFd, 0, 0); snprintf(outWhy, whyCap, "fork errno=%ld", -child); return false; }
		long status = 0;
		long w = RawSyscallDirect(UBA_NR_WAIT4, child, (long)&status, 0, 0).r1;
		FmUnregisterMappingFd(probeId, (int)probeFd);
		RawSyscallDirect(UBA_NR_CLOSE, probeFd, 0, 0); // only after the child has fetched it
		if (UbaSyscallIsErr(w)) { snprintf(outWhy, whyCap, "wait4 errno=%ld", -w); return false; }
		if ((status & 0x7f) != 0) { snprintf(outWhy, whyCap, "killed sig %ld", status & 0x7f); return false; }
		int code = (int)((status >> 8) & 0xff);
		if (code >= 128) { snprintf(outWhy, whyCap, "sendfd errno=%d", code - 128); return false; }
		return true;
	}

	inline bool FmFdTransferUsable(char* outWhy, int whyCap)
	{
		if (!FmStartFdServer()) { snprintf(outWhy, whyCap, "fd server start failed"); return false; }
		return FmFdSockProbe(outWhy, whyCap);
	}
#endif
	inline int FmClose(int fd)
	{
		auto r = RawSyscallDirect(UBA_NR_CLOSE, fd, 0, 0);
		if (UbaSyscallIsErr(r.r1)) { SetLastError((int)-r.r1); return -1; }
		return 0;
	}
	inline void* FmMmap(void* addr, u64 size, int prot, int flags, int fd, u64 offset)
	{
		auto r = RawSyscallDirect(UBA_NR_MMAP, (long)addr, (long)size, prot, flags, fd, (long)offset);
		if (UbaSyscallIsErr(r.r1)) { SetLastError((int)-r.r1); return (void*)-1L; } // MAP_FAILED
		return (void*)r.r1;
	}
	inline int FmMunmap(void* addr, u64 size)
	{
		auto r = RawSyscallDirect(UBA_NR_MUNMAP, (long)addr, (long)size, 0);
		if (UbaSyscallIsErr(r.r1)) { SetLastError((int)-r.r1); return -1; }
		return 0;
	}
#else // PLATFORM_MAC — libSystem is always linked and there is no static stub; use libc throughout.
	inline int FmClose(int fd)
	{
		int res = close(fd);
		if (res == -1)
			SetLastError(errno);
		return res;
	}
	inline void* FmMmap(void* addr, u64 size, int prot, int flags, int fd, u64 offset)
	{
		void* res = mmap(addr, size, prot, flags, fd, (off_t)offset);
		if (res == MAP_FAILED)
			SetLastError(errno);
		return res;
	}
	inline int FmMunmap(void* addr, u64 size)
	{
		int res = munmap(addr, size);
		if (res == -1)
			SetLastError(errno);
		return res;
	}

	// mac fd-transfer socket: same protocol as Linux but a filesystem socket ("/tmp/uba-fm-<pid>",
	// darwin has no abstract namespace) and libc calls with real headers.
	inline int FmFillFdSockAddr(sockaddr_un& sa, u32 creatorPid)
	{
		memset(&sa, 0, sizeof(sa));
		sa.sun_family = AF_UNIX;
		snprintf(sa.sun_path, sizeof(sa.sun_path), "/tmp/uba-fm-%u", creatorPid);
		return (int)sizeof(sa);
	}

	inline int FmSendAll(int fd, const void* data, size_t size)
	{
		const char* pos = (const char*)data;
		while (size)
		{
			ssize_t written = send(fd, pos, size, 0);
			if (written > 0)
			{
				pos += written;
				size -= size_t(written);
				continue;
			}
			if (written == -1 && errno == EINTR)
				continue;
			return written == 0 ? EPIPE : (errno ? errno : EIO);
		}
		return 0;
	}

	inline int FmRecvAll(int fd, void* data, size_t size)
	{
		char* pos = (char*)data;
		while (size)
		{
			ssize_t received = recv(fd, pos, size, 0);
			if (received > 0)
			{
				pos += received;
				size -= size_t(received);
				continue;
			}
			if (received == -1 && errno == EINTR)
				continue;
			return received == 0 ? EPROTO : (errno ? errno : EIO);
		}
		return 0;
	}

	inline long FmReceiveFdReply(int fd)
	{
		u64 status = 0;
		size_t received = 0;
		int receivedFd = -1;
		bool badControl = false;
		while (received != sizeof(status))
		{
			iovec iov { (u8*)&status + received, sizeof(status) - received };
			alignas(8) char ctrl[CMSG_SPACE(sizeof(int))] = {};
			msghdr mh = {};
			mh.msg_iov = &iov; mh.msg_iovlen = 1; mh.msg_control = ctrl; mh.msg_controllen = sizeof(ctrl);
			ssize_t rr;
			while ((rr = recvmsg(fd, &mh, 0)) == -1 && errno == EINTR) {}
			if (rr <= 0)
			{
				int error = rr == 0 ? EPROTO : (errno ? errno : EIO);
				if (receivedFd != -1)
					close(receivedFd);
				return -error;
			}

			if (mh.msg_flags & MSG_CTRUNC)
				badControl = true;
			for (cmsghdr* cm = CMSG_FIRSTHDR(&mh); cm; cm = CMSG_NXTHDR(&mh, cm))
			{
				if (cm->cmsg_level != SOL_SOCKET || cm->cmsg_type != SCM_RIGHTS || cm->cmsg_len < CMSG_LEN(sizeof(int)))
					continue;
				size_t controlLen = cm->cmsg_len < mh.msg_controllen ? cm->cmsg_len : mh.msg_controllen;
				if (controlLen < CMSG_LEN(sizeof(int)))
					continue;
				size_t fdCount = (controlLen - CMSG_LEN(0)) / sizeof(int);
				const int* fds = (const int*)CMSG_DATA(cm);
				for (size_t i = 0; i != fdCount; ++i)
				{
					if (receivedFd == -1)
						receivedFd = fds[i];
					else
						close(fds[i]);
				}
			}
			received += size_t(rr);
		}

		if (status != 0 || receivedFd == -1 || badControl)
		{
			if (receivedFd != -1)
				close(receivedFd);
			return status ? -(long)status : -EPROTO;
		}
		if (fcntl(receivedFd, F_SETFD, FD_CLOEXEC) == -1) // darwin has no MSG_CMSG_CLOEXEC
		{
			int error = errno;
			close(receivedFd);
			return -(long)error;
		}
		return receivedFd;
	}

	// Fetch the fd behind a memfd-tagged handle. Wire: 8-byte handle.internal request; reply 8-byte
	// status (0 ok, else errno) + SCM_RIGHTS fd. Returns fd or -errno.
	inline long FmFetchFdViaSocketOnce(u64 handleInternal)
	{
		int s = socket(AF_UNIX, SOCK_STREAM, 0);
		if (s == -1)
			return -errno;
		if (fcntl(s, F_SETFD, FD_CLOEXEC) == -1)
		{
			long res = -errno;
			close(s);
			return res;
		}
		int one = 1;
		if (setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one)) == -1)
		{
			long res = -errno;
			close(s);
			return res;
		}
		// Bounded IO both directions — a dead or wedged fd server must surface as an error to the
		// caller, never leave a detoured process blocked in recvmsg forever.
		timeval tv { 10, 0 };
		setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
		setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
		sockaddr_un sa;
		FmFillFdSockAddr(sa, u32((handleInternal & ~FileMappingMemfdFlag) >> 32));
		long res = -EPROTO;
		if (connect(s, (sockaddr*)&sa, sizeof(sa)) == -1)
			res = -errno;
		else
		{
			int error = FmSendAll(s, &handleInternal, sizeof(handleInternal));
			res = error ? -(long)error : FmReceiveFdReply(s);
		}
		close(s);
		return res;
	}

	inline long FmFetchFdViaSocket(u64 handleInternal)
	{
		long res = -EINTR;
		for (int attempt = 0; attempt != 2 && res == -EINTR; ++attempt)
			res = FmFetchFdViaSocketOnce(handleInternal);
		return res;
	}

	inline int g_fmFdServerListen = -1; // creator-side SCM_RIGHTS server listen fd

	inline void* FmFdServerThread(void*)
	{
		uid_t myUid = getuid();
		u32 myPid = u32(getpid());
		while (true)
		{
			int c = accept(g_fmFdServerListen, nullptr, nullptr);
			if (c == -1)
			{
				// Exit only when the listen fd itself is dead (process teardown). Everything else —
				// ECONNABORTED from a client that died mid-connect, transient EMFILE/ENFILE — must not
				// kill the server: it is the only fd source for every detoured process in the session.
				if (errno == EBADF || errno == EINVAL || errno == ENOTSOCK)
					return nullptr;
				if (errno == ENFILE || errno == EMFILE)
					usleep(10000);
				continue;
			}
			if (fcntl(c, F_SETFD, FD_CLOEXEC) == -1)
			{
				close(c);
				continue;
			}
			int one = 1;
			if (setsockopt(c, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof(one)) == -1)
			{
				close(c);
				continue;
			}
			timeval tv { 5, 0 }; // bounded IO so a wedged client can't stall the server
			setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
			setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

			u64 req = 0;
			int recvError = FmRecvAll(c, &req, sizeof(req));

			// Only serve fds that are (a) requested by the same uid, (b) tagged as ours, (c) registered
			// live mapping ids — the low 32 bits are an id resolved through g_fmLiveMappings, never a
			// raw fd number, so a closed mapping (or recycled fd number) is EBADF instead of the wrong file.
			u64 status = recvError ? u64(recvError) : u64(EPERM);
			int reqFd = -1;
			uid_t peerUid = ~0u; gid_t peerGid = ~0u;
			getpeereid(c, &peerUid, &peerGid);
			if (!recvError && peerUid == myUid && (req & FileMappingMemfdFlag) && u32((req & ~FileMappingMemfdFlag) >> 32) == myPid)
			{
				// Dup under the registry lock — the creator may close (and something else recycle)
				// the registered fd between lookup and sendmsg; the dup pins the right object.
				pthread_mutex_lock(&g_fmLiveMappingsLock);
				int liveFd = FmLookupMappingFdNoLock(u32(req & 0xffffffffu));
				// Duplicate with CLOEXEC atomically. dup()+fcntl() can leak the mapping fd into an
				// unrelated process if the multithreaded host forks between those two calls.
				reqFd = liveFd == -1 ? -1 : fcntl(liveFd, F_DUPFD_CLOEXEC, 0);
				status = reqFd == -1 ? u64(liveFd == -1 ? EBADF /*closed or never registered*/ : errno) : 0;
				pthread_mutex_unlock(&g_fmLiveMappingsLock);
			}

			iovec iov { &status, sizeof(status) };
			msghdr mh = {};
			mh.msg_iov = &iov; mh.msg_iovlen = 1;
			alignas(8) char ctrl[CMSG_SPACE(sizeof(int))] = {};
			if (status == 0)
			{
				mh.msg_control = ctrl;
				mh.msg_controllen = sizeof(ctrl);
				cmsghdr* cm = CMSG_FIRSTHDR(&mh);
				cm->cmsg_len = CMSG_LEN(sizeof(int));
				cm->cmsg_level = SOL_SOCKET;
				cm->cmsg_type = SCM_RIGHTS;
				memcpy(CMSG_DATA(cm), &reqFd, sizeof(reqFd));
			}
			ssize_t sr;
			while ((sr = sendmsg(c, &mh, 0)) == -1 && errno == EINTR) {}
			if (sr > 0 && sr < (ssize_t)sizeof(status))
				FmSendAll(c, (u8*)&status + sr, sizeof(status) - size_t(sr));
			if (reqFd != -1)
				close(reqFd); // our dup; the receiver got its own copy at sendmsg
			close(c);
		}
	}

	// Unlink leftover "/tmp/uba-fm-<pid>" sockets whose owning process is gone. Filesystem sockets (unlike
	// Linux's abstract ones) don't vanish on process exit, so without this they accumulate across builds.
	inline void FmSweepStaleFdSockets()
	{
		DIR* dir = opendir("/tmp");
		if (!dir)
			return;
		u32 myPid = u32(getpid());
		while (dirent* e = readdir(dir))
		{
			if (strncmp(e->d_name, "uba-fm-", 7) != 0)
				continue;
			const char* pidStr = e->d_name + 7;
			u32 pid = 0;
			bool valid = *pidStr != 0;
			for (const char* p = pidStr; *p; ++p)
			{
				if (*p < '0' || *p > '9') { valid = false; break; }
				pid = pid * 10 + u32(*p - '0');
			}
			if (!valid || pid == 0 || pid == myPid)
				continue;
			// kill(pid,0): 0 or EPERM => process still exists (keep); ESRCH => gone (remove).
			if (kill((pid_t)pid, 0) == 0 || errno != ESRCH)
				continue;
			char path[64];
			snprintf(path, sizeof(path), "/tmp/uba-fm-%s", pidStr);
			unlink(path);
		}
		closedir(dir);
	}

	inline char g_fmFdServerSocketPath[108] = { 0 }; // our bound socket path, for graceful unlink at exit

	inline void FmUnlinkOwnFdSocketAtExit()
	{
		if (g_fmFdServerSocketPath[0])
			unlink(g_fmFdServerSocketPath);
	}

	inline bool FmStartFdServer() // idempotent; serialized by the caller (Storage backing lock)
	{
		if (g_fmFdServerListen != -1)
			return true;
		FmSweepStaleFdSockets(); // opportunistically reap dead-process sockets so /tmp doesn't fill up
		int fd = socket(AF_UNIX, SOCK_STREAM, 0);
		if (fd == -1)
			return false;
		if (fcntl(fd, F_SETFD, FD_CLOEXEC) == -1)
		{
			close(fd);
			return false;
		}
		sockaddr_un sa;
		FmFillFdSockAddr(sa, u32(getpid()));
		unlink(sa.sun_path); // stale socket from a crashed process with a recycled pid
		if (bind(fd, (sockaddr*)&sa, sizeof(sa)) == -1 || listen(fd, 128) == -1)
		{
			close(fd);
			return false;
		}
		g_fmFdServerListen = fd;
		pthread_t t;
		if (pthread_create(&t, nullptr, FmFdServerThread, nullptr) != 0)
		{
			g_fmFdServerListen = -1;
			close(fd);
			unlink(sa.sun_path); // don't leave the bound socket behind if the server thread never started
			return false;
		}
		pthread_detach(t);
		// Remove our socket on a normal exit; the startup sweep is the backstop for crashes/kills.
		snprintf(g_fmFdServerSocketPath, sizeof(g_fmFdServerSocketPath), "%s", sa.sun_path);
		atexit(FmUnlinkOwnFdSocketAtExit);
		return true;
	}

	// Fork a child that fetches a probe fd through the socket — exactly what detoured processes
	// do at attach. Server must be listening. outWhy gets step+errno on false.
	inline bool FmFdSockProbe(char* outWhy, int whyCap)
	{
		char name[64];
		snprintf(name, sizeof(name), "/uba_probe_%u", u32(getpid()));
		int probeFd = shm_open(name, O_CREAT | O_RDWR | O_EXCL, S_IRUSR | S_IWUSR);
		if (probeFd == -1) { snprintf(outWhy, whyCap, "shm_open errno=%d", errno); return false; }
		shm_unlink(name);
		u32 probeId = FmRegisterMappingFd(probeFd); // the server resolves ids, not fd numbers
		u64 handleValue = FileMappingMemfdFlag | (u64(u32(getpid())) << 32) | u64(probeId);
		pid_t child = fork();
		if (child == 0)
		{
			long got = FmFetchFdViaSocket(handleValue);
			_exit(got < 0 ? 128 + int(-got & 0x7f) : 0);
		}
		if (child < 0) { FmUnregisterMappingFd(probeId, probeFd); close(probeFd); snprintf(outWhy, whyCap, "fork errno=%d", errno); return false; }
		int status = 0;
		pid_t w;
		while ((w = waitpid(child, &status, 0)) == -1 && errno == EINTR) {}
		FmUnregisterMappingFd(probeId, probeFd);
		close(probeFd); // only after the child has fetched it
		if (w == -1) { snprintf(outWhy, whyCap, "waitpid errno=%d", errno); return false; }
		if (!WIFEXITED(status)) { snprintf(outWhy, whyCap, "killed sig %d", WTERMSIG(status)); return false; }
		if (WEXITSTATUS(status) >= 128) { snprintf(outWhy, whyCap, "sendfd errno=%d", WEXITSTATUS(status) - 128); return false; }
		return true;
	}

	inline bool FmFdTransferUsable(char* outWhy, int whyCap)
	{
		if (!FmStartFdServer()) { snprintf(outWhy, whyCap, "fd server start failed"); return false; }
		return FmFdSockProbe(outWhy, whyCap);
	}
#endif

#endif // !PLATFORM_WINDOWS

// Host-side functions — gated out of the static-stub build. The stub only needs
// FileMapping_MapFromHost / FileMapping_MapFromHost2 (memfd path uses RawSyscallDirect,
// no glibc, no Logger). Gating these out avoids unresolved Logger:: symbols at stub link.
#if !UBA_STUB_BUILD

// Chooses where anonymous mapping fds are backed (memfd/disk on Linux, shm on mac) and starts the
// SCM_RIGHTS fd server that other processes fetch those fds through. outEnv is legacy — nothing
// needs injecting into children anymore, but old wine PE sessions still read it, so it stays empty.
bool FileMapping_ResolveBackingUnix(Logger& logger, const char* preferredDirUnix, u64 shmFloorBytes, char* outEnv, int outEnvCap)
{
	(void)shmFloorBytes;
	if (outEnv && outEnvCap) outEnv[0] = 0;
#if PLATFORM_WINDOWS
	(void)logger; (void)preferredDirUnix;
	return false; // never dispatched on native Windows; compiled only because this file is platform-shared
#else
	char why[64];
	if (!FmFdTransferUsable(why, sizeof(why)))
		logger.Warning("FileMapping fd transfer unavailable (%s) - other processes will fail to attach mappings", why);

#if PLATFORM_LINUX
	auto setResolved = [](const char* dirOrNull) // caches the choice so FmBackingDir stops hitting getenv (racy vs our setenv)
		{
			g_fmResolvedBackingDir[0] = 0;
			if (dirOrNull)
				for (int j = 0; j < (int)sizeof(g_fmResolvedBackingDir) - 1 && (g_fmResolvedBackingDir[j] = dirOrNull[j]) != 0; ++j) {}
			g_fmBackingResolved = true;
		};

	if (const char* cur = getenv("UBA_FILE_MAPPING_DIR"); cur && *cur)
	{
		setResolved(cur);
		logger.Info("FileMapping backing: disk %s (UBA_FILE_MAPPING_DIR override)", cur);
		return true;
	}
	// UBA_FILE_MAPPING_MEMFD=0 = keep mappings out of RAM; back them with files under the storage root
	if (const char* m = getenv("UBA_FILE_MAPPING_MEMFD"); m && *m == '0' && preferredDirUnix && *preferredDirUnix)
	{
		char dir[1024]; // "<preferredDir>/uba_filemap"
		int i = 0;
		for (; preferredDirUnix[i] && i < (int)sizeof(dir) - 16; ++i) dir[i] = preferredDirUnix[i];
		if (i && dir[i-1] != '/') dir[i++] = '/';
		for (const char* leaf = "uba_filemap"; *leaf; ++leaf) dir[i++] = *leaf;
		dir[i] = 0;
		mkdir(dir, 0777); // best-effort; EEXIST is fine
		setResolved(dir);
		setenv("UBA_FILE_MAPPING_DIR", dir, 1);
		logger.Info("FileMapping backing: disk %s (UBA_FILE_MAPPING_MEMFD=0) - this works but is slower.", dir);
		return true;
	}
	setResolved(nullptr);
	logger.Info("FileMapping backing: memfd");
	return false;
#else // PLATFORM_MAC
	(void)preferredDirUnix;
	logger.Info("FileMapping backing: anonymous shm");
	return false;
#endif
#endif // !PLATFORM_WINDOWS
}

bool FileMapping_ResolveBacking(Logger& logger, const fmchar* preferredDir, u64 shmFloorBytes, char* outEnv, int outEnvCap)
{
	if (outEnv && outEnvCap) outEnv[0] = 0;
#if PLATFORM_WINDOWS
	(void)logger; (void)preferredDir; (void)shmFloorBytes;
	return false; // native Windows host: SEC_RESERVE + pagefile commit, no tmpfs limit
#elif defined(UBA_FM_STRING_TYPE)
	// winelib: the real entry is the WINAPI wrapper (translates the wchar Windows path); this native
	// symbol only satisfies the default function pointer and is never dispatched.
	(void)logger; (void)preferredDir; (void)shmFloorBytes;
	return false;
#else
	return FileMapping_ResolveBackingUnix(logger, preferredDir, shmFloorBytes, outEnv, outEnvCap);
#endif
}

FileMappingHandle FileMapping_Create(Logger& logger, u32 flProtect, u64 maxSize, const fmchar* name, const fmchar* hint)
{
#if PLATFORM_WINDOWS
	ExtendedTimerScope ts(KernelStats::GetCurrent().createFileMapping);
	return u64(InternalCreateFileMappingW(logger, INVALID_HANDLE_VALUE, flProtect, (DWORD)ToHigh(maxSize), ToLow(maxSize), name, hint));
#else
	UBA_ASSERT(!name);
	UBA_ASSERT((flProtect & (~u32(PAGE_READWRITE | SEC_RESERVE))) == 0);

	// Anonymous fd: memfd or unlinked file (Linux), shm_open + immediate shm_unlink (mac). No name
	// outlives this scope — recipients fetch the fd from our fd socket via the tagged handle.
	int shmFd = -1;
#if PLATFORM_LINUX
	if (const char* dir = FmBackingDir())
	{
		static Atomic<u32> s_seq;
		for (int retry = 0; shmFd == -1 && retry != 4; ++retry)
		{
			char path[1088];
			snprintf(path, sizeof(path), "%s/uba_%u_%u", dir, u32(getpid()), u32(++s_seq));
			int fd = open(path, O_CREAT | O_RDWR | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
			if (fd == -1)
			{
				if (errno == EEXIST) // leftover from a crashed process with a recycled pid
					continue;
				SetLastError(errno);
				UBA_ASSERTF(false, "Failed to create backing file %s for %s (%s)", path, hint, strerror(errno));
				return {};
			}
			unlink(path);
			shmFd = fd;
		}
	}
	else
	{
		// raw syscall — memfd_create is missing from older glibc
		auto rc = RawSyscallDirect(UBA_NR_MEMFD_CREATE, (long)"uba", UBA_MFD_CLOEXEC, 0);
		if (UbaSyscallIsErr(rc.r1))
		{
			SetLastError(-(int)rc.r1);
			UBA_ASSERTF(false, "memfd_create failed for %s (errno %d)", hint, -(int)rc.r1);
			return {};
		}
		shmFd = (int)rc.r1;
	}
#else // PLATFORM_MAC
	static Atomic<u32> s_seq;
	for (int retry = 0; shmFd == -1 && retry != 4; ++retry)
	{
		char shmName[48];
		snprintf(shmName, sizeof(shmName), "/uba_%u_%u", u32(getpid()), u32(++s_seq));
		int fd = shm_open(shmName, O_CREAT | O_RDWR | O_EXCL, S_IRUSR | S_IWUSR);
		if (fd == -1)
		{
			if (errno == EEXIST) // leftover from a crashed process with a recycled pid
				continue;
			SetLastError(errno);
			UBA_ASSERTF(false, "shm_open %s failed for %s (%s)", shmName, hint, strerror(errno));
			return {};
		}
		shm_unlink(shmName);
		fcntl(fd, F_SETFD, FD_CLOEXEC);
		shmFd = fd;
	}
#endif
	if (shmFd == -1)
	{
		SetLastError(EEXIST);
		return {};
	}
	if (maxSize != 0 && ftruncate(shmFd, (s64)maxSize) == -1)
	{
		SetLastError(errno);
		FmClose(shmFd);
		return {};
	}
	SetLastError(0);
	FileMappingHandle h;
	h.internal = FileMappingMemfdFlag | (u64(u32(getpid())) << 32) | u64(FmRegisterMappingFd(shmFd)); // tagged (creatorPid, mappingId)
	h.shmFd = shmFd;
	return h;
#endif // !PLATFORM_WINDOWS
}

FileMappingHandle FileMapping_CreateFromFile(Logger& logger, FileHandle file, u32 protect, u64 maxSize, const fmchar* hint)
{
#if PLATFORM_WINDOWS
	ExtendedTimerScope ts(KernelStats::GetCurrent().createFileMapping);
	if (IsWineFd(file))
	{
		// Linux CreateFromFile on the fd. Grows the file the same way CreateFileMapping does, views are mapped straight from
		// the fd, which stays owned by the file handle. Only PAGE_READWRITE grows: the linux side treats any protect other
		// than its own PAGE_READONLY value as writable, and the windows values differ
		int fd = AsWineFd(file);
		FileMappingHandle h = g_wineFdMapping.backend->CreateFromFile(logger, FileHandle(u64(u32(fd))), protect, protect == PAGE_READWRITE ? maxSize : 0, hint);
		if (!h.IsValid())
			return {};
		h.internal = WineFdMappingFlag | u64(u32(fd));
		return h;
	}
	return u64(InternalCreateFileMappingW(logger, AsHANDLE(file), protect, (DWORD)ToHigh(maxSize), ToLow(maxSize), NULL, hint));
#else
	FileMappingHandle h;
	int fd = AsFileDescriptor(file);
	if (maxSize && (protect & (~PAGE_READONLY)) != 0)
	{
#if PLATFORM_MAC // For some reason lseek+write does not work on apple silicon platform
		if (ftruncate(fd, maxSize) == -1)
		{
			int error = errno;
			logger.Error("ftruncate to %llu on fd %i failed for %s: %s\n", maxSize, fd, hint, strerror(error));
			SetLastError(error);
			return h;
		}
#else
		// Allocate the full range up front instead of growing the file sparse. Writes through the mapping
		// allocate blocks at page-fault time, and on a full filesystem that fault is a SIGBUS with no error
		// path; fallocate surfaces ENOSPC here instead. Callers write the whole range anyway
		if (int error = Fd_Reserve(fd, 0, maxSize, true))
		{
			logger.Error("fallocate to %llu on fd %i failed for %s: %s\n", maxSize, fd, hint, strerror(error));
			SetLastError(error);
			return h;
		}
#endif
	}

	h.shmFd = fd;
	h.internal = ~0ull;
	return h;
#endif
}

u8* FileMapping_Map(Logger& logger, FileMappingHandle fileMappingObject, u32 desiredAccess, u64 offset, u64 bytesToMap, bool allowDiscard)
{
#if PLATFORM_WINDOWS
	ExtendedTimerScope ts(KernelStats::GetCurrent().mapViewOfFile);
	if (IsWineFdMapping(fileMappingObject))
		return g_wineFdMapping.map(logger, fileMappingObject.shmFd, desiredAccess, offset, bytesToMap);
	u8* res = (u8*)::MapViewOfFile(AsHANDLE(fileMappingObject), desiredAccess, (DWORD)ToHigh(offset), ToLow(offset), bytesToMap);
	if (!res)
		return nullptr;
	if (allowDiscard)
		InternalDiscard(logger, res, bytesToMap, TC("MapViewOfFile"), TC(""));
#else
	int prot = 0;
	if (desiredAccess & FILE_MAP_READ)
		prot |= PROT_READ;
	if (desiredAccess & FILE_MAP_WRITE)
		prot |= PROT_WRITE;
	UBA_ASSERT(fileMappingObject.IsValid());
	int shmFd = fileMappingObject.shmFd;
	void* rptr = mmap(NULL, bytesToMap, prot, MAP_SHARED, shmFd, s64(offset));
	if (rptr == MAP_FAILED)
	{
		SetLastError(errno);
		return nullptr;
	}
	u8* res = (u8*)rptr;
	//UBA_ASSERTF(false, "Failed to map file with fd %i, desiredAccess %u offset %llu, bytesToMap %llu (%s)", fd, desiredAccess, offset, bytesToMap, strerror(errno));
#endif

#if UBA_DEBUG_FILE_MAPPING
	{
		SCOPED_FUTEX(g_fileMappingsLock, lock);
		auto findIt = g_fileMappings.find(fileMappingObject.mh);
		UBA_ASSERTF(findIt != g_fileMappings.end(), TC("Mapping nonexisting handle: %llu"), u64(fileMappingObject.mh));
		auto insres = g_viewMappings.try_emplace(res, fileMappingObject.mh);
		UBA_ASSERT(insres.second);
		++findIt->second.viewCount;
	}
#endif

	return res;
}

bool FileMapping_Commit(Logger& logger, void* address, u64 size, bool allowDiscard)
{
#if PLATFORM_WINDOWS
	ExtendedTimerScope ts(KernelStats::GetCurrent().virtualAlloc);
	if (!::VirtualAlloc(address, size, MEM_COMMIT, PAGE_READWRITE))
		return false;
	if (allowDiscard)
		InternalDiscard(logger, (u8*)address, size, TC("MapViewCommit"), TC(""));
	return true;
#else
	(void)logger; (void)address; (void)size; (void)allowDiscard;
	return true; // no memory commit on posix - pages fault in lazily. Disk-extent reservation lives in Commit2
#endif
}

bool FileMapping_Commit2(Logger& logger, FileMappingHandle fileMappingObject, u64 offset, void* address, u64 size, bool allowDiscard)
{
#if PLATFORM_WINDOWS
	(void)fileMappingObject; (void)offset;
	return FileMapping_Commit(logger, address, size, allowDiscard);
#else
	// Pages fault in lazily so there is no memory commit - but disk-backed pools (UBA_FILE_MAPPING_DIR)
	// are created sparse (fallocating a multi-gb reserve upfront would fill the disk) and allocate blocks
	// at write-fault time, where a full filesystem is a SIGBUS with no error path. Commit is the point
	// where the caller knows the range will be used - reserve the extents here instead
	(void)address; (void)allowDiscard;
	#if PLATFORM_LINUX && !UBA_STUB_BUILD
	if (!FmBackingDir())
		return true;
	if (int error = Fd_Reserve(fileMappingObject.shmFd, offset, size, false)) // filesystems without fallocate keep the old sparse behavior
	{
		SetLastError(error);
		return false;
	}
	return true;
	#else
	return true;
	#endif
#endif
}

bool FileMapping_Unmap(Logger& logger, const void* address, u64 bytesToUnmap, const fmchar* hint, bool allowDiscard)
{
	if (!address)
		return true;

#if PLATFORM_WINDOWS
	ExtendedTimerScope ts(KernelStats::GetCurrent().unmapViewOfFile);
	if (g_wineFdMapping.tryUnmap && g_wineFdMapping.tryUnmap(logger, address, bytesToUnmap)) // Wine fd views are not tracked by UBA_DEBUG_FILE_MAPPING
		return true;
#endif

#if UBA_DEBUG_FILE_MAPPING
	{
		SCOPED_FUTEX(g_fileMappingsLock, lock);
		auto findIt = g_viewMappings.find(address);
		UBA_ASSERT(findIt != g_viewMappings.end());
		auto findIt2 = g_fileMappings.find(findIt->second);
		g_viewMappings.erase(findIt);
		UBA_ASSERTF(findIt2 != g_fileMappings.end(), TC("Unmap nonexisting handle: %llu"), u64(findIt->second));
		--findIt2->second.viewCount;
	}
#endif

#if PLATFORM_WINDOWS
	if (allowDiscard)
		InternalDiscard(logger, (u8*)address, bytesToUnmap, TC("UnmapViewOfFile"), hint);
	return ::UnmapViewOfFile(address);
#else
	UBA_ASSERTF(bytesToUnmap, TC("bytesToUnmap is zero unmapping %p (%s)"), address, hint);
	if (munmap((void*)address, bytesToUnmap) == 0)
		return true;
	UBA_ASSERT(false);
	return false;
#endif
}

bool FileMapping_Close(Logger& logger, FileMappingHandle h, const fmchar* hint)
{
	if (!h.IsValid())
		return true;

#if PLATFORM_WINDOWS
	if (IsWineFdMapping(h)) // Nothing to close, the fd is owned by the file handle. Not tracked by UBA_DEBUG_FILE_MAPPING
		return true;
#endif

#if UBA_DEBUG_FILE_MAPPING
	SCOPED_FUTEX(g_fileMappingsLock, lock);
	auto findIt = g_fileMappings.find(h.mh);
	UBA_ASSERTF(findIt != g_fileMappings.end(), TC("Handle: %llu"), u64(h.mh));
	UBA_ASSERTF(!findIt->second.viewCount.load(), TC("Closing file mapping with %llu open views (%s)"), findIt->second.viewCount.load(), findIt->second.hint.c_str());
	logger.Info(TC("FILEMAPPING CLOSE: %s %llu (%llu)"), findIt->second.hint.c_str(), u64(h.mh), g_fileMappings.size() - 1);
	g_fileMappings.erase(findIt);
#endif

#if PLATFORM_WINDOWS
	return ::CloseHandle(AsHANDLE(h));
#else
	// The kernel reclaims the memory when the last fd ref drops across all processes; nothing to
	// unlink. internal == ~0ull marks a FileMapping_CreateFromFile handle whose fd is caller-owned.
	if (h.shmFd != -1 && h.internal != ~0ull)
	{
		FmUnregisterMappingFd(u32(h.internal), h.shmFd);
		if (FmClose(h.shmFd) != 0)
			UBA_ASSERTF(false, "Failed to close file mapping fd %d (%s)", h.shmFd, hint);
	}
	return true;
#endif
}

#endif // !UBA_STUB_BUILD — host-side Logger/FileHandle-using functions end here.

void* FileMapping_ReservePlaceholder(void* baseAddress, u64 capacity)
{
#if PLATFORM_WINDOWS
	void* memory = VirtualAlloc2(GetCurrentProcess(), baseAddress, capacity, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, nullptr, 0);
#else
#if PLATFORM_LINUX
	int flags = UBA_MAP_PRIVATE | UBA_MAP_ANONYMOUS;
	if (baseAddress)
		flags |= UBA_MAP_FIXED;
	void* memory = FmMmap(baseAddress, capacity, UBA_PROT_NONE, flags, -1, 0);
#else
	int flags = MAP_PRIVATE | MAP_ANON;
	if (baseAddress)
		flags |= MAP_FIXED;
	void* memory = FmMmap(baseAddress, capacity, PROT_NONE, flags, -1, 0);
#endif
	if (memory == (void*)-1L)
		memory = nullptr;
#endif
	UBA_ASSERTF(memory, TC("VirtualAlloc2 failed (%s)"), LastErrorToText().data);
	return memory;
}

void* FileMapping_MapPlaceholder(FileMappingHandle handle, MemoryMapType mapType, void* targetAddress, u64 targetOffset, u64 targetCapacity, u64 handleOffset, u64 size)
{
#if PLATFORM_WINDOWS
	u32 protect = PAGE_READWRITE;
	if (mapType == MemoryMapType_ReadOnly)
		protect = PAGE_READONLY;
	else if (mapType == MemoryMapType_CopyOnWrite)
		protect = PAGE_WRITECOPY;
	else if (mapType == MemoryMapType_LazyCopyOnWrite)
		protect = PAGE_READONLY; // Caller flips pages to PAGE_WRITECOPY on first write fault to avoid eager full-view commit

	size = AlignUp(size, 4*1024); // This is needed for VirtualFree to align properly

	if (u64 toRelease = targetCapacity - targetOffset - size)
	{
		//TimerScope ts(kernelStats.virtualFree);
		#pragma warning(push)
		#pragma warning(disable:28160 6333) // MEM_PRESERVE_PLACEHOLDER splits the placeholder, which takes a size
		bool res = VirtualFree((u8*)targetAddress + targetOffset + size, toRelease, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);
		#pragma warning(pop)
		//UBA_ASSERTF(res, TC("VirtualFree for placeholder failed releasing %llu at %llu (Capacity: %llu MappedSize: %llu) - %s (%s)"), toRelease, size, m_capacity, m_mappedSize, LastErrorToText().data, hint);
		if (!res)
			return nullptr;//false;
	}

	//kernelStats.mapViewOfFile3.bytes += size;
	//TimerScope ts(kernelStats.mapViewOfFile3);
	void* viewA = MapViewOfFile3(AsHANDLE(handle), GetCurrentProcess(), (u8*)targetAddress+targetOffset, handleOffset, size, MEM_REPLACE_PLACEHOLDER, protect, nullptr, 0);
#else
#if PLATFORM_LINUX
	u32 protect = UBA_PROT_READ;
	u32 mapFlags = UBA_MAP_FIXED;
	if (mapType == MemoryMapType_CopyOnWrite || mapType == MemoryMapType_LazyCopyOnWrite) // POSIX MAP_PRIVATE already commits lazily on write fault
	{
		mapFlags |= UBA_MAP_PRIVATE;
		protect |= UBA_PROT_WRITE;
	}
	else
	{
		mapFlags |= UBA_MAP_SHARED;
		if (mapType == MemoryMapType_ReadWrite)
			protect |= UBA_PROT_WRITE;
	}
#else
	u32 protect = PROT_READ;
	u32 mapFlags = MAP_FIXED;
	if (mapType == MemoryMapType_CopyOnWrite || mapType == MemoryMapType_LazyCopyOnWrite) // POSIX MAP_PRIVATE already commits lazily on write fault
	{
		mapFlags |= MAP_PRIVATE;
		protect |= PROT_WRITE;
	}
	else
	{
		mapFlags |= MAP_SHARED;
		if (mapType == MemoryMapType_ReadWrite)
			protect |= PROT_WRITE;
	}
#endif
	void* viewA = FmMmap((u8*)targetAddress+targetOffset, size, protect, mapFlags, handle.shmFd, handleOffset);
	if (viewA == (void*)-1L)
		viewA = nullptr;
#endif
	return viewA;
}

bool FileMapping_UnmapPlaceholder(void* memory, u64 capacity, u64 mappedSize, u64* subMappings, u64 subMappingsCount)
{
#if PLATFORM_WINDOWS
	if (mappedSize)
	{
		auto& kernelStats = KernelStats::GetCurrent();
		{
			TimerScope ts(kernelStats.unmapViewOfFile2);
			if (!UnmapViewOfFile2(GetCurrentProcess(), memory, MEM_PRESERVE_PLACEHOLDER))
				UBA_ASSERTF(false, TC("UnmapViewOfFile2 failed (%u)"), GetLastError());
		}

		for (u64 i=0;i!=subMappingsCount; ++i)
		{
			TimerScope ts(kernelStats.unmapViewOfFile2);
			if (!UnmapViewOfFile2(GetCurrentProcess(), (u8*)memory + subMappings[i], MEM_PRESERVE_PLACEHOLDER))
				UBA_ASSERTF(false, TC("UnmapViewOfFile2 failed (%u)"), GetLastError());
		}

		if (mappedSize < capacity || subMappingsCount)
		{
			TimerScope ts(kernelStats.virtualFree);
			#pragma warning(push)
			#pragma warning(disable:28160 6333) // MEM_COALESCE_PLACEHOLDERS merges placeholders, which takes a size
			if (!VirtualFree(memory, capacity, MEM_RELEASE | MEM_COALESCE_PLACEHOLDERS))
				UBA_ASSERTF(false, TC("VirtualFree failed (%u)"), GetLastError());
			#pragma warning(pop)
		}
	}
	if (!VirtualFree(memory, 0, MEM_RELEASE))
		UBA_ASSERTF(false, TC("VirtualFree failed (%u)"), GetLastError());
#else
	int res = FmMunmap(memory, capacity);
	UBA_ASSERT(res == 0); (void)res;
#endif
	return true;
}

#if !PLATFORM_WINDOWS
static void FmReportAttachError(const char* operation, FileMappingHandle handle, const char* hint, u64 size, u64 offset, int error)
{
#if !UBA_STUB_BUILD
	char message[512];
	int length = snprintf(message, sizeof(message), "UbaFileMapping[%u]: %s failed (handle=0x%llx creatorPid=%u id=%u fd=%d size=%llu offset=%llu errno=%d) for %s\n",
		u32(getpid()), operation, handle.ToU64(), u32((handle.internal & ~FileMappingMemfdFlag) >> 32), u32(handle.internal), handle.shmFd, size, offset, error, hint);
	// snprintf returns the required length, not the number of bytes stored. A long file hint must
	// not make the error path read past this buffer and print unrelated stack memory.
	if (length > 0)
	{
		size_t writtenLength = size_t(length) < sizeof(message) ? size_t(length) : sizeof(message) - 1;
		message[writtenLength - 1] = '\n';
		ssize_t ignored = write(2, message, writtenLength); (void)ignored;
	}
#endif
	SetLastError(error);
}

static bool FmValidateHostMapping(FileMappingHandle handle, const char* hint, u64 size, u64 offset)
{
	if (IsMemfdHandle(handle) && u32(handle.internal) && u32((handle.internal & ~FileMappingMemfdFlag) >> 32))
		return true;
	FmReportAttachError("invalid host mapping handle (possible corrupt RPC data)", handle, hint, size, offset, EINVAL);
	return false;
}
#endif

FileMappingHandle FileMapping_DuplicateFromHost(FileMappingHandle handle, const char* hint)
{
#if PLATFORM_WINDOWS
	HANDLE realHandle;
	if (!DuplicateHandle(g_hostProcess, AsHANDLE(handle), GetCurrentProcess(), &realHandle, 0, FALSE, DUPLICATE_SAME_ACCESS))
	{
		UBA_ASSERTF(false, L"Failed to duplicate %S handle (%u)", hint, GetLastError());
		return {};
	}
	return FileMappingHandle(u64(realHandle));
#else
	if (!FmValidateHostMapping(handle, hint, 0, 0))
		return {};
	long r = FmFetchFdViaSocket(handle.internal);
	if (r < 0)
	{
		// Loud also in release — a silent {} surfaces as a null deref far from the failure.
		FmReportAttachError("mapping fd fetch", handle, hint, 0, 0, (int)-r);
		UBA_ASSERTF(false, "mapping fd fetch (pid=%u id=%u) failed for %s (errno %d)", u32((handle.internal & ~FileMappingMemfdFlag) >> 32), u32(handle.internal & 0xffffffffu), hint, (int)-r);
		return {};
	}
	FileMappingHandle newHandle = handle;
	newHandle.shmFd = (int)r;
	return newHandle;
#endif
}

#if !PLATFORM_WINDOWS
static u8* FmMapFromFd(int shmFd, u64 size, u64 offset, MemoryMapType mapType, void* targetAddress, const char* hint, bool closeFd)
{
#if PLATFORM_LINUX
	int prot = UBA_PROT_READ;
	if (mapType == MemoryMapType_ReadWrite || mapType == MemoryMapType_CopyOnWrite)
		prot |= UBA_PROT_WRITE;
	int mmapFlags = (mapType == MemoryMapType_CopyOnWrite) ? UBA_MAP_PRIVATE : UBA_MAP_SHARED;
	if (targetAddress)
		mmapFlags |= UBA_MAP_FIXED_NOREPLACE;
#else
	int prot = PROT_READ;
	if (mapType == MemoryMapType_ReadWrite || mapType == MemoryMapType_CopyOnWrite)
		prot |= PROT_WRITE;
	int mmapFlags = (mapType == MemoryMapType_CopyOnWrite) ? MAP_PRIVATE : MAP_SHARED;
	// Unlike MapPlaceholder, this address is not a reservation owned by the caller. A directory
	// snapshot must land at the host's address, but that range may already be occupied in this
	// process. MAP_FIXED would silently destroy those mappings (including heap or RPC memory).
	// Darwin has no MAP_FIXED_NOREPLACE: use a hint and reject a different result below.
#endif
	void* mem = FmMmap(targetAddress, size, prot, mmapFlags, shmFd, offset);
	if (mem != (void*)-1L)
	{
		if (closeFd)
			FmClose(shmFd);
		// Also handles Linux kernels that ignore MAP_FIXED_NOREPLACE and treat the address as a hint.
		if (targetAddress && mem != targetAddress)
		{
			FmMunmap(mem, size);
			SetLastError(EEXIST);
			return nullptr;
		}
		return (u8*)mem;
	}
	[[maybe_unused]] int mmapErr = (int)GetLastError(); // capture before FmClose overwrites
	if (closeFd)
		FmClose(shmFd);
	SetLastError(mmapErr);
	if (targetAddress)
		return nullptr;
	UBA_ASSERTF(false, "mmap failed for %s (errno=%d size=%llu offset=%llu prot=0x%x flags=0x%x targetAddress=%p shmFd=%d)", hint, mmapErr, (u64)size, (u64)offset, prot, mmapFlags, targetAddress, shmFd);
	return nullptr;
}

u8* FileMapping_MapFromFd(int fd, u64 size, u64 offset, bool writable, const char* hint)
{
	MemoryMapType mapType = writable ? MemoryMapType_ReadWrite : MemoryMapType_ReadOnly;
	return FmMapFromFd(fd, size, offset, mapType, nullptr, hint, false);
}
#endif

u8* FileMapping_MapFromHost(FileMappingHandle handle, u64 size, u64 offset, bool writable, const char* hint)
{
	MemoryMapType mapType = writable ? MemoryMapType_ReadWrite : MemoryMapType_ReadOnly;
	return FileMapping_MapFromHost2(handle, size, offset, mapType, nullptr, hint);
}

u8* FileMapping_MapFromHost2(FileMappingHandle handle, u64 size, u64 offset, MemoryMapType mapType, void* targetAddress, const char* hint)
{
#if PLATFORM_WINDOWS
	DWORD dwDesiredAccess = FILE_MAP_READ;
	if (mapType == MemoryMapType_ReadWrite)
		dwDesiredAccess |= FILE_MAP_WRITE;
	else if (mapType == MemoryMapType_CopyOnWrite)
		dwDesiredAccess = FILE_MAP_COPY;
	LARGE_INTEGER li;
	li.QuadPart = (LONGLONG)offset;
	//TimerScope ts(g_kernelStats.mapViewOfFile);
	u8* mem = (u8*)::MapViewOfFileEx(AsHANDLE(handle), dwDesiredAccess, li.HighPart, li.LowPart, size, targetAddress);
	::CloseHandle(AsHANDLE(handle));
	return mem;
#else
	if (!FmValidateHostMapping(handle, hint, size, offset))
		return nullptr;
	int shmFd = handle.shmFd;
	if (shmFd == -1)
	{
		long r = FmFetchFdViaSocket(handle.internal);
		if (r < 0)
		{
			// Loud also in release — a silent nullptr surfaces as a null deref far from the failure.
			FmReportAttachError("mapping fd fetch", handle, hint, size, offset, (int)-r);
			UBA_ASSERTF(false, "mapping fd fetch (pid=%u id=%u) failed for %s (errno %d)", u32((handle.internal & ~FileMappingMemfdFlag) >> 32), u32(handle.internal & 0xffffffffu), hint, (int)-r);
			return nullptr;
		}
		shmFd = (int)r;
	}
	// A handle returned by FileMapping_DuplicateFromHost owns its local fd. Consume it here instead
	// of fetching (and leaking) a second copy of the same mapping.
	return FmMapFromFd(shmFd, size, offset, mapType, targetAddress, hint, true);
#endif
}

////////////////////////////////////////////////////////////////////////////////////////////////////
