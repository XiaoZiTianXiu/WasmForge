// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// PlatformCrypto's modules are not on Wasm's allow list, but Verse lists PlatformCryptoContext as a direct dependency on
// every platform (UE-412081), and the base rule then compiles the OpenSSL backend, for which Wasm has no library. There is
// no OpenSSL for WebAssembly in the engine: this backend (EncryptionContextWasm.h) implements random bytes with
// crypto.getRandomValues (emscripten's getentropy) and SHA-256 with Boost.Hash2 (header-only; Boost's rule names no
// libraries for Wasm); the other entry points fail with a one-time log.

namespace UnrealBuildTool.Rules
{
	public class PlatformCryptoContext_Wasm : PlatformCryptoContext
	{
		protected override bool DefaultToSSL { get { return false; } }
		protected override string PlatformEncryptionContextHeader { get { return "EncryptionContextWasm.h"; } }

		public PlatformCryptoContext_Wasm(ReadOnlyTargetRules Target) : base(Target)
		{
			PrivateDependencyModuleNames.Add("Boost");
		}
	}
}
