// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include <atomic>
#include <cstdint>

/**
 * Single producer (browser AudioWorkletProcessor "ue-capture"), single consumer (AudioCaptureWasmWorker).
 * Lock-free SPSC ring buffer backed directly by Wasm shared linear memory (SharedArrayBuffer):
 * the JS AudioWorklet views State as Int32Array(Buffer, StateOffset, StateWordCount) using Atomics
 * and writes interleaved float PCM directly into Samples (Float32Array).
 */
struct FWasmCaptureBuffer
{
	static constexpr uint32_t Capacity = 16384;
	static constexpr uint32_t MaxChannels = 2;
	static constexpr uint32_t StateWordCount = 8;

	static constexpr uint32_t StateReadIndex = 0;
	static constexpr uint32_t StateWriteIndex = 1;
	static constexpr uint32_t StateOverflows = 2;
	static constexpr uint32_t StateRunState = 3;       // 0: paused, 1: capturing, 2: stop requested, 3: stopped
	static constexpr uint32_t StateNumChannels = 4;    // 1 or 2
	static constexpr uint32_t StateContextRunning = 5; // 1 when AudioContext.state === 'running'
	static constexpr uint32_t StateSampleRate = 6;     // AudioContext sample rate
	static constexpr uint32_t StateGeneration = 7;     // active stream generation id

	alignas(16) std::atomic<int32_t> State[StateWordCount];
	alignas(16) float Samples[Capacity * MaxChannels] = {};

	FWasmCaptureBuffer()
	{
		for (uint32_t Index = 0; Index < StateWordCount; ++Index)
		{
			State[Index].store(0, std::memory_order_relaxed);
		}
		State[StateNumChannels].store(1, std::memory_order_relaxed);
		State[StateSampleRate].store(48000, std::memory_order_relaxed);
	}

	uint32_t Available() const
	{
		const uint32_t Write = static_cast<uint32_t>(State[StateWriteIndex].load(std::memory_order_acquire));
		const uint32_t Read = static_cast<uint32_t>(State[StateReadIndex].load(std::memory_order_acquire));
		return Write - Read;
	}

	bool TakeOverflow()
	{
		return State[StateOverflows].exchange(0, std::memory_order_acq_rel) > 0;
	}

	void SetRunState(int32_t NewState)
	{
		State[StateRunState].store(NewState, std::memory_order_release);
	}

	int32_t GetRunState() const
	{
		return State[StateRunState].load(std::memory_order_acquire);
	}

	void SetContextRunning(bool bRunning)
	{
		State[StateContextRunning].store(bRunning ? 1 : 0, std::memory_order_release);
	}

	void SetNumChannels(uint32_t InChannels)
	{
		const uint32_t Clamped = (InChannels >= 1 && InChannels <= MaxChannels) ? InChannels : 1;
		State[StateNumChannels].store(static_cast<int32_t>(Clamped), std::memory_order_release);
	}

	void SetSampleRate(uint32_t InSampleRate)
	{
		State[StateSampleRate].store(static_cast<int32_t>(InSampleRate), std::memory_order_release);
	}

	void SetGeneration(int32_t InGeneration)
	{
		State[StateGeneration].store(InGeneration, std::memory_order_release);
	}

	/** Prepares ring indices and metadata for a freshly opened stream generation. */
	void ResetForGeneration(int32_t InGeneration, uint32_t InChannels, uint32_t InSampleRate)
	{
		State[StateRunState].store(0, std::memory_order_release);
		State[StateGeneration].store(InGeneration, std::memory_order_release);
		State[StateReadIndex].store(0, std::memory_order_release);
		State[StateWriteIndex].store(0, std::memory_order_release);
		State[StateOverflows].store(0, std::memory_order_release);
		SetNumChannels(InChannels);
		if (InSampleRate > 0)
		{
			SetSampleRate(InSampleRate);
		}
	}

	/** Consumer only (UE capture worker). Copies up to MaxFrames interleaved float frames. */
	uint32_t PopInterleaved(float* OutInterleaved, uint32_t MaxFrames, uint32_t DstChannels)
	{
		if (!OutInterleaved || MaxFrames == 0)
		{
			return 0;
		}

		const uint32_t Write = static_cast<uint32_t>(State[StateWriteIndex].load(std::memory_order_acquire));
		const uint32_t Read = static_cast<uint32_t>(State[StateReadIndex].load(std::memory_order_relaxed));
		uint32_t Count = Write - Read;
		if (Count > MaxFrames)
		{
			Count = MaxFrames;
		}
		if (Count == 0)
		{
			return 0;
		}

		constexpr uint32_t Mask = Capacity - 1;
		const uint32_t Channels = (DstChannels >= 1 && DstChannels <= MaxChannels) ? DstChannels : 1;
		for (uint32_t I = 0; I < Count; ++I)
		{
			const uint32_t Slot = ((Read + I) & Mask) * MaxChannels;
			if (Channels == 1)
			{
				OutInterleaved[I] = Samples[Slot];
			}
			else
			{
				OutInterleaved[I * 2] = Samples[Slot];
				OutInterleaved[I * 2 + 1] = Samples[Slot + 1];
			}
		}

		State[StateReadIndex].store(static_cast<int32_t>(Read + Count), std::memory_order_release);
		return Count;
	}

	/** Consumer only: discards unread queued frames and resets overflow counter. */
	void FlushConsumer()
	{
		const int32_t Write = State[StateWriteIndex].load(std::memory_order_acquire);
		State[StateReadIndex].store(Write, std::memory_order_release);
		State[StateOverflows].store(0, std::memory_order_release);
	}
};

static_assert((FWasmCaptureBuffer::Capacity & (FWasmCaptureBuffer::Capacity - 1)) == 0, "FWasmCaptureBuffer::Capacity must be a power of two");
static_assert(sizeof(std::atomic<int32_t>) == sizeof(int32_t) && alignof(std::atomic<int32_t>) == alignof(int32_t) && std::atomic<int32_t>::is_always_lock_free, "FWasmCaptureBuffer::State must match JS Int32Array Atomics layout");
