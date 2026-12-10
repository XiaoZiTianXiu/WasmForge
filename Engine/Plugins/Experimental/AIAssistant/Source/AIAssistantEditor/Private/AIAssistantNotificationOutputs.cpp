// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AIAssistantNotificationOutputs.h"

#include "Editor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "HAL/PlatformApplicationMisc.h"
#include "HAL/PlatformMisc.h"
#include "Widgets/SWindow.h"


namespace UE::AIAssistant
{
	namespace
	{
		class FEditorNotificationOutputs : public INotificationOutputs
		{
		public:
			virtual bool IsEditorForeground() const override
			{
				return FPlatformApplicationMisc::IsThisApplicationForeground();
			}

			virtual void DrawAttentionToEditor() override
			{
				if (!FSlateApplication::IsInitialized())
				{
					return;
				}
				const TSharedPtr<SWindow> RootWindow = FGlobalTabmanager::Get()->GetRootWindow();
				if (RootWindow.IsValid())
				{
					RootWindow->DrawAttention(
						FWindowDrawAttentionParameters(EWindowDrawAttentionRequestType::UntilActivated));
				}
			}

			virtual void SetTaskbarBadgeCount(int32 Count) override
			{
				FPlatformMisc::SetBadgeCount(Count);
			}

			virtual void PlayNotificationSound(const FSoftObjectPath& SoundAsset) override
			{
				if (GEditor != nullptr)
				{
					GEditor->PlayEditorSound(SoundAsset.ToString());
				}
			}
		};
	}

	TUniquePtr<INotificationOutputs> MakeEditorNotificationOutputs()
	{
		return MakeUnique<FEditorNotificationOutputs>();
	}
}
