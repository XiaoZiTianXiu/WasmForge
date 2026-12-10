// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DXCWrapper.h"
#include "Async/Mutex.h"
#include "Async/UniqueLock.h"
#include "Containers/StringView.h"
#include "HAL/PlatformProcess.h"
#include "HAL/FileManager.h"
#include "Templates/RefCounting.h"
#include "Misc/Paths.h"
#include "Hash/xxhash.h"
#include "Misc/FileHelper.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "ImageHlp.h"
#endif // PLATFORM_WINDOWS

// One handle object per library, shared by all wrappers so each library is loaded once. Every wrapper holds its own
// reference (see DXCWrapper.h); these pointers hold one more while at least one wrapper of that kind is alive.
static TRefCountPtr<FDllHandle> GDxilHandle;
static TRefCountPtr<FDllHandle> GDxcHandle;
static TRefCountPtr<FDllHandle> GShaderConductorHandle;
static int32 GNumDxcModuleWrappers = 0;
static int32 GNumShaderConductorModuleWrappers = 0;
static UE::FMutex GDllHandlesMutex;

#if WITH_DEV_AUTOMATION_TESTS
#include <atomic>
// Number of FDllHandle objects alive, so the test below can tell when a handle object is leaked.
static std::atomic<int32> GNumLiveDllHandlesForTests{0};
#endif

#if PLATFORM_WINDOWS
BOOL __stdcall DigestHash(DIGEST_HANDLE Handle, PBYTE Data, DWORD Length)
{
	FXxHash64Builder& Hasher = *reinterpret_cast<FXxHash64Builder*>(Handle);
	Hasher.Update(Data, Length);
	return true;
}
#endif

static FString GetShaderConductorBinariesDir()
{
#if PLATFORM_WINDOWS
#if PLATFORM_CPU_ARM_FAMILY && !PLATFORM_WINDOWS_ARM64EC
	return FPaths::EngineDir() / TEXT("Binaries/ThirdParty/ShaderConductor/WinArm64");
#else
	return FPaths::EngineDir() / TEXT("Binaries/ThirdParty/ShaderConductor/Win64");
#endif
#elif PLATFORM_MAC
	return FPaths::EngineDir() / TEXT("Binaries/ThirdParty/ShaderConductor/Mac");
#elif PLATFORM_LINUX && PLATFORM_CPU_X86_FAMILY
	return FPaths::EngineDir() / TEXT("Binaries/ThirdParty/ShaderConductor/Linux/x86_64-unknown-linux-gnu");
#else
	return FString();
#endif
}

/** Returns a hash of the ShaderConductorVersion.txt beside the ShaderConductor binaries, or 0 if there is none. */
static uint64 GetDeclaredToolchainVersion()
{
	static const uint64 DeclaredVersion = []
	{
		const FString BinariesDir = GetShaderConductorBinariesDir();
		if (BinariesDir.IsEmpty())
		{
			return uint64(0);
		}

		TArray<uint8> Contents;
		if (!FFileHelper::LoadFileToArray(Contents, *(BinariesDir / TEXT("ShaderConductorVersion.txt")), FILEREAD_Silent))
		{
			return uint64(0);
		}

		const FUtf8StringView Version = FUtf8StringView(reinterpret_cast<const UTF8CHAR*>(Contents.GetData()), Contents.Num()).TrimStartAndEnd();
		if (Version.IsEmpty())
		{
			return uint64(0);
		}

		return FXxHash64::HashBuffer(Version.GetData(), Version.Len()).Hash;
	}();
	return DeclaredVersion;
}

