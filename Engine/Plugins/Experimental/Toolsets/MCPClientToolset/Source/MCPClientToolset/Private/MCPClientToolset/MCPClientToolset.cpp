// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MCPClientToolset/MCPClientToolset.h"

#include "Async/Async.h"
#include "Containers/StringConv.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "HttpModule.h"
#include "HttpPath.h"
#include "HttpRequestHandler.h"
#include "HttpResultCallback.h"
#include "HttpRouteHandle.h"
#include "IHttpRouter.h"
#include "HttpServerModule.h"
#include "HttpServerRequest.h"
#include "HttpServerResponse.h"
#include "Interfaces/IHttpResponse.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/AES.h"
#include "Misc/Base64.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "PlatformHttp.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "MCPClientToolset/MCPClientToolsetLog.h"
#include "ToolsetRegistry/ToolAccessMode.h"

#include <atomic>

namespace
{
	FString GetOAuthTokenKeyFilePath()
	{
		return FPaths::Combine(
			FPlatformProcess::UserSettingsDir(),
			TEXT("UnrealEngine"),
			TEXT("MCPClientToolset"),
			TEXT("oauth.key"));
	}

	// 4-byte plaintext-length prefix sanity check. ECB has no auth tag, so on a key mismatch
	// the decrypt produces random-looking garbage; if that garbage interprets as a "length"
	// outside the actual buffer we know the decrypt was wrong and fail closed.
	constexpr int32 OAuthTokenLengthPrefixSize = 4;
}

// ---------------------------------------------------------------------------
// OAuth token at-rest encryption (AES-256 via Core FAES)
// ---------------------------------------------------------------------------
TArray<uint8> UE::ToolsetRegistry::FMCPClientToolset::LoadOrCreateOAuthTokenKey()
{
	const FString KeyPath = GetOAuthTokenKeyFilePath();

	// FILEREAD_Silent: a missing key file is the expected first-run case; we mint one below.
	TArray<uint8> Key;
	if (FFileHelper::LoadFileToArray(Key, *KeyPath, FILEREAD_Silent) && Key.Num() == OAuthTokenKeySize)
	{
		return Key;
	}

	// File missing, wrong size, or unreadable; mint a 32-byte key from two FGuid::NewGuid()
	// calls (16 bytes each). Randomness quality is platform-dependent but in all editor-target
	// cases yields effective entropy well above the brute-force horizon for AES at rest.
	Key.Reset();
	Key.Reserve(OAuthTokenKeySize);
	for (int32 i = 0; i < 2; ++i)
	{
		const FGuid Guid = FGuid::NewGuid();
		Key.Append(reinterpret_cast<const uint8*>(&Guid), sizeof(FGuid));
	}
	check(Key.Num() == OAuthTokenKeySize);

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(KeyPath), /*Tree=*/true);
	if (!FFileHelper::SaveArrayToFile(Key, *KeyPath))
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset: failed to persist OAuth token key to '%ls'; tokens will be "
			"encrypted with an in-memory key and re-auth will be required on the next launch",
			*KeyPath);
	}
	return Key;
}

FString UE::ToolsetRegistry::FMCPClientToolset::EncryptTokenForStorage(const FString& Plaintext, const TArrayView<const uint8> Key)
{
	if (Plaintext.IsEmpty() || Key.Num() != OAuthTokenKeySize)
	{
		return FString();
	}

	const FTCHARToUTF8 Utf8(*Plaintext);
	const uint32 Utf8Len = static_cast<uint32>(Utf8.Length());

	const uint32 PaddedSize = Align(OAuthTokenLengthPrefixSize + Utf8Len, FAES::AESBlockSize);
	TArray<uint8> Buffer;
	Buffer.SetNumZeroed(PaddedSize);
	FMemory::Memcpy(Buffer.GetData(), &Utf8Len, OAuthTokenLengthPrefixSize);
	FMemory::Memcpy(Buffer.GetData() + OAuthTokenLengthPrefixSize, Utf8.Get(), Utf8Len);

	FAES::FAESKey AesKey;
	FMemory::Memcpy(AesKey.Key, Key.GetData(), OAuthTokenKeySize);
	FAES::EncryptData(Buffer.GetData(), Buffer.Num(), AesKey);

	return FBase64::Encode(Buffer);
}

FString UE::ToolsetRegistry::FMCPClientToolset::DecryptTokenFromStorage(const FString& Base64Blob, const TArrayView<const uint8> Key)
{
	if (Base64Blob.IsEmpty() || Key.Num() != OAuthTokenKeySize)
	{
		return FString();
	}

	TArray<uint8> Buffer;
	if (!FBase64::Decode(Base64Blob, Buffer))
	{
		return FString();
	}
	if (Buffer.Num() < FAES::AESBlockSize || (Buffer.Num() % FAES::AESBlockSize) != 0)
	{
		return FString();
	}

	FAES::FAESKey AesKey;
	FMemory::Memcpy(AesKey.Key, Key.GetData(), OAuthTokenKeySize);
	FAES::DecryptData(Buffer.GetData(), Buffer.Num(), AesKey);

	uint32 Utf8Len = 0;
	FMemory::Memcpy(&Utf8Len, Buffer.GetData(), OAuthTokenLengthPrefixSize);
	if (Utf8Len == 0 || Utf8Len > static_cast<uint32>(Buffer.Num()) - OAuthTokenLengthPrefixSize)
	{
		return FString(); // length-prefix sanity check failed -> wrong key or corruption
	}

	const ANSICHAR* Utf8Ptr = reinterpret_cast<const ANSICHAR*>(Buffer.GetData() + OAuthTokenLengthPrefixSize);
	FUTF8ToTCHAR Tchar(Utf8Ptr, Utf8Len);
	return FString::ConstructFromPtrSize(Tchar.Get(), Tchar.Length());
}

// ---------------------------------------------------------------------------
// SSE event-block parser. Per WHATWG SSE spec section 9.2 the inner data: lines
// concatenate with LF; the prior assign-not-append bug silently truncated split
// JSON payloads. Both transports (legacy SSE + Streamable HTTP) share these.
// ---------------------------------------------------------------------------
bool UE::ToolsetRegistry::FMCPClientToolset::ExtractSSEEventBlock(FString& Buffer, FString& OutBlock)
{
	const int32 LFIdx   = Buffer.Find(TEXT("\n\n"),     ESearchCase::CaseSensitive);
	const int32 CRLFIdx = Buffer.Find(TEXT("\r\n\r\n"), ESearchCase::CaseSensitive);

	int32 DelimIdx    = INDEX_NONE;
	int32 DelimLength = 0;

	if (LFIdx != INDEX_NONE && (CRLFIdx == INDEX_NONE || LFIdx <= CRLFIdx))
	{
		DelimIdx    = LFIdx;
		DelimLength = 2; // \n\n
	}
	else if (CRLFIdx != INDEX_NONE)
	{
		DelimIdx    = CRLFIdx;
		DelimLength = 4; // \r\n\r\n
	}

	if (DelimIdx == INDEX_NONE)
	{
		return false;
	}

	OutBlock = Buffer.Left(DelimIdx);
	Buffer   = Buffer.Mid(DelimIdx + DelimLength);
	return true;
}

UE::ToolsetRegistry::FMCPClientToolset::FFailedResponseBody UE::ToolsetRegistry::FMCPClientToolset::ParseFailedResponseBody(const TArrayView<const uint8> Body)
{
	FFailedResponseBody FailedBody;
	if (Body.Num() == 0)
	{
		return FailedBody;
	}

	const FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Body.GetData()), Body.Num());
	const FString BodyString = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
	FailedBody.bSessionNotFound = BodyString.Contains(TEXT("session not found"), ESearchCase::IgnoreCase);

	TSharedPtr<FJsonObject> Parsed;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(BodyString);
	const TSharedPtr<FJsonObject>* ErrorObject = nullptr;
	if (!FJsonSerializer::Deserialize(Reader, Parsed) || !Parsed.IsValid() || !Parsed->TryGetObjectField(TEXT("error"), ErrorObject) || !ErrorObject)
	{
		return FailedBody;
	}

	double Code = 0.0;
	if ((*ErrorObject)->TryGetNumberField(TEXT("code"), Code))
	{
		FailedBody.JsonRpcErrorCode = static_cast<int32>(Code);
	}

	// A proxy or gateway error page without JSON-RPC framing is not presented as the server's failure.
	FString Version;
	if (Parsed->TryGetStringField(TEXT("jsonrpc"), Version) && Version == TEXT("2.0"))
	{
		FailedBody.ErrorResponse = MoveTemp(Parsed);
	}
	return FailedBody;
}

FString UE::ToolsetRegistry::FMCPClientToolset::TruncatedBodyForLog(const TArrayView<const uint8> Body)
{
	if (Body.Num() == 0)
	{
		return TEXT("<no body>");
	}

	// Explicit length, no copy, no null-terminator - mirrors DecryptTokenFromStorage's use of
	// FUTF8ToTCHAR. The cut lands on a raw byte offset, so on a body over the cap this can bisect
	// a multi-byte UTF-8 sequence - accepted here since this is a diagnostic excerpt, not data
	// being round-tripped; FUTF8ToTCHAR degrades a split trailing sequence rather than crashing on it.
	const int32 BytesToCopy = FMath::Min(Body.Num(), MaxLogBodyBytes);
	FUTF8ToTCHAR Converted(reinterpret_cast<const ANSICHAR*>(Body.GetData()), BytesToCopy);
	FString Result = FString::ConstructFromPtrSize(Converted.Get(), Converted.Length());
	if (BytesToCopy < Body.Num())
	{
		Result += TEXT("...(truncated)");
	}
	return Result;
}

bool UE::ToolsetRegistry::FMCPClientToolset::ParseSSEEventBlock(const FString& EventBlock, FString& OutEventType, FString& OutEventData)
{
	OutEventType = TEXT("message"); // SSE default
	OutEventData.Reset();

	TArray<FString> Lines;
	EventBlock.ParseIntoArrayLines(Lines, /*bCullEmpty=*/false);
	for (const FString& Line : Lines)
	{
		if (Line.StartsWith(TEXT("event:"), ESearchCase::CaseSensitive))
		{
			OutEventType = Line.Mid(6).TrimStartAndEnd(); // TrimStartAndEnd handles trailing \r
		}
		else if (Line.StartsWith(TEXT("data:"), ESearchCase::CaseSensitive))
		{
			if (!OutEventData.IsEmpty())
			{
				OutEventData.AppendChar(TEXT('\n'));
			}
			OutEventData += Line.Mid(5).TrimStartAndEnd();
		}
		// Ignore "id:", "retry:", and comment lines (":...")
	}

	return !OutEventData.IsEmpty();
}

// ---------------------------------------------------------------------------
// Minimal self-contained SHA-256
// FPlatformMisc::GetSHA256Signature is not implemented on all platforms.
// Implementation is a private static member of FMCPClientToolset (defined below);
// the test spec reaches it via friendship.
// ---------------------------------------------------------------------------
namespace
{
	static uint32 SHA256_ROTR(uint32 x, uint32 n) { return (x >> n) | (x << (32u - n)); }
}

void UE::ToolsetRegistry::FMCPClientToolset::ComputeSHA256(const uint8* Msg, uint32 MsgLen, uint8 OutHash[32])
{
	static const uint32 K[64] = {
		0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
		0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
		0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
		0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
		0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
		0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
		0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
		0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2
	};

	uint32 H[8] = {
		0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
		0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19
	};

	const uint32 PaddedLen = ((MsgLen + 9 + 63) / 64) * 64;
	TArray<uint8> Padded;
	Padded.SetNumZeroed(PaddedLen);
	FMemory::Memcpy(Padded.GetData(), Msg, MsgLen);
	Padded[MsgLen] = 0x80;
	const uint64 BitLen = (uint64)MsgLen * 8;
	for (int32 i = 0; i < 8; ++i)
	{
		Padded[PaddedLen - 8 + i] = (uint8)(BitLen >> (56 - i * 8));
	}

	for (uint32 Off = 0; Off < PaddedLen; Off += 64)
	{
		uint32 W[64];
		for (int32 i = 0; i < 16; ++i)
		{
			W[i] = ((uint32)Padded[Off+i*4]<<24)|((uint32)Padded[Off+i*4+1]<<16)
			      |((uint32)Padded[Off+i*4+2]<<8)|(uint32)Padded[Off+i*4+3];
		}
		for (int32 i = 16; i < 64; ++i)
		{
			const uint32 s0 = SHA256_ROTR(W[i-15],7)^SHA256_ROTR(W[i-15],18)^(W[i-15]>>3);
			const uint32 s1 = SHA256_ROTR(W[i-2],17)^SHA256_ROTR(W[i-2],19)^(W[i-2]>>10);
			W[i] = W[i-16] + s0 + W[i-7] + s1;
		}
		uint32 a=H[0],b=H[1],c=H[2],d=H[3],e=H[4],f=H[5],g=H[6],h=H[7];
		for (int32 i = 0; i < 64; ++i)
		{
			const uint32 S1  = SHA256_ROTR(e,6)^SHA256_ROTR(e,11)^SHA256_ROTR(e,25);
			const uint32 Ch  = (e&f)^(~e&g);
			const uint32 T1  = h + S1 + Ch + K[i] + W[i];
			const uint32 S0  = SHA256_ROTR(a,2)^SHA256_ROTR(a,13)^SHA256_ROTR(a,22);
			const uint32 Maj = (a&b)^(a&c)^(b&c);
			const uint32 T2  = S0 + Maj;
			h=g; g=f; f=e; e=d+T1; d=c; c=b; b=a; a=T1+T2;
		}
		H[0]+=a; H[1]+=b; H[2]+=c; H[3]+=d;
		H[4]+=e; H[5]+=f; H[6]+=g; H[7]+=h;
	}

	for (int32 i = 0; i < 8; ++i)
	{
		OutHash[i*4]   = (uint8)(H[i]>>24);
		OutHash[i*4+1] = (uint8)(H[i]>>16);
		OutHash[i*4+2] = (uint8)(H[i]>>8);
		OutHash[i*4+3] = (uint8)(H[i]);
	}
}

namespace UE::ToolsetRegistry
{

// ---------------------------------------------------------------------------
// FMCPStdioProcess — polling FRunnable over a child's stdio pipes. Delivers raw stdout bytes to the
// owner (framed + UTF-8-decoded on the game thread on complete lines; FInteractiveProcess's per-chunk
// FString decode can't be reused — it breaks framing and multi-byte UTF-8). stderr is a separate pipe
// so server diagnostics never interleave with the protocol stream; it is drained to the log only.
// ---------------------------------------------------------------------------
class FMCPStdioProcess : public FRunnable
{
public:
	FMCPStdioProcess(const FString& InExePath, const FString& InParams, const FString& InWorkingDir)
		: ExePath(InExePath)
		, Params(InParams)
		, WorkingDir(InWorkingDir)
	{
	}

	virtual ~FMCPStdioProcess() override
	{
		if (Thread != nullptr)
		{
			Cancel(/*bInKillTree*/ false);
			// Terminate before joining: a reader thread blocked in WritePipe (child not draining stdin)
			// only unblocks when the child dies. IsValid() skips this on natural exit (handle already
			// closed); CS guards against the reader thread's own TerminateProc/CloseProc.
			{
				FScopeLock Lock(&ProcHandleCS);
				if (ProcessHandle.IsValid())
				{
					FPlatformProcess::TerminateProc(ProcessHandle, bKillTree.load());
				}
			}
			Thread->WaitForCompletion(); // blocks until Run() returns — no callback can fire after this
			delete Thread;
			Thread = nullptr;
		}
	}

	// Reader-thread callbacks. Set before Launch(); both are invoked on the reader thread.
	// OnCompleted does NOT fire if the process is cancelled (matches teardown expectations).
	TFunction<void(TArray<uint8>&&)> OnBytes;
	TFunction<void(int32 /*ReturnCode*/)> OnCompleted;

	bool Launch()
	{
		// Child stdout: parent reads ReadPipeParent, child writes WritePipeChild (inheritable).
		if (!FPlatformProcess::CreatePipe(ReadPipeParent, WritePipeChild, /*bWritePipeLocal*/ false))
		{
			return false;
		}
		// Child stdin: parent writes WritePipeParent (kept local), child reads ReadPipeChild (inheritable).
		if (!FPlatformProcess::CreatePipe(ReadPipeChild, WritePipeParent, /*bWritePipeLocal*/ true))
		{
			ClosePipes();
			return false;
		}
		// Child stderr on its own pipe so server diagnostics can't interleave with the JSON-RPC
		// protocol on stdout. Drained and logged at Verbose; never parsed.
		if (!FPlatformProcess::CreatePipe(ReadPipeStdErrParent, WritePipeStdErrChild, /*bWritePipeLocal*/ false))
		{
			ClosePipes();
			return false;
		}

		ProcessHandle = FPlatformProcess::CreateProc(
			*ExePath, *Params, /*bLaunchDetached*/ false, /*bLaunchHidden*/ true, /*bLaunchReallyHidden*/ true,
			/*OutProcessID*/ nullptr, /*PriorityModifier*/ 0,
			WorkingDir.IsEmpty() ? nullptr : *WorkingDir, WritePipeChild, ReadPipeChild, WritePipeStdErrChild);

		if (!ProcessHandle.IsValid())
		{
			ClosePipes();
			return false;
		}

		// Unique per-instance name so two configured stdio servers are distinguishable in a thread list.
		static std::atomic<uint32> InstanceCounter { 0 };
		const FString ThreadName = FString::Printf(TEXT("FMCPStdioProcess %u"), InstanceCounter.fetch_add(1));

		Thread = FRunnableThread::Create(this, *ThreadName);
		if (Thread == nullptr)
		{
			FPlatformProcess::TerminateProc(ProcessHandle, /*KillTree*/ true);
			CloseProcessHandle(); // TerminateProc does not close the handle
			ClosePipes();
			return false;
		}
		return true;
	}

	bool IsRunning() const { return Thread != nullptr; }

	// Queue a UTF-8 line (newline appended) for the child's stdin. SPSC: only the owning
	// (game) thread enqueues; the reader thread drains and writes.
	void Send(const FString& Line)
	{
		FTCHARToUTF8 Converter(*Line);
		TArray<uint8> Bytes;
		Bytes.Append(reinterpret_cast<const uint8*>(Converter.Get()), Converter.Length());
		Bytes.Add(static_cast<uint8>('\n'));
		StdinQueue.Enqueue(MoveTemp(Bytes));
	}

