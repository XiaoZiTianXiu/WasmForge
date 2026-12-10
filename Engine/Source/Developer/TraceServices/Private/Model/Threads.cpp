// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraceServices/Model/Threads.h"
#include "Model/ThreadsPrivate.h"

#include "AnalysisServicePrivate.h"
#include "Common/StringStore.h"
#include "Misc/ScopeLock.h"

namespace TraceServices
{

FThreadProvider::FThreadProvider(IAnalysisSession& InSession)
	: Session(InSession)
{
}

FThreadProvider::~FThreadProvider()
{
	for (FThreadInfoInternal* Thread : SortedThreads)
	{
		delete Thread;
	}
	SortedThreads.Reset();
	ThreadMap.Reset();
}

void FThreadProvider::AddGameThread(uint32 Id)
{
	AddThread(Id, TEXT("GameThread"), TPri_Num);
}

void FThreadProvider::AddThread(uint32 Id, const TCHAR* Name, EThreadPriority Priority)
{
	Session.WriteAccessCheck();

	FThreadInfoInternal* ThreadInfo = nullptr;
	if (!ThreadMap.Contains(Id))
	{
		ThreadInfo = new FThreadInfoInternal();
		ThreadInfo->Id = Id;
		SortedThreads.Add(ThreadInfo);
		ThreadMap.Add(Id, ThreadInfo);
	}
	else
	{
		ThreadInfo = ThreadMap[Id];
	}
	check(ThreadInfo != nullptr);

	if (Name != nullptr)
	{
		SetThreadNameInternal(*ThreadInfo, Name);
	}

	if (Priority != TPri_Num)
	{
		SetThreadPriorityInternal(*ThreadInfo, Priority);
	}

	SortThreads();

	++ModCount;
}

void FThreadProvider::SetThreadName(uint32 Id, const TCHAR* Name)
{
	Session.WriteAccessCheck();

	if (!ThreadMap.Contains(Id))
	{
		return;
	}

	SetThreadNameInternal(*ThreadMap[Id], Name);
	SortThreads();

	++ModCount;
}

void FThreadProvider::SetThreadNameInternal(FThreadInfoInternal& Thread, const TCHAR* Name)
{
	if (!Name || (Name[0] == 0))
	{
		return;
	}

	Thread.Name = Session.StoreString(Name);

	// Assign a group automatically to some known threads, based on the thread's name prefix.
	const FStringView GroupNameMap[] =
	{
		// Thread Name Prefix			Group Name
		TEXTVIEW("GameThread"),			TEXTVIEW("GameThread"),
		TEXTVIEW("RenderThread"),		TEXTVIEW("Render"),
		TEXTVIEW("RHI"),				TEXTVIEW("Render"),
		TEXTVIEW("Foreground Worker"),	TEXTVIEW("Foreground Workers"),
		TEXTVIEW("Background Worker"),	TEXTVIEW("Background Workers"),
		TEXTVIEW("FAsyncWriter"),		TEXTVIEW("FAsyncWriter Threads"),
		TEXTVIEW("Audio"),				TEXTVIEW("Audio Threads"),
	};
	constexpr int32 GroupNameCount = UE_ARRAY_COUNT(GroupNameMap);
	for (int32 Index = 0; Index < GroupNameCount; Index += 2)
	{
		const FStringView& ThreadName = GroupNameMap[Index];
		if (!FCString::Strncmp(Thread.Name, ThreadName.GetData(), ThreadName.Len()))
		{
			const TCHAR* GroupName = Session.StoreString(GroupNameMap[Index + 1]);
			SetThreadGroupInternal(Thread, GroupName);
			break;
		}
	}
	if (Thread.GroupName == nullptr)
	{
		const TCHAR* GroupName = Session.StoreString(TEXT("Other Threads"));
		SetThreadGroupInternal(Thread, GroupName);
	}
}

void FThreadProvider::SetThreadGroup(uint32 Id, const TCHAR* GroupName)
{
	Session.WriteAccessCheck();

	if (!ThreadMap.Contains(Id))
	{
		return;
	}

	SetThreadGroupInternal(*ThreadMap[Id], GroupName);
	SortThreads();

	++ModCount;
}

void FThreadProvider::SetThreadGroupInternal(FThreadInfoInternal& Thread, const TCHAR* GroupName)
{
	Thread.GroupName = Session.StoreString(GroupName);
	Thread.GroupSortOrder = GetGroupSortOrder(Thread.GroupName);
}

void FThreadProvider::SetThreadSystemId(uint32 Id, uint32 SystemId)
{
	Session.WriteAccessCheck();

	FThreadInfoInternal* FoundThread = ThreadMap.FindRef(Id);
	if (!FoundThread)
	{
		return;
	}

	SetThreadSystemIdInternal(*FoundThread, SystemId);

	++ModCount;
}

void FThreadProvider::SetThreadSystemIdInternal(FThreadInfoInternal& Thread, uint32 SystemId)
{
	Thread.SystemId = SystemId;
}

void FThreadProvider::SetThreadSortHint(uint32 Id, int32 SortHint)
{
	Session.WriteAccessCheck();

	FThreadInfoInternal* FoundThread = ThreadMap.FindRef(Id);
	if (!FoundThread)
	{
		return;
	}

	SetThreadSortHintInternal(*FoundThread, SortHint);
	SortThreads();

	++ModCount;
}

void FThreadProvider::SetThreadSortHintInternal(FThreadInfoInternal& Thread, int32 SortHint)
{
	Thread.SortHint = SortHint;
}

void FThreadProvider::SetThreadPriority(uint32 Id, EThreadPriority Priority)
{
	Session.WriteAccessCheck();

	FThreadInfoInternal* FoundThread = ThreadMap.FindRef(Id);
	if (!FoundThread)
	{
		return;
	}

	SetThreadPriorityInternal(*FoundThread, Priority);

	++ModCount;
}

void FThreadProvider::SetThreadPriorityInternal(FThreadInfoInternal& Thread, EThreadPriority Priority)
{
	Thread.Priority = Priority;
}

void FThreadProvider::EnumerateThreads(TFunctionRef<void(const FThreadInfo &)> Callback) const
{
	Session.ReadAccessCheck();

	for (const FThreadInfoInternal* Thread : SortedThreads)
	{
		FThreadInfo ThreadInfo;
		ThreadInfo.Id = Thread->Id;
		ThreadInfo.SystemId = Thread->SystemId;
		ThreadInfo.SortHint = Thread->SortHint;
		ThreadInfo.Priority = Thread->Priority;
		ThreadInfo.Name = Thread->Name;
		ThreadInfo.GroupName = Thread->GroupName;
		Callback(ThreadInfo);
	}
}

const TCHAR* FThreadProvider::GetThreadName(uint32 ThreadId) const
{
	Session.ReadAccessCheck();

	const FThreadInfoInternal* const* FindIt = ThreadMap.Find(ThreadId);
	if (!FindIt)
	{
		return TEXT("");
	}
	return (*FindIt)->Name;
}

const TCHAR* FThreadProvider::GetThreadGroup(uint32 ThreadId) const
{
	Session.ReadAccessCheck();

	const FThreadInfoInternal* const* FindIt = ThreadMap.Find(ThreadId);
	if (!FindIt)
	{
		return nullptr;
	}
	return (*FindIt)->GroupName;
}

uint32 FThreadProvider::GetThreadSystemId(uint32 ThreadId) const
{
	Session.ReadAccessCheck();

	const FThreadInfoInternal* const* FindIt = ThreadMap.Find(ThreadId);
	if (!FindIt)
	{
		return 0;
	}
	return (*FindIt)->SystemId;
}

int32 FThreadProvider::GetThreadSortHint(uint32 ThreadId) const
{
	Session.ReadAccessCheck();

	const FThreadInfoInternal* const* FindIt = ThreadMap.Find(ThreadId);
	if (!FindIt)
	{
		return INT_MAX;
	}
	return (*FindIt)->SortHint;
}

EThreadPriority FThreadProvider::GetThreadPriority(uint32 ThreadId) const
{
	Session.ReadAccessCheck();

	const FThreadInfoInternal* const* FindIt = ThreadMap.Find(ThreadId);
	if (!FindIt)
	{
		return TPri_Num;
	}
	return (*FindIt)->Priority;
}

void FThreadProvider::SortThreads()
{
	Algo::SortBy(SortedThreads, [](const FThreadInfoInternal* In) -> const FThreadInfoInternal&
	{
		return *In;
	});
}

uint32 FThreadProvider::GetGroupSortOrder(const TCHAR* GroupName)
{
	if (!GroupName)
	{
		return uint32(-1);
	}

	// Predefined sorted order of thread groups.
	const TCHAR* SortedGroups[] =
	{
		TEXT("GameThread"),
		TEXT("Render"),
		TEXT("AsyncLoading"),
		TEXT("FAsyncWriter Threads"),
		TEXT("TaskGraphHigh"),
		TEXT("TaskGraphNormal"),
		TEXT("TaskGraphLow"),
		TEXT("LargeThreadPool"),
		TEXT("ThreadPool"),
		TEXT("BackgroundThreadPool"),
		TEXT("Background Workers"),
		TEXT("Foreground Workers"),
		TEXT("IOThreadPool"),
		TEXT("Audio Threads"),
	};
	constexpr uint32 SortedGroupsCount = UE_ARRAY_COUNT(SortedGroups);
	for (uint32 Index = 0; Index < SortedGroupsCount; ++Index)
	{
		if (!FCString::Strcmp(GroupName, SortedGroups[Index]))
		{
			return Index;
		}
	}

	return SortedGroupsCount + FCrc::Strihash_DEPRECATED(GroupName);
}

bool FThreadProvider::FThreadInfoInternal::operator<(const FThreadInfoInternal& Other) const
{
	if (GroupSortOrder == Other.GroupSortOrder)
	{
		if (SortHint == Other.SortHint)
		{
			return FCString::Strcmp(Name, Other.Name) < 0;
		}
		return SortHint < Other.SortHint;
	}
	return GroupSortOrder < Other.GroupSortOrder;
}

FName GetThreadProviderName()
{
	static const FName Name("ThreadProvider");
	return Name;
}

const IThreadProvider& ReadThreadProvider(const IAnalysisSession& Session)
{
	return *Session.ReadProvider<IThreadProvider>(GetThreadProviderName());
}

IEditableThreadProvider& EditThreadProvider(IAnalysisSession& Session)
{
	return *Session.EditProvider<IEditableThreadProvider>(GetThreadProviderName());
}

} // namespace TraceServices
