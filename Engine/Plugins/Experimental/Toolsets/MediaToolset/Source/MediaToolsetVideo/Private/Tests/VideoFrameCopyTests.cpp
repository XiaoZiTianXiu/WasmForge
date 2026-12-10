// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#include "HAL/UnrealMemory.h"
#include "ImageCore.h"
#include "Math/Color.h"
#include "Math/IntPoint.h"
#include "MediaToolsetVideo/VideoFrameReader.h"
#include "Misc/ScopeExit.h"

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
THIRD_PARTY_INCLUDES_START
#include <mfapi.h>
#include <mfidl.h>
THIRD_PARTY_INCLUDES_END
#include "Windows/HideWindowsPlatformTypes.h"
#include "Microsoft/COMPointer.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

#if MEDIATOOLSET_WITH_MEDIA_FOUNDATION
namespace UE::MediaToolsetVideo::Tests
{
	// Hide IMF2DBuffer2 to exercise the packed fallback on current Windows versions.
	class FLegacyBuffer final : public IMFMediaBuffer, public IMF2DBuffer
	{
	public:
		FLegacyBuffer(IMFMediaBuffer* InBuffer, bool bInFailLength)
			: Buffer(InBuffer), bFailLength(bInFailLength)
		{
			Buffer2D.FromQueryInterface(IID_IMF2DBuffer, Buffer);
		}

		STDMETHODIMP QueryInterface(REFIID Id, void** OutObject) override
		{
			*OutObject = nullptr;
			if (Id == IID_IUnknown || Id == IID_IMFMediaBuffer)
			{
				*OutObject = static_cast<IMFMediaBuffer*>(this);
			}
			else if (Id == IID_IMF2DBuffer)
			{
				*OutObject = static_cast<IMF2DBuffer*>(this);
			}
			if (!*OutObject)
			{
				return E_NOINTERFACE;
			}
			AddRef();
			return S_OK;
		}

		STDMETHODIMP_(ULONG) AddRef() override
		{
			return ++References;
		}

		STDMETHODIMP_(ULONG) Release() override
		{
			const ULONG Remaining = --References;
			if (Remaining == 0)
			{
				delete this;
			}
			return Remaining;
		}

		STDMETHODIMP Lock(BYTE** Bytes, DWORD* MaximumLength, DWORD* CurrentLength) override
		{
			return Buffer->Lock(Bytes, MaximumLength, CurrentLength);
		}

		STDMETHODIMP Unlock() override
		{
			return Buffer->Unlock();
		}

		STDMETHODIMP GetCurrentLength(DWORD* Length) override
		{
			return Buffer->GetCurrentLength(Length);
		}

		STDMETHODIMP SetCurrentLength(DWORD Length) override
		{
			return Buffer->SetCurrentLength(Length);
		}

		STDMETHODIMP GetMaxLength(DWORD* Length) override
		{
			return Buffer->GetMaxLength(Length);
		}

		STDMETHODIMP Lock2D(BYTE** Scanline, LONG* Pitch) override
		{
			const HRESULT Result = Buffer2D->Lock2D(Scanline, Pitch);
			if (SUCCEEDED(Result))
			{
				++Locks;
			}
			return Result;
		}

		STDMETHODIMP Unlock2D() override
		{
			--Locks;
			return Buffer2D->Unlock2D();
		}

		STDMETHODIMP GetScanline0AndPitch(BYTE** Scanline, LONG* Pitch) override
		{
			return Buffer2D->GetScanline0AndPitch(Scanline, Pitch);
		}

		STDMETHODIMP IsContiguousFormat(BOOL* IsContiguous) override
		{
			return Buffer2D->IsContiguousFormat(IsContiguous);
		}

		STDMETHODIMP GetContiguousLength(DWORD* Length) override
		{
			return bFailLength ? E_FAIL : Buffer2D->GetContiguousLength(Length);
		}

		STDMETHODIMP ContiguousCopyTo(BYTE* Destination, DWORD Length) override
		{
			return Buffer2D->ContiguousCopyTo(Destination, Length);
		}