	void Cancel(bool bInKillTree)
	{
		// First cancel wins, so the dtor's safety Cancel(false) can't downgrade an owner Cancel(true).
		// Set bKillTree before publishing bCanceling. Cancel is game-thread-sequential.
		if (!bCanceling.load())
		{
			bKillTree.store(bInKillTree);
		}
		bCanceling.store(true);
	}

	// FRunnable
	virtual uint32 Run() override
	{
		while (true)
		{
			FPlatformProcess::Sleep(0.01f);

			DrainStdout();
			DrainStderr();

			TArray<uint8> Msg;
			while (StdinQueue.Dequeue(Msg))
			{
				FPlatformProcess::WritePipe(WritePipeParent, Msg.GetData(), Msg.Num());
			}

			if (bCanceling.load())
			{
				ShutdownChild();
				CloseProcessHandle(); // neither ShutdownChild nor TerminateProc closes the handle
				ClosePipes();
				return 0; // intentionally no OnCompleted on cancel
			}

			if (!FPlatformProcess::IsProcRunning(ProcessHandle))
			{
				break;
			}
		}

		DrainStdout(); // capture anything written immediately before the child exited
		DrainStderr();

		ClosePipes();

		int32 ReturnCode = 0;
		if (!FPlatformProcess::GetProcReturnCode(ProcessHandle, &ReturnCode))
		{
			ReturnCode = -1;
		}
		CloseProcessHandle(); // release the handle now that the return code has been read
		if (OnCompleted)
		{
			OnCompleted(ReturnCode);
		}
		return 0;
	}

	virtual void Stop() override { Cancel(/*bInKillTree*/ false); }

private:
	void DrainStdout()
	{
		TArray<uint8> Bytes;
		if (FPlatformProcess::ReadPipeToArray(ReadPipeParent, Bytes) && Bytes.Num() > 0 && OnBytes)
		{
			OnBytes(MoveTemp(Bytes));
		}
	}

	// stderr is diagnostics-only: drain it (so the child can't block on a full pipe) and log at Verbose.
	void DrainStderr()
	{
		TArray<uint8> Bytes;
		if (FPlatformProcess::ReadPipeToArray(ReadPipeStdErrParent, Bytes) && Bytes.Num() > 0)
		{
			Bytes.Add(0); // null-terminate for UTF8_TO_TCHAR (a chunk may hold a partial line; fine for a log)
			UE_LOGF(LogMCPClientToolset, Verbose, "stdio MCP server (stderr): %s",
				reinterpret_cast<const ANSICHAR*>(Bytes.GetData()));
		}
	}

	// Graceful cancel: close stdin (EOF lets a well-behaved stdio server exit), wait a bounded grace,
	// then force-terminate. Drain+discard stdout meanwhile so the child can't wedge on a full pipe.
	void ShutdownChild()
	{
		CloseStdinPipe();

		const double Deadline = FPlatformTime::Seconds() + GracefulShutdownSeconds;
		while (FPlatformProcess::IsProcRunning(ProcessHandle))
		{
			if (FPlatformTime::Seconds() >= Deadline)
			{
				FScopeLock Lock(&ProcHandleCS);
				FPlatformProcess::TerminateProc(ProcessHandle, bKillTree.load());
				break;
			}
			TArray<uint8> Discard;
			FPlatformProcess::ReadPipeToArray(ReadPipeParent, Discard);        // drain stdout so the child can't block
			FPlatformProcess::ReadPipeToArray(ReadPipeStdErrParent, Discard);  // ...and stderr
			FPlatformProcess::Sleep(0.01f);
		}
	}

	void CloseStdinPipe()
	{
		if (ReadPipeChild != nullptr || WritePipeParent != nullptr)
		{
			FPlatformProcess::ClosePipe(ReadPipeChild, WritePipeParent);
			ReadPipeChild = WritePipeParent = nullptr;
		}
	}

	void ClosePipes()
	{
		if (ReadPipeParent != nullptr || WritePipeChild != nullptr)
		{
			FPlatformProcess::ClosePipe(ReadPipeParent, WritePipeChild);
			ReadPipeParent = WritePipeChild = nullptr;
		}
		if (ReadPipeStdErrParent != nullptr || WritePipeStdErrChild != nullptr)
		{
			FPlatformProcess::ClosePipe(ReadPipeStdErrParent, WritePipeStdErrChild);
			ReadPipeStdErrParent = WritePipeStdErrChild = nullptr;
		}
		CloseStdinPipe();
	}

	// Close the child's process handle. CreateProc hands back an OS handle that the launcher owns;
	// TerminateProc / GetProcReturnCode do NOT release it, so it must be closed explicitly or it
	// leaks one kernel handle per launched server. Idempotent (CloseProc null-checks and resets).
	void CloseProcessHandle()
	{
		FScopeLock Lock(&ProcHandleCS);
		FPlatformProcess::CloseProc(ProcessHandle);
	}

	FString ExePath;
	FString Params;
	FString WorkingDir;

	FProcHandle ProcessHandle;
	void* ReadPipeParent  = nullptr; // parent reads child stdout
	void* WritePipeChild  = nullptr; // child's stdout write end
	void* ReadPipeChild   = nullptr; // child's stdin read end
	void* WritePipeParent = nullptr; // parent writes child stdin
	void* ReadPipeStdErrParent = nullptr; // parent reads child stderr
	void* WritePipeStdErrChild = nullptr; // child's stderr write end

	// Serializes TerminateProc/CloseProc on ProcessHandle between the reader and owner threads.
	FCriticalSection ProcHandleCS;

	FRunnableThread* Thread = nullptr;
	TQueue<TArray<uint8>, EQueueMode::Spsc> StdinQueue; // SPSC: game thread enqueues, reader thread writes

	// Written on the game thread (Cancel), read on the reader thread (Run).
	std::atomic<bool> bCanceling { false };
	std::atomic<bool> bKillTree  { false };

	// On cancel, close the child's stdin and wait this long for a clean exit before force-terminating.
	// Bounds how long the owner's teardown join blocks the game thread, so keep it short.
	static constexpr float GracefulShutdownSeconds = 2.0f;
};

// ---------------------------------------------------------------------------
// Construction / destruction
// ---------------------------------------------------------------------------

FMCPClientToolset::FMCPClientToolset(FPrivateToken, FConfig InConfig)
	: Config(MoveTemp(InConfig))
{
	// Trim whitespace/newlines that can creep in via copy-paste in editor settings.
	// libcurl rejects URLs with trailing whitespace with CURLE_URL_MALFORMAT (error 3).
	Config.ServerUrl.TrimStartAndEndInline();
	Config.ApiKey.TrimStartAndEndInline();
	Config.Description.TrimStartAndEndInline();
	Config.OAuthClientId.TrimStartAndEndInline();
	Config.OAuthScope.TrimStartAndEndInline();
	// Stdio paths are equally paste-prone; a trailing space/newline makes CreateProc fail obscurely.
	Config.ExePath.TrimStartAndEndInline();
}

FMCPClientToolset::~FMCPClientToolset()
{
	// Fulfill the create promise before it destructs - an unfulfilled TPromise fires a check().
	if (CreatePromise.IsValid())
	{
		CreatePromise->SetValue(
			MakeError(FString::Printf(TEXT("MCP toolset '%s' was destroyed before handshake completed"),
				*Config.Name)));
		CreatePromise.Reset();
	}

	// OAuth cleanup: stop the local HTTP listener if it was started and not yet cleaned up.
	FTSTicker::GetCoreTicker().RemoveTicker(OAuthTimeoutHandle);
	if (OAuthRouter.IsValid())
	{
		if (OAuthRouteHandle.IsValid())
		{
			OAuthRouter->UnbindRoute(OAuthRouteHandle);
		}
		OAuthRouter.Reset();
	}

	FTSTicker::GetCoreTicker().RemoveTicker(SSETickerHandle);
	SSEStreamState.Reset(); // stop HTTP-thread stream callback from enqueuing after destruction

	if (SSERequest.IsValid())
	{
		SSERequest->CancelRequest();
		SSERequest.Reset();
	}

	// Stdio cleanup: stop tickers, kill the child, join the reader thread (no callback fires after).
	ShutdownStdio();

	RejectAllPendingRequests();
}

// ---------------------------------------------------------------------------
// Public factory
// ---------------------------------------------------------------------------

TFuture<TValueOrError<TSharedPtr<FMCPClientToolset>, FString>> FMCPClientToolset::Create(FConfig Config)
{
	TSharedPtr<FMCPClientToolset> Toolset = MakeShared<FMCPClientToolset>(FPrivateToken{}, MoveTemp(Config));

	auto Promise = MakeShared<TPromise<TValueOrError<TSharedPtr<FMCPClientToolset>, FString>>>();
	TFuture<TValueOrError<TSharedPtr<FMCPClientToolset>, FString>> Future = Promise->GetFuture();

	Toolset->CreatePromise = Promise;
	Toolset->Self = Toolset; // keep alive until CreatePromise resolves

	if (Toolset->Config.Transport == FConfig::ETransport::Stdio)
	{
		Toolset->StartStdioHandshake();
	}
	else if (Toolset->Config.bOAuth)
	{
		Toolset->StartOAuthFlow();
	}
	else if (Toolset->Config.Transport == FConfig::ETransport::StreamableHTTP)
	{
		Toolset->StartStreamableHTTPHandshake();
	}
	else
	{
		Toolset->StartSSEConnection();
	}

	return Future;
}

// ---------------------------------------------------------------------------
// FToolset interface
// ---------------------------------------------------------------------------

FString FMCPClientToolset::GetToolsetName() const
{
	return Config.Name;
}

FString FMCPClientToolset::GetToolsetVersion() const
{
	return ServerVersion.IsEmpty() ? TEXT("1.0") : ServerVersion;
}

FString FMCPClientToolset::GetToolsetDescription() const
{
	return BuildToolsetDescription(Config.Description, Config.Name, ServerInstructions);
}

TSharedPtr<const FJsonObject> FMCPClientToolset::GetServerMetadata() const
{
	return ServerMetadata;
}

UE::ToolsetRegistry::FToolsetJsonSchema FMCPClientToolset::GetJsonSchemaInternal() const
{
	return CachedSchema;
}

TFuture<TValueOrError<FString, FString>> FMCPClientToolset::ExecuteToolInternal(
	const FString& ToolName, const FString& JsonInput, FToolCallContext Context)
{
	// Context is deliberately unused: this client never sends MCP's notifications/cancelled, so
	// there is nothing to stop a call already on the wire, and the work happens on the remote
	// server rather than on this game thread, so there is nothing local to capture.

	// Case-sensitive: FString's default == is case-insensitive, which would otherwise let this
	// intercept swallow a real server tool named e.g. "Reconnect" or "RECONNECT" too - only our own
	// exactly-lowercase synthetic tool name should ever match. That alone still isn't enough: a real
	// server tool named exactly "reconnect" (matching case) would otherwise be permanently shadowed
	// too, since BuildSchemaFromMCPTools only omits the synthetic *schema* entry for that case - it
	// can't stop ExecuteToolInternal from intercepting the name at call time. bServerOwnsReconnectName
	// (set from that same collision check) closes that gap by falling through to the normal
	// tools/call path below instead.
	if (!bServerOwnsReconnectName && ToolName.Equals(TEXT("reconnect"), ESearchCase::CaseSensitive))
	{
		if (!Config.OnReconnectRequested)
		{
			// No subsystem owns this connection (e.g. a hand-built FConfig in a unit test) -
			// deferring would do nothing, so say so now instead of claiming "reconnecting" for a
			// call that can never actually reconnect anything.
			return MakeFulfilledPromise<TValueOrError<FString, FString>>(
				MakeError(FString(TEXT("reconnect is not available: no owner is registered for this connection")))
			).GetFuture();
		}

		// Never sent to the remote server - handled entirely by the owning subsystem. Deferred one
		// tick out: OnReconnectRequested (via UMCPClientToolsetSubsystem::ForceReconnect) unregisters
		// this toolset, which can drop the last shared_ptr keeping `this` alive. Destroying `this`
		// while still inside this virtual call would be unsafe, so capture the delegate by value
		// (independent of `this`) and let it fire after the call stack has unwound. Whether that
		// deferred call actually finds a subsystem and a tracked connection to act on can only be
		// known once it runs - by which point this result has already been returned - so that
		// outcome is Warning-logged there (see the subsystem lambda and ForceReconnect) instead of
		// reported back through this payload.
		TFunction<void()> Reconnect = Config.OnReconnectRequested;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Reconnect](float) -> bool
		{
			Reconnect();
			return false; // one-shot
		}), 0.0f);

		TSharedPtr<FJsonObject> StatusResult = MakeShared<FJsonObject>();
		StatusResult->SetStringField(TEXT("status"), TEXT("reconnecting"));
		FString StatusStr;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&StatusStr);
		FJsonSerializer::Serialize(StatusResult.ToSharedRef(), Writer);

		return MakeFulfilledPromise<TValueOrError<FString, FString>>(MakeValue(StatusStr)).GetFuture();
	}

	// Parse optional JSON input
	TSharedPtr<FJsonObject> InputJson;
	if (!JsonInput.IsEmpty())
	{
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonInput);
		FJsonSerializer::Deserialize(Reader, InputJson);
	}
	if (!InputJson.IsValid())
	{
		InputJson = MakeShared<FJsonObject>();
	}

	// Build tools/call params
	TSharedPtr<FJsonObject> Params = MakeShared<FJsonObject>();
	Params->SetStringField(TEXT("name"), ToolName);
	Params->SetObjectField(TEXT("arguments"), InputJson);

	return SendRequest(TEXT("tools/call"), Params)
		.Next([WeakThis = AsWeak()](TSharedPtr<FJsonObject> Response) -> TValueOrError<FString, FString>
		{
			if (!WeakThis.Pin().IsValid())
			{
				return MakeError(FString(TEXT("MCP toolset was destroyed before tools/call completed")));
			}
			return ToolCallResponseToResult(Response);
		});
}

// ---------------------------------------------------------------------------
// Auth header
// ---------------------------------------------------------------------------

FString FMCPClientToolset::ResolveSSEEndpointUrl(const FString& ServerUrl, const FString& Data)
{
	FString Base = ServerUrl;
	if (Base.EndsWith(TEXT("/")))
	{
		Base = Base.LeftChop(1);
	}

	if (!Data.StartsWith(TEXT("/")))
	{
		return Data;
	}

	const int32 SchemeDelim = Base.Find(TEXT("://"), ESearchCase::CaseSensitive);
	if (SchemeDelim == INDEX_NONE)
	{
		return Base + Data;
	}
	const int32 AfterScheme = SchemeDelim + 3;
	const int32 PathStart   = Base.Find(TEXT("/"), ESearchCase::CaseSensitive,
	                                    ESearchDir::FromStart, AfterScheme);
	return (PathStart != INDEX_NONE)
		? Base.Left(PathStart) + Data
		: Base + Data;
}

FString FMCPClientToolset::BuildAuthHeader(const FString& AccessToken, const FString& ApiKey)
{
	if (!AccessToken.IsEmpty())
	{
		return TEXT("Bearer ") + AccessToken;
	}
	if (!ApiKey.IsEmpty())
	{
		return TEXT("Bearer ") + ApiKey;
	}
	return FString();
}

FString FMCPClientToolset::BuildToolsetDescription(const FString& Description, const FString& Name, const FString& Instructions)
{
	FString Result = Description.IsEmpty()
		? FString::Printf(TEXT("Tools provided by the '%s' MCP server."), *Name)
		: Description;
	// Fold the server's cross-tool instructions preamble into the description the
	// agent sees (blank-line separated), when the server sent one.
	if (!Instructions.IsEmpty())
	{
		Result += TEXT("\n\n") + Instructions;
	}
	return Result;
}

FString FMCPClientToolset::BuildAuthorizeUrl(
	const FString& AuthEndpoint, const FString& ClientId, const FString& RedirectUri,
	const FString& Scope, const FString& State, const FString& CodeChallenge)
{
	// UrlEncode every value: client_id and scope can hold reserved characters, and encoding the
	// already-safe state (hex) and code_challenge (base64url) is a no-op, so encoding uniformly is safe.
	return FString::Printf(
		TEXT("%s?response_type=code&client_id=%s&redirect_uri=%s&scope=%s&state=%s&code_challenge=%s&code_challenge_method=S256"),
		*AuthEndpoint,
		*FPlatformHttp::UrlEncode(ClientId),
		*FPlatformHttp::UrlEncode(RedirectUri),
		*FPlatformHttp::UrlEncode(Scope),
		*FPlatformHttp::UrlEncode(State),
		*FPlatformHttp::UrlEncode(CodeChallenge));
}

bool FMCPClientToolset::IsClientRejectedByProbe(const FString& Body)
{
	// The gateway rejects an unknown client with an OAuth JSON error or an invalid-client HTML page.
	if (Body.IsEmpty())
	{
		return false;
	}

	TSharedPtr<FJsonObject> Json;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (FJsonSerializer::Deserialize(Reader, Json) && Json.IsValid())
	{
		FString OAuthError;
		return Json->TryGetStringField(TEXT("error"), OAuthError) && !OAuthError.IsEmpty();
	}

	return Body.Contains(TEXT("MCP client registration not found"), ESearchCase::IgnoreCase) && Body.Contains(TEXT("invalid_client"), ESearchCase::IgnoreCase);
}

FString FMCPClientToolset::GetAuthHeader() const
{
	return BuildAuthHeader(AccessToken, Config.ApiKey);
}

// ---------------------------------------------------------------------------
// SSE connection
// ---------------------------------------------------------------------------