static uint64 GetLoadedModuleVersion(const TCHAR* ModuleName)
{
#if PLATFORM_WINDOWS
	HMODULE ModuleDll = ::GetModuleHandleW(ModuleName);
	if (ModuleDll == nullptr)
	{
		return 0;
	}

	TCHAR DllPath[4096] = {};
	int32 PathLen = ::GetModuleFileNameW(ModuleDll, DllPath, UE_ARRAY_COUNT(DllPath));
	if (PathLen == 0)
	{
		return 0;
	}
	check(PathLen < UE_ARRAY_COUNT(DllPath));

	HANDLE DllHandle = ::CreateFileW(DllPath, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
	FXxHash64Builder FileHashBuilder;
	// ImageHlp APIs are not threadsafe; need a mutex around all calls.
	// At the moment this is the only usage of said APIs in the engine; if other usage 
	// is added this should be moved to a shared utility.
	static FCriticalSection ImageHlpCs;
	{
		FScopeLock Lock(&ImageHlpCs);
		bool bResult = ImageGetDigestStream(
			DllHandle,
			CERT_PE_IMAGE_DIGEST_ALL_IMPORT_INFO | CERT_PE_IMAGE_DIGEST_RESOURCES,
			DigestHash,
			reinterpret_cast<DIGEST_HANDLE>(&FileHashBuilder));
		check(bResult);
	}

	CloseHandle(DllHandle);

	return FileHashBuilder.Finalize().Hash;
#else // PLATFORM_WINDOWS
	return 0;
#endif // PLATFORM_WINDOWS
}

FDllHandle::FDllHandle(const TCHAR* InFilename)
{
#if WITH_DEV_AUTOMATION_TESTS
	++GNumLiveDllHandlesForTests;
#endif
#if PLATFORM_WINDOWS
	check(InFilename && *InFilename);
	FString ModulePath = GetShaderConductorBinariesDir() / InFilename;
	Handle = FPlatformProcess::GetDllHandle(*ModulePath);
	checkf(Handle, TEXT("Failed to load module: %s"), *ModulePath);
#endif
}

FDllHandle::~FDllHandle()
{
#if WITH_DEV_AUTOMATION_TESTS
	--GNumLiveDllHandlesForTests;
#endif
	if (Handle)
	{
		FPlatformProcess::FreeDllHandle(Handle);
		Handle = nullptr;
	}
}


FDxcModuleWrapper::FDxcModuleWrapper()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FDxcModuleWrapper::FDxcModuleWrapper);

	{
		UE::TUniqueLock<UE::FMutex> Lock(GDllHandlesMutex);
		if (!GDxcHandle.IsValid())
		{
			GDxilHandle = new FDllHandle(TEXT("dxil.dll"));
			GDxcHandle = new FDllHandle(TEXT("dxcompiler.dll"));
		}
		++GNumDxcModuleWrappers;
		DxilHandle = GDxilHandle;
		DxcHandle = GDxcHandle;
	}

	static uint64 DxcVersion = []
	{
		const uint64 DeclaredVersion = GetDeclaredToolchainVersion();
		return DeclaredVersion ? DeclaredVersion : GetLoadedModuleVersion(TEXT("dxcompiler.dll"));
	}();

	// If dxil.dll is present, it's automatically loaded by dxcompiler.dll and used for validation and signing.
	// If dxil.dll is not present, shaders will silently be unsigned and will fail to load outside of development environment.
	// This must be taken into account when computing DDC key for D3D shaders.
	static uint64 DxilVersion = GetLoadedModuleVersion(TEXT("dxil.dll"));

	ModuleVersionHash = HashCombine(GetTypeHash(DxcVersion), GetTypeHash(DxilVersion));
}

FDxcModuleWrapper::~FDxcModuleWrapper()
{
	UE::TUniqueLock<UE::FMutex> Lock(GDllHandlesMutex);
	DxcHandle.SafeRelease();
	DxilHandle.SafeRelease();
	if (--GNumDxcModuleWrappers == 0)
	{
		// Last wrapper gone: drop the shared references so the libraries are freed
		GDxcHandle.SafeRelease();
		GDxilHandle.SafeRelease();
	}
}


FShaderConductorModuleWrapper::FShaderConductorModuleWrapper()
{
	{
		UE::TUniqueLock<UE::FMutex> Lock(GDllHandlesMutex);
		if (!GShaderConductorHandle.IsValid())
		{
			GShaderConductorHandle = new FDllHandle(TEXT("ShaderConductor.dll"));
		}
		++GNumShaderConductorModuleWrappers;
		ShaderConductorHandle = GShaderConductorHandle;
	}

	if (const uint64 DeclaredVersion = GetDeclaredToolchainVersion())
	{
		ModuleVersionHash = GetTypeHash(DeclaredVersion);
		return;
	}

	static uint64 DllVersion = GetLoadedModuleVersion(TEXT("ShaderConductor.dll"));

	ModuleVersionHash = HashCombine(GetTypeHash(DllVersion), FDxcModuleWrapper::GetModuleVersionHash());
}

FShaderConductorModuleWrapper::~FShaderConductorModuleWrapper()
{
	UE::TUniqueLock<UE::FMutex> Lock(GDllHandlesMutex);
	ShaderConductorHandle.SafeRelease();
	if (--GNumShaderConductorModuleWrappers == 0)
	{
		// Last wrapper gone: drop the shared reference so the library is freed
		GShaderConductorHandle.SafeRelease();
	}
}

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"

