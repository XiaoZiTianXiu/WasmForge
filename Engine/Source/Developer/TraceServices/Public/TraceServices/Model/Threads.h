// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "HAL/PlatformAffinity.h"
#include "Templates/Function.h"
#include "TraceServices/Model/AnalysisSession.h"
#include "UObject/NameTypes.h"

namespace TraceServices
{

struct FThreadInfo
{
	uint32 Id = 0; // trace assigned thread id
	uint32 SystemId = 0;
	int32 SortHint = INT_MAX;
	EThreadPriority Priority = TPri_Num; // unknown priority
	const TCHAR* Name = nullptr;
	const TCHAR* GroupName = nullptr;
};

class IThreadProvider
	: public IProvider
{
public:
	virtual ~IThreadProvider() = default;
	virtual uint64 GetModCount() const = 0;
	virtual void EnumerateThreads(TFunctionRef<void(const FThreadInfo&)> Callback) const = 0;
	virtual const TCHAR* GetThreadName(uint32 ThreadId) const = 0;
	virtual const TCHAR* GetThreadGroup(uint32 ThreadId) const { return nullptr; }
	virtual uint32 GetThreadSystemId(uint32 ThreadId) const { return 0; }
	virtual int32 GetThreadSortHint(uint32 ThreadId) const { return INT_MAX; }
	virtual EThreadPriority GetThreadPriority(uint32 ThreadId) const { return TPri_Num /* unknown priority */; }
};

/*
* An interface that can consume thread related events from a session.
*/
class IEditableThreadProvider
	: public IEditableProvider
{
public:
	virtual ~IEditableThreadProvider() = default;

	/*
	* Note the existence of a new thread.
	*
	* @param Id			The thread identity.
	* @param Name		The name the user may know the thread by, if available.
	* @param Priority	The system priority level of the thread, if available.
	*/
	virtual void AddThread(uint32 Id, const TCHAR* Name, EThreadPriority Priority) = 0;

	virtual void SetThreadName(uint32 Id, const TCHAR* Name) {}
	virtual void SetThreadGroup(uint32 Id, const TCHAR* GroupName) {}
	virtual void SetThreadSystemId(uint32 Id, uint32 SystemId) {}
	virtual void SetThreadSortHint(uint32 Id, int32 SortHint) {}
	virtual void SetThreadPriority(uint32 Id, EThreadPriority Priority) {}

	/*
	* Gets the read provider.
	* @returns The read only provider or nullptr if not available.
	*/
	virtual const IThreadProvider* GetReadProvider() const { return nullptr; }
};

TRACESERVICES_API FName GetThreadProviderName();
TRACESERVICES_API const IThreadProvider& ReadThreadProvider(const IAnalysisSession& Session);
TRACESERVICES_API IEditableThreadProvider& EditThreadProvider(IAnalysisSession& Session);

} // namespace TraceServices
