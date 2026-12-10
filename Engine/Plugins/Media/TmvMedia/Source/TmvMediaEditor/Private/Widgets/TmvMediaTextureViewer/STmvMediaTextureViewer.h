// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Templates/SharedPointer.h"
#include "Types/SlateEnums.h"
#include "UObject/NameTypes.h"
#include "UObject/WeakObjectPtr.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SCompoundWidget.h"

class STmvMediaMipPyramid;
class STmvMediaResidencyPane;
class UMediaTexture;
template <typename OptionType> class SComboBox;

/**
 * Every mip of a media texture at the same time and, below them, the tile residency of the virtualized mip buffers
 * TMV decodes into.
 */
class STmvMediaTextureViewer : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(STmvMediaTextureViewer) {}
	SLATE_END_ARGS()

	static const FLazyName TabId;

	void Construct(const FArguments& InArgs);

	UMediaTexture* GetMediaTexture() const;
	void SetMediaTexture(UMediaTexture* InMediaTexture);

private:
	static FText GetTextureLabel(const UMediaTexture* InTexture);

	void RefreshAvailableTextures();
	TSharedRef<SWidget> OnGenerateTextureRow(TWeakObjectPtr<UMediaTexture> InTexture) const;
	void OnTextureSelectionChanged(TWeakObjectPtr<UMediaTexture> InTexture, ESelectInfo::Type InSelectInfo);

	EActiveTimerReturnType OnRefreshTimer(double InCurrentTime, float InDeltaTime);

	/** Weak, so a transient texture such as a media plate's isn't kept alive. */
	TWeakObjectPtr<UMediaTexture> MediaTexture;

	TSharedPtr<SComboBox<TWeakObjectPtr<UMediaTexture>>> TextureCombo;
	TArray<TWeakObjectPtr<UMediaTexture>> AvailableTextures;
	TSharedPtr<STmvMediaMipPyramid> MipPyramid;
	TSharedPtr<STmvMediaResidencyPane> ResidencyPane;

	/** The residency capture briefly takes the lock decode threads assign slots under, so it runs at UI rate. */
	static constexpr float RefreshPeriod = 0.1f;
};