void FMCPClientToolset::StartSSEConnection()
{
	const FString SSEUrl = Config.ServerUrl + TEXT("/sse");
	UE_LOGF(LogMCPClientToolset, Log, "MCPClientToolset '%ls': connecting to %ls", *Config.Name, *SSEUrl);

	SSERequest = FHttpModule::Get().CreateRequest();
	SSERequest->SetURL(SSEUrl);
	SSERequest->SetVerb(TEXT("GET"));
	SSERequest->SetHeader(TEXT("Accept"), TEXT("text/event-stream"));
	SSERequest->SetHeader(TEXT("Cache-Control"), TEXT("no-cache"));
	SSERequest->SetHeader(TEXT("Connection"), TEXT("keep-alive"));
	SSERequest->SetHeader(TEXT("Accept-Encoding"), TEXT("identity")); // prevent compression on the stream

	const FString AuthHeader = GetAuthHeader();
	if (!AuthHeader.IsEmpty())
	{
		SSERequest->SetHeader(TEXT("Authorization"), AuthHeader);
	}

	// SetResponseBodyReceiveStreamDelegateV2 is the only reliable way to receive streaming
	// data from a long-lived SSE connection. Once it is set, GetContent() always returns
	// empty (documented UE behaviour), so any polling approach on GetContent() cannot work.
	//
	// The stream delegate fires on the HTTP thread (not the game thread). We enqueue raw
	// byte chunks into a thread-safe SPSC queue and drain it on the game thread via
	// FTSTicker, avoiding any cross-thread race with OnProcessRequestComplete.
	SSEStreamState = MakeShared<FSSEStreamState, ESPMode::ThreadSafe>();

	// Capture the shared state by value - safe from the HTTP thread because
	// TSharedPtr<T, ESPMode::ThreadSafe> uses atomic reference counting.
	TSharedPtr<FSSEStreamState, ESPMode::ThreadSafe> CapturedState = SSEStreamState;
	const bool bStreamSet = SSERequest->SetResponseBodyReceiveStreamDelegateV2(
		FHttpRequestStreamDelegateV2::CreateLambda(
			[CapturedState](void* Ptr, int64& InOutLength)
			{
				if (CapturedState.IsValid() && InOutLength > 0)
				{
					TArray<uint8> Chunk;
					Chunk.Append(static_cast<const uint8*>(Ptr), static_cast<int32>(InOutLength));
					CapturedState->Queue.Enqueue(MoveTemp(Chunk));
				}
			}));
	if (!bStreamSet)
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': SetResponseBodyReceiveStreamDelegateV2 failed - SSE streaming unavailable",
			*Config.Name);
	}

	// Drain the SPSC queue on the game thread each frame so SSE events are dispatched there.
	SSETickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(AsShared(), &FMCPClientToolset::OnSSETick));

	SSERequest->OnProcessRequestComplete().BindLambda(
		[WeakThis = AsWeak()](FHttpRequestPtr Request, FHttpResponsePtr Response, bool bConnectedSuccessfully)
		{
			if (TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin())
			{
				StrongThis->OnSSEComplete(Request, Response, bConnectedSuccessfully);
			}
		});

	SSERequest->ProcessRequest();
}

bool FMCPClientToolset::OnSSETick(float /*DeltaTime*/)
{
	if (!SSEStreamState.IsValid())
	{
		return false; // state gone (connection closed), stop ticking
	}

	// Drain all chunks enqueued by the HTTP-thread stream callback.
	TArray<uint8> Chunk;
	while (SSEStreamState->Queue.Dequeue(Chunk))
	{
		if (Chunk.Num() > 0)
		{
			Chunk.Add(0); // null-terminate for UTF8_TO_TCHAR
			SSEBuffer += UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Chunk.GetData()));
			FlushSSEBuffer();
		}
	}

	return true; // keep ticking until OnSSEComplete removes this ticker
}

void FMCPClientToolset::OnSSEComplete(
	FHttpRequestPtr /*Request*/, FHttpResponsePtr Response, bool bConnectedSuccessfully)
{
	const int32 ResponseCode = (Response.IsValid()) ? Response->GetResponseCode() : 0;

	// Stop the per-frame drain ticker - connection is done.
	FTSTicker::GetCoreTicker().RemoveTicker(SSETickerHandle);

	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': SSE request ended - connected=%d HTTP=%d",
		*Config.Name, bConnectedSuccessfully ? 1 : 0, ResponseCode);

	// Drain any chunks the HTTP-thread stream callback enqueued before this completion
	// callback ran. OnProcessRequestComplete fires on the game thread, so no race here.
	if (SSEStreamState.IsValid())
	{
		TArray<uint8> Chunk;
		while (SSEStreamState->Queue.Dequeue(Chunk))
		{
			if (Chunk.Num() > 0)
			{
				Chunk.Add(0);
				SSEBuffer += UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(Chunk.GetData()));
				FlushSSEBuffer();
			}
		}
		SSEStreamState.Reset();
	}

	// Reject pending requests - their responses can no longer arrive via SSE.
	// Must happen before Self.Reset(), which may destroy *this.
	RejectAllPendingRequests();
	MessageEndpointUrl.Reset();

	// Reject the create handshake if it still hasn't resolved.
	// Self.Reset() is last: it may drop the ref count to zero and destroy *this,
	// so no member access is allowed after it.
	CompleteHandshake(MakeError(FString::Printf(
		TEXT("SSE connection to '%s' closed before handshake completed (HTTP %d)"),
		*Config.Name, ResponseCode)));
}

// ---------------------------------------------------------------------------
// SSE parsing
// ---------------------------------------------------------------------------

void FMCPClientToolset::FlushSSEBuffer()
{
	FString EventBlock;
	while (ExtractSSEEventBlock(SSEBuffer, EventBlock))
	{
		FString EventType;
		FString EventData;
		if (ParseSSEEventBlock(EventBlock, EventType, EventData))
		{
			DispatchSSEEvent(EventType, EventData);
		}
	}
}

void FMCPClientToolset::DispatchSSEEvent(const FString& EventType, const FString& Data)
{
	if (EventType == TEXT("endpoint"))
	{
		MessageEndpointUrl = ResolveSSEEndpointUrl(Config.ServerUrl, Data);

		UE_LOGF(LogMCPClientToolset, Log,
			"MCPClientToolset '%ls': message endpoint = %ls", *Config.Name, *MessageEndpointUrl);

		// ---- Step 2: send initialize ----
		TSharedPtr<FJsonObject> InitParams = MakeShared<FJsonObject>();
		InitParams->SetStringField(TEXT("protocolVersion"), TEXT("2024-11-05"));
		InitParams->SetObjectField(TEXT("capabilities"), MakeShared<FJsonObject>());

		TSharedPtr<FJsonObject> ClientInfo = MakeShared<FJsonObject>();
		ClientInfo->SetStringField(TEXT("name"),    TEXT("UE-ToolsetRegistry"));
		ClientInfo->SetStringField(TEXT("version"), TEXT("1.0"));
		InitParams->SetObjectField(TEXT("clientInfo"), ClientInfo);

		SendRequest(TEXT("initialize"), InitParams)
			.Next([WeakThis = AsWeak()](TSharedPtr<FJsonObject> InitResponse)
			{
				TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
				if (!StrongThis.IsValid())
				{
					return;
				}

				if (!InitResponse.IsValid() || InitResponse->HasField(TEXT("error")))
				{
					StrongThis->FailHandshake(TEXT("initialize"), InitResponse.IsValid() ? GetJsonRpcErrorMessage(*InitResponse).Get(FString()) : FString());
					return;
				}

				// Cache server version from result.serverInfo
				{
					const TSharedPtr<FJsonObject>* ResultObj = nullptr;
					if (InitResponse->TryGetObjectField(TEXT("result"), ResultObj) && ResultObj)
					{
						const TSharedPtr<FJsonObject>* ServerInfoObj = nullptr;
						if ((*ResultObj)->TryGetObjectField(TEXT("serverInfo"), ServerInfoObj) && ServerInfoObj)
						{
							(*ServerInfoObj)->TryGetStringField(TEXT("version"), StrongThis->ServerVersion);
						}
						// UE-387783: also capture the server's cross-tool instructions preamble (sibling of serverInfo under result).
						(*ResultObj)->TryGetStringField(TEXT("instructions"), StrongThis->ServerInstructions);
						const TSharedPtr<FJsonObject>* MetadataObj = nullptr;
						StrongThis->ServerMetadata = (*ResultObj)->TryGetObjectField(TEXT("_meta"), MetadataObj) && MetadataObj ? *MetadataObj : TSharedPtr<FJsonObject>();
					}
				}

				// ---- Step 3: send notifications/initialized (fire-and-forget) ----
				{
					TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> NotifRequest = FHttpModule::Get().CreateRequest();
					NotifRequest->SetURL(StrongThis->MessageEndpointUrl);
					NotifRequest->SetVerb(TEXT("POST"));
					NotifRequest->SetHeader(TEXT("Content-Type"), TEXT("application/json"));

					const FString AuthHdr = StrongThis->GetAuthHeader();
					if (!AuthHdr.IsEmpty())
					{
						NotifRequest->SetHeader(TEXT("Authorization"), AuthHdr);
					}

					TSharedPtr<FJsonObject> Notif = MakeShared<FJsonObject>();
					Notif->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
					Notif->SetStringField(TEXT("method"),  TEXT("notifications/initialized"));

					FString NotifBody;
					TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&NotifBody);
					FJsonSerializer::Serialize(Notif.ToSharedRef(), Writer);

					NotifRequest->SetContentAsString(NotifBody);
					NotifRequest->ProcessRequest();
				}

				// ---- Step 4: send tools/list ----
				StrongThis->SendRequest(TEXT("tools/list"), nullptr)
					.Next([WeakThis](TSharedPtr<FJsonObject> ToolsResponse)
					{
						TSharedPtr<FMCPClientToolset> StrongThis2 = WeakThis.Pin();
						if (!StrongThis2.IsValid())
						{
							return;
						}

						TOptional<FString> ToolsListError;
						if (StrongThis2->ApplyToolsListResult(ToolsResponse, TEXT(""), nullptr, /*bSkipInvalidTools=*/true, &ToolsListError) == INDEX_NONE)
						{
							StrongThis2->FailHandshake(TEXT("tools/list"), ToolsListError.Get(FString()));
							return;
						}

						StrongThis2->CompleteHandshake(MakeValue(StrongThis2));
					});
			});
	}
	else if (EventType == TEXT("message"))
	{
		// Parse JSON-RPC response and resolve the matching pending request
		TSharedPtr<FJsonObject> JsonResponse;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Data);
		if (!FJsonSerializer::Deserialize(Reader, JsonResponse) || !JsonResponse.IsValid())
		{
			UE_LOGF(LogMCPClientToolset, Warning,
				"MCPClientToolset '%ls': failed to parse SSE message JSON", *Config.Name);
			return;
		}

		// The id can be a number or a string in JSON-RPC 2.0
		int32 RequestId = -1;
		{
			double IdDouble = 0.0;
			if (JsonResponse->TryGetNumberField(TEXT("id"), IdDouble))
			{
				RequestId = static_cast<int32>(IdDouble);
			}
			else
			{
				FString IdStr;
				if (JsonResponse->TryGetStringField(TEXT("id"), IdStr))
				{
					RequestId = FCString::Atoi(*IdStr);
				}
			}
		}

		if (TSharedPtr<TPromise<TSharedPtr<FJsonObject>>>* PromisePtr = PendingRequests.Find(RequestId))
		{
			(*PromisePtr)->SetValue(JsonResponse);
			PendingRequests.Remove(RequestId);
		}
	}
	// Other event types (e.g., "ping", "error") are silently ignored
}

// ---------------------------------------------------------------------------
// JSON-RPC helpers
// ---------------------------------------------------------------------------

TFuture<TSharedPtr<FJsonObject>> FMCPClientToolset::SendRequest(
	const FString& Method, TSharedPtr<FJsonObject> Params)
{
	// Stdio transport: newline-delimited JSON-RPC written to the child's stdin.
	if (Config.Transport == FConfig::ETransport::Stdio)
	{
		return SendStdioRequest(Method, Params);
	}

	// Streamable HTTP transport: delegate to the per-request POST implementation.
	if (Config.Transport == FConfig::ETransport::StreamableHTTP)
	{
		return SendStreamableHTTPRequest(Method, Params);
	}

	TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
	TFuture<TSharedPtr<FJsonObject>> Future = Promise->GetFuture();
	FireSSERequest(Method, Params, Promise, /*bAllowAuthRetry=*/true);
	return Future;
}

TFuture<TSharedPtr<FJsonObject>> FMCPClientToolset::SendRequestNoAuthRetry(
	const FString& Method, TSharedPtr<FJsonObject> Params)
{
	if (Config.Transport == FConfig::ETransport::Stdio)
	{
		return SendStdioRequest(Method, Params);
	}

	TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
	TFuture<TSharedPtr<FJsonObject>> Future = Promise->GetFuture();
	if (Config.Transport == FConfig::ETransport::StreamableHTTP)
	{
		FireStreamableHTTPRequest(Method, Params, Promise, /*bAllowAuthRetry=*/false, /*bAllowSessionRetry=*/true);
	}
	else
	{
		FireSSERequest(Method, Params, Promise, /*bAllowAuthRetry=*/false);
	}
	return Future;
}

void FMCPClientToolset::FireSSERequest(
	const FString& Method, TSharedPtr<FJsonObject> Params,
	TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise, bool bAllowAuthRetry)
{
	// Legacy SSE transport: POST to MessageEndpointUrl; response arrives via SSE.
	if (MessageEndpointUrl.IsEmpty())
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': SendRequest called before endpoint is known (method=%ls)",
			*Config.Name, *Method);
		Promise->SetValue(nullptr);
		return;
	}

	const int32 RequestId = NextRequestId++;

	// Build JSON-RPC 2.0 request
	TSharedPtr<FJsonObject> JsonRpc = MakeShared<FJsonObject>();
	JsonRpc->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	JsonRpc->SetNumberField(TEXT("id"), RequestId);
	JsonRpc->SetStringField(TEXT("method"), Method);
	if (Params.IsValid())
	{
		JsonRpc->SetObjectField(TEXT("params"), Params);
	}

	FString RequestBody;
	{
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&RequestBody);
		FJsonSerializer::Serialize(JsonRpc.ToSharedRef(), Writer);
	}

	// Store promise before firing the request so the SSE response can find it
	PendingRequests.Add(RequestId, Promise);

	// Build and fire the HTTP POST
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> HttpRequest = FHttpModule::Get().CreateRequest();
	HttpRequest->SetURL(MessageEndpointUrl);
	HttpRequest->SetVerb(TEXT("POST"));
	HttpRequest->SetHeader(TEXT("Content-Type"), TEXT("application/json"));

	const FString AuthHdr = GetAuthHeader();
	if (!AuthHdr.IsEmpty())
	{
		HttpRequest->SetHeader(TEXT("Authorization"), AuthHdr);
	}
	HttpRequest->SetContentAsString(RequestBody);

	// If the HTTP POST itself fails (network error, non-2xx), reject the promise immediately.
	// On success the actual JSON-RPC response arrives via SSE, not via the POST response body.
	const int32 CapturedId = RequestId;

	HttpRequest->OnProcessRequestComplete().BindLambda(
		[WeakThis = AsWeak(), CapturedId, Method, Params, Promise, bAllowAuthRetry]
		(FHttpRequestPtr /*Req*/, FHttpResponsePtr Response, bool bSuccess)
		{
			TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
			if (!StrongThis.IsValid())
			{
				return;
			}

			const int32 ResponseCode = Response.IsValid() ? Response->GetResponseCode() : 0;
			if (StrongThis->TryEnqueueRecoveryRetry(
				ResponseCode, /*JsonRpcErrorCode=*/0, /*bSessionNotFound=*/false,
				bAllowAuthRetry, /*bAllowSessionRetry=*/false,
				CapturedId, Method, Params, Promise, /*bIsStreamable=*/false))
			{
				return;
			}

			// A 202 Accepted means the server queued the request; the response arrives via SSE.
			// Anything else (or a network failure) is a hard error.
			const bool bAccepted = bSuccess && Response.IsValid()
				&& (ResponseCode == 202 || EHttpResponseCodes::IsOk(ResponseCode));

			if (!bAccepted)
			{
				// No stream delegate is installed on this POST (unlike FireStreamableHTTPRequest),
				// so Response->GetContent() already holds the whole body.
				UE_LOGF(LogMCPClientToolset, Warning,
					"MCPClientToolset '%ls': %ls POST failed (HTTP %d, connected=%d) - %ls",
					*StrongThis->Config.Name, *Method, ResponseCode, bSuccess ? 1 : 0,
					*TruncatedBodyForLog(Response.IsValid() ? Response->GetContent() : TArrayView<const uint8>()));

				if (TSharedPtr<TPromise<TSharedPtr<FJsonObject>>>* PromisePtr =
					StrongThis->PendingRequests.Find(CapturedId))
				{
					(*PromisePtr)->SetValue(nullptr);
					StrongThis->PendingRequests.Remove(CapturedId);
				}
			}
		});

	HttpRequest->ProcessRequest();
}

