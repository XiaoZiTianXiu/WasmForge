// (C)2026 Epic Games, Inc. All rights reserved
// RadAudioInterleave in portable scalar C, for targets that build the decoder from this source and have neither the SSE
// nor the NEON kernels (WebAssembly). rada_decode.cpp's RadAInterleave calls it. N float channels in, interleaved S16
// out, scaled and clamped as radaudio_decoder.h documents (-1..1 to -32768..32767).

#include "radaudio_decoder.h"

static S16 radaudio_float_to_s16(float value)
{
   float scaled = value * 32768.0f;
   if (scaled >= 32767.0f)
      return 32767;
   if (scaled <= -32768.0f)
      return -32768;
   return (S16) (scaled < 0.0f ? scaled - 0.5f : scaled + 0.5f);
}

RADDEFFUNC void RadAudioInterleave(S16 * output, float const ** inputs, U32 input_count, U32 samples)
{
   U32 sample, channel;
   for (sample = 0; sample < samples; ++sample)
      for (channel = 0; channel < input_count; ++channel)
         *output++ = radaudio_float_to_s16(inputs[channel][sample]);
}
