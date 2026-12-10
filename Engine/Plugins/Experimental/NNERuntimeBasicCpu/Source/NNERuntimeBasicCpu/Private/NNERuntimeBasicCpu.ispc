// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

static const uniform float ExpMinInput = -87.0f;

inline float NNERuntimeBasicCPUTanH(const float X, const float Min = -10.0f, const float Max = 10.0f)
{
	const float Exp2X = exp(2.0f * clamp(X, Min, Max));
	return (Exp2X - 1) / (Exp2X + 1);
}

inline float NNERuntimeBasicCPUSigmoid(const float X)
{
	return 1.0f / (1.0f + exp(-X));
}

inline float NNERuntimeBasicCPUGELU(const float X)
{
	return X * NNERuntimeBasicCPUSigmoid(1.702f * X);
}

inline float NNERuntimeBasicCPUSquare(const float X)
{
	return X * X;
}

export void NNERuntimeBasicCPUOperatorNormalize(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Mean[],
	uniform const float Std[],
	uniform const int BatchNum,
	uniform const int InputOutputNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... InputOutputNum)
	{
		Output[BatchIdx * OutputStride + Idx] = (Input[BatchIdx * InputStride + Idx] - Mean[Idx]) / Std[Idx];
	}
}

export void NNERuntimeBasicCPUOperatorDenormalize(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Mean[],
	uniform const float Std[],
	uniform const int BatchNum,
	uniform const int InputOutputNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... InputOutputNum)
	{
		Output[BatchIdx * OutputStride + Idx] = (Input[BatchIdx * InputStride + Idx] * Std[Idx]) + Mean[Idx];
	}
}

export void NNERuntimeBasicCPUOperatorClamp(
	uniform float Output[],
	uniform const float Input[],
	uniform const float MinValues[],
	uniform const float MaxValues[],
	uniform const int BatchNum,
	uniform const int InputOutputNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... InputOutputNum)
	{
		Output[BatchIdx * OutputStride + Idx] = clamp(Input[BatchIdx * InputStride + Idx], MinValues[Idx], MaxValues[Idx]);
	}
}