namespace UE::ShaderCompilerCommon::Private
{
	// Refcount for the log only (the getter is deprecated for logic).
	static uint32 GetRefCountForLog(const FDllHandle* Handle)
	{
		PRAGMA_DISABLE_DEPRECATION_WARNINGS
		return Handle ? uint32(Handle->GetRefCount()) : 0u;
		PRAGMA_ENABLE_DEPRECATION_WARNINGS
	}

	// Makes two wrappers, destroys the first, then the second, and checks the shared handle after each step.
	template <typename WrapperType>
	static void TestSharedDllHandle(FAutomationTestBase& Test, const TCHAR* Name, const TRefCountPtr<FDllHandle>& Shared)
	{
		const int32 LiveHandlesBefore = GNumLiveDllHandlesForTests;
		FDllHandle* const HandleBefore = Shared.GetReference();
		const uint32 RefsBefore = GetRefCountForLog(HandleBefore);

		TOptional<WrapperType> First;
		TOptional<WrapperType> Second;
		First.Emplace();
		Second.Emplace();

		FDllHandle* const Handle = Shared.GetReference();
		if (!Test.TestNotNull(*FString::Printf(TEXT("%s: shared handle is set while two wrappers are alive"), Name), Handle))
		{
			return;
		}
		Test.AddInfo(FString::Printf(TEXT("%s: before: handle=%s refcount=%u live FDllHandle=%d; with two wrappers: refcount=%u live FDllHandle=%d"),
			Name, HandleBefore ? TEXT("set") : TEXT("null"), RefsBefore, LiveHandlesBefore, GetRefCountForLog(Handle), GNumLiveDllHandlesForTests.load()));
		if (HandleBefore)
		{
			Test.TestTrue(*FString::Printf(TEXT("%s: new wrappers share the existing handle"), Name), Handle == HandleBefore);
		}

		First.Reset();
		const bool bStillShared = Shared.GetReference() == Handle;
		Test.AddInfo(FString::Printf(TEXT("%s: after destroying the first wrapper: shared handle=%s refcount=%u"),
			Name, Shared.IsValid() ? (bStillShared ? TEXT("same object") : TEXT("other object")) : TEXT("null"), GetRefCountForLog(Handle)));
		Test.TestTrue(*FString::Printf(TEXT("%s: shared handle still set while the second wrapper is alive"), Name), bStillShared);

		Second.Reset();
		// Handle may be freed now; read it only through the shared pointer.
		Test.AddInfo(FString::Printf(TEXT("%s: after destroying both wrappers: shared handle=%s refcount=%u live FDllHandle=%d (expected %d)"),
			Name, Shared.IsValid() ? TEXT("set") : TEXT("null"), GetRefCountForLog(Shared.GetReference()), GNumLiveDllHandlesForTests.load(), LiveHandlesBefore));
		if (HandleBefore)
		{
			// Wrappers alive before the test (e.g. the loaded shader format modules) still need the handle.
			Test.TestTrue(*FString::Printf(TEXT("%s: shared handle kept for the wrappers alive before the test"), Name), Shared.GetReference() == HandleBefore);
			Test.TestEqual(*FString::Printf(TEXT("%s: refcount back to its value before the test"), Name), GetRefCountForLog(Shared.GetReference()), RefsBefore);
		}
		else
		{
			Test.TestFalse(*FString::Printf(TEXT("%s: shared handle released after the last wrapper"), Name), Shared.IsValid());
		}
		Test.TestEqual(*FString::Printf(TEXT("%s: no FDllHandle object leaked"), Name), GNumLiveDllHandlesForTests.load(), LiveHandlesBefore);
	}
}

// Run in the editor with `Automation RunTests Shaders.ShaderCompilerCommon.DXCWrapper`
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDXCWrapperSharedHandleTest, "Shaders.ShaderCompilerCommon.DXCWrapper.SharedHandleOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDXCWrapperSharedHandleTest::RunTest(const FString& Parameters)
{
	using namespace UE::ShaderCompilerCommon::Private;
	TestSharedDllHandle<FDxcModuleWrapper>(*this, TEXT("FDxcModuleWrapper/dxcompiler"), GDxcHandle);
	TestSharedDllHandle<FDxcModuleWrapper>(*this, TEXT("FDxcModuleWrapper/dxil"), GDxilHandle);
	TestSharedDllHandle<FShaderConductorModuleWrapper>(*this, TEXT("FShaderConductorModuleWrapper/ShaderConductor"), GShaderConductorHandle);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
