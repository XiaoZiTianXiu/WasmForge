// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "HAL/PlatformAffinity.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "TraceServices/Model/Threads.h"

namespace TraceServices
{

class FThreadProvider
	: public IThreadProvider
	, public IEditableThreadProvider
{
public:
	explicit FThreadProvider(IAnalysisSession& Session);
	virtual ~FThreadProvider();

	// IEditableThreadProvider
	virtual void AddThread(uint32 Id, const TCHAR* Name, EThreadPriority Priority) override;
	virtual void SetThreadName(uint32 Id, const TCHAR* Name) override;
	virtual void SetThreadGroup(uint32 Id, const TCHAR* GroupName) override;
	virtual void SetThreadSystemId(uint32 Id, uint32 SystemId) override;
	virtual void SetThreadSortHint(uint32 Id, int32 SortHint) override;
	virtual void SetThreadPriority(uint32 Id, EThreadPriority Priority) override;
	virtual const IThreadProvider* GetReadProvider() const  override { return this; }

	void AddGameThread(uint32 Id);

	// IThreadProvider
	virtual uint64 GetModCount() const override { return ModCount; }
	virtual void EnumerateThreads(TFunctionRef<void(const FThreadInfo&)> Callback) const override;
	virtual const TCHAR* GetThreadName(uint32 ThreadId) const override;
	virtual const TCHAR* GetThreadGroup(uint32 ThreadId) const override;
	virtual uint32 GetThreadSystemId(uint32 ThreadId) const override;
	virtual int32 GetThreadSortHint(uint32 ThreadId) const override;
	virtual EThreadPriority GetThreadPriority(uint32 ThreadId) const override;

private:
	struct FThreadInfoInternal
	{
		uint32 Id = 0;
		uint32 SystemId = 0;
		int32 SortHint = INT_MAX;
		EThreadPriority Priority = TPri_Num;
		const TCHAR* Name = TEXT("UnnamedThread");
		const TCHAR* GroupName = nullptr;
		uint32 GroupSortOrder = ~0u;
		bool operator<(const FThreadInfoInternal& Other) const;
	};

	void SortThreads();

	static uint32 GetGroupSortOrder(const TCHAR* GroupName);

	void SetThreadNameInternal(FThreadInfoInternal& Thread, const TCHAR* Name);
	void SetThreadGroupInternal(FThreadInfoInternal& Thread, const TCHAR* GroupName);
	void SetThreadSystemIdInternal(FThreadInfoInternal& Thread, uint32 SystemId);
	void SetThreadSortHintInternal(FThreadInfoInternal& Thread, int32 SortHint);
	void SetThreadPriorityInternal(FThreadInfoInternal& Thread, EThreadPriority Priority);

private:
	IAnalysisSession& Session;
	uint64 ModCount = 0;
	TMap<uint32, FThreadInfoInternal*> ThreadMap;
	TArray<FThreadInfoInternal*> SortedThreads;
};

} // namespace TraceServices