UE::ToolsetRegistry::FToolsetJsonSchema FMCPClientToolset::BuildSchemaFromMCPTools(
	const FString& Name, const FString& Description, const FString& Instructions,
	const TArray<TSharedPtr<FJsonValue>>& Tools,
	bool* OutHasReconnectCollision)
{
	// Wrap the MCP tools array in the ToolsetRegistry envelope.
	// "description" is required by the backend; "version" is conventional.
	TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("name"),        Name);
	Schema->SetStringField(TEXT("description"), BuildToolsetDescription(Description, Name, Instructions));
	Schema->SetStringField(TEXT("version"),     TEXT("1.0"));

	TArray<TSharedPtr<FJsonValue>> ToolsArray;
	// Set when a real tool's unqualified name collides with the synthetic reconnect tool's name
	// (FString comparison is case-insensitive, so "Reconnect"/"RECONNECT" collide too) - checked
	// before appending the synthetic tool below, so a genuine server tool is never shadowed by it.
	bool bHasReconnectCollision = false;
	for (const TSharedPtr<FJsonValue>& ToolValue : Tools)
	{
		const TSharedPtr<FJsonObject>* ToolObj = nullptr;
		if (!ToolValue.IsValid() || !ToolValue->TryGetObject(ToolObj) || !ToolObj)
		{
			continue;
		}

		// Shallow-copy the tool object so we can modify fields without
		// mutating the original (which may be referenced elsewhere).
		TSharedPtr<FJsonObject> Tool = MakeShared<FJsonObject>();
		Tool->Values = (*ToolObj)->Values;

		// Qualify the tool name as "ToolsetName.ToolName" so the registry can
		// route calls correctly (it splits on the last dot to find the toolset).
		FString UnqualifiedName;
		if (Tool->TryGetStringField(TEXT("name"), UnqualifiedName))
		{
			if (UnqualifiedName.Equals(TEXT("reconnect"), ESearchCase::IgnoreCase))
			{
				bHasReconnectCollision = true;
			}
			Tool->SetStringField(TEXT("name"), Name + TEXT(".") + UnqualifiedName);
		}

		// Strip top-level tool fields the backend's Pydantic model marks as extra_forbidden.
		Tool->Values.Remove(TEXT("execution"));

		// Keep an accessMode the server declares. Otherwise derive one from the MCP hints, which
		// describe a tool with no hints as one that writes and can destroy data.
		TSharedPtr<FJsonObject> Annotations = MakeShared<FJsonObject>();
		const TSharedPtr<FJsonObject>* ServerAnnotations = nullptr;
		if (Tool->TryGetObjectField(TEXT("annotations"), ServerAnnotations) && ServerAnnotations && ServerAnnotations->IsValid())
		{
			Annotations->Values = (*ServerAnnotations)->Values;
		}
		if (!Annotations->HasField(TEXT("accessMode")))
		{
			bool bReadOnly = false;
			bool bDestructive = true;
			Annotations->TryGetBoolField(TEXT("readOnlyHint"), bReadOnly);
			Annotations->TryGetBoolField(TEXT("destructiveHint"), bDestructive);
			const EToolAccessMode AccessMode = bReadOnly ? EToolAccessMode::Read
				: bDestructive ? EToolAccessMode::Execute
				: EToolAccessMode::Write;
			Annotations->SetStringField(TEXT("accessMode"), UE::ToolsetRegistry::ToAccessModeString(AccessMode));
		}
		Tool->SetObjectField(TEXT("annotations"), Annotations);

		// Strip fields from inputSchema / outputSchema that the backend rejects.
		static const TCHAR* SchemaFields[]         = { TEXT("inputSchema"), TEXT("outputSchema") };
		static const TCHAR* SchemaFieldsToStrip[]  = { TEXT("title"), TEXT("$schema"), TEXT("additionalProperties") };
		for (const TCHAR* FieldName : SchemaFields)
		{
			const TSharedPtr<FJsonObject>* SchemaPtr = nullptr;
			if (Tool->TryGetObjectField(FieldName, SchemaPtr) && SchemaPtr)
			{
				TSharedPtr<FJsonObject> Sanitized = MakeShared<FJsonObject>();
				Sanitized->Values = (*SchemaPtr)->Values;
				for (const TCHAR* StripField : SchemaFieldsToStrip)
				{
					Sanitized->Values.Remove(StripField);
				}
				Tool->SetObjectField(FieldName, Sanitized);
			}
		}

		ToolsArray.Add(MakeShared<FJsonValueObject>(Tool));
	}

	// Every MCP-backed toolset automatically carries a synthetic reconnect tool alongside the
	// server's real ones, so the AI can re-establish a live-but-stale connection without a separate
	// global command. ExecuteToolInternal special-cases the unqualified name "reconnect" and never
	// sends this one to the remote server - except when a real tool's own name collides with it
	// (checked above, surfaced to the caller via OutHasReconnectCollision), in which case
	// ExecuteToolInternal must send "reconnect" on to the real server instead of intercepting it,
	// or the genuine tool would be advertised but never actually reachable.
	//
	// Side effect worth knowing about: FToolset's "every tool is blocked -> disable the whole
	// toolset" rule (Toolset.cpp, compares DisabledTools.Num() against the full tool count) can no
	// longer trigger for an MCP toolset purely from a per-tool block list, since this synthetic
	// entry is always present and is rarely covered by an operator's block pattern. An operator who
	// intends to block every one of a server's tools this way ends up with a toolset advertising
	// only "reconnect". Blocking by the toolset's own name (rather than its individual tools) still
	// disables it outright, unaffected by this. Not changed here: fixing it means touching
	// Toolset.cpp, shared code every toolset in the engine goes through, for a non-fatal effect
	// that already has a working alternative.
	if (OutHasReconnectCollision)
	{
		*OutHasReconnectCollision = bHasReconnectCollision;
	}

	if (bHasReconnectCollision)
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': server has a tool literally named 'reconnect' (any case) - "
			"skipping the synthetic reconnect tool to avoid shadowing it",
			*Name);
	}
	else
	{
		TSharedPtr<FJsonObject> ReconnectSchema = MakeShared<FJsonObject>();
		ReconnectSchema->SetStringField(TEXT("type"), TEXT("object"));
		ReconnectSchema->SetObjectField(TEXT("properties"), MakeShared<FJsonObject>());

		TSharedPtr<FJsonObject> ReconnectTool = MakeShared<FJsonObject>();
		ReconnectTool->SetStringField(TEXT("name"), Name + TEXT(".reconnect"));
		ReconnectTool->SetStringField(TEXT("description"),
			TEXT("Force an immediate reconnect of this MCP server, re-establishing a connection that ")
			TEXT("may have gone stale. Use this if the server's tools seem unavailable or stale."));
		ReconnectTool->SetObjectField(TEXT("inputSchema"), ReconnectSchema);
		ToolsArray.Add(MakeShared<FJsonValueObject>(ReconnectTool));
	}

	Schema->SetArrayField(TEXT("tools"), ToolsArray);

	return UE::ToolsetRegistry::FToolsetJsonSchema(Schema.ToSharedRef());
}

bool FMCPClientToolset::IsValidTool(const TSharedPtr<FJsonValue>& Tool)
{
	const TSharedPtr<FJsonObject>* ToolObject = nullptr;
	if (!Tool.IsValid() || !Tool->TryGetObject(ToolObject) || !ToolObject || !ToolObject->IsValid())
	{
		return false;
	}
	const TSharedPtr<FJsonValue> NameValue = (*ToolObject)->TryGetField(TEXT("name"));
	FString Name;
	if (!NameValue.IsValid() || NameValue->Type != EJson::String || !NameValue->TryGetString(Name) || Name.IsEmpty())
	{
		return false;
	}
	const TSharedPtr<FJsonObject>* InputSchema = nullptr;
	return (*ToolObject)->TryGetObjectField(TEXT("inputSchema"), InputSchema) && InputSchema && InputSchema->IsValid();
}

int32 FMCPClientToolset::ApplyToolsListResult(const TSharedPtr<FJsonObject>& Response, const TCHAR* ContextLabel, bool* OutWentFromNonEmptyToZero, bool bSkipInvalidTools, TOptional<FString>* OutServerError)
{
	if (!Response.IsValid())
	{
		return INDEX_NONE;
	}
	if (Response->HasField(TEXT("error")))
	{
		if (OutServerError)
		{
			*OutServerError = GetJsonRpcErrorMessage(*Response).Get(FString());
		}
		return INDEX_NONE;
	}
	const TSharedPtr<FJsonObject>* ResultObj = nullptr;
	if (!Response->TryGetObjectField(TEXT("result"), ResultObj) || !ResultObj || !ResultObj->IsValid())
	{
		return INDEX_NONE;
	}
	const TArray<TSharedPtr<FJsonValue>>* ToolsArray = nullptr;
	if (!(*ResultObj)->TryGetArrayField(TEXT("tools"), ToolsArray) || !ToolsArray)
	{
		return INDEX_NONE;
	}
	TArray<TSharedPtr<FJsonValue>> Tools;
	for (const TSharedPtr<FJsonValue>& Tool : *ToolsArray)
	{
		if (IsValidTool(Tool))
		{
			Tools.Add(Tool);
		}
		else if (bSkipInvalidTools)
		{
			UE_LOGF(LogMCPClientToolset, Warning, "MCPClientToolset '%ls': skipping an invalid tool in the initial tools/list", *Config.Name);
		}
		else
		{
			return INDEX_NONE;
		}
	}

	CachedSchema = BuildSchemaFromMCPTools(
		Config.Name, Config.Description, ServerInstructions, Tools, &bServerOwnsReconnectName);

	if (OutWentFromNonEmptyToZero)
	{
		*OutWentFromNonEmptyToZero = (LastKnownToolCount > 0 && Tools.Num() == 0);
	}
	LastKnownToolCount = Tools.Num();

	if (Tools.Num() == 0)
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': tools/list returned zero tools%ls - toolset registered empty",
			*Config.Name, ContextLabel);
	}
	else
	{
		UE_LOGF(LogMCPClientToolset, Log,
			"MCPClientToolset '%ls': registered %d tool(s)%ls",
			*Config.Name, Tools.Num(), ContextLabel);
	}
	return Tools.Num();
}

FString FMCPClientToolset::MCPResultToString(TSharedPtr<FJsonObject> Result)
{
	// The backend requires tool_response.content.response to be a JSON object (dict).
	// Always return a serialized FJsonObject, never a bare scalar or plain string.

	if (!Result.IsValid())
	{
		return TEXT("{}");
	}

	// MCP content items: [{ "type": "text", "text": "..." },
	//                     { "type": "image", "mimeType": "...", "data": "<base64>" }, ...]
	const TArray<TSharedPtr<FJsonValue>>* ContentArray = nullptr;
	if (!Result->TryGetArrayField(TEXT("content"), ContentArray) || !ContentArray)
	{
		// Result has no content array - serialize the whole result object as-is.
		FString FallbackStr;
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&FallbackStr);
		FJsonSerializer::Serialize(Result.ToSharedRef(), Writer);
		return FallbackStr;
	}

	const TArray<FString> TextParts = GetTextContent(*Result);
	TArray<TSharedPtr<FJsonValue>> ImageParts; // preserved MCP ImageContent blocks
	for (const TSharedPtr<FJsonValue>& Item : *ContentArray)
	{
		const TSharedPtr<FJsonObject>* ItemObj = nullptr;
		if (!Item.IsValid() || !Item->TryGetObject(ItemObj) || !ItemObj)
		{
			continue;
		}

		FString Type;
		(*ItemObj)->TryGetStringField(TEXT("type"), Type);
		if (Type == TEXT("image"))
		{
			// Preserve the MCP ImageContent block ({type, mimeType, data}) so the
			// image is forwarded to the agent instead of dropped (UE-387920).
			// Defensive: skip a malformed block missing its base64 data or mimeType.
			FString Data, MimeType;
			if ((*ItemObj)->TryGetStringField(TEXT("data"), Data) && !Data.IsEmpty()
				&& (*ItemObj)->TryGetStringField(TEXT("mimeType"), MimeType) && !MimeType.IsEmpty())
			{
				TSharedPtr<FJsonObject> ImageObj = MakeShared<FJsonObject>();
				ImageObj->SetStringField(TEXT("type"),     TEXT("image"));
				ImageObj->SetStringField(TEXT("mimeType"), MimeType);
				ImageObj->SetStringField(TEXT("data"),     Data);
				ImageParts.Add(MakeShared<FJsonValueObject>(ImageObj));
			}
		}
	}

	// Wrap the joined text in an object so the backend receives a dict.
	TSharedPtr<FJsonObject> Response = MakeShared<FJsonObject>();
	Response->SetStringField(TEXT("text"), FString::Join(TextParts, TEXT("\n")));

	// Forward any preserved image blocks as an MCP-style content array. Only added
	// when present, so text-only results keep their existing { "text": ... } shape.
	if (ImageParts.Num() > 0)
	{
		Response->SetArrayField(TEXT("content"), ImageParts);
	}

	FString ResponseStr;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&ResponseStr);
	FJsonSerializer::Serialize(Response.ToSharedRef(), Writer);
	return ResponseStr;
}

TValueOrError<FString, FString> FMCPClientToolset::ToolCallResponseToResult(const TSharedPtr<FJsonObject>& Response)
{
	if (!Response.IsValid())
	{
		return MakeError(FString(TEXT("tools/call failed: no response received")));
	}

	// JSON-RPC error object
	if (const TOptional<FString> ErrorMessage = GetJsonRpcErrorMessage(*Response))
	{
		return MakeError(ErrorMessage->IsEmpty() ? FString(TEXT("Unknown MCP error")) : *ErrorMessage);
	}

	// Extract result
	const TSharedPtr<FJsonObject>* ResultObj = nullptr;
	if (Response->TryGetObjectField(TEXT("result"), ResultObj) && ResultObj)
	{
		// A tool execution failure is a result with isError; it may have run, so pass its text through as a failure.
		bool bIsError = false;
		if ((*ResultObj)->TryGetBoolField(TEXT("isError"), bIsError) && bIsError)
		{
			TArray<FString> ErrorMessages = GetTextContent(**ResultObj);
			ErrorMessages.RemoveAll([](const FString& Text) { return Text.IsEmpty(); });
			return MakeError(ErrorMessages.IsEmpty()
				? FString(TEXT("MCP tool reported an error with no message"))
				: FString::Join(ErrorMessages, TEXT("\n")));
		}
		return MakeValue(MCPResultToString(*ResultObj));
	}

	return MakeError(FString(TEXT("tools/call: response contained no result")));
}

TArray<FString> FMCPClientToolset::GetTextContent(const FJsonObject& Result)
{
	TArray<FString> Texts;
	const TArray<TSharedPtr<FJsonValue>>* Content = nullptr;
	if (!Result.TryGetArrayField(TEXT("content"), Content) || !Content)
	{
		return Texts;
	}
	for (const TSharedPtr<FJsonValue>& Item : *Content)
	{
		const TSharedPtr<FJsonObject>* ContentObject = nullptr;
		FString Type;
		FString Text;
		if (Item.IsValid() && Item->TryGetObject(ContentObject) && ContentObject
			&& (*ContentObject)->TryGetStringField(TEXT("type"), Type) && Type == TEXT("text")
			&& (*ContentObject)->TryGetStringField(TEXT("text"), Text))
		{
			Texts.Add(MoveTemp(Text));
		}
	}
	return Texts;
}

TOptional<FString> FMCPClientToolset::GetJsonRpcErrorMessage(const FJsonObject& Response)
{
	const TSharedPtr<FJsonObject>* Error = nullptr;
	if (!Response.TryGetObjectField(TEXT("error"), Error) || !Error)
	{
		return {};
	}
	FString Message;
	(*Error)->TryGetStringField(TEXT("message"), Message);
	return TOptional<FString>(MoveTemp(Message));
}

void FMCPClientToolset::RejectAllPendingRequests()
{
	for (auto& Pair : PendingRequests)
	{
		if (Pair.Value.IsValid())
		{
			Pair.Value->SetValue(nullptr);
		}
	}
	PendingRequests.Empty();

	// Parked recovery retries are tracked separately (already removed from PendingRequests when
	// they failed) - fail both kinds here so "reject all" means all. Disjoint sets, no double-resolve.
	DrainRecoveryRetries(ERetryKind::Auth,    /*bRecoverySucceeded=*/false);
	DrainRecoveryRetries(ERetryKind::Session, /*bRecoverySucceeded=*/false);

	// Settle from a local copy so a continuation cannot modify the array mid-iteration.
	const TArray<TSharedPtr<TPromise<bool>>> Notifications = MoveTemp(PendingNotifications);
	for (const TSharedPtr<TPromise<bool>>& Promise : Notifications)
	{
		Promise->SetValue(false);
	}
}

void FMCPClientToolset::FailHandshake(const FString& Stage, const FString& ServerError)
{
	const TCHAR* ServerKind = Config.Transport == FConfig::ETransport::Stdio ? TEXT("stdio server ") : TEXT("");
	FString Message = FString::Printf(TEXT("MCP %s failed for %s'%s'"), *Stage, ServerKind, *Config.Name);
	if (!ServerError.IsEmpty())
	{
		Message += TEXT(": ") + ServerError;
	}
	CompleteHandshake(MakeError(MoveTemp(Message)));
}

void FMCPClientToolset::CompleteHandshake(TValueOrError<TSharedPtr<FMCPClientToolset>, FString> Result)
{
	if (CreatePromise.IsValid())
	{
		CreatePromise->SetValue(MoveTemp(Result));
		CreatePromise.Reset();
	}
	Self.Reset();
}

namespace Private
{
	// Logs why a post-refresh or post-reinit tools/list kept the cached catalog.
	static void LogKeptCachedToolsList(const FString& ToolsetName, const TCHAR* Phase, const TSharedPtr<FJsonObject>& Response, const TOptional<FString>& ServerError)
	{
		if (!Response.IsValid() || ServerError.IsSet())
		{
			const FString Detail = ServerError.IsSet() && !ServerError->IsEmpty() ? TEXT(": ") + *ServerError : FString();
			UE_LOGF(LogMCPClientToolset, Warning, "MCPClientToolset '%ls': %ls tools/list failed%ls - keeping previously cached tool list", *ToolsetName, Phase, *Detail);
		}
		else
		{
			UE_LOGF(LogMCPClientToolset, Warning, "MCPClientToolset '%ls': %ls tools/list returned an invalid result - keeping previously cached tool list", *ToolsetName, Phase);
		}
	}
}

// ---------------------------------------------------------------------------
// Streamable HTTP transport
// ---------------------------------------------------------------------------

TFuture<bool> FMCPClientToolset::SendStreamableHTTPInitialized()
{
	const TSharedPtr<TPromise<bool>> Promise = MakeShared<TPromise<bool>>();
	PendingNotifications.Add(Promise);
	TFuture<bool> Future = Promise->GetFuture();
	TSharedPtr<FJsonObject> Notif = MakeShared<FJsonObject>();
	Notif->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	Notif->SetStringField(TEXT("method"), TEXT("notifications/initialized"));
	FString NotifBody;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&NotifBody);
	FJsonSerializer::Serialize(Notif.ToSharedRef(), Writer);
	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> NotifRequest = FHttpModule::Get().CreateRequest();
	NotifRequest->SetURL(Config.ServerUrl);
	NotifRequest->SetVerb(TEXT("POST"));
	NotifRequest->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	NotifRequest->SetHeader(TEXT("Accept"), TEXT("application/json, text/event-stream"));
	const FString AuthHdr = GetAuthHeader();
	if (!AuthHdr.IsEmpty())
	{
		NotifRequest->SetHeader(TEXT("Authorization"), AuthHdr);
	}
	if (!StreamableSessionId.IsEmpty())
	{
		NotifRequest->SetHeader(TEXT("Mcp-Session-Id"), StreamableSessionId);
	}
	NotifRequest->SetContentAsString(NotifBody);
	// The toolset owns the promise; the delegate holds it weakly. Whichever of completion or
	// RejectAllPendingRequests removes it from PendingNotifications settles it, exactly once.
	NotifRequest->OnProcessRequestComplete().BindLambda([WeakThis = AsWeak(), WeakPromise = TWeakPtr<TPromise<bool>>(Promise)](FHttpRequestPtr, FHttpResponsePtr Response, bool bSuccess)
	{
		const TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
		const TSharedPtr<TPromise<bool>> StrongPromise = WeakPromise.Pin();
		if (StrongThis.IsValid() && StrongThis->PendingNotifications.RemoveSingleSwap(StrongPromise) > 0)
		{
			StrongPromise->SetValue(bSuccess && Response.IsValid() && EHttpResponseCodes::IsOk(Response->GetResponseCode()));
		}
	});
	if (!NotifRequest->ProcessRequest() && PendingNotifications.RemoveSingleSwap(Promise) > 0)
	{
		Promise->SetValue(false);
	}
	return Future;
}