export void NNERuntimeBasicCPUOperatorLinear(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Weights[],
	uniform const float Biases[],
	uniform const int BatchNum,
	uniform const int ColNum,
	uniform const int RowNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchNum; BatchIdx++)
	{
		uniform const int BatchInputOffset = BatchIdx * InputStride;
		uniform const int BatchOutputOffset = BatchIdx * OutputStride;

		foreach(ColIdx = 0 ... ColNum)
		{
			Output[BatchOutputOffset + ColIdx] = Biases[ColIdx];
		}

		for (uniform int RowIdx = 0; RowIdx < RowNum; RowIdx++)
		{
			uniform const int RowOffset = RowIdx * ColNum;

			uniform const float Value = Input[BatchInputOffset + RowIdx];

			if (Value != 0.0f)
			{
				foreach(ColIdx = 0 ... ColNum)
				{
					Output[BatchOutputOffset + ColIdx] += Value * Weights[RowOffset + ColIdx];
				}
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorCompressedLinear(
	uniform float Output[],
	uniform const float Input[],
	uniform const uint16 Weights[],
	uniform const float WeightOffsets[],
	uniform const float WeightScales[],
	uniform const float Biases[],
	uniform const int BatchNum,
	uniform const int ColNum,
	uniform const int RowNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchNum; BatchIdx++)
	{
		uniform const int BatchInputOffset = BatchIdx * InputStride;
		uniform const int BatchOutputOffset = BatchIdx * OutputStride;

		foreach(ColIdx = 0 ... ColNum)
		{
			Output[BatchOutputOffset + ColIdx] = Biases[ColIdx];
		}

		uniform float WeightOffsetSum = 0.0f;

		for (uniform int RowIdx = 0; RowIdx < RowNum; RowIdx++)
		{
			uniform const int RowOffset = RowIdx * ColNum;

			uniform const float Value = Input[BatchInputOffset + RowIdx];

			WeightOffsetSum += Value * WeightOffsets[RowIdx];

			uniform const float Scale = Value * WeightScales[RowIdx];

			if (Scale != 0.0f)
			{
				foreach(ColIdx = 0 ... ColNum)
				{
					Output[BatchOutputOffset + ColIdx] += Scale * Weights[RowOffset + ColIdx];
				}
			}
		}

		foreach(ColIdx = 0 ... ColNum)
		{
			Output[BatchOutputOffset + ColIdx] += WeightOffsetSum;
		}
	}
}

// Number of input rows for which the indices of the non-zero inputs are gathered at a time in the optimized linear
// operators. A smaller chunk is used when processing four batch items at a time as their outputs already take up
// a lot of the L1 cache for wide layers.
#define NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK 256
#define NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK_BATCHED 64

// Linear layers with at most this many weights (i.e. which easily fit in cache) use the small matrix path
#define NNE_RUNTIME_BASIC_CPU_LINEAR_SMALL_WEIGHT_NUM 32768

// Compressed linear layers with at least this many weights (512KB, the size of a typical L2 cache) use the streaming
// path when evaluating a single batch item, along with the number of rows ahead to prefetch
#define NNE_RUNTIME_BASIC_CPU_COMPRESSED_LINEAR_STREAMING_WEIGHT_NUM 262144
#define NNE_RUNTIME_BASIC_CPU_COMPRESSED_LINEAR_STREAMING_PREFETCH_ROWS 16

// The optimized linear operators below compute the same thing as the simple versions above, which are kept
// for reference, but are structured as follows:
//
// - Four batch items are processed at a time so that each read of the weights is re-used four times.
//
// - Rows for which the input is zero (for all batch items being processed) are skipped by first gathering
//   the indices of the non-zero rows. This is common after ReLU activations.
//
// - For large matrices the weights are read row-by-row which is sequential in memory, and four rows are
//   accumulated into the output at a time to reduce the number of reads and writes of the output (which stays
//   in L1) relative to the reads of the weights. Reading the weights in a strided order to keep a block of
//   outputs in registers performs much worse once the weights no longer fit in cache.
//
// - For small matrices the weights stay in cache, so blocks of outputs are kept in registers while
//   accumulating all the rows, and the weights are read in a strided order. These use programIndex and
//   programCount explicitly to keep several vectors of outputs in registers - versions using foreach with
//   a single vector of outputs were 1.5-2.5x slower due to the per-row overheads.
//
// - For the compressed linear operator with a single batch item, the weight rows of the next block are
//   prefetched. The rows are short (two bytes per weight), so the hardware prefetcher does not handle them
//   well when rows are skipped. This does not help (and slightly hurts) the uncompressed version.
//
// - For large compressed linear layers with a single batch item the weights are unlikely to still be in cache
//   from the previous evaluation, and in that case (when the input is dense) accumulating one row at a time (a single sequential stream
//   of weights) while prefetching rows far ahead into L2 is up to 1.8x faster than the four row version. When
//   the weights are in cache it is slower for 512x512 layers but still faster for 1024x1024 layers.
//
// The order of accumulation is different to the simple versions so results can differ by small numerical errors.

static inline uniform int NNERuntimeBasicCPUGatherNonZeroRows1(
	uniform int RowIndices[],
	uniform const float Input0[],
	uniform const int RowStart,
	uniform const int RowEnd)
{
	uniform int RowIndexNum = 0;

	foreach (RowIdx = RowStart ... RowEnd)
	{
		if (Input0[RowIdx] != 0.0f)
		{
			RowIndexNum += packed_store_active(&RowIndices[RowIndexNum], RowIdx);
		}
	}

	return RowIndexNum;
}

static inline uniform int NNERuntimeBasicCPUGatherNonZeroRows4(
	uniform int RowIndices[],
	uniform const float Input0[],
	uniform const float Input1[],
	uniform const float Input2[],
	uniform const float Input3[],
	uniform const int RowStart,
	uniform const int RowEnd)
{
	uniform int RowIndexNum = 0;

	foreach (RowIdx = RowStart ... RowEnd)
	{
		if (Input0[RowIdx] != 0.0f || Input1[RowIdx] != 0.0f || Input2[RowIdx] != 0.0f || Input3[RowIdx] != 0.0f)
		{
			RowIndexNum += packed_store_active(&RowIndices[RowIndexNum], RowIdx);
		}
	}

	return RowIndexNum;
}

static inline void NNERuntimeBasicCPULinearAccumulate1(
	uniform float Output0[],
	uniform const float Input0[],
	uniform const float Weights[],
	uniform const int ColNum,
	uniform const int RowIndices[],
	uniform const int RowIndexNum)
{
	uniform int RowIndexIdx = 0;

	for (; RowIndexIdx + 4 <= RowIndexNum; RowIndexIdx += 4)
	{
		uniform const int RowIdx0 = RowIndices[RowIndexIdx + 0];
		uniform const int RowIdx1 = RowIndices[RowIndexIdx + 1];
		uniform const int RowIdx2 = RowIndices[RowIndexIdx + 2];
		uniform const int RowIdx3 = RowIndices[RowIndexIdx + 3];

		uniform const float* uniform Row0 = Weights + RowIdx0 * ColNum;
		uniform const float* uniform Row1 = Weights + RowIdx1 * ColNum;
		uniform const float* uniform Row2 = Weights + RowIdx2 * ColNum;
		uniform const float* uniform Row3 = Weights + RowIdx3 * ColNum;

		uniform const float Value0 = Input0[RowIdx0], Value1 = Input0[RowIdx1], Value2 = Input0[RowIdx2], Value3 = Input0[RowIdx3];

		foreach (ColIdx = 0 ... ColNum)
		{
			Output0[ColIdx] = (((Output0[ColIdx] + Value0 * Row0[ColIdx]) + Value1 * Row1[ColIdx]) + Value2 * Row2[ColIdx]) + Value3 * Row3[ColIdx];
		}
	}

	for (; RowIndexIdx < RowIndexNum; RowIndexIdx++)
	{
		uniform const int RowIdx = RowIndices[RowIndexIdx];
		uniform const float* uniform Row = Weights + RowIdx * ColNum;
		uniform const float Value = Input0[RowIdx];

		foreach (ColIdx = 0 ... ColNum)
		{
			Output0[ColIdx] += Value * Row[ColIdx];
		}
	}
}

static inline void NNERuntimeBasicCPULinearAccumulate4(
	uniform float Output0[],
	uniform float Output1[],
	uniform float Output2[],
	uniform float Output3[],
	uniform const float Input0[],
	uniform const float Input1[],
	uniform const float Input2[],
	uniform const float Input3[],
	uniform const float Weights[],
	uniform const int ColNum,
	uniform const int RowIndices[],
	uniform const int RowIndexNum)
{
	uniform int RowIndexIdx = 0;

	for (; RowIndexIdx + 4 <= RowIndexNum; RowIndexIdx += 4)
	{
		uniform const int RowIdx0 = RowIndices[RowIndexIdx + 0];
		uniform const int RowIdx1 = RowIndices[RowIndexIdx + 1];
		uniform const int RowIdx2 = RowIndices[RowIndexIdx + 2];
		uniform const int RowIdx3 = RowIndices[RowIndexIdx + 3];

		uniform const float* uniform Row0 = Weights + RowIdx0 * ColNum;
		uniform const float* uniform Row1 = Weights + RowIdx1 * ColNum;
		uniform const float* uniform Row2 = Weights + RowIdx2 * ColNum;
		uniform const float* uniform Row3 = Weights + RowIdx3 * ColNum;

		uniform const float Value00 = Input0[RowIdx0], Value01 = Input0[RowIdx1], Value02 = Input0[RowIdx2], Value03 = Input0[RowIdx3];
		uniform const float Value10 = Input1[RowIdx0], Value11 = Input1[RowIdx1], Value12 = Input1[RowIdx2], Value13 = Input1[RowIdx3];
		uniform const float Value20 = Input2[RowIdx0], Value21 = Input2[RowIdx1], Value22 = Input2[RowIdx2], Value23 = Input2[RowIdx3];
		uniform const float Value30 = Input3[RowIdx0], Value31 = Input3[RowIdx1], Value32 = Input3[RowIdx2], Value33 = Input3[RowIdx3];

		foreach (ColIdx = 0 ... ColNum)
		{
			const float Weight0 = Row0[ColIdx];
			const float Weight1 = Row1[ColIdx];
			const float Weight2 = Row2[ColIdx];
			const float Weight3 = Row3[ColIdx];

			Output0[ColIdx] = (((Output0[ColIdx] + Value00 * Weight0) + Value01 * Weight1) + Value02 * Weight2) + Value03 * Weight3;
			Output1[ColIdx] = (((Output1[ColIdx] + Value10 * Weight0) + Value11 * Weight1) + Value12 * Weight2) + Value13 * Weight3;
			Output2[ColIdx] = (((Output2[ColIdx] + Value20 * Weight0) + Value21 * Weight1) + Value22 * Weight2) + Value23 * Weight3;
			Output3[ColIdx] = (((Output3[ColIdx] + Value30 * Weight0) + Value31 * Weight1) + Value32 * Weight2) + Value33 * Weight3;
		}
	}

	for (; RowIndexIdx < RowIndexNum; RowIndexIdx++)
	{
		uniform const int RowIdx = RowIndices[RowIndexIdx];
		uniform const float* uniform Row = Weights + RowIdx * ColNum;
		uniform const float Value0 = Input0[RowIdx], Value1 = Input1[RowIdx], Value2 = Input2[RowIdx], Value3 = Input3[RowIdx];

		foreach (ColIdx = 0 ... ColNum)
		{
			const float Weight = Row[ColIdx];
			Output0[ColIdx] += Value0 * Weight;
			Output1[ColIdx] += Value1 * Weight;
			Output2[ColIdx] += Value2 * Weight;
			Output3[ColIdx] += Value3 * Weight;
		}
	}
}

static inline void NNERuntimeBasicCPULinearAccumulateSmall1(
	uniform float Output0[],
	uniform const float Input0[],
	uniform const float Weights[],
	uniform const int ColNum,
	uniform const int RowIndices[],
	uniform const int RowIndexNum)
{
	uniform int ColIdx = 0;

	for (; ColIdx + 4 * programCount <= ColNum; ColIdx += 4 * programCount)
	{
		float Acc0 = Output0[ColIdx + 0 * programCount + programIndex];
		float Acc1 = Output0[ColIdx + 1 * programCount + programIndex];
		float Acc2 = Output0[ColIdx + 2 * programCount + programIndex];
		float Acc3 = Output0[ColIdx + 3 * programCount + programIndex];

		for (uniform int RowIndexIdx = 0; RowIndexIdx < RowIndexNum; RowIndexIdx++)
		{
			uniform const int RowIdx = RowIndices[RowIndexIdx];
			uniform const float* uniform Row = Weights + RowIdx * ColNum + ColIdx;
			uniform const float Value = Input0[RowIdx];

			Acc0 += Value * Row[0 * programCount + programIndex];
			Acc1 += Value * Row[1 * programCount + programIndex];
			Acc2 += Value * Row[2 * programCount + programIndex];
			Acc3 += Value * Row[3 * programCount + programIndex];
		}

		Output0[ColIdx + 0 * programCount + programIndex] = Acc0;
		Output0[ColIdx + 1 * programCount + programIndex] = Acc1;
		Output0[ColIdx + 2 * programCount + programIndex] = Acc2;
		Output0[ColIdx + 3 * programCount + programIndex] = Acc3;
	}

	foreach (Col = ColIdx ... ColNum)
	{
		float Acc = Output0[Col];

		for (uniform int RowIndexIdx = 0; RowIndexIdx < RowIndexNum; RowIndexIdx++)
		{
			uniform const int RowIdx = RowIndices[RowIndexIdx];
			Acc += Input0[RowIdx] * Weights[RowIdx * ColNum + Col];
		}

		Output0[Col] = Acc;
	}
}

static inline void NNERuntimeBasicCPULinearAccumulateSmall4(
	uniform float Output0[],
	uniform float Output1[],
	uniform float Output2[],
	uniform float Output3[],
	uniform const float Input0[],
	uniform const float Input1[],
	uniform const float Input2[],
	uniform const float Input3[],
	uniform const float Weights[],
	uniform const int ColNum,
	uniform const int RowIndices[],
	uniform const int RowIndexNum)
{
	uniform int ColIdx = 0;

	for (; ColIdx + 2 * programCount <= ColNum; ColIdx += 2 * programCount)
	{
		float Acc00 = Output0[ColIdx + programIndex], Acc01 = Output0[ColIdx + programCount + programIndex];
		float Acc10 = Output1[ColIdx + programIndex], Acc11 = Output1[ColIdx + programCount + programIndex];
		float Acc20 = Output2[ColIdx + programIndex], Acc21 = Output2[ColIdx + programCount + programIndex];
		float Acc30 = Output3[ColIdx + programIndex], Acc31 = Output3[ColIdx + programCount + programIndex];

		for (uniform int RowIndexIdx = 0; RowIndexIdx < RowIndexNum; RowIndexIdx++)
		{
			uniform const int RowIdx = RowIndices[RowIndexIdx];
			uniform const float* uniform Row = Weights + RowIdx * ColNum + ColIdx;
			const float Weight0 = Row[programIndex];
			const float Weight1 = Row[programCount + programIndex];
			uniform const float Value0 = Input0[RowIdx], Value1 = Input1[RowIdx], Value2 = Input2[RowIdx], Value3 = Input3[RowIdx];

			Acc00 += Value0 * Weight0; Acc01 += Value0 * Weight1;
			Acc10 += Value1 * Weight0; Acc11 += Value1 * Weight1;
			Acc20 += Value2 * Weight0; Acc21 += Value2 * Weight1;
			Acc30 += Value3 * Weight0; Acc31 += Value3 * Weight1;
		}

		Output0[ColIdx + programIndex] = Acc00; Output0[ColIdx + programCount + programIndex] = Acc01;
		Output1[ColIdx + programIndex] = Acc10; Output1[ColIdx + programCount + programIndex] = Acc11;
		Output2[ColIdx + programIndex] = Acc20; Output2[ColIdx + programCount + programIndex] = Acc21;
		Output3[ColIdx + programIndex] = Acc30; Output3[ColIdx + programCount + programIndex] = Acc31;
	}

	foreach (Col = ColIdx ... ColNum)
	{
		float Acc0 = Output0[Col], Acc1 = Output1[Col], Acc2 = Output2[Col], Acc3 = Output3[Col];

		for (uniform int RowIndexIdx = 0; RowIndexIdx < RowIndexNum; RowIndexIdx++)
		{
			uniform const int RowIdx = RowIndices[RowIndexIdx];
			const float Weight = Weights[RowIdx * ColNum + Col];
			Acc0 += Input0[RowIdx] * Weight;
			Acc1 += Input1[RowIdx] * Weight;
			Acc2 += Input2[RowIdx] * Weight;
			Acc3 += Input3[RowIdx] * Weight;
		}

		Output0[Col] = Acc0; Output1[Col] = Acc1; Output2[Col] = Acc2; Output3[Col] = Acc3;
	}
}

static inline void NNERuntimeBasicCPULinearOptimized(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Weights[],
	uniform const float Biases[],
	uniform const int BatchNum,
	uniform const int ColNum,
	uniform const int RowNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	uniform const bool bSmall = RowNum * ColNum <= NNE_RUNTIME_BASIC_CPU_LINEAR_SMALL_WEIGHT_NUM;

	uniform int RowIndices[NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK];

	uniform int BatchIdx = 0;

	for (; BatchIdx + 4 <= BatchNum; BatchIdx += 4)
	{
		uniform const float* uniform Input0 = Input + (BatchIdx + 0) * InputStride;
		uniform const float* uniform Input1 = Input + (BatchIdx + 1) * InputStride;
		uniform const float* uniform Input2 = Input + (BatchIdx + 2) * InputStride;
		uniform const float* uniform Input3 = Input + (BatchIdx + 3) * InputStride;
		uniform float* uniform Output0 = Output + (BatchIdx + 0) * OutputStride;
		uniform float* uniform Output1 = Output + (BatchIdx + 1) * OutputStride;
		uniform float* uniform Output2 = Output + (BatchIdx + 2) * OutputStride;
		uniform float* uniform Output3 = Output + (BatchIdx + 3) * OutputStride;

		foreach (ColIdx = 0 ... ColNum)
		{
			const float Bias = Biases[ColIdx];
			Output0[ColIdx] = Bias;
			Output1[ColIdx] = Bias;
			Output2[ColIdx] = Bias;
			Output3[ColIdx] = Bias;
		}

		for (uniform int RowChunkStart = 0; RowChunkStart < RowNum; RowChunkStart += NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK_BATCHED)
		{
			uniform const int RowChunkEnd = min(RowChunkStart + NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK_BATCHED, RowNum);
			uniform const int RowIndexNum = NNERuntimeBasicCPUGatherNonZeroRows4(RowIndices, Input0, Input1, Input2, Input3, RowChunkStart, RowChunkEnd);

			if (bSmall)
			{
				NNERuntimeBasicCPULinearAccumulateSmall4(Output0, Output1, Output2, Output3, Input0, Input1, Input2, Input3, Weights, ColNum, RowIndices, RowIndexNum);
			}
			else
			{
				NNERuntimeBasicCPULinearAccumulate4(Output0, Output1, Output2, Output3, Input0, Input1, Input2, Input3, Weights, ColNum, RowIndices, RowIndexNum);
			}
		}
	}

	for (; BatchIdx < BatchNum; BatchIdx++)
	{
		uniform const float* uniform Input0 = Input + BatchIdx * InputStride;
		uniform float* uniform Output0 = Output + BatchIdx * OutputStride;

		foreach (ColIdx = 0 ... ColNum)
		{
			Output0[ColIdx] = Biases[ColIdx];
		}

		for (uniform int RowChunkStart = 0; RowChunkStart < RowNum; RowChunkStart += NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK)
		{
			uniform const int RowChunkEnd = min(RowChunkStart + NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK, RowNum);
			uniform const int RowIndexNum = NNERuntimeBasicCPUGatherNonZeroRows1(RowIndices, Input0, RowChunkStart, RowChunkEnd);

			if (bSmall)
			{
				NNERuntimeBasicCPULinearAccumulateSmall1(Output0, Input0, Weights, ColNum, RowIndices, RowIndexNum);
			}
			else
			{
				NNERuntimeBasicCPULinearAccumulate1(Output0, Input0, Weights, ColNum, RowIndices, RowIndexNum);
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorLinearOptimized(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Weights[],
	uniform const float Biases[],
	uniform const int BatchNum,
	uniform const int ColNum,
	uniform const int RowNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	NNERuntimeBasicCPULinearOptimized(Output, Input, Weights, Biases, BatchNum, ColNum, RowNum, OutputStride, InputStride);
}

export void NNERuntimeBasicCPUOperatorMultiLinearOptimized(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Weights[],
	uniform const float Biases[],
	uniform const int BatchNum,
	uniform const int BlockNum,
	uniform const int ColNum,
	uniform const int RowNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	// Each block is a linear layer acting on a slice of the input and output. Evaluating each block for the whole
	// batch at a time (rather than each batch item for all blocks) keeps the weights of each block in cache.

	for (uniform int BlockIdx = 0; BlockIdx < BlockNum; BlockIdx++)
	{
		NNERuntimeBasicCPULinearOptimized(
			Output + BlockIdx * ColNum,
			Input + BlockIdx * RowNum,
			Weights + BlockIdx * RowNum * ColNum,
			Biases + BlockIdx * ColNum,
			BatchNum,
			ColNum,
			RowNum,
			OutputStride,
			InputStride);
	}
}

static inline void NNERuntimeBasicCPUCompressedLinearAccumulate1(
	uniform float Output0[],
	uniform const uint16 Weights[],
	uniform const int ColNum,
	uniform const int RowIndices[],
	uniform const float RowScales0[],
	uniform const int RowIndexNum)
{
	uniform int RowIndexIdx = 0;

	for (; RowIndexIdx + 4 <= RowIndexNum; RowIndexIdx += 4)
	{
		uniform const uint16* uniform Row0 = Weights + RowIndices[RowIndexIdx + 0] * ColNum;
		uniform const uint16* uniform Row1 = Weights + RowIndices[RowIndexIdx + 1] * ColNum;
		uniform const uint16* uniform Row2 = Weights + RowIndices[RowIndexIdx + 2] * ColNum;
		uniform const uint16* uniform Row3 = Weights + RowIndices[RowIndexIdx + 3] * ColNum;

		uniform const float Scale0 = RowScales0[RowIndexIdx + 0];
		uniform const float Scale1 = RowScales0[RowIndexIdx + 1];
		uniform const float Scale2 = RowScales0[RowIndexIdx + 2];
		uniform const float Scale3 = RowScales0[RowIndexIdx + 3];

		// Prefetch the rows of the next block one cache line (32 weights) at a time, interleaved with the computation

		if (RowIndexIdx + 8 <= RowIndexNum)
		{
			uniform const uint16* uniform NextRow0 = Weights + RowIndices[RowIndexIdx + 4] * ColNum;
			uniform const uint16* uniform NextRow1 = Weights + RowIndices[RowIndexIdx + 5] * ColNum;
			uniform const uint16* uniform NextRow2 = Weights + RowIndices[RowIndexIdx + 6] * ColNum;
			uniform const uint16* uniform NextRow3 = Weights + RowIndices[RowIndexIdx + 7] * ColNum;

			uniform int ColIdx = 0;

			for (; ColIdx + 32 <= ColNum; ColIdx += 32)
			{
				prefetch_l1(&NextRow0[ColIdx]);
				prefetch_l1(&NextRow1[ColIdx]);
				prefetch_l1(&NextRow2[ColIdx]);
				prefetch_l1(&NextRow3[ColIdx]);

				foreach (Col = ColIdx ... ColIdx + 32)
				{
					Output0[Col] = (((Output0[Col] + Scale0 * Row0[Col]) + Scale1 * Row1[Col]) + Scale2 * Row2[Col]) + Scale3 * Row3[Col];
				}
			}

			foreach (Col = ColIdx ... ColNum)
			{
				Output0[Col] = (((Output0[Col] + Scale0 * Row0[Col]) + Scale1 * Row1[Col]) + Scale2 * Row2[Col]) + Scale3 * Row3[Col];
			}
		}
		else
		{
			foreach (ColIdx = 0 ... ColNum)
			{
				Output0[ColIdx] = (((Output0[ColIdx] + Scale0 * Row0[ColIdx]) + Scale1 * Row1[ColIdx]) + Scale2 * Row2[ColIdx]) + Scale3 * Row3[ColIdx];
			}
		}
	}

	for (; RowIndexIdx < RowIndexNum; RowIndexIdx++)
	{
		uniform const uint16* uniform Row = Weights + RowIndices[RowIndexIdx] * ColNum;
		uniform const float Scale = RowScales0[RowIndexIdx];

		foreach (ColIdx = 0 ... ColNum)
		{
			Output0[ColIdx] += Scale * Row[ColIdx];
		}
	}
}

static inline void NNERuntimeBasicCPUCompressedLinearAccumulateStreaming1(
	uniform float Output0[],
	uniform const uint16 Weights[],
	uniform const int ColNum,
	uniform const int RowIndices[],
	uniform const float RowScales0[],
	uniform const int RowIndexNum)
{
	for (uniform int RowIndexIdx = 0; RowIndexIdx < RowIndexNum; RowIndexIdx++)
	{
		uniform const uint16* uniform Row = Weights + RowIndices[RowIndexIdx] * ColNum;
		uniform const float Scale = RowScales0[RowIndexIdx];

		if (RowIndexIdx + NNE_RUNTIME_BASIC_CPU_COMPRESSED_LINEAR_STREAMING_PREFETCH_ROWS < RowIndexNum)
		{
			// Prefetch the row ahead one cache line (32 weights) at a time, interleaved with the computation

			uniform const uint16* uniform NextRow = Weights + RowIndices[RowIndexIdx + NNE_RUNTIME_BASIC_CPU_COMPRESSED_LINEAR_STREAMING_PREFETCH_ROWS] * ColNum;

			uniform int ColIdx = 0;

			for (; ColIdx + 32 <= ColNum; ColIdx += 32)
			{
				prefetch_l2(&NextRow[ColIdx]);

				foreach (Col = ColIdx ... ColIdx + 32)
				{
					Output0[Col] += Scale * Row[Col];
				}
			}

			foreach (Col = ColIdx ... ColNum)
			{
				Output0[Col] += Scale * Row[Col];
			}
		}
		else
		{
			foreach (ColIdx = 0 ... ColNum)
			{
				Output0[ColIdx] += Scale * Row[ColIdx];
			}
		}
	}
}

static inline void NNERuntimeBasicCPUCompressedLinearAccumulate4(
	uniform float Output0[],
	uniform float Output1[],
	uniform float Output2[],
	uniform float Output3[],
	uniform const uint16 Weights[],
	uniform const int ColNum,
	uniform const int RowIndices[],
	uniform const float RowScales0[],
	uniform const float RowScales1[],
	uniform const float RowScales2[],
	uniform const float RowScales3[],
	uniform const int RowIndexNum)
{
	uniform int RowIndexIdx = 0;

	for (; RowIndexIdx + 4 <= RowIndexNum; RowIndexIdx += 4)
	{
		uniform const uint16* uniform Row0 = Weights + RowIndices[RowIndexIdx + 0] * ColNum;
		uniform const uint16* uniform Row1 = Weights + RowIndices[RowIndexIdx + 1] * ColNum;
		uniform const uint16* uniform Row2 = Weights + RowIndices[RowIndexIdx + 2] * ColNum;
		uniform const uint16* uniform Row3 = Weights + RowIndices[RowIndexIdx + 3] * ColNum;

		uniform const float Scale00 = RowScales0[RowIndexIdx + 0], Scale01 = RowScales0[RowIndexIdx + 1], Scale02 = RowScales0[RowIndexIdx + 2], Scale03 = RowScales0[RowIndexIdx + 3];
		uniform const float Scale10 = RowScales1[RowIndexIdx + 0], Scale11 = RowScales1[RowIndexIdx + 1], Scale12 = RowScales1[RowIndexIdx + 2], Scale13 = RowScales1[RowIndexIdx + 3];
		uniform const float Scale20 = RowScales2[RowIndexIdx + 0], Scale21 = RowScales2[RowIndexIdx + 1], Scale22 = RowScales2[RowIndexIdx + 2], Scale23 = RowScales2[RowIndexIdx + 3];
		uniform const float Scale30 = RowScales3[RowIndexIdx + 0], Scale31 = RowScales3[RowIndexIdx + 1], Scale32 = RowScales3[RowIndexIdx + 2], Scale33 = RowScales3[RowIndexIdx + 3];

		foreach (ColIdx = 0 ... ColNum)
		{
			const float Weight0 = Row0[ColIdx];
			const float Weight1 = Row1[ColIdx];
			const float Weight2 = Row2[ColIdx];
			const float Weight3 = Row3[ColIdx];

			Output0[ColIdx] = (((Output0[ColIdx] + Scale00 * Weight0) + Scale01 * Weight1) + Scale02 * Weight2) + Scale03 * Weight3;
			Output1[ColIdx] = (((Output1[ColIdx] + Scale10 * Weight0) + Scale11 * Weight1) + Scale12 * Weight2) + Scale13 * Weight3;
			Output2[ColIdx] = (((Output2[ColIdx] + Scale20 * Weight0) + Scale21 * Weight1) + Scale22 * Weight2) + Scale23 * Weight3;
			Output3[ColIdx] = (((Output3[ColIdx] + Scale30 * Weight0) + Scale31 * Weight1) + Scale32 * Weight2) + Scale33 * Weight3;
		}
	}

	for (; RowIndexIdx < RowIndexNum; RowIndexIdx++)
	{
		uniform const uint16* uniform Row = Weights + RowIndices[RowIndexIdx] * ColNum;
		uniform const float Scale0 = RowScales0[RowIndexIdx], Scale1 = RowScales1[RowIndexIdx], Scale2 = RowScales2[RowIndexIdx], Scale3 = RowScales3[RowIndexIdx];

		foreach (ColIdx = 0 ... ColNum)
		{
			const float Weight = Row[ColIdx];
			Output0[ColIdx] += Scale0 * Weight;
			Output1[ColIdx] += Scale1 * Weight;
			Output2[ColIdx] += Scale2 * Weight;
			Output3[ColIdx] += Scale3 * Weight;
		}
	}
}

export void NNERuntimeBasicCPUOperatorCompressedLinearOptimized(
	uniform float Output[],
	uniform const float Input[],
	uniform const uint16 Weights[],
	uniform const float WeightOffsets[],
	uniform const float WeightScales[],
	uniform const float Biases[],
	uniform const int BatchNum,
	uniform const int ColNum,
	uniform const int RowNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	uniform const bool bStreaming = RowNum * ColNum >= NNE_RUNTIME_BASIC_CPU_COMPRESSED_LINEAR_STREAMING_WEIGHT_NUM;

	uniform int RowIndices[NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK];
	uniform float RowScales0[NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK];
	uniform float RowScales1[NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK_BATCHED];
	uniform float RowScales2[NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK_BATCHED];
	uniform float RowScales3[NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK_BATCHED];

	uniform int BatchIdx = 0;

	for (; BatchIdx + 4 <= BatchNum; BatchIdx += 4)
	{
		uniform const float* uniform Input0 = Input + (BatchIdx + 0) * InputStride;
		uniform const float* uniform Input1 = Input + (BatchIdx + 1) * InputStride;
		uniform const float* uniform Input2 = Input + (BatchIdx + 2) * InputStride;
		uniform const float* uniform Input3 = Input + (BatchIdx + 3) * InputStride;
		uniform float* uniform Output0 = Output + (BatchIdx + 0) * OutputStride;
		uniform float* uniform Output1 = Output + (BatchIdx + 1) * OutputStride;
		uniform float* uniform Output2 = Output + (BatchIdx + 2) * OutputStride;
		uniform float* uniform Output3 = Output + (BatchIdx + 3) * OutputStride;

		// The weight offsets contribute the same amount to every output so are summed up front and added with the biases

		float WeightOffsetSum0 = 0.0f, WeightOffsetSum1 = 0.0f, WeightOffsetSum2 = 0.0f, WeightOffsetSum3 = 0.0f;
		foreach (RowIdx = 0 ... RowNum)
		{
			const float WeightOffset = WeightOffsets[RowIdx];
			WeightOffsetSum0 += Input0[RowIdx] * WeightOffset;
			WeightOffsetSum1 += Input1[RowIdx] * WeightOffset;
			WeightOffsetSum2 += Input2[RowIdx] * WeightOffset;
			WeightOffsetSum3 += Input3[RowIdx] * WeightOffset;
		}

		uniform const float Offset0 = reduce_add(WeightOffsetSum0);
		uniform const float Offset1 = reduce_add(WeightOffsetSum1);
		uniform const float Offset2 = reduce_add(WeightOffsetSum2);
		uniform const float Offset3 = reduce_add(WeightOffsetSum3);

		foreach (ColIdx = 0 ... ColNum)
		{
			const float Bias = Biases[ColIdx];
			Output0[ColIdx] = Bias + Offset0;
			Output1[ColIdx] = Bias + Offset1;
			Output2[ColIdx] = Bias + Offset2;
			Output3[ColIdx] = Bias + Offset3;
		}

		for (uniform int RowChunkStart = 0; RowChunkStart < RowNum; RowChunkStart += NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK_BATCHED)
		{
			uniform const int RowChunkEnd = min(RowChunkStart + NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK_BATCHED, RowNum);
			uniform const int RowIndexNum = NNERuntimeBasicCPUGatherNonZeroRows4(RowIndices, Input0, Input1, Input2, Input3, RowChunkStart, RowChunkEnd);

			for (uniform int RowIndexIdx = 0; RowIndexIdx < RowIndexNum; RowIndexIdx++)
			{
				uniform const int RowIdx = RowIndices[RowIndexIdx];
				RowScales0[RowIndexIdx] = Input0[RowIdx] * WeightScales[RowIdx];
				RowScales1[RowIndexIdx] = Input1[RowIdx] * WeightScales[RowIdx];
				RowScales2[RowIndexIdx] = Input2[RowIdx] * WeightScales[RowIdx];
				RowScales3[RowIndexIdx] = Input3[RowIdx] * WeightScales[RowIdx];
			}

			NNERuntimeBasicCPUCompressedLinearAccumulate4(Output0, Output1, Output2, Output3, Weights, ColNum, RowIndices, RowScales0, RowScales1, RowScales2, RowScales3, RowIndexNum);
		}
	}

	for (; BatchIdx < BatchNum; BatchIdx++)
	{
		uniform const float* uniform Input0 = Input + BatchIdx * InputStride;
		uniform float* uniform Output0 = Output + BatchIdx * OutputStride;

		float WeightOffsetSum0 = 0.0f;
		foreach (RowIdx = 0 ... RowNum)
		{
			WeightOffsetSum0 += Input0[RowIdx] * WeightOffsets[RowIdx];
		}

		uniform const float Offset0 = reduce_add(WeightOffsetSum0);

		foreach (ColIdx = 0 ... ColNum)
		{
			Output0[ColIdx] = Biases[ColIdx] + Offset0;
		}

		for (uniform int RowChunkStart = 0; RowChunkStart < RowNum; RowChunkStart += NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK)
		{
			uniform const int RowChunkEnd = min(RowChunkStart + NNE_RUNTIME_BASIC_CPU_LINEAR_ROW_CHUNK, RowNum);
			uniform const int RowIndexNum = NNERuntimeBasicCPUGatherNonZeroRows1(RowIndices, Input0, RowChunkStart, RowChunkEnd);

			for (uniform int RowIndexIdx = 0; RowIndexIdx < RowIndexNum; RowIndexIdx++)
			{
				uniform const int RowIdx = RowIndices[RowIndexIdx];
				RowScales0[RowIndexIdx] = Input0[RowIdx] * WeightScales[RowIdx];
			}

			// Only use the streaming path when most rows are non-zero (i.e. the input is dense)

			if (bStreaming && 4 * RowIndexNum >= 3 * (RowChunkEnd - RowChunkStart))
			{
				NNERuntimeBasicCPUCompressedLinearAccumulateStreaming1(Output0, Weights, ColNum, RowIndices, RowScales0, RowIndexNum);
			}
			else
			{
				NNERuntimeBasicCPUCompressedLinearAccumulate1(Output0, Weights, ColNum, RowIndices, RowScales0, RowIndexNum);
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorMultiLinear(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Weights[],
	uniform const float Biases[],
	uniform const int BatchNum,
	uniform const int BlockNum,
	uniform const int ColNum,
	uniform const int RowNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchNum; BatchIdx++)
	{
		for (uniform int BlockIdx = 0; BlockIdx < BlockNum; BlockIdx++)
		{
			foreach(ColIdx = 0 ... ColNum)
			{
				Output[BatchIdx * OutputStride + BlockIdx * ColNum + ColIdx] = Biases[BlockIdx * ColNum + ColIdx];
			}

			for (uniform int RowIdx = 0; RowIdx < RowNum; RowIdx++)
			{
				uniform const float Value = Input[BatchIdx * InputStride + BlockIdx * RowNum + RowIdx];

				if (Value != 0.0f)
				{
					foreach (ColIdx = 0 ... ColNum)
					{
						Output[BatchIdx * OutputStride + BlockIdx * ColNum + ColIdx] += Value * Weights[BlockIdx * RowNum * ColNum + RowIdx * ColNum + ColIdx];
					}
				}
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorCopy(
	uniform float Output[],
	uniform const float Input[],
	uniform const int BatchNum,
	uniform const int Num,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... Num)
	{
		Output[BatchIdx * OutputStride + Idx] = Input[BatchIdx * InputStride + Idx];
	}
}

export void NNERuntimeBasicCPUOperatorAddInplace(
	uniform float Output[],
	uniform const float Input[],
	uniform const int BatchNum,
	uniform const int Num,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... Num)
	{
		Output[BatchIdx * OutputStride + Idx] += Input[BatchIdx * InputStride + Idx];
	}
}

export void NNERuntimeBasicCPUOperatorTile(
	uniform float Output[],
	uniform const float Input[],
	uniform const int BatchNum,
	uniform const int Num,
	uniform const int Repeats,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Repeat = 0 ... Repeats, Idx = 0 ... Num)
	{
		Output[BatchIdx * OutputStride + Repeat * Num + Idx] = Input[BatchIdx * InputStride + Idx];
	}
}


export void NNERuntimeBasicCPUOperatorReLU(
	uniform float Output[],
	uniform const float Input[],
	uniform const int BatchNum,
	uniform const int Num,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... Num)
	{
		Output[BatchIdx * OutputStride + Idx] = max(Input[BatchIdx * InputStride + Idx], 0.0f);
	}
}

export void NNERuntimeBasicCPUOperatorELU(
	uniform float Output[],
	uniform const float Input[],
	uniform const int BatchNum,
	uniform const int Num,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... Num)
	{
		const float Value = Input[BatchIdx * InputStride + Idx];
		Output[BatchIdx * OutputStride + Idx] = select(Value > 0.0f, Value, exp(Value) - 1.0f);
	}
}

export void NNERuntimeBasicCPUOperatorGELU(
	uniform float Output[],
	uniform const float Input[],
	uniform const int BatchNum,
	uniform const int Num,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... Num)
	{
		Output[BatchIdx * OutputStride + Idx] = NNERuntimeBasicCPUGELU(Input[BatchIdx * InputStride + Idx]);
	}
}

export void NNERuntimeBasicCPUOperatorTanH(
	uniform float Output[],
	uniform const float Input[],
	uniform const int BatchNum,
	uniform const int Num,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... Num)
	{
		Output[BatchIdx * OutputStride + Idx] = NNERuntimeBasicCPUTanH(Input[BatchIdx * InputStride + Idx]);
	}
}

export void NNERuntimeBasicCPUOperatorPReLU(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Alpha[],
	uniform const int BatchNum,
	uniform const int Num,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	foreach(BatchIdx = 0 ... BatchNum, Idx = 0 ... Num)
	{
		const float Value = Input[BatchIdx * InputStride + Idx];
		Output[BatchIdx * OutputStride + Idx] = select(Value > 0.0f, Value, Alpha[Idx] * Value);
	}
}

export void NNERuntimeBasicCPUOperatorSoftmax(
	uniform float Output[],
	uniform const float Input[],
	uniform const int BatchNum,
	uniform const int Num,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	for (uniform int32 BatchIdx = 0; BatchIdx < BatchNum; BatchIdx++)
	{
		float Maxs = 0.0f;
		foreach (Idx = 0 ... Num)
		{
			Maxs = max(Maxs, Input[BatchIdx * InputStride + Idx]);
		}
		uniform float Max = reduce_max(Maxs);

		float Denoms = 0.0f;
		foreach (Idx = 0 ... Num)
		{
			Denoms += exp(Input[BatchIdx * InputStride + Idx] - Max);
		}
		uniform float Denom = max(reduce_add(Denoms), 1e-8f);

		foreach (Idx = 0 ... Num)
		{
			Output[BatchIdx * OutputStride + Idx] = exp(Input[BatchIdx * InputStride + Idx] - Max) / Denom;
		}
	}
}

export void NNERuntimeBasicCPUOperatorMemoryCellUpdateMemory(
	uniform float Output[],
	uniform const float RememberGate[],
	uniform const float Memory[],
	uniform const float Update[],
	uniform const int BatchSize,
	uniform const int MemorySize,
	uniform const int OutputStride,
	uniform const int RememberGateStride,
	uniform const int MemoryStride,
	uniform const int UpdateStride)
{
	foreach(BatchIdx = 0 ... BatchSize, Idx = 0 ... MemorySize)
	{
		const float Gate = NNERuntimeBasicCPUSigmoid(RememberGate[BatchIdx * RememberGateStride + Idx]);
		const float Prev = Memory[BatchIdx * MemoryStride + Idx];
		const float Targ = NNERuntimeBasicCPUTanH(Update[BatchIdx * UpdateStride + Idx]);

		Output[BatchIdx * OutputStride + Idx] = (1.0f - Gate) * Prev + Gate * Targ;
	}
}

export void NNERuntimeBasicCPUOperatorMemoryCellUpdateOutput(
	uniform float Output[],
	uniform const float PassthroughGate[],
	uniform const float MemoryUpdate[],
	uniform const float InputUpdate[],
	uniform const int BatchSize,
	uniform const int OutputSize,
	uniform const int OutputStride,
	uniform const int PassthroughGateStride,
	uniform const int MemoryUpdateStride,
	uniform const int InputUpdateStride)
{
	foreach(BatchIdx = 0 ... BatchSize, Idx = 0 ... OutputSize)
	{
		const float Gate = NNERuntimeBasicCPUSigmoid(PassthroughGate[BatchIdx * PassthroughGateStride + Idx]);
		const float MemTarg = NNERuntimeBasicCPUTanH(MemoryUpdate[BatchIdx * MemoryUpdateStride + Idx]);
		const float InTarg = NNERuntimeBasicCPUTanH(InputUpdate[BatchIdx * InputUpdateStride + Idx]);

		Output[BatchIdx * OutputStride + Idx] = (1.0f - Gate) * MemTarg + Gate * InTarg;
	}
}

export void NNERuntimeBasicCPUOperatorGRUMaskInput(
	uniform float Masked[],
	uniform const float InputMemory[],
	uniform const float RememberGate[],
	uniform const int BatchSize,
	uniform const int OutputSize,
	uniform const int InputSize,
	uniform const int MaskedStride,
	uniform const int InputMemoryStride,
	uniform const int RememberGateStride)
{
	foreach(BatchIdx = 0 ... BatchSize, Idx = 0 ... InputSize)
	{
		Masked[BatchIdx * MaskedStride + Idx] = InputMemory[BatchIdx * InputMemoryStride + Idx];
	}

	foreach(BatchIdx = 0 ... BatchSize, Idx = 0 ... OutputSize)
	{
		Masked[BatchIdx * MaskedStride + InputSize + Idx] =
			NNERuntimeBasicCPUSigmoid(RememberGate[BatchIdx * RememberGateStride + Idx]) *
			InputMemory[BatchIdx * InputMemoryStride + InputSize + Idx];
	}
}

export void NNERuntimeBasicCPUOperatorGRUCellUpdateOutput(
	uniform float OutputMemory[],
	uniform const float InputMemory[],
	uniform const float UpdateGate[],
	uniform const float ActivationGate[],
	uniform const int BatchSize,
	uniform const int OutputSize,
	uniform const int InputSize,
	uniform const int OutputMemoryStride,
	uniform const int InputMemoryStride,
	uniform const int UpdateGateStride,
	uniform const int ActivationGateStride)
{
	foreach(BatchIdx = 0 ... BatchSize, Idx = 0 ... OutputSize)
	{
		const float MemoryValue = InputMemory[BatchIdx * InputMemoryStride + InputSize + Idx];
		const float UpdateGateValue = NNERuntimeBasicCPUSigmoid(UpdateGate[BatchIdx * UpdateGateStride + Idx]);
		const float ActivationGateValue = NNERuntimeBasicCPUTanH(ActivationGate[BatchIdx * ActivationGateStride + Idx]);
		const float OutputValue = (1.0f - UpdateGateValue) * MemoryValue + UpdateGateValue * ActivationGateValue;

		OutputMemory[BatchIdx * OutputMemoryStride + Idx] = OutputValue;
		OutputMemory[BatchIdx * OutputMemoryStride + OutputSize + Idx] = OutputValue;
	}
}

export void NNERuntimeBasicCPUOperatorAggregateGatherElements(
	uniform float OutputBuffer[],
	uniform const float InputBuffer[],
	uniform const uint32 ElementNums[],
	uniform const uint32 ElementOffsets[],
	uniform const int BatchSize,
	uniform const int ElementSize,
	uniform const int InputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		uniform const uint32 ElementNum = ElementNums[BatchIdx];
		uniform const uint32 ElementOffset = ElementOffsets[BatchIdx];

		foreach (ElementIdx = 0 ... ElementNum, Idx = 0 ... ElementSize)
		{
			OutputBuffer[(ElementOffset + ElementIdx) * ElementSize + Idx] = InputBuffer[BatchIdx * InputStride + ElementIdx * ElementSize + Idx];
		}
	}
}

export void NNERuntimeBasicCPUOperatorAggregateInsertOneHot(
	uniform float QueryBuffer[],
	uniform const int Index,
	uniform const int BatchSize,
	uniform const int MaskSize,
	uniform const int QueryBufferStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		foreach (MaskIdx = 0 ... MaskSize)
		{
			QueryBuffer[BatchIdx * QueryBufferStride + MaskIdx] = 0.0f;
		}

		QueryBuffer[BatchIdx * QueryBufferStride + Index] = 1.0f;
	}
}

export void NNERuntimeBasicCPUOperatorAggregateCountElementNum(
	uniform uint32& TotalElementNum,
	uniform uint32 ElementNums[],
	uniform uint32 ElementOffsets[],
	uniform const float MaskBuffer[],
	uniform const int BatchSize,
	uniform const int MaskSize,
	uniform const int MaskBufferStride)
{
	TotalElementNum = 0;

	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		uint32 ElementSumAccum = 0;

		foreach (MaskIdx = 0 ... MaskSize)
		{
			if (MaskBuffer[BatchIdx * MaskBufferStride + MaskIdx]) { ElementSumAccum++; }
		}

		uniform uint32 ElementSum = reduce_add(ElementSumAccum);

		ElementOffsets[BatchIdx] = TotalElementNum;
		ElementNums[BatchIdx] = ElementSum;
		TotalElementNum += ElementSum;
	}
}

export void NNERuntimeBasicCPUOperatorAggregateDotProductAttention(
	uniform float Attention[],
	uniform const float Queries[],
	uniform const float Keys[],
	uniform const int ElementNum,
	uniform const int AttentionEncodingSize,
	uniform const int AttentionHeadNum)
{
	uniform float Rescale = rsqrt((uniform float)AttentionEncodingSize);

	for (uniform int ElementIdx = 0; ElementIdx < ElementNum; ElementIdx++)
	{
		for (uniform int HeadIdx = 0; HeadIdx < AttentionHeadNum; HeadIdx++)
		{
			float AttentionAccum = 0.0f;

			foreach (Idx = 0 ... AttentionEncodingSize)
			{
				AttentionAccum += (
					Keys[ElementIdx * AttentionHeadNum * AttentionEncodingSize + HeadIdx * AttentionEncodingSize + Idx] *
					Queries[ElementIdx * AttentionHeadNum * AttentionEncodingSize + HeadIdx * AttentionEncodingSize + Idx]);
			}

			Attention[ElementIdx * AttentionHeadNum + HeadIdx] = reduce_add(AttentionAccum) * Rescale;
		}
	}
}

export void NNERuntimeBasicCPUOperatorAggregateCrossDotProductAttention(
	uniform float Attention[],
	uniform const float Queries[],
	uniform const float Keys[],
	uniform const uint32 ElementNums[],
	uniform const uint32 ElementOffsets[],
	uniform const int BatchSize,
	uniform const int AttentionEncodingSize,
	uniform const int AttentionHeadNum)
{
	uniform float Rescale = rsqrt((uniform float)AttentionEncodingSize);

	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		uniform const uint32 ElementNum = ElementNums[BatchIdx];
		uniform const uint32 ElementOffset = ElementOffsets[BatchIdx];

		for (uniform uint32 ElementIdx = ElementOffset; ElementIdx < ElementOffset + ElementNum; ElementIdx++)
		{
			for (uniform int HeadIdx = 0; HeadIdx < AttentionHeadNum; HeadIdx++)
			{
				float AttentionAccum = 0.0f;

				foreach (Idx = 0 ... AttentionEncodingSize)
				{
					AttentionAccum += (
						Keys[ElementIdx * AttentionHeadNum * AttentionEncodingSize + HeadIdx * AttentionEncodingSize + Idx] *
						Queries[BatchIdx * AttentionHeadNum * AttentionEncodingSize + HeadIdx * AttentionEncodingSize + Idx]);
				}

				Attention[ElementIdx * AttentionHeadNum + HeadIdx] = reduce_add(AttentionAccum) * Rescale;
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorAggregateSoftmaxPlusOneInplace(
	uniform float AttentionMaxs[],
	uniform float AttentionDenoms[],
	uniform float Attention[],
	uniform const uint32 ElementNums[],
	uniform const uint32 ElementOffsets[],
	uniform const int BatchSize,
	uniform const int AttentionHeadNum)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		uniform const uint32 ElementNum = ElementNums[BatchIdx];
		uniform const uint32 ElementOffset = ElementOffsets[BatchIdx];

		foreach (HeadIdx = 0 ... AttentionHeadNum)
		{
			AttentionMaxs[HeadIdx] = 0.0f;
			AttentionDenoms[HeadIdx] = 0.0f;
		}

		for (uniform uint32 ElementIdx = ElementOffset; ElementIdx < ElementOffset + ElementNum; ElementIdx++)
		{
			foreach (HeadIdx = 0 ... AttentionHeadNum)
			{
				AttentionMaxs[HeadIdx] = max(AttentionMaxs[HeadIdx], Attention[ElementIdx * AttentionHeadNum + HeadIdx]);
			}
		}

		for (uniform uint32 ElementIdx = ElementOffset; ElementIdx < ElementOffset + ElementNum; ElementIdx++)
		{
			foreach (HeadIdx = 0 ... AttentionHeadNum)
			{
				AttentionDenoms[HeadIdx] += exp(Attention[ElementIdx * AttentionHeadNum + HeadIdx] - AttentionMaxs[HeadIdx]);
			}
		}

		foreach (ElementIdx = ElementOffset ... ElementOffset + ElementNum, HeadIdx = 0 ... AttentionHeadNum)
		{
			Attention[ElementIdx * AttentionHeadNum + HeadIdx] = exp(Attention[ElementIdx * AttentionHeadNum + HeadIdx] - AttentionMaxs[HeadIdx]) / (AttentionDenoms[HeadIdx] + 1.0f);
		}
	}
}

export void NNERuntimeBasicCPUOperatorAggregateAttentionSum(
	uniform float Output[],
	uniform const float Attention[],
	uniform const float Values[],
	uniform const uint32 ElementNums[],
	uniform const uint32 ElementOffsets[],
	uniform const int BatchSize,
	uniform const int EncodingSize,
	uniform const int AttentionHeadNum,
	uniform const int OutputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		foreach (HeadIdx = 0 ... AttentionHeadNum, Idx = 0 ... EncodingSize)
		{
			Output[BatchIdx * OutputStride + HeadIdx * EncodingSize + Idx] = 0.0f;
		}

		uniform const uint32 ElementNum = ElementNums[BatchIdx];
		uniform const uint32 ElementOffset = ElementOffsets[BatchIdx];

		for (uniform uint32 ElementIdx = ElementOffset; ElementIdx < ElementOffset + ElementNum; ElementIdx++)
		{
			for (uniform int HeadIdx = 0; HeadIdx < AttentionHeadNum; HeadIdx++)
			{
				uniform const float Scale = Attention[ElementIdx * AttentionHeadNum + HeadIdx];

				if (Scale != 0.0f)
				{
					foreach(Idx = 0 ... EncodingSize)
					{
						Output[BatchIdx * OutputStride + HeadIdx * EncodingSize + Idx] += Scale * Values[ElementIdx * AttentionHeadNum * EncodingSize + HeadIdx * EncodingSize + Idx];
					}
				}
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorAggregateGatherQueryValueFromSubLayers(
	uniform float QueryBuffer[],
	uniform float KeyBuffer[],
	uniform float ValueBuffer[],
	uniform uint32 ElementAccum[],
	uniform const uint32 ElementOffsets[],
	uniform const float SubLayerQueryBuffer[],
	uniform const float SubLayerKeyBuffer[],
	uniform const float SubLayerValueBuffer[],
	uniform const uint32 SubLayerBatchIndicesBuffer[],
	uniform const int SubLayerBatchIndexNum,
	uniform const int QuerySize,
	uniform const int KeySize,
	uniform const int ValueSize)
{
	for (uniform int ElementIdx = 0; ElementIdx < SubLayerBatchIndexNum; ElementIdx++)
	{
		uniform const uint32 BatchIdx = SubLayerBatchIndicesBuffer[ElementIdx];
		uniform const uint32 ElementOffset = ElementOffsets[BatchIdx] + ElementAccum[BatchIdx];

		foreach (QueryIdx = 0 ... QuerySize)
		{
			QueryBuffer[ElementOffset * QuerySize + QueryIdx] = SubLayerQueryBuffer[ElementIdx * QuerySize + QueryIdx];
		}

		foreach(KeyIdx = 0 ... KeySize)
		{
			KeyBuffer[ElementOffset * KeySize + KeyIdx] = SubLayerKeyBuffer[ElementIdx * KeySize + KeyIdx];
		}

		foreach(ValueIdx = 0 ... ValueSize)
		{
			ValueBuffer[ElementOffset * ValueSize + ValueIdx] = SubLayerValueBuffer[ElementIdx * ValueSize + ValueIdx];
		}

		ElementAccum[BatchIdx]++;
	}
}

export void NNERuntimeBasicCPUOperatorGather(
	uniform float OutputBuffer[],
	uniform const float InputBuffer[],
	uniform const uint32 BatchIndices[],
	uniform const int BatchIndexNum,
	uniform const int InputOutputSize,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	for (uniform int BatchIndexIdx = 0; BatchIndexIdx < BatchIndexNum; BatchIndexIdx++)
	{
		uniform const uint32 SrcBatchIdx = BatchIndices[BatchIndexIdx];

		foreach (Idx = 0 ... InputOutputSize)
		{
			OutputBuffer[BatchIndexIdx * OutputStride + Idx] = InputBuffer[SrcBatchIdx * InputStride + Idx];
		}
	}
}

export void NNERuntimeBasicCPUOperatorScatter(
	uniform float OutputBuffer[],
	uniform const float InputBuffer[],
	uniform const uint32 BatchIndices[],
	uniform const int BatchIndexNum,
	uniform const int InputOutputSize,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	for (uniform int BatchIndexIdx = 0; BatchIndexIdx < BatchIndexNum; BatchIndexIdx++)
	{
		uniform const uint32 DstBatchIdx = BatchIndices[BatchIndexIdx];

		foreach (Idx = 0 ... InputOutputSize)
		{
			OutputBuffer[DstBatchIdx * OutputStride + Idx] = InputBuffer[BatchIndexIdx * InputStride + Idx];
		}
	}
}

export void NNERuntimeBasicCPUOperatorLayerNorm(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Offset[],
	uniform const float Scale[],
	uniform const float Epsilon,
	uniform const int BatchNum,
	uniform const int InputOutputNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	uniform float InvInputOutputNum = 1.0f / InputOutputNum;

	for (uniform int BatchIdx = 0; BatchIdx < BatchNum; BatchIdx++)
	{
		float MeanAccum = 0.0f;
		foreach (Idx = 0 ... InputOutputNum)
		{
			MeanAccum += Input[BatchIdx * InputStride + Idx];
		}
		uniform float Mean = reduce_add(MeanAccum) * InvInputOutputNum;

		float VarAccum = 0.0f;
		foreach (Idx = 0 ... InputOutputNum)
		{
			VarAccum += NNERuntimeBasicCPUSquare(Input[BatchIdx * InputStride + Idx] - Mean);
		}
		uniform float InvStd = rsqrt(reduce_add(VarAccum) * InvInputOutputNum + Epsilon);

		foreach (Idx = 0 ... InputOutputNum)
		{
			Output[BatchIdx * OutputStride + Idx] = ((Input[BatchIdx * InputStride + Idx] - Mean) * InvStd) * Scale[Idx] + Offset[Idx];
		}
	}
}

export void NNERuntimeBasicCPUOperatorRMSNorm(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Scale[],
	uniform const float Epsilon,
	uniform const int BatchNum,
	uniform const int InputOutputNum,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	uniform float InvInputOutputNum = 1.0f / InputOutputNum;

	for (uniform int BatchIdx = 0; BatchIdx < BatchNum; BatchIdx++)
	{
		float RMSAccum = 0.0f;
		foreach (Idx = 0 ... InputOutputNum)
		{
			RMSAccum += NNERuntimeBasicCPUSquare(Input[BatchIdx * InputStride + Idx]);
		}
		uniform float InvRMS = rsqrt(reduce_add(RMSAccum) * InvInputOutputNum + Epsilon);

		foreach (Idx = 0 ... InputOutputNum)
		{
			Output[BatchIdx * OutputStride + Idx] = (Input[BatchIdx * InputStride + Idx] * InvRMS) * Scale[Idx];
		}
	}
}

export void NNERuntimeBasicCPUOperatorLayerFiLM(
	uniform float InputOutput[],
	uniform const float Condition[],
	uniform const int BatchNum,
	uniform const int InputOutputNum,
	uniform const int InputOutputStride,
	uniform const int ConditionStride)
{
	foreach (BatchIdx = 0 ... BatchNum, Idx = 0 ... InputOutputNum)
	{
		InputOutput[BatchIdx * InputOutputStride + Idx] =
			(InputOutput[BatchIdx * InputOutputStride + Idx] *
				Condition[BatchIdx * ConditionStride + Idx]) +
			Condition[BatchIdx * ConditionStride + InputOutputNum + Idx];
	}
}

export void NNERuntimeBasicCPUOperatorAggregatePoolMax(
	uniform float Output[],
	uniform const float EncodedElementBuffer[],
	uniform const uint32 ElementNums[],
	uniform const uint32 ElementOffsets[],
	uniform const int BatchSize,
	uniform const int ElementOutputSize,
	uniform const int OutputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		uniform const uint32 Count = ElementNums[BatchIdx];
		uniform const uint32 Offset = ElementOffsets[BatchIdx];

		if (Count == 0)
		{
			foreach (d = 0 ... ElementOutputSize)
			{
				Output[BatchIdx * OutputStride + d] = 0.0f;
			}
			continue;
		}

		foreach (d = 0 ... ElementOutputSize)
		{
			Output[BatchIdx * OutputStride + d] = EncodedElementBuffer[Offset * ElementOutputSize + d];
		}

		for (uniform uint32 e = 1; e < Count; e++)
		{
			foreach (d = 0 ... ElementOutputSize)
			{
				Output[BatchIdx * OutputStride + d] = max(
					Output[BatchIdx * OutputStride + d],
					EncodedElementBuffer[(Offset + e) * ElementOutputSize + d]);
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorAggregatePoolMean(
	uniform float Output[],
	uniform const float EncodedElementBuffer[],
	uniform const uint32 ElementNums[],
	uniform const uint32 ElementOffsets[],
	uniform const int BatchSize,
	uniform const int ElementOutputSize,
	uniform const int OutputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		uniform const uint32 Count = ElementNums[BatchIdx];
		uniform const uint32 Offset = ElementOffsets[BatchIdx];

		if (Count == 0)
		{
			foreach (d = 0 ... ElementOutputSize)
			{
				Output[BatchIdx * OutputStride + d] = 0.0f;
			}
			continue;
		}

		uniform const float InvCount = 1.0f / (uniform float)Count;

		foreach (d = 0 ... ElementOutputSize)
		{
			Output[BatchIdx * OutputStride + d] = 0.0f;
		}

		for (uniform uint32 e = 0; e < Count; e++)
		{
			foreach (d = 0 ... ElementOutputSize)
			{
				Output[BatchIdx * OutputStride + d] += EncodedElementBuffer[(Offset + e) * ElementOutputSize + d] * InvCount;
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorAggregatePoolSum(
	uniform float Output[],
	uniform const float EncodedElementBuffer[],
	uniform const uint32 ElementNums[],
	uniform const uint32 ElementOffsets[],
	uniform const int BatchSize,
	uniform const int ElementOutputSize,
	uniform const int OutputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		uniform const uint32 Count = ElementNums[BatchIdx];
		uniform const uint32 Offset = ElementOffsets[BatchIdx];

		if (Count == 0)
		{
			foreach (d = 0 ... ElementOutputSize)
			{
				Output[BatchIdx * OutputStride + d] = 0.0f;
			}
			continue;
		}

		foreach (d = 0 ... ElementOutputSize)
		{
			Output[BatchIdx * OutputStride + d] = 0.0f;
		}

		for (uniform uint32 e = 0; e < Count; e++)
		{
			foreach (d = 0 ... ElementOutputSize)
			{
				Output[BatchIdx * OutputStride + d] += EncodedElementBuffer[(Offset + e) * ElementOutputSize + d];
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorAggregatePoolMin(
	uniform float Output[],
	uniform const float EncodedElementBuffer[],
	uniform const uint32 ElementNums[],
	uniform const uint32 ElementOffsets[],
	uniform const int BatchSize,
	uniform const int ElementOutputSize,
	uniform const int OutputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		uniform const uint32 Count = ElementNums[BatchIdx];
		uniform const uint32 Offset = ElementOffsets[BatchIdx];

		if (Count == 0)
		{
			foreach (d = 0 ... ElementOutputSize)
			{
				Output[BatchIdx * OutputStride + d] = 0.0f;
			}
			continue;
		}

		foreach (d = 0 ... ElementOutputSize)
		{
			Output[BatchIdx * OutputStride + d] = EncodedElementBuffer[Offset * ElementOutputSize + d];
		}

		for (uniform uint32 e = 1; e < Count; e++)
		{
			foreach (d = 0 ... ElementOutputSize)
			{
				Output[BatchIdx * OutputStride + d] = min(
					Output[BatchIdx * OutputStride + d],
					EncodedElementBuffer[(Offset + e) * ElementOutputSize + d]);
			}
		}
	}
}

export void NNERuntimeBasicCPUOperatorAggregatePoolLogSumExp(
	uniform float Output[],
	uniform const float EncodedElementBuffer[],
	uniform const uint32 ElementNums[],
	uniform const uint32 ElementOffsets[],
	uniform const int BatchSize,
	uniform const int ElementOutputSize,
	uniform const int OutputStride)
{
	for (uniform int BatchIdx = 0; BatchIdx < BatchSize; BatchIdx++)
	{
		uniform const uint32 Count = ElementNums[BatchIdx];
		uniform const uint32 Offset = ElementOffsets[BatchIdx];

		if (Count == 0)
		{
			foreach (d = 0 ... ElementOutputSize)
			{
				Output[BatchIdx * OutputStride + d] = 0.0f;
			}
			continue;
		}

		foreach (d = 0 ... ElementOutputSize)
		{
			float MaxVal = EncodedElementBuffer[Offset * ElementOutputSize + d];
			for (uniform uint32 e = 1; e < Count; e++)
			{
				MaxVal = max(MaxVal, EncodedElementBuffer[(Offset + e) * ElementOutputSize + d]);
			}

			float SumExp = 0.0f;
			for (uniform uint32 e = 0; e < Count; e++)
			{
				SumExp += exp(max(EncodedElementBuffer[(Offset + e) * ElementOutputSize + d] - MaxVal, ExpMinInput));
			}

			Output[BatchIdx * OutputStride + d] = MaxVal + log(max(SumExp, 1.0e-8f));
		}
	}
}

export void NNERuntimeBasicCPUOperatorConv1d(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Weights[],
	uniform const float Biases[],
	uniform const int BatchNum,
	uniform const int InChannelsNum,
	uniform const int OutChannelsNum,
	uniform const int InputNum,
	uniform const int KernelSize,
	uniform const int Padding,
	uniform const int PaddingMode,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	uniform int OutputNum = InputNum + 2 * Padding - KernelSize + 1;

	for (uniform int BatchIdx = 0; BatchIdx < BatchNum; BatchIdx++)
	{
		uniform const float* InputItr = Input + BatchIdx * InputStride;
		uniform float* OutputItr = Output + BatchIdx * OutputStride;

		for (uniform int OutChannelsIdx = 0; OutChannelsIdx < OutChannelsNum; OutChannelsIdx++)
		{
			uniform const float* WeightsItr = Weights + OutChannelsIdx * InChannelsNum * KernelSize;
			uniform float* OutChannelsItr = OutputItr + OutChannelsIdx * OutputNum;
			uniform float Bias = Biases[OutChannelsIdx];

			foreach (OutputIdx = 0 ... OutputNum)
			{
				float Sum = Bias;

				for (uniform int InChannelsIdx = 0; InChannelsIdx < InChannelsNum; InChannelsIdx++)
				{
					uniform const float* WeightsInChannelsItr = WeightsItr + InChannelsIdx * KernelSize;
					uniform const float* InChannelsItr = InputItr + InChannelsIdx * InputNum;

					if (PaddingMode == 0) //Zeros
					{
						for (uniform int KernelIdx = 0; KernelIdx < KernelSize; KernelIdx++)
						{
							int Idx = OutputIdx + KernelIdx - Padding;
							float Val = (Idx < 0 || Idx >= InputNum) ? 0.0f : InChannelsItr[Idx];
							Sum += Val * WeightsInChannelsItr[KernelIdx];
						}
					}
					else if (PaddingMode == 1) //Circular
					{
						for (uniform int KernelIdx = 0; KernelIdx < KernelSize; KernelIdx++)
						{
							int Idx = OutputIdx + KernelIdx - Padding;
							#pragma ignore warning
							Idx = Idx % InputNum;
							if (Idx < 0) {Idx += InputNum;}
							#pragma ignore warning
							Sum += InChannelsItr[Idx] * WeightsInChannelsItr[KernelIdx];
						}
					}
				}
				OutChannelsItr[OutputIdx] = Sum;
			}
		}
	}
}


export void NNERuntimeBasicCPUOperatorConv2d(
	uniform float Output[],
	uniform const float Input[],
	uniform const float Weights[],
	uniform const float Biases[],
	uniform const int BatchNum,
	uniform const int InChannelsNum,
	uniform const int OutChannelsNum,
	uniform const int InputHeight,
	uniform const int InputWidth,
	uniform const int KernelSize,
	uniform const int Stride,
	uniform const int Padding,
	uniform const int PaddingMode,
	uniform const int OutputStride,
	uniform const int InputStride)
{
	uniform int OutputHeight = (InputHeight + 2 * Padding - KernelSize) / Stride + 1;
	uniform int OutputWidth = (InputWidth + 2 * Padding - KernelSize) / Stride + 1;

	for (uniform int BatchIdx = 0; BatchIdx < BatchNum; BatchIdx++)
	{
		uniform const float* InputBatchItr = Input + BatchIdx * InputStride;
		uniform float* OutputBatchItr = Output + BatchIdx * OutputStride;

		for (uniform int OutChannelsIdx = 0; OutChannelsIdx < OutChannelsNum; OutChannelsIdx++)
		{
			uniform const float* WeightsItr = Weights + OutChannelsIdx * InChannelsNum * KernelSize * KernelSize;
			uniform float Bias = Biases[OutChannelsIdx];

			foreach (OutputHeightIdx = 0 ... OutputHeight, OutputWidthIdx = 0 ... OutputWidth)
			{
                float Sum = Bias;

                for (uniform int InChannelsIdx = 0; InChannelsIdx < InChannelsNum; InChannelsIdx++)
                {
                    uniform const float* WeightsInChannelsItr = WeightsItr + InChannelsIdx * KernelSize * KernelSize;
                    uniform const float* InChannelsItr = InputBatchItr + InChannelsIdx * InputHeight * InputWidth;

                    for (uniform int KernelHeight = 0; KernelHeight < KernelSize; KernelHeight++)
                    {
                        for (uniform int KernelWidth = 0; KernelWidth < KernelSize; KernelWidth++)
                        {
                            int HeightIdx = OutputHeightIdx * Stride + KernelHeight - Padding;
                            int WidthIdx = OutputWidthIdx * Stride + KernelWidth - Padding;
                            
                            float Val = 0.0f;
                            if (HeightIdx >= 0 && HeightIdx < InputHeight && WidthIdx >= 0 && WidthIdx < InputWidth)
                            {
								#pragma ignore warning
                                Val = InChannelsItr[HeightIdx * InputWidth + WidthIdx];
                            }
                            Sum += Val * WeightsInChannelsItr[KernelHeight * KernelSize + KernelWidth];
                        }
                    }
                }
                OutputBatchItr[OutChannelsIdx * OutputHeight * OutputWidth + OutputHeightIdx * OutputWidth + OutputWidthIdx] = Sum;
			}
		}
	}
}