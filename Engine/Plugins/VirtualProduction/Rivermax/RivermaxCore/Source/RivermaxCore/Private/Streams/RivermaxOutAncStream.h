// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RivermaxOutStream.h"

#include "Async/Future.h"
#include "Containers/SpscQueue.h"
#include "HAL/Runnable.h"
#include "RivermaxWrapper.h"
#include "RivermaxOutputFrame.h"
#include "RivermaxTypes.h"
#include "RTPHeader.h"


class FEvent;
class IRivermaxCoreModule;

namespace UE::RivermaxCore::Private
{
	using UE::RivermaxCore::FRivermaxOutputOptions;

	/** Generic ANC. */
	class FRivermaxOutputStreamAnc : public FRivermaxOutStream
	{
	public:
		FRivermaxOutputStreamAnc(const TArray<char>& SDPDescription);

	public:

		//~ Begin IRivermaxOutputStream interface
		virtual bool PushFrame(TSharedPtr<IRivermaxOutputInfo> FrameInfo) override;
		virtual bool ReserveFrame(uint64 FrameCounter) const override;
		//~ End IRivermaxOutputStream interface

	protected:

		//~ Begin FRivermaxOutStream interface. Refer to the parent class for more information.
		virtual bool IsFrameAvailableToSend();
		virtual bool InitializeStreamMemoryConfig();
		virtual bool CopyFrameData(const TSharedPtr<FRivermaxOutputFrame>& SourceFrame, uint8* DestinationBase);
		virtual bool SetupFrameManagement();
		virtual void CleanupFrameManagement() override;
		virtual void CompleteCurrentFrame(bool bReleaseFrame) override;
		virtual void SetupRTPHeadersForChunk() override;
		virtual void LogStreamDescriptionOnCreation() const override;
		virtual TSharedPtr<FRivermaxOutputFrame> GetNextFrameToSend(bool bWait = false);
		//~ End FRivermaxOutStream interface

	private:

		/** Pending ANC payload, paired with NextFrameToSend. Guarded by ReservedFramesCS. */
		TSharedPtr<FRivermaxOutputInfoAnc> FrameInfoToSend;

		/** Next frame to send. Guarded by ReservedFramesCS. */
		TSharedPtr<FRivermaxOutputFrame> NextFrameToSend;

		/** Payload of the frame GetNextFrameToSend() handed out, consumed with it. Only touched by the output thread. */
		TSharedPtr<FRivermaxOutputInfoAnc> CurrentFrameInfoToSend;
	};

	/** Ancillary Timecode. */
	class FRivermaxOutputStreamAncTimecode : public FRivermaxOutputStreamAnc
	{
	public:
		FRivermaxOutputStreamAncTimecode(const TArray<char>& SDPDescription);
	public:

		//~ Begin IRivermaxOutputStream interface
		virtual bool PushFrame(TSharedPtr<IRivermaxOutputInfo> FrameInfo) override;
		//~ End IRivermaxOutputStream interface
	};
}