void FMCPClientToolset::StartStreamableHTTPHandshake()
{
	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': starting Streamable HTTP handshake at %ls",
		*Config.Name, *Config.ServerUrl);

	TSharedPtr<FJsonObject> InitParams = MakeShared<FJsonObject>();
	InitParams->SetStringField(TEXT("protocolVersion"), TEXT("2024-11-05"));
	InitParams->SetObjectField(TEXT("capabilities"), MakeShared<FJsonObject>());

	TSharedPtr<FJsonObject> ClientInfo = MakeShared<FJsonObject>();
	ClientInfo->SetStringField(TEXT("name"),    TEXT("UE-ToolsetRegistry"));
	ClientInfo->SetStringField(TEXT("version"), TEXT("1.0"));
	InitParams->SetObjectField(TEXT("clientInfo"), ClientInfo);

	const TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> InitPromise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
	FireStreamableHTTPRequest(TEXT("initialize"), InitParams, InitPromise, true, false);
	InitPromise->GetFuture()
		.Next([WeakThis = AsWeak()](TSharedPtr<FJsonObject> InitResponse)
		{
			TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
			if (!StrongThis.IsValid())
			{
				return;
			}

			if (!InitResponse.IsValid() || InitResponse->HasField(TEXT("error")))
			{
				StrongThis->FailHandshake(TEXT("initialize"), InitResponse.IsValid() ? GetJsonRpcErrorMessage(*InitResponse).Get(FString()) : FString());
				return;
			}

			// Cache server version from result.serverInfo
			{
				const TSharedPtr<FJsonObject>* ResultObj = nullptr;
				if (InitResponse->TryGetObjectField(TEXT("result"), ResultObj) && ResultObj)
				{
					const TSharedPtr<FJsonObject>* ServerInfoObj = nullptr;
					if ((*ResultObj)->TryGetObjectField(TEXT("serverInfo"), ServerInfoObj) && ServerInfoObj)
					{
						(*ServerInfoObj)->TryGetStringField(TEXT("version"), StrongThis->ServerVersion);
					}
					// UE-387783: also capture the server's cross-tool instructions preamble (sibling of serverInfo under result).
					(*ResultObj)->TryGetStringField(TEXT("instructions"), StrongThis->ServerInstructions);
					const TSharedPtr<FJsonObject>* MetadataObj = nullptr;
					StrongThis->ServerMetadata = (*ResultObj)->TryGetObjectField(TEXT("_meta"), MetadataObj) && MetadataObj ? *MetadataObj : TSharedPtr<FJsonObject>();
				}
			}

			StrongThis->SendStreamableHTTPInitialized().Next([WeakThis](bool bInitialized)
			{
				const TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
				if (!StrongThis.IsValid())
				{
					return;
				}
				if (!bInitialized)
				{
					StrongThis->FailHandshake(TEXT("initialized notification"));
					return;
				}
				// tools/list
				const TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> ToolsPromise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
				StrongThis->FireStreamableHTTPRequest(TEXT("tools/list"), nullptr, ToolsPromise, true, false);
				ToolsPromise->GetFuture()
					.Next([WeakThis](TSharedPtr<FJsonObject> ToolsResponse)
					{
						TSharedPtr<FMCPClientToolset> StrongThis2 = WeakThis.Pin();
						if (!StrongThis2.IsValid())
						{
							return;
						}

						TOptional<FString> ToolsListError;
						if (StrongThis2->ApplyToolsListResult(ToolsResponse, TEXT(""), nullptr, /*bSkipInvalidTools=*/true, &ToolsListError) == INDEX_NONE)
						{
							StrongThis2->FailHandshake(TEXT("tools/list"), ToolsListError.Get(FString()));
							return;
						}

						StrongThis2->CompleteHandshake(MakeValue(StrongThis2));
					});
			});
		});
}

TFuture<TSharedPtr<FJsonObject>> FMCPClientToolset::SendStreamableHTTPRequest(
	const FString& Method, TSharedPtr<FJsonObject> Params)
{
	TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
	TFuture<TSharedPtr<FJsonObject>> Future = Promise->GetFuture();
	FireStreamableHTTPRequest(Method, Params, Promise, /*bAllowAuthRetry=*/true, /*bAllowSessionRetry=*/true);
	return Future;
}

void FMCPClientToolset::FireStreamableHTTPRequest(
	const FString& Method, TSharedPtr<FJsonObject> Params,
	TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise,
	bool bAllowAuthRetry, bool bAllowSessionRetry)
{
	if (bSessionReinitInFlight && bAllowSessionRetry)
	{
		EnqueueRecoveryRetry(ERetryKind::Session, Method, Params, Promise, true, bAllowAuthRetry, bAllowSessionRetry);
		return;
	}
	const int32 RequestId = NextRequestId++;

	// Build JSON-RPC 2.0 request body
	TSharedPtr<FJsonObject> JsonRpc = MakeShared<FJsonObject>();
	JsonRpc->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	JsonRpc->SetNumberField(TEXT("id"), RequestId);
	JsonRpc->SetStringField(TEXT("method"), Method);
	if (Params.IsValid())
	{
		JsonRpc->SetObjectField(TEXT("params"), Params);
	}

	FString RequestBody;
	{
		TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&RequestBody);
		FJsonSerializer::Serialize(JsonRpc.ToSharedRef(), Writer);
	}

	PendingRequests.Add(RequestId, Promise);

	// Per-request SPSC queue for the streaming response body
	TSharedPtr<FSSEStreamState, ESPMode::ThreadSafe> StreamState =
		MakeShared<FSSEStreamState, ESPMode::ThreadSafe>();

	UE_LOGF(LogMCPClientToolset, Log, "MCPClientToolset '%ls': SendStreamableHTTPRequest URL='%ls' len=%d method=%ls",
		*Config.Name, *Config.ServerUrl, Config.ServerUrl.Len(), *Method);

	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> HttpRequest = FHttpModule::Get().CreateRequest();
	HttpRequest->SetURL(Config.ServerUrl);
	HttpRequest->SetVerb(TEXT("POST"));
	HttpRequest->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	HttpRequest->SetHeader(TEXT("Accept"), TEXT("application/json, text/event-stream"));

	const FString AuthHdr = GetAuthHeader();
	if (!AuthHdr.IsEmpty())
	{
		HttpRequest->SetHeader(TEXT("Authorization"), AuthHdr);
	}
	const FString RequestSessionId = StreamableSessionId;
	const uint64 RequestSessionRecoveryGeneration = SessionRecoveryGeneration;
	if (!RequestSessionId.IsEmpty())
	{
		HttpRequest->SetHeader(TEXT("Mcp-Session-Id"), RequestSessionId);
	}
	HttpRequest->SetContentAsString(RequestBody);

	// Stream delegate - HTTP thread enqueues, game thread drains in OnProcessRequestComplete
	TSharedPtr<FSSEStreamState, ESPMode::ThreadSafe> CapturedStreamState = StreamState;
	HttpRequest->SetResponseBodyReceiveStreamDelegateV2(
		FHttpRequestStreamDelegateV2::CreateLambda(
			[CapturedStreamState](void* Ptr, int64& InOutLength)
			{
				if (CapturedStreamState.IsValid() && InOutLength > 0)
				{
					TArray<uint8> Chunk;
					Chunk.Append(static_cast<const uint8*>(Ptr), static_cast<int32>(InOutLength));
					CapturedStreamState->Queue.Enqueue(MoveTemp(Chunk));
				}
			}));

	const int32 CapturedId = RequestId;

	HttpRequest->OnProcessRequestComplete().BindLambda(
		[WeakThis = AsWeak(), CapturedStreamState, CapturedId, Method, Params, Promise, bAllowAuthRetry, bAllowSessionRetry, RequestSessionId, RequestSessionRecoveryGeneration]
		(FHttpRequestPtr /*Req*/, FHttpResponsePtr Response, bool bSuccess)
		{
			TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
			if (!StrongThis.IsValid())
			{
				return;
			}

			// Drain the SPSC queue into a single buffer
			TArray<uint8> AllBytes;
			if (CapturedStreamState.IsValid())
			{
				TArray<uint8> Chunk;
				while (CapturedStreamState->Queue.Dequeue(Chunk))
				{
					AllBytes.Append(Chunk);
				}
			}

			const int32 ResponseCode = Response.IsValid() ? Response->GetResponseCode() : 0;

			// Parse JSON-RPC errors only for failed HTTP responses; some servers return plain text.
			const bool bResponseOk = EHttpResponseCodes::IsOk(ResponseCode);
			const FFailedResponseBody FailedBody = bResponseOk ? FFailedResponseBody() : ParseFailedResponseBody(AllBytes);

			if (StrongThis->TryEnqueueRecoveryRetry(
				ResponseCode, FailedBody.JsonRpcErrorCode, FailedBody.bSessionNotFound,
				bAllowAuthRetry, bAllowSessionRetry,
				CapturedId, Method, Params, Promise, /*bIsStreamable=*/true, RequestSessionId))
			{
				return;
			}

			// Handle failure
			if (!bSuccess || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
			{
				UE_LOGF(LogMCPClientToolset, Warning,
					"MCPClientToolset '%ls': %ls failed (HTTP %d, connected=%d) - %ls",
					*StrongThis->Config.Name, *Method, ResponseCode, bSuccess ? 1 : 0,
					*TruncatedBodyForLog(AllBytes));

				if (TSharedPtr<TPromise<TSharedPtr<FJsonObject>>>* PromisePtr =
					StrongThis->PendingRequests.Find(CapturedId))
				{
					TSharedPtr<FJsonObject> ErrorResponse;
					if (bSuccess && Response.IsValid())
					{
						ErrorResponse = FailedBody.ErrorResponse;
					}
					(*PromisePtr)->SetValue(ErrorResponse);
					StrongThis->PendingRequests.Remove(CapturedId);
				}
				return;
			}

			if (Method == TEXT("tools/list") && (RequestSessionRecoveryGeneration != StrongThis->SessionRecoveryGeneration || StrongThis->bSessionReinitInFlight))
			{
				const TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> StalePromise = StrongThis->PendingRequests.FindRef(CapturedId);
				StrongThis->PendingRequests.Remove(CapturedId);
				if (StalePromise.IsValid())
				{
					StalePromise->SetValue(nullptr);
				}
				return;
			}

			// Only initialization can install a session because old requests can complete during recovery.
			if (Method == TEXT("initialize") && RequestSessionId.IsEmpty() && StrongThis->StreamableSessionId.IsEmpty())
			{
				FString SessionId = Response->GetHeader(TEXT("Mcp-Session-Id"));
				if (SessionId.IsEmpty())
				{
					SessionId = Response->GetHeader(TEXT("mcp-session-id"));
				}
				if (!SessionId.IsEmpty())
				{
					StrongThis->StreamableSessionId = SessionId;
				}
			}

			const FString ContentType = Response->GetHeader(TEXT("Content-Type"));
			TSharedPtr<FJsonObject> ParsedResponse;

			if (ContentType.Contains(TEXT("application/json")))
			{
				if (AllBytes.Num() > 0)
				{
					AllBytes.Add(0); // null-terminate for UTF8_TO_TCHAR
					const FString JsonStr = UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(AllBytes.GetData()));
					TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
					FJsonSerializer::Deserialize(Reader, ParsedResponse);
				}
			}
			else
			{
				// text/event-stream - parse SSE events inline to find our response
				if (AllBytes.Num() > 0)
				{
					AllBytes.Add(0);
					FString Buffer = UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(AllBytes.GetData()));

					FString EventBlock;
					while (ExtractSSEEventBlock(Buffer, EventBlock))
					{
						FString EventType;
						FString EventData;
						if (!ParseSSEEventBlock(EventBlock, EventType, EventData))
						{
							continue;
						}

						if (EventType == TEXT("message"))
						{
							TSharedPtr<FJsonObject> EventJson;
							TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(EventData);
							if (FJsonSerializer::Deserialize(Reader, EventJson) && EventJson.IsValid())
							{
								int32 EventId = -1;
								double IdDouble = -1.0;
								if (EventJson->TryGetNumberField(TEXT("id"), IdDouble))
								{
									EventId = static_cast<int32>(IdDouble);
								}
								else
								{
									FString IdStr;
									if (EventJson->TryGetStringField(TEXT("id"), IdStr))
									{
										EventId = FCString::Atoi(*IdStr);
									}
								}

								if (EventId == CapturedId)
								{
									ParsedResponse = EventJson;
									break;
								}
							}
						}
					}
				}
			}

			if (TSharedPtr<TPromise<TSharedPtr<FJsonObject>>>* PromisePtr =
				StrongThis->PendingRequests.Find(CapturedId))
			{
				(*PromisePtr)->SetValue(ParsedResponse);
				StrongThis->PendingRequests.Remove(CapturedId);
			}
		});

	if (!HttpRequest->ProcessRequest())
	{
		if (TSharedPtr<TPromise<TSharedPtr<FJsonObject>>>* PendingPromise = PendingRequests.Find(CapturedId))
		{
			const TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> FailedPromise = *PendingPromise;
			PendingRequests.Remove(CapturedId);
			FailedPromise->SetValue(nullptr);
		}
	}
}

// ---------------------------------------------------------------------------
// Mid-session recovery (coalesced 401 -> token refresh; dead session -> reinit)
// ---------------------------------------------------------------------------

bool FMCPClientToolset::TryEnqueueRecoveryRetry(
	int32 ResponseCode, int32 JsonRpcErrorCode, bool bSessionNotFound,
	bool bAllowAuthRetry, bool bAllowSessionRetry, int32 CapturedId,
	const FString& Method, TSharedPtr<FJsonObject> Params,
	TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise, bool bIsStreamable, const FString& RequestSessionId)
{
	// Auth first: a re-initialize sends Authorization, so a dead token must be healed first.
	if (bAllowAuthRetry && ResponseCode == 401 && !RefreshToken.IsEmpty())
	{
		PendingRequests.Remove(CapturedId);
		EnqueueRecoveryRetry(ERetryKind::Auth, Method, Params, Promise, bIsStreamable,
			bAllowAuthRetry, bAllowSessionRetry);
		return true;
	}

	// Then session expiry. Only streamable HTTP carries Mcp-Session-Id, so SSE is a no-op here.
	if (bAllowSessionRetry && bIsStreamable
		&& IsSessionExpired(ResponseCode, JsonRpcErrorCode, bSessionNotFound, !RequestSessionId.IsEmpty()))
	{
		PendingRequests.Remove(CapturedId);
		if (!RequestSessionId.IsEmpty() && !RequestSessionId.Equals(StreamableSessionId, ESearchCase::CaseSensitive) && !bSessionReinitInFlight)
		{
			if (bSessionRecoveryFailed || Method == TEXT("tools/list"))
			{
				Promise->SetValue(nullptr);
			}
			else
			{
				FireStreamableHTTPRequest(Method, Params, Promise, bAllowAuthRetry, /*bAllowSessionRetry=*/false);
			}
			return true;
		}
		EnqueueRecoveryRetry(ERetryKind::Session, Method, Params, Promise, bIsStreamable,
			bAllowAuthRetry, bAllowSessionRetry);
		return true;
	}

	return false;
}

void FMCPClientToolset::EnqueueRecoveryRetry(
	ERetryKind Kind,
	const FString& Method, TSharedPtr<FJsonObject> Params,
	TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> Promise, bool bIsStreamable,
	bool bOrigAllowAuthRetry, bool bOrigAllowSessionRetry)
{
	FPendingRecoveryRetry& Retry = PendingRecoveryRetries.AddDefaulted_GetRef();
	Retry.Kind                   = Kind;
	Retry.Method                 = Method;
	Retry.Params                 = Params;
	Retry.Promise                = Promise;
	Retry.bIsStreamable          = bIsStreamable;
	Retry.bOrigAllowAuthRetry    = bOrigAllowAuthRetry;
	Retry.bOrigAllowSessionRetry = bOrigAllowSessionRetry;

	if (Kind == ERetryKind::Auth)
	{
		BeginTokenRefreshIfNeeded();
	}
	else
	{
		BeginSessionReinitIfNeeded();
	}
}

void FMCPClientToolset::BeginTokenRefreshIfNeeded()
{
	// Coalesce: only one refresh request is ever in flight. Concurrent 401s queue and replay
	// together once it lands, avoiding a refresh stampede and an AccessToken write race.
	if (bAuthRefreshInFlight)
	{
		return;
	}

	if (RefreshToken.IsEmpty() || OAuthTokenEndpoint.IsEmpty())
	{
		// Nothing to refresh with - fail the queued Auth retries so callers get a clean error
		// instead of hanging forever.
		DrainRecoveryRetries(ERetryKind::Auth, /*bRecoverySucceeded=*/false);
		return;
	}

	bAuthRefreshInFlight = true;
	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': access token rejected (401) - refreshing mid-session", *Config.Name);

	IssueRefreshTokenRequest([this](bool bRefreshed)
	{
		bAuthRefreshInFlight = false;

		if (bRefreshed)
		{
			UE_LOGF(LogMCPClientToolset, Log,
				"MCPClientToolset '%ls': token refreshed mid-session", *Config.Name);

			if (!bSessionReinitInFlight && !CreatePromise.IsValid())
			{
				// Some gateways invalidate the MCP session as a side effect of a token refresh without
				// ever surfacing the clean 404+-32000 signal BeginSessionReinitIfNeeded waits for, which
				// would otherwise leave the toolset silently wedged on its previously cached tool list.
				// Re-list now so that gets caught and repaired automatically.
				//
				// NoAuthRetry: this call is itself minted from inside an auth-recovery completion. If
				// the "refreshed" token is still rejected (401), TryEnqueueRecoveryRetry would otherwise
				// see bAllowAuthRetry=true and start another refresh - which on success fires another
				// tools/list, unbounded, at network speed. A second 401 here must just fail cleanly.
				SendRequestNoAuthRetry(TEXT("tools/list"), nullptr)
					.Next([WeakThis = AsWeak()](TSharedPtr<FJsonObject> ToolsResponse)
					{
						TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
						if (!StrongThis.IsValid())
						{
							return;
						}

						bool bWentToZero = false;
						TOptional<FString> ToolsListError;
						if (StrongThis->ApplyToolsListResult(ToolsResponse, TEXT(" after mid-session token refresh"), &bWentToZero, /*bSkipInvalidTools=*/false, &ToolsListError) == INDEX_NONE)
						{
							Private::LogKeptCachedToolsList(StrongThis->Config.Name, TEXT("post-refresh"), ToolsResponse, ToolsListError);
							return;
						}

						// Hand the outcome to the owning subsystem: either re-apply the refreshed schema
						// through the registry (recomputes tool filters, fires the rebuild broadcasts),
						// or - if tools just dropped from some to none - treat this like a connection
						// failure and let the normal backoff/retry loop take over instead of leaving an
						// empty-but-registered toolset behind.
						if (StrongThis->Config.OnMidSessionSchemaRefreshed)
						{
							StrongThis->Config.OnMidSessionSchemaRefreshed(bWentToZero);
						}
					});
			}
		}
		else
		{
			// The refresh token is dead. Clear both tokens (and persist that) so we stop re-POSTing
			// the same dead grant on every subsequent 401, and so the next editor restart triggers a
			// clean re-auth instead of loading a token that LoadTokensFromConfig will just reject.
			AccessToken.Reset();
			RefreshToken.Reset();
			SaveTokensToConfig();
			UE_LOGF(LogMCPClientToolset, Warning,
				"MCPClientToolset '%ls': mid-session token refresh failed; cleared tokens - restart editor to re-auth",
				*Config.Name);
		}

		DrainRecoveryRetries(ERetryKind::Auth, bRefreshed);
	});
}

