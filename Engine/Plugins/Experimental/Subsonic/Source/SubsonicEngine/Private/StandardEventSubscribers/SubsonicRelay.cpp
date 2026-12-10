// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "StandardEventSubscribers/SubsonicRelay.h"

#include "AudioMixerDevice.h"
#include "SubsonicGenerator.h"

namespace UE::Subsonic
{
	void FSubsonicRelay::EnqueueCommand(FRelayCommand&& Cmd)
	{
		FScopeLock ScopeLock(&CommandLock);
		PendingCommands.Add(MoveTemp(Cmd));
	}

	void FSubsonicRelay::Tick(Audio::FMixerDevice& MixerDevice)
	{
		TArray<FRelayCommand> Commands;
		{
			FScopeLock ScopeLock(&CommandLock);
			Commands = MoveTemp(PendingCommands);
			// PendingCommands is now empty after move
		}

		if (Commands.IsEmpty())
		{
			return;
		}

		MixerDevice.AudioRenderThreadCommand([Cmds = MoveTemp(Commands)]()
		{
			for (const FRelayCommand& Cmd : Cmds)
			{
				if (!Cmd.Target)
				{
					continue;
				}

				switch (Cmd.Type)
				{
					case FRelayCommand::EType::SetParameters:
					{
						if (Cmd.Payload.IsValid())
						{
							Cmd.Target->ApplyParameters(*Cmd.Payload);
						}
					}
					break;

					case FRelayCommand::EType::Play:
					{
						Cmd.Target->Play();
					}
					break;

					case FRelayCommand::EType::Stop:
					{
						Cmd.Target->Stop();
					}
					break;
				}
			}
		});
	}
} // namespace UE::Subsonic
