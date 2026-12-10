// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "EventLoop/EventLoopIOManagerNull.h"
#include "EventLoop/IEventLoop.h"
#include "EventLoop/IEventLoopIOManager.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/Timespan.h"
#include "Templates/Function.h"

#include <emscripten/threading.h>

#include <atomic>
#include <limits.h>

namespace UE::Wasm
{
	/**
	 * A word in wasm memory that one thread sleeps on until another thread, or JavaScript on the browser's main thread, raises
	 * bits in it. Waking never blocks, so the browser's main thread can wake a pthread from a fetch() or WebSocket callback.
	 *
	 * From JavaScript, with Address from GetAddressForJs():
	 *   var Word = new Int32Array(HEAP8.buffer, Address, 1); Atomics.or(Word, 0, Bits); Atomics.notify(Word, 0);
	 * (the view is made at each wake: HEAP8.buffer changes when the memory grows)
	 */
	class FWakeWord
	{
	public:
		/** Raises Bits and wakes the waiting thread. Any thread */
		void Wake(uint32 Bits)
		{
			Word.fetch_or(int32(Bits));
			emscripten_futex_wake(&Word, INT_MAX);
		}

		/**
		 * Waits up to Milliseconds until a bit is raised, then takes every raised bit (0: none). Never waits on the browser's main
		 * thread, which cannot block
		 */
		uint32 Wait(double Milliseconds)
		{
			if (Milliseconds > 0.0 && !emscripten_is_main_browser_thread())
			{
				// Returns at once when a bit is already raised: the wait starts only while the word is still 0
				emscripten_futex_wait(&Word, 0, Milliseconds);
			}
			return uint32(Word.exchange(0));
		}

		/** The word's address for JavaScript (a double, as every pointer handed to JavaScript here: it holds a wasm64 address) */
		double GetAddressForJs() const
		{
			return double(UPTRINT(&Word));
		}

	private:
		alignas(4) std::atomic<int32> Word{ 0 };
		static_assert(sizeof(std::atomic<int32>) == 4 && std::atomic<int32>::is_always_lock_free, "JavaScript changes the word with Atomics on an Int32Array");
	};

	/**
	 * An event loop's I/O on the web platform, for a thread whose work comes from JavaScript on the browser's main thread (there
	 * are no sockets to wait on). Use it as TEventLoop<FWakeWordIOManager>: the loop sleeps on a FWakeWord until its next timer, a
	 * task posted from another thread (Notify), or a wake from JavaScript, and then calls OnWake with the bits JavaScript raised.
	 * It replaces sleeping in fixed steps, not the loop's own timers: a loop with a periodic timer still wakes for it, and how much
	 * work a wake does is up to OnWake.
	 */
	class FWakeWordIOManager final : public UE::EventLoop::IIOManager
	{
	public:
		using FIOAccess = UE::EventLoop::FIOAccessNull;

		/** The bit Notify raises; JavaScript raises any of the others */
		static constexpr uint32 NotifyBit = 1u << 30;

		/** The longest single wait (the loop's timers and wakes end it sooner) */
		static constexpr double MaxWaitMilliseconds = 1000.0;

		struct FParams
		{
			/** The word to sleep on; it must outlive the event loop */
			FWakeWord* WakeWord = nullptr;
			/** Runs on the loop's thread after a wake from JavaScript, with the bits it raised */
			TUniqueFunction<void(uint32 Bits)> OnWake;
		};

		FWakeWordIOManager(UE::EventLoop::IEventLoop& EventLoop, FParams&& InParams)
			: Params(MoveTemp(InParams))
		{
		}

		virtual ~FWakeWordIOManager() = default;

		virtual bool Init() override
		{
			return Params.WakeWord != nullptr;
		}

		virtual void Shutdown() override
		{
		}

		virtual void Notify() override
		{
			Params.WakeWord->Wake(NotifyBit);
		}

		virtual void Poll(FTimespan WaitTime) override
		{
			const double Milliseconds = FMath::Clamp(WaitTime.GetTotalMilliseconds(), 0.0, MaxWaitMilliseconds);
			const uint32 Bits = Params.WakeWord->Wait(Milliseconds) & ~NotifyBit;
			if (Bits != 0 && Params.OnWake)
			{
				Params.OnWake(Bits);
			}
		}

		FIOAccess& GetIOAccess()
		{
			return IOAccess;
		}

	private:
		FIOAccess IOAccess;
		FParams Params;
	};
}