void FMCPClientToolset::BeginSessionReinitIfNeeded()
{
	// Coalesce: only one reinit ever in flight. Concurrent 404s queue and replay together.
	if (bSessionReinitInFlight)
	{
		return;
	}
	bSessionReinitInFlight = true;
	++SessionRecoveryGeneration;

	// Drop the dead id so the reinit posts without a Mcp-Session-Id header and so the response's
	// fresh id is captured by the IsEmpty() guard in FireStreamableHTTPRequest's completion handler.
	StreamableSessionId.Reset();

	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': session expired - reinitializing", *Config.Name);

	TSharedPtr<FJsonObject> InitParams = MakeShared<FJsonObject>();
	InitParams->SetStringField(TEXT("protocolVersion"), TEXT("2024-11-05"));
	InitParams->SetObjectField(TEXT("capabilities"), MakeShared<FJsonObject>());

	TSharedPtr<FJsonObject> ClientInfo = MakeShared<FJsonObject>();
	ClientInfo->SetStringField(TEXT("name"),    TEXT("UE-ToolsetRegistry"));
	ClientInfo->SetStringField(TEXT("version"), TEXT("1.0"));
	InitParams->SetObjectField(TEXT("clientInfo"), ClientInfo);

	// Fire via the request path so a 401 mid-reinit chains into the Auth recovery. bAllowSessionRetry
	// is false on this call so the reinit cannot recursively trigger itself.
	TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> InitPromise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
	FireStreamableHTTPRequest(TEXT("initialize"), InitParams, InitPromise,
		/*bAllowAuthRetry=*/true, /*bAllowSessionRetry=*/false);

	InitPromise->GetFuture().Next([WeakThis = AsWeak()](TSharedPtr<FJsonObject> InitResponse)
	{
		TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
		if (!StrongThis.IsValid())
		{
			return;
		}
		if (!InitResponse.IsValid() || InitResponse->HasField(TEXT("error")))
		{
			StrongThis->CompleteSessionReinit(false, InitResponse.IsValid() ? GetJsonRpcErrorMessage(*InitResponse).Get(FString()) : FString());
			return;
		}
		// A restarted server is a new process, so its metadata replaces the previous session's.
		const TSharedPtr<FJsonObject>* ResultObj = nullptr;
		const TSharedPtr<FJsonObject>* MetadataObj = nullptr;
		StrongThis->ServerMetadata = InitResponse->TryGetObjectField(TEXT("result"), ResultObj) && ResultObj && (*ResultObj)->TryGetObjectField(TEXT("_meta"), MetadataObj) && MetadataObj ? *MetadataObj : TSharedPtr<FJsonObject>();
		StrongThis->SendStreamableHTTPInitialized().Next([WeakThis](bool bInitialized)
		{
			const TSharedPtr<FMCPClientToolset> Toolset = WeakThis.Pin();
			if (Toolset.IsValid())
			{
				Toolset->CompleteSessionReinit(bInitialized);
			}
		});
	});
}

void FMCPClientToolset::CompleteSessionReinit(bool bSucceeded, const FString& ServerError)
{
	bSessionReinitInFlight = false;
	bSessionRecoveryFailed = !bSucceeded;
	if (bSucceeded)
	{
		UE_LOGF(LogMCPClientToolset, Log,
			"MCPClientToolset '%ls': session reinitialized", *Config.Name);
		const bool bCatalogRetryQueued = PendingRecoveryRetries.ContainsByPredicate([](const FPendingRecoveryRetry& Retry) { return Retry.Kind == ERetryKind::Session && Retry.Method == TEXT("tools/list"); });
		if (!bCatalogRetryQueued)
		{
			const TSharedPtr<TPromise<TSharedPtr<FJsonObject>>> ToolsPromise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
			FireStreamableHTTPRequest(TEXT("tools/list"), nullptr, ToolsPromise, /*bAllowAuthRetry=*/false, /*bAllowSessionRetry=*/false);
			ToolsPromise->GetFuture().Next([WeakThis = AsWeak()](TSharedPtr<FJsonObject> ToolsResponse)
			{
				const TSharedPtr<FMCPClientToolset> Toolset = WeakThis.Pin();
				if (!Toolset.IsValid())
				{
					return;
				}
				bool bWentToZero = false;
				TOptional<FString> ToolsListError;
				if (Toolset->ApplyToolsListResult(ToolsResponse, TEXT(" after session reinitialization"), &bWentToZero, /*bSkipInvalidTools=*/false, &ToolsListError) == INDEX_NONE)
				{
					Private::LogKeptCachedToolsList(Toolset->Config.Name, TEXT("post-reinit"), ToolsResponse, ToolsListError);
					return;
				}
				if (Toolset->Config.OnMidSessionSchemaRefreshed)
				{
					Toolset->Config.OnMidSessionSchemaRefreshed(bWentToZero);
				}
			});
		}
	}
	else
	{
		StreamableSessionId.Reset();
		UE_LOGF(LogMCPClientToolset, Warning, "MCPClientToolset '%ls': session reinit failed%ls; queued requests will be failed",
			*Config.Name, ServerError.IsEmpty() ? TEXT("") : *(TEXT(": ") + ServerError));
	}
	DrainRecoveryRetries(ERetryKind::Session, bSucceeded);
	if (!bSucceeded && Config.OnReconnectRequested)
	{
		const TFunction<void()> Reconnect = Config.OnReconnectRequested;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Reconnect](float)
		{
			Reconnect();
			return false;
		}));
	}
}

void FMCPClientToolset::DrainRecoveryRetries(ERetryKind Kind, bool bRecoverySucceeded)
{
	// Pop only the matching-kind retries so the other kind's queue stays intact for its own recovery.
	TArray<FPendingRecoveryRetry> Local;
	for (int32 i = PendingRecoveryRetries.Num() - 1; i >= 0; --i)
	{
		if (PendingRecoveryRetries[i].Kind == Kind)
		{
			Local.Add(MoveTemp(PendingRecoveryRetries[i]));
			PendingRecoveryRetries.RemoveAt(i);
		}
	}

	for (FPendingRecoveryRetry& Retry : Local)
	{
		if (!Retry.Promise.IsValid())
		{
			continue;
		}

		if (bRecoverySucceeded)
		{
			// Replay with the consumed kind disabled so it can't loop on the same failure, ANDed
			// against the original call's own flags so a replay can't regain a kind the caller
			// explicitly disabled - e.g. SendRequestNoAuthRetry's bAllowAuthRetry=false must stay
			// false even after a Session-kind recovery succeeds, or a 401 on the replay restarts the
			// token-refresh loop that call exists to prevent. NOTE: a replay is a fresh Fire*Request
			// and allocates a NEW JSON-RPC id, so an idempotency-by-id MCP server would see the retry
			// as a brand-new request. Harmless for the stateless tools/call verbs we use; flagged for
			// any future id-deduplicating server.
			const bool bAllowAuthRetry    = Retry.bOrigAllowAuthRetry    && (Kind != ERetryKind::Auth);
			const bool bAllowSessionRetry = Retry.bOrigAllowSessionRetry && (Kind != ERetryKind::Session);
			if (Retry.bIsStreamable)
			{
				FireStreamableHTTPRequest(Retry.Method, Retry.Params, Retry.Promise,
					bAllowAuthRetry, bAllowSessionRetry);
			}
			else
			{
				FireSSERequest(Retry.Method, Retry.Params, Retry.Promise, bAllowAuthRetry);
			}
		}
		else
		{
			Retry.Promise->SetValue(nullptr);
		}
	}
}

// ---------------------------------------------------------------------------
// Stdio transport
// Launches Config.ExePath and speaks MCP JSON-RPC as newline-delimited JSON over its stdin/stdout.
// Same handshake as the HTTP transports; FMCPStdioProcess delivers raw stdout on its reader thread,
// framed + parsed on the game thread (OnStdioTick).
// ---------------------------------------------------------------------------

// If the child neither completes the handshake nor exits within this window, the watchdog
// fails Create() rather than leaving CreatePromise (and the child) leaked indefinitely.
static constexpr float StdioHandshakeTimeoutSeconds = 20.0f;

// Reject in-flight requests after this much stdout silence. Matches HTTP, which fails on silence too
// (HttpActivityTimeout=30s; HttpTotalTimeout is disabled, so there is no wall-clock deadline).
static constexpr float StdioInactivityTimeoutSeconds = 30.0f;

void FMCPClientToolset::StartStdioHandshake()
{
	// Assemble the command line. Args containing a space are wrapped in quotes unless already
	// quoted. This is deliberately minimal: embedded quotes/tabs are not escaped — callers that
	// need richer quoting should pre-quote the arg in settings.
	TArray<FString> QuotedArgs;
	QuotedArgs.Reserve(Config.Args.Num());
	for (const FString& Arg : Config.Args)
	{
		QuotedArgs.Add((Arg.Contains(TEXT(" ")) && !Arg.StartsWith(TEXT("\"")))
			? FString::Printf(TEXT("\"%s\""), *Arg)
			: Arg);
	}
	const FString Params = FString::Join(QuotedArgs, TEXT(" "));

	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': launching stdio MCP server: %ls %ls",
		*Config.Name, *Config.ExePath, *Params);

	StdioStreamState = MakeShared<FStdioStreamState, ESPMode::ThreadSafe>();
	TSharedPtr<FStdioStreamState, ESPMode::ThreadSafe> CapturedState = StdioStreamState;

	// Run the child in the exe's own directory so its cwd is deterministic (not the editor's).
	StdioProcess = MakeShared<FMCPStdioProcess>(Config.ExePath, Params, FPaths::GetPath(Config.ExePath));

	// OnBytes fires on the process reader thread — capture only the thread-safe queue (its atomic
	// refcount makes the captured TSharedPtr safe to touch off the game thread).
	StdioProcess->OnBytes = [CapturedState](TArray<uint8>&& Bytes)
	{
		if (CapturedState.IsValid())
		{
			CapturedState->Queue.Enqueue(MoveTemp(Bytes));
		}
	};

	// OnCompleted also fires on the reader thread; hop to the game thread before touching state.
	StdioProcess->OnCompleted = [WeakThis = AsWeak()](int32 ReturnCode)
	{
		AsyncTask(ENamedThreads::GameThread, [WeakThis, ReturnCode]()
		{
			if (TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin())
			{
				StrongThis->OnStdioCompleted(ReturnCode);
			}
		});
	};

	if (!StdioProcess->Launch())
	{
		StdioProcess.Reset();
		StdioStreamState.Reset();
		FailHandshake(TEXT("process launch"));
		return;
	}

	LastStdioActivitySeconds = FPlatformTime::Seconds(); // start the inactivity clock at launch

	// Drain stdout + dispatch JSON-RPC responses on the game thread.
	StdioTickerHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(AsShared(), &FMCPClientToolset::OnStdioTick));

	// Handshake watchdog (one-shot): see StdioHandshakeTimeoutSeconds.
	StdioTimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(AsShared(), &FMCPClientToolset::OnStdioTimeout),
		StdioHandshakeTimeoutSeconds);

	// ---- Step 1: initialize ----
	TSharedPtr<FJsonObject> InitParams = MakeShared<FJsonObject>();
	InitParams->SetStringField(TEXT("protocolVersion"), TEXT("2024-11-05"));
	InitParams->SetObjectField(TEXT("capabilities"), MakeShared<FJsonObject>());

	TSharedPtr<FJsonObject> ClientInfo = MakeShared<FJsonObject>();
	ClientInfo->SetStringField(TEXT("name"),    TEXT("UE-ToolsetRegistry"));
	ClientInfo->SetStringField(TEXT("version"), TEXT("1.0"));
	InitParams->SetObjectField(TEXT("clientInfo"), ClientInfo);

	SendStdioRequest(TEXT("initialize"), InitParams)
		.Next([WeakThis = AsWeak()](TSharedPtr<FJsonObject> InitResponse)
		{
			TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
			if (!StrongThis.IsValid())
			{
				return;
			}
			if (!InitResponse.IsValid() || InitResponse->HasField(TEXT("error")))
			{
				StrongThis->FailHandshake(TEXT("initialize"), InitResponse.IsValid() ? GetJsonRpcErrorMessage(*InitResponse).Get(FString()) : FString());
				return;
			}

			// Cache server version from result.serverInfo
			{
				const TSharedPtr<FJsonObject>* ResultObj = nullptr;
				if (InitResponse->TryGetObjectField(TEXT("result"), ResultObj) && ResultObj)
				{
					const TSharedPtr<FJsonObject>* ServerInfoObj = nullptr;
					if ((*ResultObj)->TryGetObjectField(TEXT("serverInfo"), ServerInfoObj) && ServerInfoObj)
					{
						(*ServerInfoObj)->TryGetStringField(TEXT("version"), StrongThis->ServerVersion);
					}
					// UE-387783: also capture the server's cross-tool instructions preamble (sibling of serverInfo under result).
					(*ResultObj)->TryGetStringField(TEXT("instructions"), StrongThis->ServerInstructions);
					const TSharedPtr<FJsonObject>* MetadataObj = nullptr;
					StrongThis->ServerMetadata = (*ResultObj)->TryGetObjectField(TEXT("_meta"), MetadataObj) && MetadataObj ? *MetadataObj : TSharedPtr<FJsonObject>();
				}
			}

			// ---- Step 2: notifications/initialized (fire-and-forget) ----
			StrongThis->SendStdioNotification(TEXT("notifications/initialized"));

			// ---- Step 3: tools/list ----
			StrongThis->SendStdioRequest(TEXT("tools/list"), nullptr)
				.Next([WeakThis](TSharedPtr<FJsonObject> ToolsResponse)
				{
					TSharedPtr<FMCPClientToolset> StrongThis2 = WeakThis.Pin();
					if (!StrongThis2.IsValid())
					{
						return;
					}
					TOptional<FString> ToolsListError;
					if (StrongThis2->ApplyToolsListResult(ToolsResponse, TEXT(" over stdio"), nullptr, /*bSkipInvalidTools=*/true, &ToolsListError) == INDEX_NONE)
					{
						StrongThis2->FailHandshake(TEXT("tools/list"), ToolsListError.Get(FString()));
						return;
					}

					// Handshake done — retire the one-shot watchdog (the drain ticker stays for tool calls).
					FTSTicker::GetCoreTicker().RemoveTicker(StrongThis2->StdioTimeoutHandle);

					StrongThis2->CompleteHandshake(MakeValue(StrongThis2));
				});
		});
}

TFuture<TSharedPtr<FJsonObject>> FMCPClientToolset::SendStdioRequest(
	const FString& Method, TSharedPtr<FJsonObject> Params)
{
	auto Promise = MakeShared<TPromise<TSharedPtr<FJsonObject>>>();
	TFuture<TSharedPtr<FJsonObject>> Future = Promise->GetFuture();

	if (!StdioProcess.IsValid() || !StdioProcess->IsRunning())
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': SendStdioRequest('%ls') with no running process",
			*Config.Name, *Method);
		Promise->SetValue(nullptr);
		return Future;
	}

	const int32 RequestId = NextRequestId++;

	TSharedPtr<FJsonObject> JsonRpc = MakeShared<FJsonObject>();
	JsonRpc->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	JsonRpc->SetNumberField(TEXT("id"), RequestId);
	JsonRpc->SetStringField(TEXT("method"), Method);
	if (Params.IsValid())
	{
		JsonRpc->SetObjectField(TEXT("params"), Params);
	}

	// Condensed (single-line) JSON is mandatory — the wire framing is one JSON object per line.
	FString Line;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
	FJsonSerializer::Serialize(JsonRpc.ToSharedRef(), Writer);

	// Re-arm the inactivity window on idle→waiting so a request after a quiet period gets a fresh window,
	// not a stale timestamp. Requests added mid-wait keep the existing window, so a wedged child is caught.
	if (PendingRequests.Num() == 0)
	{
		LastStdioActivitySeconds = FPlatformTime::Seconds();
	}

	PendingRequests.Add(RequestId, Promise);
	StdioProcess->Send(Line); // Send() appends the framing newline
	return Future;
}

void FMCPClientToolset::SendStdioNotification(const FString& Method)
{
	if (!StdioProcess.IsValid() || !StdioProcess->IsRunning())
	{
		return;
	}

	TSharedPtr<FJsonObject> Notif = MakeShared<FJsonObject>();
	Notif->SetStringField(TEXT("jsonrpc"), TEXT("2.0"));
	Notif->SetStringField(TEXT("method"),  Method);

	FString Line;
	TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Line);
	FJsonSerializer::Serialize(Notif.ToSharedRef(), Writer);

	StdioProcess->Send(Line); // Send() appends the framing newline
}

