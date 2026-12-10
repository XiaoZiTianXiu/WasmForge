// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	DistanceFieldMipPackCodec.h

	The packed form of one mesh distance field mip, and its exact inverse.

	A cooked mip (FSparseDistanceFieldMip's bytes: a uint32 indirection table over the mip's cells, then 8x8x8 uint8
	bricks sampled on voxel corners) is pure derived data with structure the container's Oodle cannot see:
	  * the builder numbers bricks in cell order (MeshDistanceFieldUtilities.cpp), so the table is a function of which
	    cells hold a brick: one bit per cell;
	  * a brick's x=0, y=0 and z=0 planes are its lower neighbours' x=7, y=7 and z=7 planes (bricks overlap by one
	    voxel), so with that neighbour present they are copies;
	  * the field is smooth, so every other voxel is predicted and only the residual (mod 256) is stored: from its causal
	    neighbours in the brick (the predictive modes), or, for a heightfield's field (terrain), from a line per voxel
	    column whose parameters the encoder derives from the field itself (the column mode).
	The cooker writes the packed form when r.DistanceFields.PackedMips is on; the runtime restores the exact bytes
	(Decode) before anything reads them. Integer arithmetic only: the cooker's encoder (editor, precise floating point)
	and the game's decoder (/fp:fast) compute every prediction bit for bit alike. No engine types: the file compiles on
	its own (C++17 and the C library), so a standalone test can exercise the codec outside the engine.

	Packed layout (little-endian):
	  Header (HeaderBytes = 28): Magic "DFPK", Version, Mode, 2 reserved bytes, SizeX, SizeY, SizeZ (uint16 each),
	    a reserved uint16, NumBricks, FaceBytes, SideBytes (uint32 each).
	  Occupancy: one bit per cell (LSB first, cells in the indirection table's order).
	  Side: SideBytes of mode data (the column mode's parameters; none for the predictive modes).
	  Face residuals: for each brick in order, its face voxels (x, y or z = 0) that are not copies, in raster order.
	  Interior residuals: InteriorBytes (7*7*7) per brick, the voxels with x, y, z >= 1, in raster order (the column
	    mode: column by column, y then x, each column bottom to top).
	A packed mip is always smaller than the raw mip (Encode keeps a mip raw otherwise), so the two are told apart by size
	as well as by the magic: a raw mip has exactly RawBytes(Shape) bytes, and its first uint32 is 0 or 0xFFFFFFFF.
=============================================================================*/

#pragma once

#include <stdint.h>
#include <string.h>

// The predictive modes' interiors decode 8 bricks at a time with SSE2 where it exists (x64), else brick by brick; both
// paths compute the same function (a test can check them against DecodeReference, the portable one in a build that
// defines DISTANCEFIELDMIPPACK_SSE2 as 0).
#ifndef DISTANCEFIELDMIPPACK_SSE2
#if defined(__SSE2__) || defined(_M_X64) || defined(_M_AMD64)
#define DISTANCEFIELDMIPPACK_SSE2 1
#else
#define DISTANCEFIELDMIPPACK_SSE2 0
#endif
#endif
#if DISTANCEFIELDMIPPACK_SSE2
#include <emmintrin.h>
#endif

namespace DistanceFieldMipPackCodec
{
	inline constexpr uint32_t Magic = 0x4B504644u;		// the bytes 'D' 'F' 'P' 'K'
	inline constexpr uint8_t Version = 1;				// the packed layout (Decode reads exactly this version)
	inline constexpr uint32_t EncoderRevision = 1;		// bumped when Encode's choices change (the cook's class schema)
	inline constexpr uint32_t HeaderBytes = 28;
	inline constexpr uint32_t InvalidBrick = 0xFFFFFFFFu;
	inline constexpr uint32_t BrickBytes = 512;
	inline constexpr uint32_t InteriorBytes = 343;
	inline constexpr uint32_t MaxDimension = 1024;		// DistanceField::MaxIndirectionDimension

	// How the voxels that are not copies are predicted. The predictive modes use neighbours already decoded in the same
	// brick (a = x-1, b = y-1, c = z-1, ab = (x-1, y-1), and so on); the column mode uses only the side data.
	enum EMode : uint8_t
	{
		ModeX = 0,			// a
		ModeXZ = 1,			// a + c - ac (2-D Lorenzo in x, z)
		ModeXY = 2,			// a + b - ab
		ModeYZ = 3,			// b + c - bc
		ModeLorenzo = 4,	// a + b + c - ab - ac - bc + abc (3-D Lorenzo)
		ModeAverage = 5,	// floor((2a + 2b + 2c - ab - ac - bc + 1) / 3): the mean of the three 2-D Lorenzo values
		ModeMedian = 6,		// the median of the three 2-D Lorenzo values
		ModeColumn = 7,		// per voxel column (x, y of the mip's voxel grid) a folded line in z: see PredictColumn
		ModeCount = 8
	};

	struct FMipShape
	{
		uint32_t SizeX = 0;
		uint32_t SizeY = 0;
		uint32_t SizeZ = 0;
		uint32_t NumBricks = 0;
	};

	inline uint64_t NumCells(const FMipShape& S) { return uint64_t(S.SizeX) * S.SizeY * S.SizeZ; }
	inline uint64_t RawBytes(const FMipShape& S) { return NumCells(S) * 4 + uint64_t(S.NumBricks) * BrickBytes; }
	inline uint64_t BitmapBytes(const FMipShape& S) { return (NumCells(S) + 7) / 8; }

	namespace Private
	{
		inline uint32_t ReadU32(const uint8_t* P) { uint32_t V; memcpy(&V, P, 4); return V; }
		inline uint16_t ReadU16(const uint8_t* P) { uint16_t V; memcpy(&V, P, 2); return V; }
		inline void WriteU32(uint8_t* P, uint32_t V) { memcpy(P, &V, 4); }
		inline void WriteU16(uint8_t* P, uint16_t V) { memcpy(P, &V, 2); }

		inline bool ShapeIsValid(const FMipShape& S)
		{
			return S.SizeX >= 1 && S.SizeY >= 1 && S.SizeZ >= 1 && S.SizeX <= MaxDimension && S.SizeY <= MaxDimension
				&& S.SizeZ <= MaxDimension && uint64_t(S.NumBricks) <= NumCells(S);
		}

		inline int Clamp255(int V) { return V < 0 ? 0 : (V > 255 ? 255 : V); }

		inline int Median3(int A, int B, int C)
		{
			const int Lo = A < B ? A : B;
			const int Hi = A < B ? B : A;
			return C < Lo ? Lo : (C > Hi ? Hi : C);
		}

		// floor(T / 3) for T in [-1536, 2047], without division or a signed shift: (T + 1536) is in [0, 3583] and
		// (N * 43691) >> 17 == N / 3 for every N below 131072.
		inline int FloorDiv3(int T) { return int((uint32_t(T + 1536) * 43691u) >> 17) - 512; }

		// Interior voxel (x, y, z >= 1: every neighbour exists). The result is clamped to 0..255.
		template <int Mode>
		inline int PredictInterior(int A, int B, int C, int AB, int AC, int BC, int ABC)
		{
			int P;
			if constexpr (Mode == ModeX) { P = A; }
			else if constexpr (Mode == ModeXZ) { P = A + C - AC; }
			else if constexpr (Mode == ModeXY) { P = A + B - AB; }
			else if constexpr (Mode == ModeYZ) { P = B + C - BC; }
			else if constexpr (Mode == ModeLorenzo) { P = A + B + C - AB - AC - BC + ABC; }
			else if constexpr (Mode == ModeAverage) { P = FloorDiv3(2 * A + 2 * B + 2 * C - AB - AC - BC + 1); }
			else { P = Median3(A + B - AB, A + C - AC, B + C - BC); }
			(void)A; (void)B; (void)C; (void)AB; (void)AC; (void)BC; (void)ABC;
			return Clamp255(P);
		}

		// A face voxel of a predictive mode that is not a copy (its lower neighbour brick is absent): the 2-D Lorenzo value
		// of the axes it has, then 1-D, then mid-grey.
		inline int PredictFace(const uint8_t* Brick, int X, int Y, int Z)
		{
			const int I = Z * 64 + Y * 8 + X;
			int P;
			if (Z == 0)
			{
				if (X > 0 && Y > 0) { P = Brick[I - 1] + Brick[I - 8] - Brick[I - 9]; }
				else if (X > 0) { P = Brick[I - 1]; }
				else if (Y > 0) { P = Brick[I - 8]; }
				else { P = 128; }
			}
			else if (Y == 0)
			{
				P = X > 0 ? Brick[I - 1] + Brick[I - 64] - Brick[I - 65] : Brick[I - 64];
			}
			else
			{
				P = Brick[I - 8] + Brick[I - 64] - Brick[I - 72];	// X == 0
			}
			return Clamp255(P);
		}

		// The precisions keep the slope's error over a column below a level; 10 and 7 fractional bits coded heightfield
		// fields smaller than 12 and 8.
		inline constexpr int ColumnSlopeBits = 10;		// fractional bits of a column's slope A
		inline constexpr int ColumnHeightBits = 7;		// fractional bits of a column's height H
		inline constexpr int ColumnShift = ColumnSlopeBits + ColumnHeightBits;

		// The column mode's interior residuals are stored column by column inside a brick (y, then x, then z), so a
		// column's misses sit together (smaller on heightfield fields than raster order).
		inline int ColumnInteriorIndex(int X, int Y, int Z) { return (Y - 1) * 49 + (X - 1) * 7 + (Z - 1); }

		// The column mode's parameters of one voxel column: the fold index F, the slope A (levels per z voxel, with
		// ColumnSlopeBits fractional bits) and the height H (z voxels, ColumnHeightBits fractional bits) where the unfolded
		// line u crosses 128.
		struct FColumn
		{
			int32_t F = 0;
			int32_t A = 0;
			int32_t H = 0;
		};

		// The column mode's prediction at voxel height Z: the line u = 128 + A (Z - H), mirrored about 128 below the fold
		// (a heightfield's field is the signed distance above the surface, negative just below it, and positive again
		// where too few of the builder's sign rays reach the surface: the fold), clamped to 0..255.
		inline int PredictColumn(const FColumn& C, int32_t Z)
		{
			const int64_t T = int64_t(C.A) * ((int64_t(Z) << ColumnHeightBits) - C.H);
			const int64_t U = 128 + ((T + (int64_t(1) << (ColumnShift - 1))) >> ColumnShift);
			const int64_t V = Z < C.F ? 256 - U : U;
			return V < 0 ? 0 : (V > 255 ? 255 : int(V));
		}

#if DISTANCEFIELDMIPPACK_SSE2
		inline __m128i Load8(const uint8_t* P) { return _mm_loadl_epi64(reinterpret_cast<const __m128i*>(P)); }
		inline void Store8(uint8_t* P, __m128i V) { _mm_storel_epi64(reinterpret_cast<__m128i*>(P), V); }

		// Rows[k] + Offset (8 bytes each, k = 0..7) to 8 vectors of 8 bytes at Out (vector j holds byte j of every row).
		inline void Transpose8x8(const uint8_t* const* Rows, uint64_t Offset, uint8_t* Out)
		{
			const __m128i A0 = _mm_unpacklo_epi8(Load8(Rows[0] + Offset), Load8(Rows[1] + Offset));
			const __m128i A1 = _mm_unpacklo_epi8(Load8(Rows[2] + Offset), Load8(Rows[3] + Offset));
			const __m128i A2 = _mm_unpacklo_epi8(Load8(Rows[4] + Offset), Load8(Rows[5] + Offset));
			const __m128i A3 = _mm_unpacklo_epi8(Load8(Rows[6] + Offset), Load8(Rows[7] + Offset));
			const __m128i B0 = _mm_unpacklo_epi16(A0, A1);
			const __m128i B1 = _mm_unpackhi_epi16(A0, A1);
			const __m128i B2 = _mm_unpacklo_epi16(A2, A3);
			const __m128i B3 = _mm_unpackhi_epi16(A2, A3);
			const __m128i C0 = _mm_unpacklo_epi32(B0, B2);
			const __m128i C1 = _mm_unpackhi_epi32(B0, B2);
			const __m128i C2 = _mm_unpacklo_epi32(B1, B3);
			const __m128i C3 = _mm_unpackhi_epi32(B1, B3);
			_mm_storeu_si128(reinterpret_cast<__m128i*>(Out + 0), C0);
			_mm_storeu_si128(reinterpret_cast<__m128i*>(Out + 16), C1);
			_mm_storeu_si128(reinterpret_cast<__m128i*>(Out + 32), C2);
			_mm_storeu_si128(reinterpret_cast<__m128i*>(Out + 48), C3);
		}

		// The inverse: 8 vectors of 8 bytes at In to the rows Rows[k] + Offset.
		inline void TransposeBack8x8(const uint8_t* In, uint8_t* const* Rows, uint64_t Offset)
		{
			const __m128i A0 = _mm_unpacklo_epi8(Load8(In + 0), Load8(In + 8));
			const __m128i A1 = _mm_unpacklo_epi8(Load8(In + 16), Load8(In + 24));
			const __m128i A2 = _mm_unpacklo_epi8(Load8(In + 32), Load8(In + 40));
			const __m128i A3 = _mm_unpacklo_epi8(Load8(In + 48), Load8(In + 56));
			const __m128i B0 = _mm_unpacklo_epi16(A0, A1);
			const __m128i B1 = _mm_unpackhi_epi16(A0, A1);
			const __m128i B2 = _mm_unpacklo_epi16(A2, A3);
			const __m128i B3 = _mm_unpackhi_epi16(A2, A3);
			const __m128i C0 = _mm_unpacklo_epi32(B0, B2);
			const __m128i C1 = _mm_unpackhi_epi32(B0, B2);
			const __m128i C2 = _mm_unpacklo_epi32(B1, B3);
			const __m128i C3 = _mm_unpackhi_epi32(B1, B3);
			Store8(Rows[0] + Offset, C0);
			Store8(Rows[1] + Offset, _mm_srli_si128(C0, 8));
			Store8(Rows[2] + Offset, C1);
			Store8(Rows[3] + Offset, _mm_srli_si128(C1, 8));
			Store8(Rows[4] + Offset, C2);
			Store8(Rows[5] + Offset, _mm_srli_si128(C2, 8));
			Store8(Rows[6] + Offset, C3);
			Store8(Rows[7] + Offset, _mm_srli_si128(C3, 8));
		}
#endif

		// The three lower neighbour bricks (null when absent).
		struct FNeighbours
		{
			const uint8_t* X = nullptr;
			const uint8_t* Y = nullptr;
			const uint8_t* Z = nullptr;
		};

		// True with *OutValue the copy when the face voxel lies on a face whose neighbour is present (z first, then y,
		// then x; the encoder checks that all of them agree with the voxel).
		inline bool CopySource(const FNeighbours& N, int X, int Y, int Z, int* OutValue)
		{
			if (Z == 0 && N.Z) { *OutValue = N.Z[7 * 64 + Y * 8 + X]; return true; }
			if (Y == 0 && N.Y) { *OutValue = N.Y[Z * 64 + 7 * 8 + X]; return true; }
			if (X == 0 && N.X) { *OutValue = N.X[Z * 64 + Y * 8 + 7]; return true; }
			return false;
		}

		// Visits the face positions of a brick in raster order (z = 0 slice, then per slice its y = 0 row and x = 0 column).
		template <typename FuncType>
		inline void ForEachFaceVoxel(FuncType&& Func)
		{
			for (int Y = 0; Y < 8; ++Y)
			{
				for (int X = 0; X < 8; ++X)
				{
					Func(X, Y, 0);
				}
			}
			for (int Z = 1; Z < 8; ++Z)
			{
				for (int X = 0; X < 8; ++X)
				{
					Func(X, 0, Z);
				}
				for (int Y = 1; Y < 8; ++Y)
				{
					Func(0, Y, Z);
				}
			}
		}

		// Walks the occupied cells in order: Func(BrickIndex, Neighbours, BX, BY, BZ) with the lower neighbours' brick data,
		// taken from Table (the indirection table, cell order) and Bricks.
		template <typename FuncType>
		inline void ForEachBrick(const FMipShape& S, const uint8_t* Table, const uint8_t* Bricks, FuncType&& Func)
		{
			const uint32_t SX = S.SizeX, SY = S.SizeY, SZ = S.SizeZ;
			const uint64_t SliceCells = uint64_t(SX) * SY;
			uint64_t Cell = 0;
			for (uint32_t BZ = 0; BZ < SZ; ++BZ)
			{
				for (uint32_t BY = 0; BY < SY; ++BY)
				{
					for (uint32_t BX = 0; BX < SX; ++BX, ++Cell)
					{
						const uint32_t Index = ReadU32(Table + Cell * 4);
						if (Index == InvalidBrick)
						{
							continue;
						}
						FNeighbours N;
						if (BX > 0) { const uint32_t I = ReadU32(Table + (Cell - 1) * 4); if (I != InvalidBrick) { N.X = Bricks + uint64_t(I) * BrickBytes; } }
						if (BY > 0) { const uint32_t I = ReadU32(Table + (Cell - SX) * 4); if (I != InvalidBrick) { N.Y = Bricks + uint64_t(I) * BrickBytes; } }
						if (BZ > 0) { const uint32_t I = ReadU32(Table + (Cell - SliceCells) * 4); if (I != InvalidBrick) { N.Z = Bricks + uint64_t(I) * BrickBytes; } }
						Func(Index, N, BX, BY, BZ);
					}
				}
			}
		}

		// ---------------------------------------------------------------- the column mode's side data

		// Side data: three varint streams (F, A, H in that order), each value the difference to its prediction from the
		// column to the left, the one above and the one above-left (left + above - above-left; a missing neighbour leaves
		// the one that exists, none gives 0), zigzag-coded, LEB128. Two uint32 lengths (F, A streams) lead.
		inline int64_t PredictParam(const int32_t* P, uint32_t NX, uint32_t X, uint32_t Y)
		{
			const uint64_t I = uint64_t(Y) * NX + X;
			if (X > 0 && Y > 0) { return int64_t(P[I - 1]) + P[I - NX] - P[I - NX - 1]; }
			if (X > 0) { return P[I - 1]; }
			if (Y > 0) { return P[I - NX]; }
			return 0;
		}

		inline uint32_t PutVarint(uint8_t* Out, int64_t V)
		{
			uint64_t Z = V >= 0 ? uint64_t(V) << 1 : (uint64_t(-(V + 1)) << 1) | 1;
			uint32_t N = 0;
			do
			{
				uint8_t B = uint8_t(Z & 0x7F);
				Z >>= 7;
				Out[N++] = uint8_t(B | (Z ? 0x80 : 0));
			}
			while (Z);
			return N;
		}

		inline bool GetVarint(const uint8_t*& P, const uint8_t* End, int64_t& V)
		{
			uint64_t Z = 0;
			for (int Shift = 0; Shift < 64; Shift += 7)
			{
				if (P >= End)
				{
					return false;
				}
				const uint8_t B = *P++;
				Z |= uint64_t(B & 0x7F) << Shift;
				if (!(B & 0x80))
				{
					V = (Z & 1) ? -int64_t(Z >> 1) - 1 : int64_t(Z >> 1);
					return true;
				}
			}
			return false;
		}

		// Decodes the column parameters (NX * NY of them) from the side data. False when malformed.
		inline bool DecodeColumns(const uint8_t* Side, uint64_t SideBytes, uint32_t NX, uint32_t NY, FColumn* Columns)
		{
			if (SideBytes < 8)
			{
				return false;
			}
			const uint64_t LenF = ReadU32(Side), LenA = ReadU32(Side + 4);
			if (8 + LenF + LenA > SideBytes)
			{
				return false;
			}
			const uint8_t* Streams[3] = {Side + 8, Side + 8 + LenF, Side + 8 + LenF + LenA};
			const uint8_t* Ends[3] = {Side + 8 + LenF, Side + 8 + LenF + LenA, Side + SideBytes};
			const uint64_t Count = uint64_t(NX) * NY;
			int32_t* Fields[3];
			// The parameters are decoded field by field into the FColumn array's members through a temporary view.
			int32_t* Temp = new int32_t[size_t(Count) * 3];
			Fields[0] = Temp;
			Fields[1] = Temp + Count;
			Fields[2] = Temp + 2 * Count;
			bool bOk = true;
			for (int K = 0; K < 3 && bOk; ++K)
			{
				const uint8_t* P = Streams[K];
				for (uint32_t Y = 0; Y < NY && bOk; ++Y)
				{
					for (uint32_t X = 0; X < NX; ++X)
					{
						int64_t D;
						if (!GetVarint(P, Ends[K], D))
						{
							bOk = false;
							break;
						}
						// a prediction is under 2^33 in magnitude and a value fits 32 bits, so a valid difference is under
						// 2^34: refusing larger ones first keeps the sum from overflowing
						if (D > (int64_t(1) << 34) || D < -(int64_t(1) << 34))
						{
							bOk = false;
							break;
						}
						const int64_t V = PredictParam(Fields[K], NX, X, Y) + D;
						if (V < INT32_MIN || V > INT32_MAX)
						{
							bOk = false;
							break;
						}
						Fields[K][uint64_t(Y) * NX + X] = int32_t(V);
					}
				}
				bOk = bOk && P == Ends[K];
			}
			if (bOk)
			{
				for (uint64_t I = 0; I < Count; ++I)
				{
					Columns[I].F = Fields[0][I];
					Columns[I].A = Fields[1][I];
					Columns[I].H = Fields[2][I];
				}
			}
			delete[] Temp;
			return bOk;
		}

		// ---------------------------------------------------------------- brick decode

		struct FDecodeContext
		{
			const uint8_t* Face = nullptr;
			const uint8_t* FaceEnd = nullptr;
			const uint8_t* Interior = nullptr;
			const FColumn* Columns = nullptr;	// column mode
			uint32_t NX = 0;
			bool bOk = true;
		};

		// The reference decode of one brick: one voxel at a time, in the stream's order.
		template <int Mode>
		inline void DecodeBrickReference(FDecodeContext& Ctx, uint8_t* Brick, const FNeighbours& N, uint32_t Index, uint32_t BX, uint32_t BY, uint32_t BZ)
		{
			ForEachFaceVoxel([&](int X, int Y, int Z)
			{
				int V;
				if (!CopySource(N, X, Y, Z, &V))
				{
					if (Ctx.Face >= Ctx.FaceEnd)
					{
						Ctx.bOk = false;
						V = 0;
					}
					else
					{
						int P;
						if constexpr (Mode == ModeColumn)
						{
							P = PredictColumn(Ctx.Columns[(uint64_t(BY) * 7 + Y) * Ctx.NX + uint64_t(BX) * 7 + X], int32_t(BZ * 7 + Z));
						}
						else
						{
							P = PredictFace(Brick, X, Y, Z);
						}
						V = (P + *Ctx.Face++) & 255;
					}
				}
				Brick[Z * 64 + Y * 8 + X] = uint8_t(V);
			});
			const uint8_t* R = Ctx.Interior + uint64_t(Index) * InteriorBytes;
			for (int Z = 1; Z < 8; ++Z)
			{
				for (int Y = 1; Y < 8; ++Y)
				{
					uint8_t* Row = Brick + Z * 64 + Y * 8;
					for (int X = 1; X < 8; ++X)
					{
						if constexpr (Mode == ModeColumn)
						{
							const int P = PredictColumn(Ctx.Columns[(uint64_t(BY) * 7 + Y) * Ctx.NX + uint64_t(BX) * 7 + X], int32_t(BZ * 7 + Z));
							Row[X] = uint8_t((P + R[ColumnInteriorIndex(X, Y, Z)]) & 255);
						}
						else
						{
							const int P = PredictInterior<Mode>(Row[X - 1], Row[X - 8], Row[X - 64], Row[X - 9], Row[X - 65], Row[X - 72], Row[X - 73]);
							Row[X] = uint8_t((P + R[(Z - 1) * 49 + (Y - 1) * 7 + (X - 1)]) & 255);
						}
					}
				}
			}
		}

		// N independent interior rows (of one anti-diagonal: no row reads another), one x step for all of them at a time,
		// so their dependency chains (each voxel needs the one before it) run side by side.
		template <int Mode, int N>
		inline void DecodeRows(uint8_t* const* Rows, const uint8_t* const* Res)
		{
			int A[N];
			for (int K = 0; K < N; ++K)
			{
				A[K] = Rows[K][0];
			}
			for (int X = 1; X < 8; ++X)
			{
				for (int K = 0; K < N; ++K)
				{
					uint8_t* Row = Rows[K];
					const int P = PredictInterior<Mode>(A[K], Row[X - 8], Row[X - 64], Row[X - 9], Row[X - 65], Row[X - 72], Row[X - 73]);
					A[K] = (P + Res[K][X - 1]) & 255;
					Row[X] = uint8_t(A[K]);
				}
			}
		}

		// The faces of one brick (the fast path's first half): the copied planes as block copies, lowest precedence first
		// (x, then y, then z: z wins where planes meet, as CopySource), then the coded face voxels in raster order from
		// Ctx.Face (advanced past them). False when the face residuals run out.
		template <int Mode>
		inline bool DecodeBrickFaces(FDecodeContext& Ctx, uint8_t* Brick, const FNeighbours& N, uint32_t BX, uint32_t BY, uint32_t BZ)
		{
			if (N.X)
			{
				for (int I = 0; I < 512; I += 8)
				{
					Brick[I] = N.X[I + 7];
				}
			}
			if (N.Y)
			{
				for (int Z = 0; Z < 8; ++Z)
				{
					memcpy(Brick + Z * 64, N.Y + Z * 64 + 56, 8);
				}
			}
			if (N.Z)
			{
				memcpy(Brick, N.Z + 448, 64);
			}
			const FColumn* ColumnRow = nullptr;
			if constexpr (Mode == ModeColumn)
			{
				ColumnRow = Ctx.Columns + uint64_t(BY) * 7 * Ctx.NX + uint64_t(BX) * 7;
			}
			const uint32_t NX = Ctx.NX;
			(void)NX;
			(void)ColumnRow;
			auto FacePredict = [&](int X, int Y, int Z) -> int
			{
				if constexpr (Mode == ModeColumn)
				{
					return PredictColumn(ColumnRow[uint64_t(Y) * NX + X], int32_t(BZ * 7 + Z));
				}
				else
				{
					return PredictFace(Brick, X, Y, Z);
				}
			};
			const uint8_t* Face = Ctx.Face;
			const uint8_t* const FaceEnd = Ctx.FaceEnd;
			// z = 0 slice: coded where neither N.Z nor (y = 0 and N.Y) nor (x = 0 and N.X) copies it
			if (!N.Z)
			{
				for (int Y = 0; Y < 8; ++Y)
				{
					for (int X = 0; X < 8; ++X)
					{
						if ((Y == 0 && N.Y) || (X == 0 && N.X))
						{
							continue;
						}
						if (Face >= FaceEnd) { return false; }
						Brick[Y * 8 + X] = uint8_t((FacePredict(X, Y, 0) + *Face++) & 255);
					}
				}
			}
			for (int Z = 1; Z < 8; ++Z)
			{
				if (!N.Y)
				{
					for (int X = N.X ? 1 : 0; X < 8; ++X)
					{
						if (Face >= FaceEnd) { return false; }
						Brick[Z * 64 + X] = uint8_t((FacePredict(X, 0, Z) + *Face++) & 255);
					}
				}
				if (!N.X)
				{
					for (int Y = 1; Y < 8; ++Y)
					{
						if (Face >= FaceEnd) { return false; }
						Brick[Z * 64 + Y * 8] = uint8_t((FacePredict(0, Y, Z) + *Face++) & 255);
					}
				}
			}
			Ctx.Face = Face;
			return true;
		}

		// The interior of one brick (the fast path's second half), brick by brick: the column mode's lines advance one
		// slope step per voxel; the predictive modes go in wavefront order (rows (y, z) with y + z = D depend only on the
		// diagonals D - 1 and D - 2, so the rows of a diagonal advance one x step together and their dependency chains
		// overlap), each row reading its own run of 7 raster-order residuals.
		template <int Mode>
		inline void DecodeBrickInterior(const FDecodeContext& Ctx, uint8_t* Brick, uint32_t Index, uint32_t BX, uint32_t BY, uint32_t BZ)
		{
			const uint8_t* Residuals = Ctx.Interior + uint64_t(Index) * InteriorBytes;
			(void)BX;
			(void)BY;
			(void)BZ;
			if constexpr (Mode == ModeColumn)
			{
				const uint32_t NX = Ctx.NX;
				const FColumn* ColumnRow = Ctx.Columns + uint64_t(BY) * 7 * NX + uint64_t(BX) * 7;
				// in the residuals' order: column by column (y, then x), each column bottom to top; the line advances by
				// one slope step per voxel (the same values as PredictColumn)
				const uint8_t* R = Residuals;
				const int32_t Z1 = int32_t(BZ * 7 + 1);
#if DISTANCEFIELDMIPPACK_SSE2
				// a row of 8 columns (x = 0..7) in 8 lanes of 32 bits, one z step at a time: T = Q 2^17 + R0 + z Step, so
				// u = 128 + Q + ((R0 + z Step) >> 17) stays in 32 bits while |Step| <= 2^27 (a row with a steeper column takes
				// the scalar loop); 128 + Q clamped to +-2^20 leaves the final clamp to 0..255 unchanged. Lane 0 (the x = 0
				// face column) is computed and dropped. The row's residuals, column by column, are transposed to z-major.
				alignas(16) uint8_t LocalResiduals[InteriorBytes + 13];
				memcpy(LocalResiduals, Residuals, InteriorBytes);
				memset(LocalResiduals + InteriorBytes, 0, sizeof(LocalResiduals) - InteriorBytes);
				alignas(16) static const uint8_t ZeroRow[16] = {};
				const __m128i Mirror = _mm_set1_epi32(256);
				const __m128i Lane0 = _mm_setr_epi32(0xFF, 0, 0, 0);
				const int64_t Limit = int64_t(1) << 27, Clamp = int64_t(1) << 20;
#endif
				for (int Y = 1; Y < 8; ++Y)
				{
					const FColumn* C = ColumnRow + uint64_t(Y) * NX;
#if DISTANCEFIELDMIPPACK_SSE2
					alignas(16) int32_t Base[8], Rem[8], Steps[8], Folds[8];
					bool bFits = true;
					for (int X = 0; X < 8 && bFits; ++X)
					{
						const FColumn Col = C[X];
						const int64_t Step = int64_t(Col.A) * (int64_t(1) << ColumnHeightBits);
						bFits = Step >= -Limit && Step <= Limit;
						const int64_t T = int64_t(Col.A) * ((int64_t(Z1) << ColumnHeightBits) - Col.H) + (int64_t(1) << (ColumnShift - 1));
						const int64_t Q = T >> ColumnShift;
						const int64_t BaseU = 128 + Q;
						const int64_t FoldRel = int64_t(Col.F) - Z1;
						Base[X] = int32_t(BaseU < -Clamp ? -Clamp : (BaseU > Clamp ? Clamp : BaseU));
						Rem[X] = int32_t(T - Q * (int64_t(1) << ColumnShift));
						Steps[X] = bFits ? int32_t(Step) : 0;
						Folds[X] = int32_t(FoldRel < -1 ? -1 : (FoldRel > 8 ? 8 : FoldRel));
					}
					if (bFits)
					{
						const uint8_t* ColumnResiduals[8] = {ZeroRow};
						for (int X = 1; X < 8; ++X)
						{
							ColumnResiduals[X] = LocalResiduals + (Y - 1) * 49 + (X - 1) * 7;
						}
						alignas(16) uint8_t ZMajor[64];
						Transpose8x8(ColumnResiduals, 0, ZMajor);
						const __m128i B0 = _mm_load_si128(reinterpret_cast<const __m128i*>(Base));
						const __m128i B1 = _mm_load_si128(reinterpret_cast<const __m128i*>(Base + 4));
						const __m128i S0 = _mm_load_si128(reinterpret_cast<const __m128i*>(Steps));
						const __m128i S1 = _mm_load_si128(reinterpret_cast<const __m128i*>(Steps + 4));
						const __m128i F0 = _mm_load_si128(reinterpret_cast<const __m128i*>(Folds));
						const __m128i F1 = _mm_load_si128(reinterpret_cast<const __m128i*>(Folds + 4));
						__m128i T0 = _mm_load_si128(reinterpret_cast<const __m128i*>(Rem));
						__m128i T1 = _mm_load_si128(reinterpret_cast<const __m128i*>(Rem + 4));
						for (int Z = 0; Z < 7; ++Z)
						{
							const __m128i ZV = _mm_set1_epi32(Z);
							const __m128i U0 = _mm_add_epi32(B0, _mm_srai_epi32(T0, ColumnShift));
							const __m128i U1 = _mm_add_epi32(B1, _mm_srai_epi32(T1, ColumnShift));
							const __m128i M0 = _mm_cmpgt_epi32(F0, ZV);
							const __m128i M1 = _mm_cmpgt_epi32(F1, ZV);
							const __m128i V0 = _mm_or_si128(_mm_and_si128(M0, _mm_sub_epi32(Mirror, U0)), _mm_andnot_si128(M0, U0));
							const __m128i V1 = _mm_or_si128(_mm_and_si128(M1, _mm_sub_epi32(Mirror, U1)), _mm_andnot_si128(M1, U1));
							const __m128i P16 = _mm_packs_epi32(V0, V1);
							uint8_t* Row = Brick + (Z + 1) * 64 + Y * 8;
							const __m128i V = _mm_add_epi8(_mm_packus_epi16(P16, P16), Load8(ZMajor + Z * 8));
							Store8(Row, _mm_or_si128(_mm_andnot_si128(Lane0, V), _mm_and_si128(Lane0, Load8(Row))));
							T0 = _mm_add_epi32(T0, S0);
							T1 = _mm_add_epi32(T1, S1);
						}
						R += 49;
						continue;
					}
#endif
					for (int X = 1; X < 8; ++X, R += 7)
					{
						const FColumn Col = C[X];
						const int64_t Step = int64_t(Col.A) * (int64_t(1) << ColumnHeightBits);
						int64_t T = int64_t(Col.A) * ((int64_t(Z1) << ColumnHeightBits) - Col.H) + (int64_t(1) << (ColumnShift - 1));
						uint8_t* Voxel = Brick + 64 + Y * 8 + X;
						for (int Z = 0; Z < 7; ++Z, T += Step)
						{
							const int64_t U = 128 + (T >> ColumnShift);
							const int64_t V = Z1 + Z < Col.F ? 256 - U : U;
							const int P = V < 0 ? 0 : (V > 255 ? 255 : int(V));
							Voxel[Z * 64] = uint8_t((P + R[Z]) & 255);
						}
					}
				}
			}
			else
			{
				for (int D = 2; D <= 14; ++D)
				{
					const int Z0 = D - 7 > 1 ? D - 7 : 1;
					const int Z1 = D - 1 < 7 ? D - 1 : 7;
					const int Count = Z1 - Z0 + 1;
					uint8_t* Rows[7];
					const uint8_t* Res[7];
					for (int K = 0; K < Count; ++K)
					{
						const int Z = Z0 + K, Y = D - Z;
						Rows[K] = Brick + Z * 64 + Y * 8;
						Res[K] = Residuals + (Z - 1) * 49 + (Y - 1) * 7;
					}
					int K = 0;
					for (; K + 3 <= Count; K += 3)
					{
						DecodeRows<Mode, 3>(Rows + K, Res + K);
					}
					if (Count - K == 2)
					{
						DecodeRows<Mode, 2>(Rows + K, Res + K);
					}
					else if (Count - K == 1)
					{
						DecodeRows<Mode, 1>(Rows + K, Res + K);
					}
				}
			}
		}

#if DISTANCEFIELDMIPPACK_SSE2
		// ------------------------------------------------ 8 bricks at a time (SSE2)

		// PredictInterior on 8 lanes of 16 bits (the same operations, so the same values).
		template <int Mode>
		inline __m128i PredictInterior8(__m128i A, __m128i B, __m128i C, __m128i AB, __m128i AC, __m128i BC, __m128i ABC)
		{
			__m128i P;
			if constexpr (Mode == ModeX) { P = A; }
			else if constexpr (Mode == ModeXZ) { P = _mm_sub_epi16(_mm_add_epi16(A, C), AC); }
			else if constexpr (Mode == ModeXY) { P = _mm_sub_epi16(_mm_add_epi16(A, B), AB); }
			else if constexpr (Mode == ModeYZ) { P = _mm_sub_epi16(_mm_add_epi16(B, C), BC); }
			else if constexpr (Mode == ModeLorenzo)
			{
				P = _mm_add_epi16(_mm_sub_epi16(_mm_add_epi16(_mm_add_epi16(A, B), C), _mm_add_epi16(_mm_add_epi16(AB, AC), BC)), ABC);
			}
			else if constexpr (Mode == ModeAverage)
			{
				// T = 2a + 2b + 2c - ab - ac - bc + 1 in [-764, 1531]; floor(T / 3) = ((T + 1536) * 43691 >> 17) - 512
				const __m128i S = _mm_add_epi16(_mm_add_epi16(A, B), C);
				const __m128i T = _mm_add_epi16(_mm_sub_epi16(_mm_add_epi16(S, S), _mm_add_epi16(_mm_add_epi16(AB, AC), BC)), _mm_set1_epi16(1));
				const __m128i N = _mm_add_epi16(T, _mm_set1_epi16(1536));
				// -21845 is the bit pattern 0xAAAB, 43691 in an unsigned 16-bit lane
				P = _mm_sub_epi16(_mm_srli_epi16(_mm_mulhi_epu16(N, _mm_set1_epi16(-21845)), 1), _mm_set1_epi16(512));
			}
			else
			{
				const __m128i X1 = _mm_sub_epi16(_mm_add_epi16(A, B), AB);
				const __m128i X2 = _mm_sub_epi16(_mm_add_epi16(A, C), AC);
				const __m128i X3 = _mm_sub_epi16(_mm_add_epi16(B, C), BC);
				P = _mm_max_epi16(_mm_min_epi16(X1, X2), _mm_min_epi16(X3, _mm_max_epi16(X1, X2)));
			}
			(void)A; (void)B; (void)C; (void)AB; (void)AC; (void)BC; (void)ABC;
			return _mm_min_epi16(_mm_max_epi16(P, _mm_setzero_si128()), _mm_set1_epi16(255));
		}

		// One interior row of the 8 bricks in W (voxel-major: voxel i of brick k at W[i * 8 + k]), with its 7 residual
		// vectors at Res; two rows of one anti-diagonal at a time so their chains overlap.
		template <int Mode>
		inline void DecodeRows8(uint8_t* W, int RowA, const uint8_t* ResA, int RowB, const uint8_t* ResB, bool bTwo)
		{
			const __m128i Zero = _mm_setzero_si128();
			const __m128i Mask = _mm_set1_epi16(255);
			uint8_t* VA = W + RowA * 64;
			uint8_t* VB = W + RowB * 64;
			__m128i AA = _mm_unpacklo_epi8(Load8(VA), Zero);
			__m128i AB2 = bTwo ? _mm_unpacklo_epi8(Load8(VB), Zero) : Zero;
			for (int X = 1; X < 8; ++X)
			{
				{
					uint8_t* V = VA + X * 8;
					const __m128i P = PredictInterior8<Mode>(AA,
						_mm_unpacklo_epi8(Load8(V - 64), Zero), _mm_unpacklo_epi8(Load8(V - 512), Zero),
						_mm_unpacklo_epi8(Load8(V - 72), Zero), _mm_unpacklo_epi8(Load8(V - 520), Zero),
						_mm_unpacklo_epi8(Load8(V - 576), Zero), _mm_unpacklo_epi8(Load8(V - 584), Zero));
					AA = _mm_and_si128(_mm_add_epi16(P, _mm_unpacklo_epi8(Load8(ResA + (X - 1) * 8), Zero)), Mask);
					Store8(V, _mm_packus_epi16(AA, AA));
				}
				if (bTwo)
				{
					uint8_t* V = VB + X * 8;
					const __m128i P = PredictInterior8<Mode>(AB2,
						_mm_unpacklo_epi8(Load8(V - 64), Zero), _mm_unpacklo_epi8(Load8(V - 512), Zero),
						_mm_unpacklo_epi8(Load8(V - 72), Zero), _mm_unpacklo_epi8(Load8(V - 520), Zero),
						_mm_unpacklo_epi8(Load8(V - 576), Zero), _mm_unpacklo_epi8(Load8(V - 584), Zero));
					AB2 = _mm_and_si128(_mm_add_epi16(P, _mm_unpacklo_epi8(Load8(ResB + (X - 1) * 8), Zero)), Mask);
					Store8(V, _mm_packus_epi16(AB2, AB2));
				}
			}
		}

		// The interiors of 8 bricks whose faces are decoded (Bricks[k]; Residuals[k] its 343 interior residuals).
		template <int Mode>
		inline void DecodeInteriors8(uint8_t* const* Bricks, const uint8_t* const* Residuals)
		{
			alignas(16) uint8_t W[512 * 8];
			alignas(16) uint8_t Res[8][344 + 8];
			alignas(16) uint8_t RT[49 * 64];
			for (int K = 0; K < 8; ++K)
			{
				memcpy(Res[K], Residuals[K], InteriorBytes);
				memset(Res[K] + InteriorBytes, 0, sizeof(Res[K]) - InteriorBytes);
			}
			const uint8_t* ResRows[8] = {Res[0], Res[1], Res[2], Res[3], Res[4], Res[5], Res[6], Res[7]};
			for (int Row = 0; Row < 64; ++Row)
			{
				Transpose8x8(Bricks, uint64_t(Row) * 8, W + Row * 64);
			}
			for (int Z = 1; Z < 8; ++Z)
			{
				for (int Y = 1; Y < 8; ++Y)
				{
					Transpose8x8(ResRows, uint64_t((Z - 1) * 49 + (Y - 1) * 7), RT + ((Z - 1) * 7 + (Y - 1)) * 64);
				}
			}
			for (int D = 2; D <= 14; ++D)
			{
				const int Z0 = D - 7 > 1 ? D - 7 : 1;
				const int Z1 = D - 1 < 7 ? D - 1 : 7;
				for (int Z = Z0; Z <= Z1; Z += 2)
				{
					const int YA = D - Z;
					const bool bTwo = Z + 1 <= Z1;
					const int ZB = bTwo ? Z + 1 : Z, YB = D - ZB;
					DecodeRows8<Mode>(W, Z * 8 + YA, RT + ((Z - 1) * 7 + (YA - 1)) * 64, ZB * 8 + YB, RT + ((ZB - 1) * 7 + (YB - 1)) * 64, bTwo);
				}
			}
			for (int Z = 1; Z < 8; ++Z)
			{
				for (int Y = 1; Y < 8; ++Y)
				{
					const int Row = Z * 8 + Y;
					TransposeBack8x8(W + Row * 64, Bricks, uint64_t(Row) * 8);
				}
			}
		}

		// The predictive modes' fast path: bricks by wavefront level (x + y + z of the cell): a brick's faces read only its
		// lower neighbours, one level down, and its interior only its faces, so the bricks of one level are decoded 8 at a
		// time. Each brick's face residuals start where the counts of the bricks before it (in cell order) end.
		template <int Mode>
		inline bool DecodeBricksByLevel(FDecodeContext& Ctx, const FMipShape& Shape, uint8_t* Out)
		{
			const uint64_t Cells = NumCells(Shape);
			uint8_t* const Bricks = Out + Cells * 4;
			const uint32_t NumBricks = Shape.NumBricks;
			if (NumBricks == 0)
			{
				return Ctx.Face == Ctx.FaceEnd;
			}
			// coded face voxels per neighbour pattern (bit 0: x neighbour, 1: y, 2: z)
			uint32_t FaceCounts[8];
			for (int Pattern = 0; Pattern < 8; ++Pattern)
			{
				FNeighbours N;
				static const uint8_t Dummy = 0;
				N.X = (Pattern & 1) ? &Dummy : nullptr;
				N.Y = (Pattern & 2) ? &Dummy : nullptr;
				N.Z = (Pattern & 4) ? &Dummy : nullptr;
				uint32_t Count = 0;
				ForEachFaceVoxel([&](int X, int Y, int Z) { Count += ((Z == 0 && N.Z) || (Y == 0 && N.Y) || (X == 0 && N.X)) ? 0 : 1; });
				FaceCounts[Pattern] = Count;
			}
			struct FBrickInfo
			{
				uint32_t Neighbour[3];
				uint32_t Level;
				uint32_t BX, BY, BZ;
				uint64_t FaceOffset;
			};
			// Level is UnseenLevel until a cell names the brick: every brick must be named by exactly one cell
			constexpr uint32_t UnseenLevel = ~0u;
			FBrickInfo* Info = new FBrickInfo[NumBricks]();
			for (uint32_t Index = 0; Index < NumBricks; ++Index)
			{
				Info[Index].Level = UnseenLevel;
			}
			uint32_t* Order = new uint32_t[NumBricks];
			const uint32_t NumLevels = Shape.SizeX + Shape.SizeY + Shape.SizeZ - 2;
			uint32_t* LevelStart = new uint32_t[NumLevels + 1];
			memset(LevelStart, 0, sizeof(uint32_t) * (NumLevels + 1));
			uint64_t FaceOffset = 0;
			uint32_t NumSeen = 0;
			bool bOk = true;
			{
				const uint32_t SX = Shape.SizeX, SY = Shape.SizeY;
				const uint64_t SliceCells = uint64_t(SX) * SY;
				uint64_t Cell = 0;
				for (uint32_t BZ = 0; BZ < Shape.SizeZ && bOk; ++BZ)
				{
					for (uint32_t BY = 0; BY < SY && bOk; ++BY)
					{
						for (uint32_t BX = 0; BX < SX && bOk; ++BX, ++Cell)
						{
							const uint32_t Index = ReadU32(Out + Cell * 4);
							if (Index == InvalidBrick)
							{
								continue;
							}
							if (Index >= NumBricks || Info[Index].Level != UnseenLevel)
							{
								bOk = false;
								break;
							}
							FBrickInfo& B = Info[Index];
							B.Neighbour[0] = BX > 0 ? ReadU32(Out + (Cell - 1) * 4) : InvalidBrick;
							B.Neighbour[1] = BY > 0 ? ReadU32(Out + (Cell - SX) * 4) : InvalidBrick;
							B.Neighbour[2] = BZ > 0 ? ReadU32(Out + (Cell - SliceCells) * 4) : InvalidBrick;
							for (const uint32_t Neighbour : B.Neighbour)
							{
								bOk &= Neighbour == InvalidBrick || Neighbour < NumBricks;
							}
							++NumSeen;
							B.Level = BX + BY + BZ;
							B.BX = BX; B.BY = BY; B.BZ = BZ;
							B.FaceOffset = FaceOffset;
							const int Pattern = (B.Neighbour[0] != InvalidBrick ? 1 : 0) | (B.Neighbour[1] != InvalidBrick ? 2 : 0)
								| (B.Neighbour[2] != InvalidBrick ? 4 : 0);
							FaceOffset += FaceCounts[Pattern];
							LevelStart[B.Level + 1]++;
						}
					}
				}
			}
			bOk = bOk && NumSeen == NumBricks && FaceOffset == uint64_t(Ctx.FaceEnd - Ctx.Face);
			if (bOk)
			{
				for (uint32_t L = 0; L < NumLevels; ++L)
				{
					LevelStart[L + 1] += LevelStart[L];
				}
				uint32_t* Fill = new uint32_t[NumLevels];
				memcpy(Fill, LevelStart, sizeof(uint32_t) * NumLevels);
				for (uint32_t Index = 0; Index < NumBricks; ++Index)
				{
					Order[Fill[Info[Index].Level]++] = Index;
				}
				delete[] Fill;
				alignas(16) uint8_t DummyBrick[BrickBytes];
				alignas(16) uint8_t DummyResiduals[InteriorBytes];
				memset(DummyBrick, 0, sizeof(DummyBrick));
				memset(DummyResiduals, 0, sizeof(DummyResiduals));
				const uint8_t* const FaceBase = Ctx.Face;
				for (uint32_t L = 0; L < NumLevels && bOk; ++L)
				{
					for (uint32_t I = LevelStart[L]; I < LevelStart[L + 1] && bOk; ++I)
					{
						const uint32_t Index = Order[I];
						const FBrickInfo& B = Info[Index];
						FNeighbours N;
						N.X = B.Neighbour[0] != InvalidBrick ? Bricks + uint64_t(B.Neighbour[0]) * BrickBytes : nullptr;
						N.Y = B.Neighbour[1] != InvalidBrick ? Bricks + uint64_t(B.Neighbour[1]) * BrickBytes : nullptr;
						N.Z = B.Neighbour[2] != InvalidBrick ? Bricks + uint64_t(B.Neighbour[2]) * BrickBytes : nullptr;
						FDecodeContext Local = Ctx;
						Local.Face = FaceBase + B.FaceOffset;
						bOk = DecodeBrickFaces<Mode>(Local, Bricks + uint64_t(Index) * BrickBytes, N, B.BX, B.BY, B.BZ);
					}
					for (uint32_t I = LevelStart[L]; I < LevelStart[L + 1] && bOk; I += 8)
					{
						uint8_t* Group[8];
						const uint8_t* GroupResiduals[8];
						for (uint32_t K = 0; K < 8; ++K)
						{
							if (I + K < LevelStart[L + 1])
							{
								const uint32_t Index = Order[I + K];
								Group[K] = Bricks + uint64_t(Index) * BrickBytes;
								GroupResiduals[K] = Ctx.Interior + uint64_t(Index) * InteriorBytes;
							}
							else
							{
								Group[K] = DummyBrick;
								GroupResiduals[K] = DummyResiduals;
							}
						}
						DecodeInteriors8<Mode>(Group, GroupResiduals);
					}
				}
				Ctx.Face = Ctx.FaceEnd;
			}
			delete[] LevelStart;
			delete[] Order;
			delete[] Info;
			return bOk;
		}
#endif

		template <int Mode, bool bReference>
		inline bool DecodeBricksInCellOrder(FDecodeContext& Ctx, const FMipShape& Shape, uint8_t* Out)
		{
			const uint64_t Cells = NumCells(Shape);
			uint8_t* const Bricks = Out + Cells * 4;
			ForEachBrick(Shape, Out, Bricks, [&](uint32_t Index, const FNeighbours& N, uint32_t BX, uint32_t BY, uint32_t BZ)
			{
				if (Ctx.bOk)
				{
					uint8_t* Brick = Bricks + uint64_t(Index) * BrickBytes;
					if constexpr (bReference)
					{
						DecodeBrickReference<Mode>(Ctx, Brick, N, Index, BX, BY, BZ);
					}
					else
					{
						if (DecodeBrickFaces<Mode>(Ctx, Brick, N, BX, BY, BZ))
						{
							DecodeBrickInterior<Mode>(Ctx, Brick, Index, BX, BY, BZ);
						}
						else
						{
							Ctx.bOk = false;
						}
					}
				}
			});
			return Ctx.bOk && Ctx.Face == Ctx.FaceEnd;
		}

		template <int Mode, bool bReference>
		inline bool DecodeBricks(FDecodeContext& Ctx, const FMipShape& Shape, uint8_t* Out)
		{
#if DISTANCEFIELDMIPPACK_SSE2
			if constexpr (!bReference && Mode != ModeColumn)
			{
				return DecodeBricksByLevel<Mode>(Ctx, Shape, Out);
			}
			else
			{
				return DecodeBricksInCellOrder<Mode, bReference>(Ctx, Shape, Out);
			}
#else
			return DecodeBricksInCellOrder<Mode, bReference>(Ctx, Shape, Out);
#endif
		}

		template <bool bReference>
		inline bool DecodeImpl(const uint8_t* Packed, uint64_t PackedSize, const FMipShape& Shape, uint8_t* Out, uint64_t OutSize);
	}

	// True when Data (Size bytes) is a packed mip of this shape. A raw mip is never packed: it has RawBytes(Shape) bytes.
	inline bool IsPacked(const uint8_t* Data, uint64_t Size, const FMipShape& Shape)
	{
		using namespace Private;
		return Data && Size >= HeaderBytes && Size < RawBytes(Shape) && ReadU32(Data) == Magic && Data[4] == Version;
	}

	template <bool bReference>
	inline bool Private::DecodeImpl(const uint8_t* Packed, uint64_t PackedSize, const FMipShape& Shape, uint8_t* Out, uint64_t OutSize)
	{
		if (!ShapeIsValid(Shape) || !IsPacked(Packed, PackedSize, Shape) || OutSize != RawBytes(Shape) || !Out)
		{
			return false;
		}
		const int Mode = Packed[5];
		if (Mode >= ModeCount || ReadU16(Packed + 8) != Shape.SizeX || ReadU16(Packed + 10) != Shape.SizeY
			|| ReadU16(Packed + 12) != Shape.SizeZ || ReadU32(Packed + 16) != Shape.NumBricks)
		{
			return false;
		}
		const uint64_t Cells = NumCells(Shape);
		const uint64_t FaceBytes = ReadU32(Packed + 20);
		const uint64_t SideBytes = ReadU32(Packed + 24);
		const uint64_t InteriorTotal = uint64_t(Shape.NumBricks) * InteriorBytes;
		if (uint64_t(HeaderBytes) + BitmapBytes(Shape) + SideBytes + FaceBytes + InteriorTotal != PackedSize
			|| ((Mode == ModeColumn) != (SideBytes != 0)))
		{
			return false;
		}
		const uint8_t* Bitmap = Packed + HeaderBytes;
		const uint8_t* Side = Bitmap + BitmapBytes(Shape);
		FDecodeContext Ctx;
		Ctx.Face = Side + SideBytes;
		Ctx.FaceEnd = Ctx.Face + FaceBytes;
		Ctx.Interior = Ctx.FaceEnd;
		Ctx.NX = 7 * Shape.SizeX + 1;

		// The indirection table: bricks numbered in cell order.
		uint32_t Next = 0;
		for (uint64_t Cell = 0; Cell < Cells; ++Cell)
		{
			const bool bOccupied = (Bitmap[Cell >> 3] >> (Cell & 7)) & 1;
			if (bOccupied && Next >= Shape.NumBricks)
			{
				return false;
			}
			WriteU32(Out + Cell * 4, bOccupied ? Next++ : InvalidBrick);
		}
		if (Next != Shape.NumBricks)
		{
			return false;
		}

		FColumn* Columns = nullptr;
		if (Mode == ModeColumn)
		{
			const uint32_t NY = 7 * Shape.SizeY + 1;
			// every column takes at least three bytes of side data: checked before the allocation
			if (SideBytes < 8 + 3 * uint64_t(Ctx.NX) * NY)
			{
				return false;
			}
			Columns = new FColumn[size_t(uint64_t(Ctx.NX) * NY)];
			if (!DecodeColumns(Side, SideBytes, Ctx.NX, NY, Columns))
			{
				delete[] Columns;
				return false;
			}
			Ctx.Columns = Columns;
		}
		bool bOk;
		switch (Mode)
		{
		case ModeX: bOk = DecodeBricks<ModeX, bReference>(Ctx, Shape, Out); break;
		case ModeXZ: bOk = DecodeBricks<ModeXZ, bReference>(Ctx, Shape, Out); break;
		case ModeXY: bOk = DecodeBricks<ModeXY, bReference>(Ctx, Shape, Out); break;
		case ModeYZ: bOk = DecodeBricks<ModeYZ, bReference>(Ctx, Shape, Out); break;
		case ModeLorenzo: bOk = DecodeBricks<ModeLorenzo, bReference>(Ctx, Shape, Out); break;
		case ModeAverage: bOk = DecodeBricks<ModeAverage, bReference>(Ctx, Shape, Out); break;
		case ModeMedian: bOk = DecodeBricks<ModeMedian, bReference>(Ctx, Shape, Out); break;
		default: bOk = DecodeBricks<ModeColumn, bReference>(Ctx, Shape, Out); break;
		}
		delete[] Columns;
		return bOk;
	}

	// Restores the raw mip (OutSize must be RawBytes(Shape)) from a packed one. False, with Out undefined, when the data is
	// not a well-formed packed mip of this shape; never reads or writes outside the two buffers.
	inline bool Decode(const uint8_t* Packed, uint64_t PackedSize, const FMipShape& Shape, uint8_t* Out, uint64_t OutSize)
	{
		return Private::DecodeImpl<false>(Packed, PackedSize, Shape, Out, OutSize);
	}

	// The same function by the plain per-voxel loops (a test can check the two agree on every mip).
	inline bool DecodeReference(const uint8_t* Packed, uint64_t PackedSize, const FMipShape& Shape, uint8_t* Out, uint64_t OutSize)
	{
		return Private::DecodeImpl<true>(Packed, PackedSize, Shape, Out, OutSize);
	}

	// ================================================================ encoder

	struct FEncodeResult
	{
		uint64_t PackedSize = 0;			// 0: the mip stays raw
		int Mode = -1;
		const char* RawReason = nullptr;	// why it stays raw
	};

	// A cost of a candidate packed mip (smaller is better; e.g. its size after the container's compressor). Encode ranks
	// the modes with it; without one it uses its own estimate (order-0 entropy per 64 KiB block).
	using FCostFunction = uint64_t (*)(const uint8_t* Data, uint64_t Size, void* Context);

	namespace Private
	{
		template <int Mode>
		inline void EncodeInterior(const uint8_t* Brick, uint8_t* Residuals)
		{
			for (int Z = 1; Z < 8; ++Z)
			{
				for (int Y = 1; Y < 8; ++Y)
				{
					const uint8_t* Row = Brick + Z * 64 + Y * 8;
					for (int X = 1; X < 8; ++X)
					{
						const int P = PredictInterior<Mode>(Row[X - 1], Row[X - 8], Row[X - 64], Row[X - 9], Row[X - 65], Row[X - 72], Row[X - 73]);
						*Residuals++ = uint8_t((Row[X] - P) & 255);
					}
				}
			}
		}

		inline void EncodeInteriorMode(int Mode, const uint8_t* Brick, uint8_t* Residuals)
		{
			switch (Mode)
			{
			case ModeX: EncodeInterior<ModeX>(Brick, Residuals); break;
			case ModeXZ: EncodeInterior<ModeXZ>(Brick, Residuals); break;
			case ModeXY: EncodeInterior<ModeXY>(Brick, Residuals); break;
			case ModeYZ: EncodeInterior<ModeYZ>(Brick, Residuals); break;
			case ModeLorenzo: EncodeInterior<ModeLorenzo>(Brick, Residuals); break;
			case ModeAverage: EncodeInterior<ModeAverage>(Brick, Residuals); break;
			default: EncodeInterior<ModeMedian>(Brick, Residuals); break;
			}
		}

		// log2(N) in 16.16 fixed point for N >= 1 (integer only: the estimate ranks modes the same on every build).
		inline uint64_t Log2Fixed(uint64_t N)
		{
			int E = 63;
			while (!(N >> E)) { --E; }
			// mantissa in [1, 2) as Q31
			uint64_t M = E >= 31 ? N >> (E - 31) : N << (31 - E);
			uint64_t R = uint64_t(E) << 16;
			for (int Bit = 15; Bit >= 0; --Bit)
			{
				M = (M * M) >> 31;				// square: [1, 4)
				if (M >= (uint64_t(2) << 31))
				{
					M >>= 1;
					R |= uint64_t(1) << Bit;
				}
			}
			return R;
		}

		// Order-0 entropy, in 1/65536 bits, of a byte stream counted per 64 KiB block (the container compresses blocks
		// of that size independently). Used to rank modes when no cost function is given.
		inline uint64_t EstimateCost(const uint8_t* Data, uint64_t Size)
		{
			uint64_t Cost = 0;
			for (uint64_t Start = 0; Start < Size; Start += 65536)
			{
				const uint64_t End = Start + 65536 < Size ? Start + 65536 : Size;
				uint32_t Counts[256] = {};
				for (uint64_t I = Start; I < End; ++I)
				{
					Counts[Data[I]]++;
				}
				const uint64_t LogN = Log2Fixed(End - Start);
				for (int K = 0; K < 256; ++K)
				{
					if (Counts[K])
					{
						Cost += uint64_t(Counts[K]) * (LogN - Log2Fixed(Counts[K]));
					}
				}
			}
			return Cost;
		}

		// ------------------------------------------------ the column mode's fit (encoder side)

		// The interval of heights H (8 fractional bits) for which PredictColumn gives V at height Z with slope A > 0 and
		// the fold F, as [Lo, Hi] (Lo > Hi: none). The unfolded value q(H) = 128 + floor((A (256 Z - H) + 2^19) / 2^20)
		// does not increase with H.
		inline void HeightInterval(int32_t A, int32_t Z, int V, bool bBelowFold, int64_t& Lo, int64_t& Hi)
		{
			// the q values that give V
			int64_t QLo, QHi;
			const int64_t Inf = int64_t(1) << 40;
			if (bBelowFold)		// V = clamp(256 - q)
			{
				if (V == 255) { QLo = -Inf; QHi = 1; }
				else if (V == 0) { QLo = 256; QHi = Inf; }
				else { QLo = QHi = 256 - V; }
			}
			else				// V = clamp(q)
			{
				if (V == 255) { QLo = 255; QHi = Inf; }
				else if (V == 0) { QLo = -Inf; QHi = 0; }
				else { QLo = QHi = V; }
			}
			const int64_t Base = int64_t(A) * (int64_t(Z) << ColumnHeightBits) + (int64_t(1) << (ColumnShift - 1));
			// q(H) >= QLo  <=>  A H <= Base - (QLo - 128) 2^20  <=>  H <= floor((Base - (QLo - 128) 2^20) / A)
			// q(H) <= QHi  <=>  A H >  Base - (QHi - 127) 2^20  <=>  H >= floor((Base - (QHi - 127) 2^20) / A) + 1
			auto FloorDiv = [](int64_t N, int64_t D) { int64_t Q = N / D; if ((N % D != 0) && ((N < 0) != (D < 0))) { --Q; } return Q; };
			Hi = QLo == -Inf ? Inf : FloorDiv(Base - (QLo - 128) * (int64_t(1) << ColumnShift), A);
			Lo = QHi == Inf ? -Inf : FloorDiv(Base - (QHi - 127) * (int64_t(1) << ColumnShift), A) + 1;
		}

		// Rough cost in bits of a side-data difference (a zigzag varint after the container's entropy coder).
		inline int SideBits(int64_t D)
		{
			if (D == 0)
			{
				return 1;
			}
			uint64_t M = D > 0 ? uint64_t(D) : uint64_t(-D);
			int B = 0;
			while (M) { ++B; M >>= 1; }
			return 2 * B + 2;
		}

		inline constexpr int32_t HeightWindow = 1 << (ColumnHeightBits - 1);	// the height search: +-0.5 z voxel around the fit
		// What an exactly predicted voxel is worth against side-data bits, in half bits (16 coded heightfield fields
		// smaller than 5-10; above 16 the sizes flatten out).
		inline constexpr int64_t MatchBitsX2 = 16;

		// The best height for slope A and fold F within HeightWindow of HCenter: the height that predicts the most voxels
		// exactly (each voxel's exact heights form an interval, accumulated in a difference array over the window); among
		// the best, the one nearest HPred. Returns the number of voxels it predicts exactly.
		inline int BestHeight(const uint8_t* V, const uint8_t* M, int32_t NZ, int32_t A, int32_t F, int64_t HCenter, int64_t HPred,
			int32_t& OutH, int32_t* Diff)
		{
			const int64_t WLo = HCenter - HeightWindow, WHi = HCenter + HeightWindow;
			memset(Diff, 0, sizeof(int32_t) * (2 * HeightWindow + 2));
			for (int32_t Z = 0; Z < NZ; ++Z)
			{
				if (!M[Z])
				{
					continue;
				}
				int64_t Lo, Hi;
				HeightInterval(A, Z, V[Z], Z < F, Lo, Hi);
				Lo = Lo < WLo ? WLo : Lo;
				Hi = Hi > WHi ? WHi : Hi;
				if (Lo > Hi)
				{
					continue;
				}
				Diff[Lo - WLo] += 1;
				Diff[Hi - WLo + 1] -= 1;
			}
			// each height scored by its exact voxels against the bits of its difference to the predicted height
			int Depth = 0, Best = -1;
			int64_t BestH = HCenter, BestScore = INT64_MIN;
			for (int32_t I = 0; I <= 2 * HeightWindow; ++I)
			{
				Depth += Diff[I];
				const int64_t H = WLo + I;
				const int64_t Score = int64_t(Depth) * MatchBitsX2 - 2 * SideBits(H - HPred);
				if (Score > BestScore)
				{
					BestScore = Score;
					Best = Depth;
					BestH = H;
				}
			}
			OutH = int32_t(BestH < INT32_MIN ? INT32_MIN : (BestH > INT32_MAX ? INT32_MAX : BestH));
			return Best;
		}

		inline int CountMatches(const uint8_t* V, const uint8_t* M, int32_t NZ, const FColumn& C)
		{
			int N = 0;
			for (int32_t Z = 0; Z < NZ; ++Z)
			{
				N += (M[Z] && PredictColumn(C, Z) == V[Z]) ? 1 : 0;
			}
			return N;
		}

		// Chooses one column's parameters: candidate folds (none, the steepest drop, the in-band minimum, the predicted
		// one), a least-squares line per fold (double precision; the result is stored as integers, so only the encoder
		// computes in floating point), slopes around it and the predicted slope, the best height for each, scored by exact
		// voxels against the side-data bits.
		inline FColumn FitColumn(const uint8_t* V, const uint8_t* M, int32_t NZ, const FColumn& Pred, int32_t* Diff)
		{
			int32_t Folds[5] = {};	// only the first NumFolds entries (the ones written) are read; zeroed anyway, as static analysis cannot see that
			int NumFolds = 0;
			auto AddFold = [&](int32_t F)
			{
				F = F < 0 ? 0 : (F > NZ ? NZ : F);
				for (int I = 0; I < NumFolds; ++I) { if (Folds[I] == F) { return; } }
				if (NumFolds < 5) { Folds[NumFolds++] = F; }
			};
			AddFold(0);
			AddFold(Pred.F);
			{
				int BestDrop = 0;
				int32_t DropZ = 0;
				int MinV = 256;
				int32_t MinZ = -1;
				for (int32_t Z = 0; Z + 1 < NZ; ++Z)
				{
					if (M[Z] && M[Z + 1] && int(V[Z]) - int(V[Z + 1]) > BestDrop)
					{
						BestDrop = int(V[Z]) - int(V[Z + 1]);
						DropZ = Z + 1;
					}
				}
				for (int32_t Z = 0; Z < NZ; ++Z)
				{
					if (M[Z] && V[Z] > 0 && V[Z] < 255 && V[Z] < MinV)
					{
						MinV = V[Z];
						MinZ = Z;
					}
				}
				if (BestDrop >= 16) { AddFold(DropZ); }
				if (MinZ >= 0) { AddFold(MinZ); }
			}
			FColumn Best = Pred;
			int64_t BestScore = INT64_MIN;
			auto Consider = [&](const FColumn& C, int Matches)
			{
				const int64_t Score = int64_t(Matches) * MatchBitsX2
					- 2 * (SideBits(int64_t(C.F) - Pred.F) + SideBits(int64_t(C.A) - Pred.A) + SideBits(int64_t(C.H) - Pred.H));
				if (Score > BestScore)
				{
					BestScore = Score;
					Best = C;
				}
			};
			Consider(Pred, CountMatches(V, M, NZ, Pred));
			for (int FI = 0; FI < NumFolds; ++FI)
			{
				const int32_t F = Folds[FI];
				// least-squares line of the unfolded in-band voxels
				double SN = 0, SZ = 0, SZZ = 0, SU = 0, SZU = 0;
				for (int32_t Z = 0; Z < NZ; ++Z)
				{
					if (M[Z] && V[Z] > 0 && V[Z] < 255)
					{
						const double U = Z < F ? 256.0 - V[Z] : double(V[Z]);
						SN += 1; SZ += Z; SZZ += double(Z) * Z; SU += U; SZU += double(Z) * U;
					}
				}
				const double Den = SN * SZZ - SZ * SZ;
				int32_t Slopes[16];
				int NumSlopes = 0;
				int64_t HCenter = Pred.H;
				if (SN >= 2 && Den > 0)
				{
					const double Beta = (SN * SZU - SZ * SU) / Den;
					const double Alpha = (SU - Beta * SZ) / SN;
					if (Beta > 1.0 / (1 << ColumnSlopeBits))
					{
						const int32_t A0 = int32_t(Beta * (1 << ColumnSlopeBits) + 0.5);
						static const int Steps[] = {0, -1, 1, -2, 2, -4, 4, -8, 8};
						for (int D : Steps) { if (A0 + D > 0) { Slopes[NumSlopes++] = A0 + D; } }
						const double H0 = (128.0 - Alpha) / Beta * double(1 << ColumnHeightBits);
						HCenter = H0 > 1e9 ? int64_t(1e9) : (H0 < -1e9 ? int64_t(-1e9) : int64_t(H0 < 0 ? H0 - 0.5 : H0 + 0.5));
					}
				}
				if (Pred.A > 0) { Slopes[NumSlopes++] = Pred.A; }
				for (int SI = 0; SI < NumSlopes; ++SI)
				{
					FColumn C;
					C.F = F;
					C.A = Slopes[SI];
					const int Matches = BestHeight(V, M, NZ, C.A, F, HCenter, Pred.H, C.H, Diff);
					Consider(C, Matches);
					if (Pred.H < HCenter - HeightWindow || Pred.H > HCenter + HeightWindow)
					{
						FColumn CP = C;
						CP.H = Pred.H;
						Consider(CP, CountMatches(V, M, NZ, CP));
					}
				}
			}
			return Best;
		}

		// Fits every column of the mip's voxel grid from the merged volume (Vol, Mask: NZ x NY x NX, x fastest) and
		// writes the side data into Side (returns its size).
		inline uint64_t EncodeColumns(const uint8_t* Vol, const uint8_t* Mask, uint32_t NX, uint32_t NY, uint32_t NZ, FColumn* Columns, uint8_t* Side)
		{
			int32_t* Diff = new int32_t[2 * HeightWindow + 2];
			uint8_t* ColV = new uint8_t[NZ];
			uint8_t* ColM = new uint8_t[NZ];
			int32_t* Fields[3];
			const uint64_t Count = uint64_t(NX) * NY;
			int32_t* Temp = new int32_t[size_t(Count) * 3];
			Fields[0] = Temp; Fields[1] = Temp + Count; Fields[2] = Temp + 2 * Count;
			for (uint32_t Y = 0; Y < NY; ++Y)
			{
				for (uint32_t X = 0; X < NX; ++X)
				{
					for (uint32_t Z = 0; Z < NZ; ++Z)
					{
						const uint64_t I = (uint64_t(Z) * NY + Y) * NX + X;
						ColV[Z] = Vol[I];
						ColM[Z] = Mask[I];
					}
					FColumn Pred;
					Pred.F = int32_t(PredictParam(Fields[0], NX, X, Y));
					Pred.A = int32_t(PredictParam(Fields[1], NX, X, Y));
					Pred.H = int32_t(PredictParam(Fields[2], NX, X, Y));
					const FColumn C = FitColumn(ColV, ColM, int32_t(NZ), Pred, Diff);
					const uint64_t I = uint64_t(Y) * NX + X;
					Columns[I] = C;
					Fields[0][I] = C.F;
					Fields[1][I] = C.A;
					Fields[2][I] = C.H;
				}
			}
			uint64_t Pos = 8;
			uint32_t Lens[2] = {0, 0};
			for (int K = 0; K < 3; ++K)
			{
				const uint64_t Start = Pos;
				for (uint32_t Y = 0; Y < NY; ++Y)
				{
					for (uint32_t X = 0; X < NX; ++X)
					{
						const int64_t D = int64_t(Fields[K][uint64_t(Y) * NX + X]) - PredictParam(Fields[K], NX, X, Y);
						Pos += PutVarint(Side + Pos, D);
					}
				}
				if (K < 2) { Lens[K] = uint32_t(Pos - Start); }
			}
			WriteU32(Side, Lens[0]);
			WriteU32(Side + 4, Lens[1]);
			delete[] Temp;
			delete[] ColM;
			delete[] ColV;
			delete[] Diff;
			return Pos;
		}

		inline uint64_t MaxSideBytes(const FMipShape& S)
		{
			return 8 + (uint64_t(S.SizeX) * 7 + 1) * (uint64_t(S.SizeY) * 7 + 1) * 3 * 10;
		}
	}

	// An upper bound of Encode's output (the caller allocates it).
	inline uint64_t MaxPackedBytes(const FMipShape& S)
	{
		return HeaderBytes + BitmapBytes(S) + Private::MaxSideBytes(S) + uint64_t(S.NumBricks) * BrickBytes;
	}

	// Packs one raw mip (Raw: RawBytes(Shape) bytes) into Out (OutCapacity >= MaxPackedBytes(Shape)). Ranks the modes by
	// Cost (or the built-in estimate), or uses ForcedMode (0..ModeCount-1). The result is decoded again and compared byte
	// for byte with Raw; any difference, a table that is not in the builder's cell order, shared planes that disagree, or
	// no size gain keeps the mip raw (PackedSize 0).
	inline FEncodeResult Encode(const uint8_t* Raw, uint64_t RawSize, const FMipShape& Shape, uint8_t* Out, uint64_t OutCapacity,
		int ForcedMode = -1, FCostFunction Cost = nullptr, void* CostContext = nullptr)
	{
		using namespace Private;
		FEncodeResult Result;
		if (!ShapeIsValid(Shape) || !Raw || RawSize != RawBytes(Shape) || !Out || OutCapacity < MaxPackedBytes(Shape))
		{
			Result.RawReason = "shape";
			return Result;
		}
		const uint64_t Cells = NumCells(Shape);
		const uint8_t* Table = Raw;
		const uint8_t* Bricks = Raw + Cells * 4;

		// 1. The table must be the builder's: bricks numbered 0, 1, 2, ... in cell order.
		{
			uint32_t Next = 0;
			for (uint64_t Cell = 0; Cell < Cells; ++Cell)
			{
				const uint32_t Index = ReadU32(Table + Cell * 4);
				if (Index != InvalidBrick)
				{
					if (Index != Next)
					{
						Result.RawReason = "table order";
						return Result;
					}
					++Next;
				}
			}
			if (Next != Shape.NumBricks)
			{
				Result.RawReason = "brick count";
				return Result;
			}
		}

		// 2. Every copied face voxel must equal each of its copy sources; count the coded face voxels.
		uint64_t FaceCount = 0;
		bool bPlanesAgree = true;
		ForEachBrick(Shape, Table, Bricks, [&](uint32_t Index, const FNeighbours& N, uint32_t, uint32_t, uint32_t)
		{
			const uint8_t* Brick = Bricks + uint64_t(Index) * BrickBytes;
			ForEachFaceVoxel([&](int X, int Y, int Z)
			{
				const int V = Brick[Z * 64 + Y * 8 + X];
				const bool bZ = Z == 0 && N.Z, bY = Y == 0 && N.Y, bX = X == 0 && N.X;
				if (bZ && N.Z[7 * 64 + Y * 8 + X] != V) { bPlanesAgree = false; }
				if (bY && N.Y[Z * 64 + 7 * 8 + X] != V) { bPlanesAgree = false; }
				if (bX && N.X[Z * 64 + Y * 8 + 7] != V) { bPlanesAgree = false; }
				if (!bZ && !bY && !bX) { ++FaceCount; }
			});
		});
		if (!bPlanesAgree)
		{
			Result.RawReason = "shared planes differ";
			return Result;
		}
		if (FaceCount > 0xFFFFFFFFull)
		{
			Result.RawReason = "size";
			return Result;
		}
		const uint64_t InteriorTotal = uint64_t(Shape.NumBricks) * InteriorBytes;
		const uint64_t BaseSize = HeaderBytes + BitmapBytes(Shape) + FaceCount + InteriorTotal;
		if (BaseSize >= RawSize)
		{
			Result.RawReason = "no gain";
			return Result;
		}

		// 3. The header and the occupancy (the same for every mode).
		uint8_t* P = Out;
		WriteU32(P, Magic);
		P[4] = Version;
		P[5] = 0;
		WriteU16(P + 6, 0);
		WriteU16(P + 8, uint16_t(Shape.SizeX));
		WriteU16(P + 10, uint16_t(Shape.SizeY));
		WriteU16(P + 12, uint16_t(Shape.SizeZ));
		WriteU16(P + 14, 0);
		WriteU32(P + 16, Shape.NumBricks);
		WriteU32(P + 20, uint32_t(FaceCount));
		WriteU32(P + 24, 0);
		uint8_t* const Bitmap = P + HeaderBytes;
		memset(Bitmap, 0, size_t(BitmapBytes(Shape)));
		for (uint64_t Cell = 0; Cell < Cells; ++Cell)
		{
			if (ReadU32(Table + Cell * 4) != InvalidBrick)
			{
				Bitmap[Cell >> 3] |= uint8_t(1u << (Cell & 7));
			}
		}
		uint8_t* const Side = Bitmap + BitmapBytes(Shape);

		// The column mode's inputs: the merged volume of the stored voxels and its mask.
		const uint32_t NX = 7 * Shape.SizeX + 1, NY = 7 * Shape.SizeY + 1, NZ = 7 * Shape.SizeZ + 1;
		const uint64_t VolumeVoxels = uint64_t(NX) * NY * NZ;

		// Writes the face and interior residuals of Mode after SideBytes of side data; returns the packed size.
		FColumn* Columns = nullptr;
		auto WriteMode = [&](int Mode, uint64_t SideBytes) -> uint64_t
		{
			P[5] = uint8_t(Mode);
			WriteU32(P + 24, uint32_t(SideBytes));
			uint8_t* Face = Side + SideBytes;
			uint8_t* const Interior = Face + FaceCount;
			ForEachBrick(Shape, Table, Bricks, [&](uint32_t Index, const FNeighbours& N, uint32_t BX, uint32_t BY, uint32_t BZ)
			{
				const uint8_t* Brick = Bricks + uint64_t(Index) * BrickBytes;
				ForEachFaceVoxel([&](int X, int Y, int Z)
				{
					int Copy;
					if (!CopySource(N, X, Y, Z, &Copy))
					{
						const int Pred = Mode == ModeColumn
							? PredictColumn(Columns[(uint64_t(BY) * 7 + Y) * NX + uint64_t(BX) * 7 + X], int32_t(BZ * 7 + Z))
							: PredictFace(Brick, X, Y, Z);
						*Face++ = uint8_t((Brick[Z * 64 + Y * 8 + X] - Pred) & 255);
					}
				});
				uint8_t* R = Interior + uint64_t(Index) * InteriorBytes;
				if (Mode == ModeColumn)
				{
					for (int Z = 1; Z < 8; ++Z)
					{
						for (int Y = 1; Y < 8; ++Y)
						{
							for (int X = 1; X < 8; ++X)
							{
								const int Pred = PredictColumn(Columns[(uint64_t(BY) * 7 + Y) * NX + uint64_t(BX) * 7 + X], int32_t(BZ * 7 + Z));
								R[ColumnInteriorIndex(X, Y, Z)] = uint8_t((Brick[Z * 64 + Y * 8 + X] - Pred) & 255);
							}
						}
					}
				}
				else
				{
					EncodeInteriorMode(Mode, Brick, R);
				}
			});
			return BaseSize + SideBytes;
		};
		auto ModeCost = [&](uint64_t Size) -> uint64_t
		{
			if (Cost)
			{
				return Cost(Out, Size, CostContext);
			}
			// the side data and the residuals (the parts that differ between modes)
			return EstimateCost(Side, Size - HeaderBytes - BitmapBytes(Shape));
		};

		// 4. Every mode (or the forced one), ranked by cost; the column mode only for a volume small enough to merge.
		const bool bColumnPossible = VolumeVoxels <= (uint64_t(1) << 26);
		int Mode = ForcedMode;
		if (Mode == ModeColumn && !bColumnPossible)
		{
			Result.RawReason = "column mode: volume too large";
			return Result;
		}
		uint64_t ColumnSideBytes = 0;
		auto PrepareColumns = [&]()
		{
			uint8_t* Vol = new uint8_t[size_t(VolumeVoxels)];
			uint8_t* Mask = new uint8_t[size_t(VolumeVoxels)];
			memset(Vol, 0, size_t(VolumeVoxels));
			memset(Mask, 0, size_t(VolumeVoxels));
			ForEachBrick(Shape, Table, Bricks, [&](uint32_t Index, const FNeighbours&, uint32_t BX, uint32_t BY, uint32_t BZ)
			{
				const uint8_t* Brick = Bricks + uint64_t(Index) * BrickBytes;
				for (int Z = 0; Z < 8; ++Z)
				{
					for (int Y = 0; Y < 8; ++Y)
					{
						const uint64_t Row = ((uint64_t(BZ) * 7 + Z) * NY + uint64_t(BY) * 7 + Y) * NX + uint64_t(BX) * 7;
						memcpy(Vol + Row, Brick + Z * 64 + Y * 8, 8);
						memset(Mask + Row, 1, 8);
					}
				}
			});
			Columns = new FColumn[size_t(uint64_t(NX) * NY)];
			ColumnSideBytes = EncodeColumns(Vol, Mask, NX, NY, NZ, Columns, Side);
			delete[] Mask;
			delete[] Vol;
		};
		if (Mode < 0 || Mode >= ModeCount)
		{
			uint64_t BestCost = 0;
			Mode = -1;
			for (int M = 0; M < ModeCount; ++M)
			{
				uint64_t Size;
				if (M == ModeColumn)
				{
					if (!bColumnPossible)
					{
						continue;
					}
					PrepareColumns();
					Size = WriteMode(M, ColumnSideBytes);
				}
				else
				{
					Size = WriteMode(M, 0);
				}
				if (Size >= RawSize)
				{
					continue;	// a packed mip must be smaller than the raw one
				}
				const uint64_t C = ModeCost(Size);
				if (Mode < 0 || C < BestCost)
				{
					BestCost = C;
					Mode = M;
				}
			}
			if (Mode < 0)
			{
				delete[] Columns;
				Result.RawReason = "no gain";
				return Result;
			}
		}
		else if (Mode == ModeColumn)
		{
			PrepareColumns();
		}
		const uint64_t PackedSize = WriteMode(Mode, Mode == ModeColumn ? ColumnSideBytes : 0);
		delete[] Columns;
		if (PackedSize >= RawSize)
		{
			Result.RawReason = "no gain";
			return Result;
		}

		// 5. The round trip: the packed mip must decode to exactly the raw bytes.
		uint8_t* Check = new uint8_t[size_t(RawSize)];
		const bool bSame = Decode(Out, PackedSize, Shape, Check, RawSize) && memcmp(Check, Raw, size_t(RawSize)) == 0;
		delete[] Check;
		if (!bSame)
		{
			Result.RawReason = "round trip";
			return Result;
		}
		Result.Mode = Mode;
		Result.PackedSize = PackedSize;
		return Result;
	}
}
