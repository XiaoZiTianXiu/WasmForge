// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NNERuntimeLiteRTEnv.h"

#if WITH_NNE_RUNTIME_LITERT

#include "HAL/PlatformProcess.h"
#include "Misc/Paths.h"
#include "NNELiteRT.h"
#include "NNERuntimeLiteRTLog.h"

namespace UE::NNERuntimeLiteRT::Private
{
	namespace DllHelper
	{
		static bool GetDllHandle(const FString& DllPath, TArray<void*>& DllHandles)
		{
#if !PLATFORM_ANDROID
			// Android's .so path isn't a real filesystem path (linker resolves via nativeLibraryDir); skip the existence check.
			if (!FPaths::FileExists(DllPath))
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to find the third party library %ls.", *DllPath);
				return false;
			}
#endif

			void* DllHandle = FPlatformProcess::GetDllHandle(*DllPath);
			if (!DllHandle)
			{
				UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to load the third party library %ls.", *DllPath);
				return false;
			}

			DllHandles.Add(DllHandle);
			return true;
		}
	} // namespace DllHelper

	TSharedPtr<FLiteRTEnv> FLiteRTEnv::Make(const FString& SharedLibPath)
	{
		TSharedRef<FLiteRTEnv> NewEnv = MakeShared<FLiteRTEnv>();

		if (!DllHelper::GetDllHandle(SharedLibPath, NewEnv->Runtime.DllHandles.Handles))
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "Failed to load LiteRT shared library. NNERuntimeLiteRT will not be available.");
			return {};
		}

		UE_LOGF(LogNNERuntimeLiteRT, Display, "LiteRT shared library loaded successfully (%ls)", *SharedLibPath);

		int Resolved = 0;
		int Total = 0;
		if (!UE::NNELiteRT::PopulateRuntimeCApi(NewEnv->Runtime.DllHandles.Handles[0], NewEnv->Runtime.CApiTable, &Resolved, &Total))
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "LiteRT C-API resolution failed (resolved %d/%d function pointers). NNERuntimeLiteRT will not be available.", Resolved, Total);
			return {};
		}
		UE_LOGF(LogNNERuntimeLiteRT, Display, "LiteRT C-API resolved (%d/%d function pointers)", Resolved, Total);

		// Inject the dispatch table into litert::Environment via kSystemRuntimeHandle so RuntimeProxy routes through it.
		const litert::EnvironmentOptions::Option SystemRuntimeOpt(
			litert::EnvironmentOptions::Tag::kSystemRuntimeHandle,
			static_cast<const void*>(&NewEnv->Runtime.CApiTable));
		const litert::EnvironmentOptions EnvOpts(absl::MakeConstSpan(&SystemRuntimeOpt, 1));

		litert::Expected<litert::Environment> EnvOr = litert::Environment::Create(EnvOpts);
		if (!EnvOr)
		{
			UE_LOGF(LogNNERuntimeLiteRT, Error, "litert::Environment::Create failed: %hs", EnvOr.Error().Message().c_str());
			return {};
		}
		NewEnv->LiteRtEnv.Emplace(MoveTemp(*EnvOr));
		UE_LOGF(LogNNERuntimeLiteRT, Display, "LiteRT environment created");

		return NewEnv;
	}
} // namespace UE::NNERuntimeLiteRT::Private

#endif // WITH_NNE_RUNTIME_LITERT