bool FMCPClientToolset::OnStdioTick(float /*DeltaTime*/)
{
	if (!StdioStreamState.IsValid())
	{
		return false; // process gone — stop ticking
	}

	TArray<uint8> Chunk;
	bool bReceivedBytes = false;
	while (StdioStreamState->Queue.Dequeue(Chunk))
	{
		StdioBuffer.Append(Chunk);
		bReceivedBytes = true;
	}
	if (bReceivedBytes)
	{
		LastStdioActivitySeconds = FPlatformTime::Seconds(); // any stdout = the child is alive
	}

	// One JSON-RPC message per line. Safe to split on the raw 0x0A byte (it never occurs inside a
	// multi-byte UTF-8 sequence); only complete lines are decoded. A trailing partial line is left
	// buffered until its newline arrives (or flushed on exit by OnStdioCompleted).
	int32 NewlineIdx = INDEX_NONE;
	while (StdioBuffer.Find(static_cast<uint8>('\n'), NewlineIdx))
	{
		DecodeAndHandleStdioLine(StdioBuffer.GetData(), NewlineIdx);
		StdioBuffer.RemoveAt(0, NewlineIdx + 1); // drop the line and its newline
	}

	// Inactivity watchdog: total stdout silence with requests in flight means the child is stalled for all
	// of them (one shared pipe), so reject them all — but leave the child running, so a transient stall
	// doesn't tear down a server other tools may still use. Any progress byte above keeps the clock fresh.
	if (PendingRequests.Num() > 0 &&
		FPlatformTime::Seconds() - LastStdioActivitySeconds > StdioInactivityTimeoutSeconds)
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': stdio server idle >%.0fs with %d request(s) in flight — rejecting them",
			*Config.Name, StdioInactivityTimeoutSeconds, PendingRequests.Num());
		RejectAllPendingRequests(); // rejects pending promises; child stays running
	}

	return true; // keep ticking until OnStdioCompleted / destruction clears the state
}

void FMCPClientToolset::HandleStdioLine(const FString& Line)
{
	TSharedPtr<FJsonObject> JsonResponse;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Line);
	if (!FJsonSerializer::Deserialize(Reader, JsonResponse) || !JsonResponse.IsValid())
	{
		// Non-JSON line (e.g. the server logged to stdout) — ignore.
		UE_LOGF(LogMCPClientToolset, Verbose,
			"MCPClientToolset '%ls': ignoring non-JSON stdio line", *Config.Name);
		return;
	}

	// Match responses by numeric id only (we only send numeric ids). String-id/no-id messages are
	// server-initiated requests or notifications — ignore them rather than let Atoi collide them onto id 0.
	double IdDouble = 0.0;
	if (!JsonResponse->TryGetNumberField(TEXT("id"), IdDouble))
	{
		return;
	}
	const int32 RequestId = static_cast<int32>(IdDouble);

	if (TSharedPtr<TPromise<TSharedPtr<FJsonObject>>>* PromisePtr = PendingRequests.Find(RequestId))
	{
		(*PromisePtr)->SetValue(JsonResponse);
		PendingRequests.Remove(RequestId);
	}
}

void FMCPClientToolset::DecodeAndHandleStdioLine(const uint8* Data, int32 Len)
{
	if (Len <= 0)
	{
		return; // empty line (e.g. a bare newline) — nothing to decode
	}

	TArray<uint8> LineBytes;
	LineBytes.Append(Data, Len);
	LineBytes.Add(0); // null-terminate for UTF8_TO_TCHAR

	FString JsonLine = UTF8_TO_TCHAR(reinterpret_cast<const ANSICHAR*>(LineBytes.GetData()));
	JsonLine.TrimStartAndEndInline(); // tolerate a trailing \r
	if (!JsonLine.IsEmpty())
	{
		HandleStdioLine(JsonLine);
	}
}

void FMCPClientToolset::OnStdioCompleted(int32 ReturnCode)
{
	// Always invoked on the game thread (the reader-thread callback hops via AsyncTask).
	FTSTicker::GetCoreTicker().RemoveTicker(StdioTickerHandle);
	FTSTicker::GetCoreTicker().RemoveTicker(StdioTimeoutHandle);

	// Drain anything the reader thread enqueued just before the child exited — a response
	// delivered immediately before exit may complete the handshake here.
	OnStdioTick(0.f);

	// A server may emit its final line without a trailing newline before exiting. No more bytes can
	// arrive now, so flush the buffered tail as a complete line (mid-stream we never do this).
	DecodeAndHandleStdioLine(StdioBuffer.GetData(), StdioBuffer.Num());
	StdioBuffer.Reset();

	StdioStreamState.Reset();
	// The child is gone: drop the process so any later SendStdioRequest fails fast via its IsRunning()
	// guard instead of queueing to a dead reader thread and hanging with no watchdog left to time it out.
	StdioProcess.Reset();
	RejectAllPendingRequests();

	// If the drain above didn't already resolve Create(), the child died mid-handshake.
	CompleteHandshake(MakeError(FString::Printf(
		TEXT("stdio MCP server '%s' exited (code %d) before handshake completed"),
		*Config.Name, ReturnCode)));
}

bool FMCPClientToolset::OnStdioTimeout(float /*DeltaTime*/)
{
	// One-shot watchdog. If Create() already resolved, the handshake succeeded (or failed) — nothing to do.
	if (CreatePromise.IsValid())
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': stdio handshake timed out after %.0fs",
			*Config.Name, StdioHandshakeTimeoutSeconds);
		FailHandshake(TEXT("handshake timeout")); // Self.Reset() → ~dtor kills the child + tickers
	}
	return false; // do not reschedule
}

void FMCPClientToolset::ShutdownStdio()
{
	// Cancel(true) requests a kill-tree teardown; ~FMCPStdioProcess terminates the child before joining,
	// so the join is bounded.
	FTSTicker::GetCoreTicker().RemoveTicker(StdioTickerHandle);
	FTSTicker::GetCoreTicker().RemoveTicker(StdioTimeoutHandle);
	if (StdioProcess.IsValid())
	{
		StdioProcess->Cancel(/*bInKillTree*/ true);
		StdioProcess.Reset();
	}
	StdioStreamState.Reset();
}

// ---------------------------------------------------------------------------
// OAuth 2.0 Authorization Code + PKCE
// ---------------------------------------------------------------------------

void FMCPClientToolset::StartOAuthFlow()
{
	OAuthState = EOAuthState::Discovering;

	// RFC 8414: metadata lives at {origin}/.well-known/oauth-authorization-server,
	// where origin = scheme + "://" + host (+ optional port), with no path component.
	FString Origin = Config.ServerUrl;
	{
		const int32 SchemeEnd = Origin.Find(TEXT("://"), ESearchCase::CaseSensitive);
		if (SchemeEnd != INDEX_NONE)
		{
			const int32 PathStart = Origin.Find(TEXT("/"), ESearchCase::CaseSensitive,
				ESearchDir::FromStart, SchemeEnd + 3);
			if (PathStart != INDEX_NONE)
			{
				Origin = Origin.Left(PathStart);
			}
		}
	}
	const FString DiscoveryUrl = Origin + TEXT("/.well-known/oauth-authorization-server");
	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': starting OAuth 2.0 discovery at %ls",
		*Config.Name, *DiscoveryUrl);

	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(DiscoveryUrl);
	Request->SetVerb(TEXT("GET"));

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis = AsWeak()](FHttpRequestPtr Req, FHttpResponsePtr Response, bool bSuccess)
		{
			if (TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin())
			{
				StrongThis->OnOAuthDiscoveryComplete(Req, Response, bSuccess);
			}
		});
	Request->ProcessRequest();
}

void FMCPClientToolset::OnOAuthDiscoveryComplete(
	FHttpRequestPtr /*Req*/, FHttpResponsePtr Response, bool bSuccess)
{
	if (!bSuccess || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
	{
		FailOAuth(FString::Printf(TEXT("OAuth discovery request failed for '%s'"), *Config.Name));
		return;
	}

	TSharedPtr<FJsonObject> Json;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response->GetContentAsString());
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		FailOAuth(FString::Printf(TEXT("OAuth discovery JSON parse failed for '%s'"), *Config.Name));
		return;
	}

	if (!Json->TryGetStringField(TEXT("authorization_endpoint"), OAuthAuthEndpoint) ||
		!Json->TryGetStringField(TEXT("token_endpoint"), OAuthTokenEndpoint))
	{
		FailOAuth(FString::Printf(TEXT("OAuth discovery missing endpoints for '%s'"), *Config.Name));
		return;
	}

	// Optional: RFC 7591 dynamic client registration endpoint
	Json->TryGetStringField(TEXT("registration_endpoint"), OAuthRegistrationEndpoint);

	// Load any previously-saved tokens (access token, refresh token, cached client ID).
	LoadTokensFromConfig();

	// Use the cached access token only if it has comfortable life left. If it's valid but
	// expiring soon (and we can refresh), fall through to the silent refresh below so a long
	// editor session doesn't start on a token that dies minutes later.
	const FTimespan ProactiveRefreshWindow = FTimespan::FromMinutes(ProactiveRefreshWindowMinutes);
	if (!AccessToken.IsEmpty()
		&& (RefreshToken.IsEmpty()
			|| !ShouldProactivelyRefresh(TokenExpiresAt, FDateTime::UtcNow(), ProactiveRefreshWindow)))
	{
		UE_LOGF(LogMCPClientToolset, Log,
			"MCPClientToolset '%ls': using cached OAuth access token", *Config.Name);
		OAuthState = EOAuthState::Complete;
		if (Config.Transport == FConfig::ETransport::StreamableHTTP)
			StartStreamableHTTPHandshake();
		else
			StartSSEConnection();
		return;
	}

	// Either no access token, or it's about to expire and we can refresh: attempt a silent
	// refresh before opening a browser.
	if (!RefreshToken.IsEmpty())
	{
		TryRefreshToken();
		return;
	}

	// No cached credentials - proceed with the full browser flow.
	BeginBrowserAuthFlow();
}

void FMCPClientToolset::RegisterOAuthClient()
{
	const FString RedirectUri = FString::Printf(TEXT("http://localhost:%d/callback"), OAuthLocalPort);

	TSharedPtr<FJsonObject> RegBody = MakeShared<FJsonObject>();
	RegBody->SetStringField(TEXT("client_name"), TEXT("UE-ToolsetRegistry"));
	RegBody->SetStringField(TEXT("token_endpoint_auth_method"), TEXT("none")); // public client

	TArray<TSharedPtr<FJsonValue>> RedirectUris;
	RedirectUris.Add(MakeShared<FJsonValueString>(RedirectUri));
	RegBody->SetArrayField(TEXT("redirect_uris"), RedirectUris);

	TArray<TSharedPtr<FJsonValue>> GrantTypes;
	GrantTypes.Add(MakeShared<FJsonValueString>(TEXT("authorization_code")));
	RegBody->SetArrayField(TEXT("grant_types"), GrantTypes);

	TArray<TSharedPtr<FJsonValue>> ResponseTypes;
	ResponseTypes.Add(MakeShared<FJsonValueString>(TEXT("code")));
	RegBody->SetArrayField(TEXT("response_types"), ResponseTypes);

	FString RegBodyStr;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&RegBodyStr);
	FJsonSerializer::Serialize(RegBody.ToSharedRef(), Writer);

	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': registering OAuth client at %ls",
		*Config.Name, *OAuthRegistrationEndpoint);

	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(OAuthRegistrationEndpoint);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetContentAsString(RegBodyStr);

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis = AsWeak()](FHttpRequestPtr Req, FHttpResponsePtr Response, bool bSuccess)
		{
			if (TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin())
			{
				StrongThis->OnOAuthClientRegistered(Req, Response, bSuccess);
			}
		});
	Request->ProcessRequest();
}

void FMCPClientToolset::OnOAuthClientRegistered(
	FHttpRequestPtr /*Req*/, FHttpResponsePtr Response, bool bSuccess)
{
	if (!bSuccess || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
	{
		FailOAuth(FString::Printf(TEXT("OAuth dynamic client registration failed for '%s'"), *Config.Name));
		return;
	}

	TSharedPtr<FJsonObject> Json;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response->GetContentAsString());
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		FailOAuth(FString::Printf(TEXT("OAuth registration response parse failed for '%s'"), *Config.Name));
		return;
	}

	FString NewClientId;
	if (!Json->TryGetStringField(TEXT("client_id"), NewClientId) || NewClientId.IsEmpty())
	{
		FailOAuth(FString::Printf(TEXT("OAuth registration response missing client_id for '%s'"), *Config.Name));
		return;
	}

	Config.OAuthClientId = NewClientId;
	OAuthRegisteredPort = OAuthLocalPort;
	bClientIdFromDynamicRegistration = true; // we own this client, so it may be re-registered if rejected
	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': dynamic client registration succeeded (client_id=%ls)",
		*Config.Name, *Config.OAuthClientId);

	// Persist the client ID so we skip re-registration on future editor runs.
	SaveTokensToConfig();

	LaunchOAuthBrowser();
}

void FMCPClientToolset::LaunchOAuthBrowser()
{
	// 1. Generate code_verifier: 43 random chars from [A-Za-z0-9-._~]
	static const TCHAR Charset[] =
		TEXT("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-._~");
	constexpr int32 CharsetLen = UE_ARRAY_COUNT(Charset) - 1; // exclude null terminator

	OAuthCodeVerifier.Reset();
	OAuthCodeVerifier.Reserve(43);
	for (int32 i = 0; i < 43; ++i)
	{
		OAuthCodeVerifier += Charset[FMath::RandRange(0, CharsetLen - 1)];
	}

	// 2. SHA-256(UTF-8(code_verifier))
	uint8 HashBytes[32];
	{
		FTCHARToUTF8 Utf8(*OAuthCodeVerifier);
		ComputeSHA256(reinterpret_cast<const uint8*>(Utf8.Get()), static_cast<uint32>(Utf8.Length()), HashBytes);
	}

	// 3. code_challenge = Base64URL(hash), no padding
	FString CodeChallenge;
	{
		TArray<uint8> HashArray(HashBytes, 32);
		CodeChallenge = FBase64::Encode(HashArray, EBase64Mode::UrlSafe);
		while (CodeChallenge.EndsWith(TEXT("=")))
		{
			CodeChallenge.LeftChopInline(1);
		}
	}

	// 4. state = 16 random hex chars (CSRF protection)
	OAuthCSRFState = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(16).ToLower();

	// 5. Bind GET /callback and start the listener
	// (OAuthLocalPort and OAuthRouter were set in OnOAuthDiscoveryComplete)
	OAuthRouteHandle = OAuthRouter->BindRoute(
		FHttpPath(TEXT("/callback")),
		EHttpServerRequestVerbs::VERB_GET,
		FHttpRequestHandler::CreateLambda(
			[WeakThis = AsWeak()](const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete) -> bool
			{
				if (TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin())
				{
					return StrongThis->HandleOAuthCallback(Request, OnComplete);
				}
				return false;
			}));

	FHttpServerModule::Get().StartAllListeners();
	OAuthState = EOAuthState::WaitingForCode;

	// 7. Build the authorization URL
	const FString RedirectUri = FString::Printf(TEXT("http://localhost:%d/callback"), OAuthLocalPort);
	const FString AuthUrl = BuildAuthorizeUrl(
		OAuthAuthEndpoint, Config.OAuthClientId, RedirectUri, Config.OAuthScope, OAuthCSRFState, CodeChallenge);

	// 8. Open the browser
	FPlatformProcess::LaunchURL(*AuthUrl, nullptr, nullptr);

	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': browser opened - waiting for user authorization at http://localhost:%d/callback",
		*Config.Name, OAuthLocalPort);

	// 9. Schedule a 5-minute timeout
	OAuthTimeoutHandle = FTSTicker::GetCoreTicker().AddTicker(
		FTickerDelegate::CreateSP(AsShared(), &FMCPClientToolset::OnOAuthTimeout),
		300.0f);
}

bool FMCPClientToolset::HandleOAuthCallback(
	const FHttpServerRequest& Request, const FHttpResultCallback& OnComplete)
{
	// Extract code and state from query parameters
	const FString* CodePtr  = Request.QueryParams.Find(TEXT("code"));
	const FString* StatePtr = Request.QueryParams.Find(TEXT("state"));

	if (!CodePtr || CodePtr->IsEmpty() || !StatePtr || StatePtr->IsEmpty())
	{
		TUniquePtr<FHttpServerResponse> ErrorResp =
			FHttpServerResponse::Create(FString(TEXT("Missing code or state parameter")), TEXT("text/plain"));
		ErrorResp->Code = EHttpServerResponseCodes::BadRequest;
		OnComplete(MoveTemp(ErrorResp));
		FailOAuth(FString::Printf(TEXT("OAuth callback missing parameters for '%s'"), *Config.Name));
		return true;
	}

	if (*StatePtr != OAuthCSRFState)
	{
		TUniquePtr<FHttpServerResponse> ErrorResp =
			FHttpServerResponse::Create(FString(TEXT("OAuth state mismatch")), TEXT("text/plain"));
		ErrorResp->Code = EHttpServerResponseCodes::BadRequest;
		OnComplete(MoveTemp(ErrorResp));
		FailOAuth(FString::Printf(TEXT("OAuth state mismatch for '%s'"), *Config.Name));
		return true;
	}

	// Send the success page before cleaning up
	TUniquePtr<FHttpServerResponse> SuccessResp = FHttpServerResponse::Create(
		FString(TEXT("<html><body><h1>Authorization complete</h1><p>You may close this tab.</p></body></html>")),
		TEXT("text/html"));
	OnComplete(MoveTemp(SuccessResp));

	// Clean up our route binding; leave the port registered in the module
	// so other systems' listeners on other ports are unaffected.
	if (OAuthRouter.IsValid())
	{
		if (OAuthRouteHandle.IsValid())
		{
			OAuthRouter->UnbindRoute(OAuthRouteHandle);
		}
		OAuthRouter.Reset();
	}
	FTSTicker::GetCoreTicker().RemoveTicker(OAuthTimeoutHandle);

	// Proceed with code exchange
	const FString Code = *CodePtr;
	ExchangeOAuthCode(Code);
	return true;
}

