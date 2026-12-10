// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Apple/ApplePlatformCrashContext.h"

struct CORE_API FMacCrashContext : public FApplePlatformCrashContext
{
	/** Constructor */
	FMacCrashContext(ECrashContextType InType, const TCHAR* InErrorMessage);

	/** Copies the PLCrashReporter minidump */
	void CopyMinidump(char const* OutputPath, char const* InputPath) const;

	/** Generates the ensure/crash info into the given folder */
	void GenerateInfoInFolder(char const* const InfoFolder) const;
	
	/** Generates crash or ensure information for reporter */
	void GenerateInfoAndLaunchCrashReporter(bool IsCrash /* false means ensure */) const;
	
	/** Generates information for crash reporter */
	void GenerateCrashInfoAndLaunchReporter() const;
	
	/** Generates information for ensures sent via the CrashReporter */
	void GenerateEnsureInfoAndLaunchReporter() const;

	/** Captures all information about all threads */
	void CaptureAllThreadContext(uint32 ThreadIdEnteredOn) const;

protected:
	virtual bool GetPlatformAllThreadContextsString(FString& OutStr) const override;
	virtual void AddPlatformSpecificProperties() const override;

private:
	/** Captured on the reporting thread, before stack walking or crash serialization can reenter Cocoa. */
	uint64 CocoaThreadCallState;
	double CocoaThreadCallWaitSeconds;

	void AddThreadContext(
		uint32 ThreadIdEnteredOn, 
		uint32 ThreadId,
		const FString& ThreadName,
		const TArray<FCrashStackFrame>& PortableCallStack) const;

	/**
	* <Thread>
	*   <CallStack>...</CallStack>
	*   <IsCrashed>...</IsCrashed>
	*   <Registers>...</Registers>
	*   <ThreadID>...</ThreadID>
	*   <ThreadName>...</ThreadName>
	* </Thead>
	* <Thread>...</Thread>
	* ...
	*/
};

typedef FMacCrashContext FPlatformCrashContext;
