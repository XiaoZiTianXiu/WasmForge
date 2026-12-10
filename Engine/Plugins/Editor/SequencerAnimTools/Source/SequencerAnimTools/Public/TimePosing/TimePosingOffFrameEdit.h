// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "Misc/FrameNumber.h"
#include "Templates/SharedPointer.h"
#include "Templates/UniquePtr.h"

class FScopedTransaction;
class ISequencer;

namespace UE::AIE::TimePosing
{
	/**
	 * Opt-in scope for viewport interactions that key at frames other than the playhead (motion trail
	 * keys, ghosts). Wrap the whole edit, passing the frames it will key in focused local time.
	 *
	 * While Time Posing is active on InSequencer, the scope pauses Time Posing's live spreading. For a single
	 * distinct edit frame it also snapshots every tracked section there and opens a transaction; on destruction
	 * it spreads the committed key deltas at that frame using the window as drawn. Edits spanning more than one
	 * distinct frame are keyed without spreading or a transaction. Cancel() ends the scope without spreading.
	 * A no-op when Time Posing is inactive.
	 */
	class SEQUENCERANIMTOOLS_API FTimePosingOffFrameEditScope : public FNoncopyable
	{
	public:
		FTimePosingOffFrameEditScope(const TSharedPtr<ISequencer>& InSequencer, TConstArrayView<FFrameNumber> InEditFrames);
		~FTimePosingOffFrameEditScope();

		/** End the scope now without spreading; keys already written stay, in the open transaction. */
		void Cancel();

	private:
		TWeakPtr<ISequencer> WeakSequencer;
		TUniquePtr<FScopedTransaction> Transaction;
		/** Interactor off-frame generation this scope began in. */
		uint32 Generation = 0;
		bool bBegun = false;
	};
}