		STDMETHODIMP ContiguousCopyFrom(const BYTE* Source, DWORD Length) override
		{
			return Buffer2D->ContiguousCopyFrom(Source, Length);
		}

		int32 Locks = 0;

	private:
		ULONG References = 0;
		TComPtr<IMFMediaBuffer> Buffer;
		TComPtr<IMF2DBuffer> Buffer2D;
		bool bFailLength;
	};
}
#endif

BEGIN_DEFINE_SPEC(FVideoFrameCopySpec, "AIAssistant.Toolsets.MediaToolset.FrameCopy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProgramContext | EAutomationTestFlags::ProductFilter)
END_DEFINE_SPEC(FVideoFrameCopySpec)

void FVideoFrameCopySpec::Define()
{
#if !MEDIATOOLSET_WITH_MEDIA_FOUNDATION
	It("Skips Media Foundation buffer tests on non-Windows hosts.", [this]()
	{
		AddInfo(TEXT("Skipped: buffer-copy tests require Windows Media Foundation."));
	});
#else
	for (bool bBottomUp : {false, true})
	{
		for (bool bLegacy : {false, true})
		{
			It(FString::Printf(TEXT("Copies %s %s buffers without flipping rows."), bLegacy ? TEXT("legacy") : TEXT("bounded"), bBottomUp ? TEXT("bottom-up") : TEXT("top-down")), [this, bBottomUp, bLegacy]()
			{
				FString MediaFoundationError;
				if (!UE::MediaToolsetVideo::IsMediaFoundationInstalled(MediaFoundationError))
				{
					AddInfo(MediaFoundationError);
					return;
				}
				if (!TestTrue(TEXT("MF startup"), SUCCEEDED(MFStartup(MF_VERSION))))
				{
					return;
				}
				ON_SCOPE_EXIT
				{
					MFShutdown();
				};
				TComPtr<IMFMediaBuffer> Buffer;
				if (!TestTrue(TEXT("2D buffer"), SUCCEEDED(MFCreate2DMediaBuffer(2, 2, MFVideoFormat_RGB32.Data1, bBottomUp, &Buffer))))
				{
					return;
				}
				TComPtr<IMF2DBuffer> Buffer2D;
				Buffer2D.FromQueryInterface(IID_IMF2DBuffer, Buffer);
				BYTE* Scanline = nullptr;
				LONG Pitch = 0;
				if (!TestTrue(TEXT("Lock"), SUCCEEDED(Buffer2D->Lock2D(&Scanline, &Pitch))))
				{
					return;
				}
				const FColor Top = FColor::Red;
				const FColor Bottom = FColor::Blue;
				FMemory::Memcpy(Scanline, &Top, sizeof(Top));
				FMemory::Memcpy(Scanline + Pitch, &Bottom, sizeof(Bottom));
				TestTrue(TEXT("Unlock"), SUCCEEDED(Buffer2D->Unlock2D()));
				if (bLegacy)
				{
					Buffer = new UE::MediaToolsetVideo::Tests::FLegacyBuffer(Buffer, false);
				}
				TComPtr<IMFSample> Sample;
				if (!TestTrue(TEXT("Sample"), SUCCEEDED(MFCreateSample(&Sample))))
				{
					return;
				}
				TestTrue(TEXT("Sample buffer"), SUCCEEDED(Sample->AddBuffer(Buffer)));
				FImage Image;
				FString Error;
				if (TestTrue(TEXT("Copy"), UE::MediaToolsetVideo::CopyVideoSampleForTesting(*Sample, FIntPoint(2, 2), Pitch, Image, Error)))
				{
					TestEqual(TEXT("Top row"), Image.AsBGRA8()[0], Top);
					TestEqual(TEXT("Bottom row"), Image.AsBGRA8()[2], Bottom);
				}
				else
				{
					AddError(Error);
				}
			});
		}
	}

	It("Fails closed on short buffers and failed legacy length queries, releasing every lock.", [this]()
	{
		FString MediaFoundationError;
		if (!UE::MediaToolsetVideo::IsMediaFoundationInstalled(MediaFoundationError))
		{
			AddInfo(MediaFoundationError);
			return;
		}
		if (!TestTrue(TEXT("MF startup"), SUCCEEDED(MFStartup(MF_VERSION))))
		{
			return;
		}
		ON_SCOPE_EXIT
		{
			MFShutdown();
		};
		for (bool bLegacy : {false, true})
		{
			TComPtr<IMFMediaBuffer> Buffer;
			if (!TestTrue(TEXT("Buffer"), SUCCEEDED(MFCreate2DMediaBuffer(2, 2, MFVideoFormat_RGB32.Data1, false, &Buffer))))
			{
				return;
			}
			TComPtr<IMF2DBuffer> Buffer2D;
			Buffer2D.FromQueryInterface(IID_IMF2DBuffer, Buffer);
			UE::MediaToolsetVideo::Tests::FLegacyBuffer* Legacy = nullptr;
			if (bLegacy)
			{
				Legacy = new UE::MediaToolsetVideo::Tests::FLegacyBuffer(Buffer, true);
				Buffer = Legacy;
			}
			TComPtr<IMFSample> Sample;
			if (!TestTrue(TEXT("Sample"), SUCCEEDED(MFCreateSample(&Sample))))
			{
				return;
			}
			TestTrue(TEXT("Sample buffer"), SUCCEEDED(Sample->AddBuffer(Buffer)));
			FImage Image;
			FString Error;
			TestFalse(TEXT("Unsafe copy rejected"), UE::MediaToolsetVideo::CopyVideoSampleForTesting(*Sample, FIntPoint(2, bLegacy ? 2 : 100), 8, Image, Error));
			TestFalse(TEXT("Error supplied"), Error.IsEmpty());
			if (Legacy)
			{
				TestEqual(TEXT("Legacy lock balanced"), Legacy->Locks, 0);
			}
			BYTE* Scanline = nullptr;
			LONG Pitch = 0;
			if (TestTrue(TEXT("Buffer remains lockable"), SUCCEEDED(Buffer2D->Lock2D(&Scanline, &Pitch))))
			{
				Buffer2D->Unlock2D();
			}
		}
	});

	for (bool bBottomUp : {false, true})
	{
		It(FString::Printf(TEXT("Crops %s buffers to the display aperture."), bBottomUp ? TEXT("bottom-up") : TEXT("top-down")), [this, bBottomUp]()
		{
			FString MediaFoundationError;
			if (!UE::MediaToolsetVideo::IsMediaFoundationInstalled(MediaFoundationError))
			{
				AddInfo(MediaFoundationError);
				return;
			}
			if (!TestTrue(TEXT("MF startup"), SUCCEEDED(MFStartup(MF_VERSION))))
			{
				return;
			}
			ON_SCOPE_EXIT
			{
				MFShutdown();
			};
			// A 4x6 frame whose displayed part is the 2x3 at (1, 2), as a decoder pads a frame to whole macroblocks.
			const FIntPoint FrameSize(4, 6);
			const auto MakePixel = [](int32 X, int32 Y)
			{
				return FColor(static_cast<uint8>(X * 40), static_cast<uint8>(Y * 40), 200, 255);
			};
			TComPtr<IMFMediaBuffer> Buffer;
			if (!TestTrue(TEXT("2D buffer"), SUCCEEDED(MFCreate2DMediaBuffer(FrameSize.X, FrameSize.Y, MFVideoFormat_RGB32.Data1, bBottomUp, &Buffer))))
			{
				return;
			}
			TComPtr<IMF2DBuffer> Buffer2D;
			Buffer2D.FromQueryInterface(IID_IMF2DBuffer, Buffer);
			BYTE* Scanline = nullptr;
			LONG Pitch = 0;
			if (!TestTrue(TEXT("Lock"), SUCCEEDED(Buffer2D->Lock2D(&Scanline, &Pitch))))
			{
				return;
			}
			for (int32 Y = 0; Y < FrameSize.Y; ++Y)
			{
				for (int32 X = 0; X < FrameSize.X; ++X)
				{
					const FColor Pixel = MakePixel(X, Y);
					FMemory::Memcpy(Scanline + static_cast<int64>(Y) * Pitch + X * 4, &Pixel, sizeof(Pixel));
				}
			}
			TestTrue(TEXT("Unlock"), SUCCEEDED(Buffer2D->Unlock2D()));
			TComPtr<IMFSample> Sample;
			if (!TestTrue(TEXT("Sample"), SUCCEEDED(MFCreateSample(&Sample))))
			{
				return;
			}
			TestTrue(TEXT("Sample buffer"), SUCCEEDED(Sample->AddBuffer(Buffer)));

			const FIntPoint ApertureOffset(1, 2);
			const FIntPoint ApertureSize(2, 3);
			FImage Image;
			FString Error;
			if (!TestTrue(TEXT("Copy"), UE::MediaToolsetVideo::CopyVideoSampleForTesting(*Sample, FrameSize, Pitch, ApertureOffset, ApertureSize, Image, Error)))
			{
				AddError(Error);
				return;
			}
			if (TestEqual(TEXT("The image is the aperture's size"), FIntPoint(Image.SizeX, Image.SizeY), ApertureSize))
			{
				for (int32 Y = 0; Y < ApertureSize.Y; ++Y)
				{
					for (int32 X = 0; X < ApertureSize.X; ++X)
					{
						TestEqual(FString::Printf(TEXT("Pixel (%d, %d)"), X, Y), Image.AsBGRA8()[Y * ApertureSize.X + X], MakePixel(X + ApertureOffset.X, Y + ApertureOffset.Y));
					}
				}
			}
			TestFalse(TEXT("An aperture reaching outside the frame is rejected"),
				UE::MediaToolsetVideo::CopyVideoSampleForTesting(*Sample, FrameSize, Pitch, FIntPoint(3, 2), ApertureSize, Image, Error));
		});
	}

	It("Reads the minimum display aperture within the frame.", [this]()
	{
		FString MediaFoundationError;
		if (!UE::MediaToolsetVideo::IsMediaFoundationInstalled(MediaFoundationError))
		{
			AddInfo(MediaFoundationError);
			return;
		}
		if (!TestTrue(TEXT("MF startup"), SUCCEEDED(MFStartup(MF_VERSION))))
		{
			return;
		}
		ON_SCOPE_EXIT
		{
			MFShutdown();
		};
		TComPtr<IMFMediaType> Type;
		if (!TestTrue(TEXT("Media type"), SUCCEEDED(MFCreateMediaType(&Type))))
		{
			return;
		}
		const FIntPoint FrameSize(640, 432);
		FIntPoint Offset;
		FIntPoint Size;
		TestFalse(TEXT("No aperture attribute reads as none"), UE::MediaToolsetVideo::GetMinimumDisplayApertureForTesting(*Type, FrameSize, Offset, Size));

		MFVideoArea Area = {};
		Area.OffsetY.value = 2;
		Area.OffsetY.fract = 0x8000;
		Area.Area.cx = 640;
		Area.Area.cy = 420;
		TestTrue(TEXT("Set the aperture"), SUCCEEDED(Type->SetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<const UINT8*>(&Area), sizeof(Area))));
		if (TestTrue(TEXT("The aperture reads"), UE::MediaToolsetVideo::GetMinimumDisplayApertureForTesting(*Type, FrameSize, Offset, Size)))
		{
			TestEqual(TEXT("The fixed-point offset 2.5 rounds to 3"), Offset, FIntPoint(0, 3));
			TestEqual(TEXT("Size"), Size, FIntPoint(640, 420));
		}

		Area.Area.cy = 431;
		TestTrue(TEXT("Set an oversized aperture"), SUCCEEDED(Type->SetBlob(MF_MT_MINIMUM_DISPLAY_APERTURE, reinterpret_cast<const UINT8*>(&Area), sizeof(Area))));
		TestFalse(TEXT("An aperture reaching past the frame is ignored"), UE::MediaToolsetVideo::GetMinimumDisplayApertureForTesting(*Type, FrameSize, Offset, Size));
	});
#endif
}

#endif