void FMCPClientToolset::ExchangeOAuthCode(const FString& Code)
{
	OAuthState = EOAuthState::Exchanging;

	const FString RedirectUri = FString::Printf(TEXT("http://localhost:%d/callback"), OAuthLocalPort);

	const FString PostBody = FString::Printf(
		TEXT("grant_type=authorization_code&code=%s&redirect_uri=%s&client_id=%s&code_verifier=%s"),
		*FPlatformHttp::UrlEncode(Code),
		*FPlatformHttp::UrlEncode(RedirectUri),
		*FPlatformHttp::UrlEncode(Config.OAuthClientId),
		*FPlatformHttp::UrlEncode(OAuthCodeVerifier));

	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(OAuthTokenEndpoint);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/x-www-form-urlencoded"));
	Request->SetContentAsString(PostBody);

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis = AsWeak()](FHttpRequestPtr Req, FHttpResponsePtr Response, bool bSuccess)
		{
			if (TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin())
			{
				StrongThis->OnOAuthTokenExchangeComplete(Req, Response, bSuccess);
			}
		});
	Request->ProcessRequest();
}

void FMCPClientToolset::OnOAuthTokenExchangeComplete(
	FHttpRequestPtr /*Req*/, FHttpResponsePtr Response, bool bSuccess)
{
	if (!bSuccess || !Response.IsValid() || !EHttpResponseCodes::IsOk(Response->GetResponseCode()))
	{
		FailOAuth(FString::Printf(TEXT("OAuth token exchange failed for '%s'"), *Config.Name));
		return;
	}

	TSharedPtr<FJsonObject> Json;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Response->GetContentAsString());
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		FailOAuth(FString::Printf(TEXT("OAuth token JSON parse failed for '%s'"), *Config.Name));
		return;
	}

	FString NewAccessToken;
	if (!Json->TryGetStringField(TEXT("access_token"), NewAccessToken) || NewAccessToken.IsEmpty())
	{
		FailOAuth(FString::Printf(TEXT("OAuth response missing access_token for '%s'"), *Config.Name));
		return;
	}

	AccessToken = NewAccessToken.TrimStartAndEnd();
	OAuthState  = EOAuthState::Complete;

	FString NewRefreshToken;
	if (Json->TryGetStringField(TEXT("refresh_token"), NewRefreshToken) && !NewRefreshToken.IsEmpty())
	{
		RefreshToken = NewRefreshToken.TrimStartAndEnd();
	}

	int32 ExpiresIn = 0;
	if (Json->TryGetNumberField(TEXT("expires_in"), ExpiresIn) && ExpiresIn > 0)
	{
		// Subtract 60s as a buffer so we refresh slightly before the token actually expires.
		TokenExpiresAt = FDateTime::UtcNow() + FTimespan::FromSeconds(ExpiresIn - 60);
	}

	SaveTokensToConfig();

	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': OAuth token obtained", *Config.Name);

	// Proceed with the MCP handshake now that we have a valid token
	if (Config.Transport == FConfig::ETransport::StreamableHTTP)
	{
		StartStreamableHTTPHandshake();
	}
	else
	{
		StartSSEConnection();
	}
}

bool FMCPClientToolset::OnOAuthTimeout(float /*DeltaTime*/)
{
	FailOAuth(FString::Printf(TEXT("OAuth authorization timed out for '%s'"), *Config.Name));
	return false; // do not reschedule
}

void FMCPClientToolset::AllocateOAuthPort()
{
	OAuthLocalPort = 0;
	OAuthRouter.Reset();
	FHttpServerModule::Get().StartAllListeners();

	if (UseFixedOAuthPort(Config.OAuthCallbackPort))
	{
		// Fixed port: bind exactly the allowlisted port. Leave OAuthLocalPort == 0 on failure so
		// BeginBrowserAuthFlow's existing port check surfaces a legible error.
		const TSharedPtr<IHttpRouter> Router = FHttpServerModule::Get().GetHttpRouter(Config.OAuthCallbackPort, true);
		if (Router.IsValid())
		{
			OAuthRouter    = Router;
			OAuthLocalPort = Config.OAuthCallbackPort;
		}

		return;
	}

	for (int32 Port = 49152; Port <= 49162; ++Port)
	{
		const TSharedPtr<IHttpRouter> Router = FHttpServerModule::Get().GetHttpRouter(Port, true);
		if (Router.IsValid())
		{
			OAuthRouter    = Router;
			OAuthLocalPort = Port;
			return;
		}
	}
}

// ---------------------------------------------------------------------------
// OAuth token persistence
// ---------------------------------------------------------------------------

FString FMCPClientToolset::GetOAuthConfigSection(const FString& ServerName)
{
	FString Sanitized = ServerName;
	for (TCHAR& Ch : Sanitized)
	{
		if (!FChar::IsAlnum(Ch))
		{
			Ch = TEXT('_');
		}
	}
	return TEXT("MCPClientToolset_OAuth_") + Sanitized;
}

void FMCPClientToolset::SaveTokensToConfig()
{
	if (!GConfig)
	{
		return;
	}
	const FString Section = GetOAuthConfigSection(Config.Name);
	const TArray<uint8> Key = LoadOrCreateOAuthTokenKey();

	// Always write every field so stale values from a previous session are overwritten.
	GConfig->SetString(*Section, TEXT("ClientId"),     *Config.OAuthClientId,      GEditorPerProjectIni);
	GConfig->SetInt(*Section, TEXT("RegisteredCallbackPort"), bClientIdFromDynamicRegistration ? OAuthRegisteredPort : 0, GEditorPerProjectIni);
	GConfig->SetString(*Section, TEXT("AccessToken"),  *EncryptTokenForStorage(AccessToken,  Key), GEditorPerProjectIni);
	GConfig->SetString(*Section, TEXT("RefreshToken"), *EncryptTokenForStorage(RefreshToken, Key), GEditorPerProjectIni);
	GConfig->SetString(*Section, TEXT("ExpiresAt"),    *TokenExpiresAt.ToString(), GEditorPerProjectIni);
	GConfig->Flush(false, GEditorPerProjectIni);
}

void FMCPClientToolset::LoadTokensFromConfig()
{
	if (!GConfig)
	{
		return;
	}
	const FString Section = GetOAuthConfigSection(Config.Name);
	const TArray<uint8> Key = LoadOrCreateOAuthTokenKey();

	// Load the dynamically-registered client ID if none was provided in the settings. A client ID
	// restored from cache is one we registered before, so flag it re-registerable: unlike a
	// user-configured ID, we may discard and re-mint it when the gateway later rejects it.
	if (Config.OAuthClientId.IsEmpty())
	{
		FString CachedClientId;
		GConfig->GetString(*Section, TEXT("ClientId"), CachedClientId, GEditorPerProjectIni);
		Config.OAuthClientId = CachedClientId;
		bClientIdFromDynamicRegistration = !CachedClientId.IsEmpty();
		OAuthRegisteredPort = 0;
		GConfig->GetInt(*Section, TEXT("RegisteredCallbackPort"), OAuthRegisteredPort, GEditorPerProjectIni);
	}

	// A stored blob that fails to decrypt may be plaintext residue from a pre-encryption
	// build; remove it so secrets don't linger in the INI.
	auto LoadEncrypted = [&Section, &Key](const TCHAR* FieldName, FString& OutValue)
	{
		FString Stored;
		if (!GConfig->GetString(*Section, FieldName, Stored, GEditorPerProjectIni) || Stored.IsEmpty())
		{
			OutValue.Reset();
			return;
		}
		OutValue = DecryptTokenFromStorage(Stored, Key);
		if (OutValue.IsEmpty())
		{
			GConfig->RemoveKey(*Section, FieldName, GEditorPerProjectIni);
		}
	};

	FString StoredAccessToken;
	LoadEncrypted(TEXT("AccessToken"),  StoredAccessToken);
	LoadEncrypted(TEXT("RefreshToken"), RefreshToken);

	FString ExpiresAtStr;
	if (GConfig->GetString(*Section, TEXT("ExpiresAt"), ExpiresAtStr, GEditorPerProjectIni))
	{
		FDateTime::Parse(ExpiresAtStr, TokenExpiresAt);
	}

	// Only restore the access token if it hasn't expired.
	if (!StoredAccessToken.IsEmpty() && FDateTime::UtcNow() < TokenExpiresAt)
	{
		AccessToken = StoredAccessToken;
	}
}

// ---------------------------------------------------------------------------
// OAuth silent token refresh
// ---------------------------------------------------------------------------

void FMCPClientToolset::TryRefreshToken()
{
	// Startup silent refresh: continue the normal handshake on success, fall back to a full browser
	// auth on failure. Shares the POST + token parsing with the mid-session refresh path.
	IssueRefreshTokenRequest([this](bool bRefreshed)
	{
		if (bRefreshed)
		{
			UE_LOGF(LogMCPClientToolset, Log,
				"MCPClientToolset '%ls': OAuth token refreshed silently", *Config.Name);
			if (Config.Transport == FConfig::ETransport::StreamableHTTP)
			{
				StartStreamableHTTPHandshake();
			}
			else
			{
				StartSSEConnection();
			}
		}
		else
		{
			FallBackToBrowserAuth();
		}
	});
}

void FMCPClientToolset::FallBackToBrowserAuth()
{
	// The cached refresh token is unusable - clear it and start a fresh browser-based auth.
	RefreshToken.Reset();
	SaveTokensToConfig();

	BeginBrowserAuthFlow();
}

void FMCPClientToolset::ResetOAuthClientForPortChange()
{
	if (bClientIdFromDynamicRegistration && OAuthRegisteredPort != OAuthLocalPort)
	{
		Config.OAuthClientId.Reset();
		bClientIdFromDynamicRegistration = false;
		OAuthRegisteredPort = 0;
		SaveTokensToConfig();
	}
}

void FMCPClientToolset::BeginBrowserAuthFlow()
{
	AllocateOAuthPort();
	if (OAuthLocalPort == 0)
	{
		FailOAuth(TEXT("No available local port for OAuth callback listener"));
		return;
	}

	ResetOAuthClientForPortChange();

	// If no client ID was configured, attempt dynamic registration (RFC 7591). A missing registration
	// endpoint with no client ID is unrecoverable.
	if (Config.OAuthClientId.IsEmpty())
	{
		if (!OAuthRegistrationEndpoint.IsEmpty())
		{
			RegisterOAuthClient();
		}
		else
		{
			FailOAuth(FString::Printf(
				TEXT("OAuth client ID not set and server '%s' does not advertise a registration endpoint"),
				*Config.Name));
		}
		return;
	}

	// We hold a client ID. If we minted it via dynamic registration (so we may re-mint it) and the
	// server still advertises a registration endpoint, validate it before opening the browser: a gateway
	// that has forgotten/expired the registration would otherwise show the user an "unknown client_id"
	// page and fire no callback, leaving us blind to the failure. A user-configured client ID is trusted
	// as-is and never re-registered.
	if (bClientIdFromDynamicRegistration && !OAuthRegistrationEndpoint.IsEmpty())
	{
		ValidateClientThenBrowser();
	}
	else
	{
		LaunchOAuthBrowser();
	}
}

void FMCPClientToolset::ValidateClientThenBrowser()
{
	// Throwaway PKCE + state: the gateway checks client_id before it ever inspects these, so a
	// placeholder challenge is enough to learn whether the client is still accepted. The real values are
	// minted fresh in LaunchOAuthBrowser, so nothing here can leak into the actual authorization, and no
	// code is ever exchanged from this probe.
	const FString RedirectUri  = FString::Printf(TEXT("http://localhost:%d/callback"), OAuthLocalPort);
	const FString ProbeState   = FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(16).ToLower();
	// A syntactically valid 43-char base64url code_challenge placeholder.
	const FString ProbeChallenge = TEXT("0000000000000000000000000000000000000000000");
	const FString ProbeUrl = BuildAuthorizeUrl(
		OAuthAuthEndpoint, Config.OAuthClientId, RedirectUri, Config.OAuthScope, ProbeState, ProbeChallenge);

	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': validating cached OAuth client before redirect", *Config.Name);

	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(ProbeUrl);
	Request->SetVerb(TEXT("GET"));

	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis = AsWeak()](FHttpRequestPtr Req, FHttpResponsePtr Response, bool bSuccess)
		{
			if (TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin())
			{
				StrongThis->OnClientValidationComplete(Req, Response, bSuccess);
			}
		});
	Request->ProcessRequest();
}

void FMCPClientToolset::OnClientValidationComplete(
	FHttpRequestPtr /*Req*/, FHttpResponsePtr Response, bool bSuccess)
{
	const int32   ResponseCode = Response.IsValid() ? Response->GetResponseCode()      : 0;
	const FString Body         = Response.IsValid() ? Response->GetContentAsString()   : FString();

	if (bSuccess && IsClientRejectedByProbe(Body))
	{
		// The gateway has forgotten our dynamically-registered client. Discard it and re-register so the
		// browser is handed a live client_id. RegisterOAuthClient launches the browser on success and
		// fails the flow if registration itself fails.
		UE_LOGF(LogMCPClientToolset, Log,
			"MCPClientToolset '%ls': cached OAuth client rejected by gateway (HTTP %d) - re-registering",
			*Config.Name, ResponseCode);
		Config.OAuthClientId.Reset();
		bClientIdFromDynamicRegistration = false; // RegisterOAuthClient re-sets it on success
		RegisterOAuthClient();
		return;
	}

	// Alive, or the probe was inconclusive (network error / unrecognized body): fail safe to the cached
	// client and proceed. An undetected-dead client is no worse than the pre-validation behaviour.
	LaunchOAuthBrowser();
}

void FMCPClientToolset::IssueRefreshTokenRequest(TFunction<void(bool bRefreshed)> OnComplete)
{
	// Shared refresh_token grant POST for both the startup (TryRefreshToken) and mid-session
	// (BeginTokenRefreshIfNeeded) paths. On completion the new tokens are parsed and persisted
	// (on success) before OnComplete runs - callers only decide what to do next.
	UE_LOGF(LogMCPClientToolset, Log,
		"MCPClientToolset '%ls': requesting OAuth token refresh", *Config.Name);

	const FString Body = FString::Printf(
		TEXT("grant_type=refresh_token&refresh_token=%s&client_id=%s"),
		*FPlatformHttp::UrlEncode(RefreshToken),
		*FPlatformHttp::UrlEncode(Config.OAuthClientId));

	TSharedPtr<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(OAuthTokenEndpoint);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/x-www-form-urlencoded"));
	Request->SetContentAsString(Body);

	const TSharedRef<bool> Completed = MakeShared<bool>(false);
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis = AsWeak(), OnComplete, Completed]
		(FHttpRequestPtr /*Req*/, FHttpResponsePtr Response, bool bSuccess)
		{
			if (*Completed)
			{
				return;
			}
			*Completed = true;
			TSharedPtr<FMCPClientToolset> StrongThis = WeakThis.Pin();
			if (!StrongThis.IsValid())
			{
				return;
			}
			// 'this' inside OnComplete is valid - we only invoke it after a successful Pin.
			const bool bRefreshed = StrongThis->ApplyRefreshedTokens(Response, bSuccess);
			OnComplete(bRefreshed);
		});

	if (!Request->ProcessRequest() && !*Completed)
	{
		*Completed = true;
		OnComplete(false);
	}
}

bool FMCPClientToolset::ApplyRefreshedTokens(FHttpResponsePtr Response, bool bSuccess)
{
	const int32 ResponseCode = Response.IsValid() ? Response->GetResponseCode() : 0;
	if (!bSuccess || !Response.IsValid() || !EHttpResponseCodes::IsOk(ResponseCode))
	{
		// 5xx / network failures are transient (worth a later retry); 4xx usually means the grant
		// is gone. Log the code so ops can tell the two apart.
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': token refresh HTTP failure (success=%d code=%d)",
			*Config.Name, bSuccess ? 1 : 0, ResponseCode);
		return false;
	}

	const FString Body = Response->GetContentAsString();
	TSharedPtr<FJsonObject> Json;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Body);
	if (!FJsonSerializer::Deserialize(Reader, Json) || !Json.IsValid())
	{
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': token refresh response was not valid JSON (%d bytes)",
			*Config.Name, Body.Len());
		return false;
	}

	FString NewAccessToken;
	if (!Json->TryGetStringField(TEXT("access_token"), NewAccessToken) || NewAccessToken.IsEmpty())
	{
		// OAuth error responses carry "error" / "error_description" (RFC 6749 §5.2). Surface them so
		// a revoked grant ("invalid_grant" - user must re-auth) is distinguishable from a server bug.
		FString OAuthError;
		FString OAuthErrorDesc;
		Json->TryGetStringField(TEXT("error"), OAuthError);
		Json->TryGetStringField(TEXT("error_description"), OAuthErrorDesc);
		UE_LOGF(LogMCPClientToolset, Warning,
			"MCPClientToolset '%ls': token refresh returned no access_token (error='%ls' desc='%ls')",
			*Config.Name, *OAuthError, *OAuthErrorDesc);
		return false;
	}

	AccessToken = NewAccessToken.TrimStartAndEnd();
	OAuthState  = EOAuthState::Complete;

	FString NewRefreshToken;
	if (Json->TryGetStringField(TEXT("refresh_token"), NewRefreshToken) && !NewRefreshToken.IsEmpty())
	{
		RefreshToken = NewRefreshToken.TrimStartAndEnd();
	}

	int32 ExpiresIn = 0;
	if (Json->TryGetNumberField(TEXT("expires_in"), ExpiresIn) && ExpiresIn > 0)
	{
		TokenExpiresAt = FDateTime::UtcNow()
			+ FTimespan::FromSeconds(ExpiresIn - TokenExpirySkewSeconds);
	}
	else
	{
		// RFC 6749 allows omitting expires_in on a refresh. Don't persist the stale prior value
		// (it's usually already in the past) - that would make LoadTokensFromConfig discard this
		// perfectly-good token on the next launch. Assume the spec-default ~1h instead.
		TokenExpiresAt = FDateTime::UtcNow() + FTimespan::FromHours(1.0);
	}

	SaveTokensToConfig();
	return true;
}

void FMCPClientToolset::FailOAuth(const FString& Reason)
{
	UE_LOGF(LogMCPClientToolset, Warning,
		"MCPClientToolset: OAuth failed - %ls", *Reason);

	FTSTicker::GetCoreTicker().RemoveTicker(OAuthTimeoutHandle);

	if (OAuthRouter.IsValid())
	{
		if (OAuthRouteHandle.IsValid())
		{
			OAuthRouter->UnbindRoute(OAuthRouteHandle);
		}
		OAuthRouter.Reset();
	}

	OAuthState = EOAuthState::Idle;

	CompleteHandshake(MakeError(Reason));
}

} // namespace UE::ToolsetRegistry
