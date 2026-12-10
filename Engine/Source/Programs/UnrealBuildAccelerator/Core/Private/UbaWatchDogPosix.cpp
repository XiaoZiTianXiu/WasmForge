// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UbaWatchDogPosix.h"

#if PLATFORM_LINUX && !UBA_STUB_BUILD
#include <signal.h>
#include <sys/prctl.h>
#include <unistd.h>
#elif PLATFORM_MAC
#include <pthread.h>
#include <stdint.h>
#include <sys/event.h>
#include <unistd.h>
#endif

namespace uba
{
	#if PLATFORM_LINUX && !UBA_STUB_BUILD
	void WatchSessionParent(int ownerPid)
	{
		// Intermediate parents (such as mold's fast-exit parent) may exit before
		// their helpers finish. The owner's orphan reaper still covers the tree.
		if (ownerPid > 0 && getppid() == ownerPid)
			prctl(PR_SET_PDEATHSIG, SIGHUP, 0, 0, 0);
	}
	#elif PLATFORM_MAC
	// macOS has no parent-death signal; watch the direct parent with kqueue NOTE_EXIT.
	void WatchParentExit()
	{
		int kq = kqueue();
		if (kq != -1)
		{
			struct kevent ke;
			EV_SET(&ke, getppid(), EVFILT_PROC, EV_ADD | EV_ONESHOT, NOTE_EXIT, 0, NULL);
			if (kevent(kq, &ke, 1, NULL, 0, NULL) == 0)
			{
				pthread_t t;
				if (pthread_create(&t, NULL, [](void* arg) -> void*
					{
						int kqLocal = (int)(intptr_t)arg;
						struct kevent ev;
						kevent(kqLocal, NULL, 0, &ev, 1, NULL);
						close(kqLocal);
						_exit(1340);
						return NULL;
					}, (void*)(intptr_t)kq) == 0)
					pthread_detach(t);
				else
					close(kq);
			}
			else
				close(kq);
		}
	}
	#endif
}
