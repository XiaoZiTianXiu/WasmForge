// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Containers/BitArray.h"
#include "RHIDefinitions.h"

#if RHI_RAYTRACING

// Whether to run logic to detect stale handle (only intended for debugging)
#ifndef UE_RAYTRACING_VALIDATE_GROUP_REFERENCES
	#define UE_RAYTRACING_VALIDATE_GROUP_REFERENCES DO_CHECK
#endif

#if UE_RAYTRACING_VALIDATE_GROUP_REFERENCES && !DO_CHECK
	#error UE_RAYTRACING_VALIDATE_GROUP_REFERENCES requires DO_CHECK - the checks it feeds compile out otherwise.
#endif

class IRayTracingGeometryManager;
class FRayTracingScene;

namespace RayTracing
{
	struct FGeometryGroupReferenceMask;

	struct FGeometryManagerHandle
	{
		FGeometryManagerHandle()
		{
		}

		bool IsNull() const
		{
			return Internal == UINT32_MAX;
		}

		inline friend uint32 GetTypeHash(const FGeometryManagerHandle& Handle)
		{
			return Handle.Internal;
		}

	protected:
		FGeometryManagerHandle(uint32 InInternal)
			: Internal(InInternal)
		{
		}

		friend bool operator==(const FGeometryManagerHandle&, const FGeometryManagerHandle&) = default;

		uint32 Internal = UINT32_MAX;

	private:
		static constexpr uint32 IndexNumBits = 22;
		static constexpr uint32 IndexMask = (1u << IndexNumBits) - 1;
		static constexpr uint32 VersionMask = (1u << (32 - IndexNumBits)) - 1;

		uint32 GetIndex() const
		{
			return Internal & IndexMask;
		}

		uint32 GetVersion() const
		{
			return Internal >> IndexNumBits;
		}

		static uint32 Pack(uint32 Version, uint32 Index)
		{
			check(Version <= VersionMask && Index < IndexMask);
			return (Version << IndexNumBits) | (Index & IndexMask);
		}

		static uint32 GetNextVersion(uint32 Version)
		{
			return (Version + 1) & VersionMask;
		}

		friend class ::IRayTracingGeometryManager;
		friend struct FGeometryGroupReferenceMask;
	};

	struct FGeometryHandle : public FGeometryManagerHandle
	{
		FGeometryHandle()
			: FGeometryManagerHandle()
		{
		}

		friend bool operator==(const FGeometryHandle&, const FGeometryHandle&) = default;
		bool operator==(const FGeometryManagerHandle&) const = delete;

	private:
		FGeometryHandle(uint32 InInternal)
			: FGeometryManagerHandle(InInternal)
		{
		}

		friend class ::IRayTracingGeometryManager;
		friend class ::FRayTracingScene;
	};

	struct FGeometryGroupHandle : public FGeometryManagerHandle
	{
		FGeometryGroupHandle()
			: FGeometryManagerHandle()
		{
		}

		friend bool operator==(const FGeometryGroupHandle&, const FGeometryGroupHandle&) = default;
		bool operator==(const FGeometryManagerHandle&) const = delete;

	private:
		FGeometryGroupHandle(uint32 InInternal)
			: FGeometryManagerHandle(InInternal)
		{
		}

		friend class ::IRayTracingGeometryManager;
	};

	struct FBuildRequestHandle : public FGeometryManagerHandle
	{
		FBuildRequestHandle()
			: FGeometryManagerHandle()
		{
		}

		friend bool operator==(const FBuildRequestHandle&, const FBuildRequestHandle&) = default;
		bool operator==(const FGeometryManagerHandle&) const = delete;

	private:
		FBuildRequestHandle(uint32 InInternal)
			: FGeometryManagerHandle(InInternal)
		{
		}

		friend class ::IRayTracingGeometryManager;
	};

	struct FGeometryGroupReferenceMask
	{
		void Add(FGeometryGroupHandle Handle)
		{
			if (Handle.IsNull())
			{
				// A null handle has no index, and its bit pattern would reserve the entire index range.
				return;
			}

			const int32 Index = int32(Handle.GetIndex());

			if (!Bits.IsValidIndex(Index))
			{
				GrowToFit(Index);
			}

#if UE_RAYTRACING_VALIDATE_GROUP_REFERENCES
			ReferencedHandles.Add(Handle);
#endif

			Bits[Index] = true;
		}

		void Remove(FGeometryGroupHandle Handle)
		{
			if (Handle.IsNull())
			{
				return;
			}

			const int32 Index = int32(Handle.GetIndex());

			if (Bits.IsValidIndex(Index))
			{
				// Note that the corresponding handles are deliberately left behind in ReferencedHandles.
				Bits[Index] = false;
			}
		}

		bool Contains(FGeometryGroupHandle Handle) const
		{
			if (Handle.IsNull())
			{
				return false;
			}

			const int32 Index = int32(Handle.GetIndex());
			return Bits.IsValidIndex(Index) && Bits[Index];
		}

		void Append(const FGeometryGroupReferenceMask& Other)
		{
			Bits.CombineWithBitwiseOR(Other.Bits, EBitwiseOperatorFlags::MaxSize);

#if UE_RAYTRACING_VALIDATE_GROUP_REFERENCES
			ReferencedHandles.Append(Other.ReferencedHandles);
#endif
		}

		// Clears every reference but keeps the allocation, so a per-frame reset costs a memset.
		void Reset()
		{
			Bits.SetRange(0, Bits.Num(), false);

#if UE_RAYTRACING_VALIDATE_GROUP_REFERENCES
			ReferencedHandles.Reset();
#endif
		}

		bool HasAnyReference() const
		{
			return Bits.Find(true) != INDEX_NONE;
		}

#if UE_RAYTRACING_VALIDATE_GROUP_REFERENCES
		// The distinct handles this mask was built from.
		const TSet<FGeometryGroupHandle>& GetReferencedHandles() const
		{
			return ReferencedHandles;
		}
#endif

		UE_INTERNAL const TBitArray<>& GetBitArray() const
		{
			return Bits;
		}

	private:

		void GrowToFit(int32 MaxIndex)
		{
			const int32 NumEntries = int32(FMath::RoundUpToPowerOfTwo(uint32(MaxIndex) + 1));

			Bits.SetNum(NumEntries, false);
		}

		TBitArray<> Bits;

#if UE_RAYTRACING_VALIDATE_GROUP_REFERENCES
		TSet<FGeometryGroupHandle> ReferencedHandles;
#endif
	};
}

#endif // RHI_RAYTRACING
