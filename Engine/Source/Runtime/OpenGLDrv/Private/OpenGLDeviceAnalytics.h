// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "RHIDeviceAnalyticsInternal.h"

namespace RHI::DeviceAnalytics
{

// Important!
// Update this number every time meaning of enums change in defines below.
// No need to update if values are appended without changing meaning of existing values.
static const uint16 RHIDeviceAnalyticsOpenGLSchemaVersion = 1;

#define GL_DEVICE_ANALYTICS_KEYS(M, C) \
	M(C, Str_GL_VENDOR,                                           0x1F00, 1000, String) \
	M(C, Str_GL_RENDERER,                                         0x1F01, 1001, String) \
	M(C, Str_GL_VERSION,                                          0x1F02, 1002, String) \
	M(C, Str_GL_SHADING_LANGUAGE_VERSION,                         0x8B8C, 1003, String) \
	M(C, Cap_GL_MAJOR_VERSION,                                    0x821B, 1004, Int) \
	M(C, Cap_GL_MINOR_VERSION,                                    0x821C, 1005, Int) \
	M(C, Cap_GL_MAX_ELEMENTS_VERTICES,                            0x80E8, 1006, Int) \
	M(C, Cap_GL_MAX_ELEMENTS_INDICES,                             0x80E9, 1007, Int) \
	M(C, Cap_GL_MAX_3D_TEXTURE_SIZE,                              0x8073, 1008, Int) \
	M(C, Cap_GL_MAX_CUBE_MAP_TEXTURE_SIZE,                        0x851C, 1009, Int) \
	M(C, Cap_GL_MAX_TEXTURE_LOD_BIAS,                             0x84FD, 1010, Int) \
	M(C, Cap_GL_MAX_DRAW_BUFFERS,                                 0x8824, 1011, Int) \
	M(C, Cap_GL_MAX_VERTEX_ATTRIBS,                               0x8869, 1012, Int) \
	M(C, Cap_GL_MAX_TEXTURE_IMAGE_UNITS,                          0x8872, 1013, Int) \
	M(C, Cap_GL_MAX_FRAGMENT_UNIFORM_COMPONENTS,                  0x8B49, 1014, Int) \
	M(C, Cap_GL_MAX_VERTEX_UNIFORM_COMPONENTS,                    0x8B4A, 1015, Int) \
	M(C, Cap_GL_MAX_VARYING_FLOATS,                               0x8B4B, 1016, Int) \
	M(C, Cap_GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS,                   0x8B4C, 1017, Int) \
	M(C, Cap_GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS,                 0x8B4D, 1018, Int) \
	M(C, Cap_GL_MAX_ARRAY_TEXTURE_LAYERS,                         0x88FF, 1019, Int) \
	M(C, Cap_GL_MIN_PROGRAM_TEXEL_OFFSET,                         0x8904, 1020, Int) \
	M(C, Cap_GL_MAX_PROGRAM_TEXEL_OFFSET,                         0x8905, 1021, Int) \
	M(C, Cap_GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_COMPONENTS,       0x8C80, 1022, Int) \
	M(C, Cap_GL_MAX_TRANSFORM_FEEDBACK_SEPARATE_ATTRIBS,          0x8C8B, 1023, Int) \
	M(C, Cap_GL_MAX_TRANSFORM_FEEDBACK_INTERLEAVED_COMPONENTS,    0x8C8A, 1024, Int) \
	M(C, Cap_GL_MAX_TEXTURE_BUFFER_SIZE,                          0x8C2B, 1025, Int) \
	M(C, Cap_GL_MAX_RECTANGLE_TEXTURE_SIZE,                       0x84F8, 1026, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_TEXTURE_IMAGE_UNITS,                 0x8C29, 1027, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_UNIFORM_COMPONENTS,                  0x8DDF, 1028, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_OUTPUT_VERTICES,                     0x8DE0, 1029, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_TOTAL_OUTPUT_COMPONENTS,             0x8DE1, 1030, Int) \
	M(C, Cap_GL_MAX_VERTEX_OUTPUT_COMPONENTS,                     0x9122, 1031, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_INPUT_COMPONENTS,                    0x9123, 1032, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_OUTPUT_COMPONENTS,                   0x9124, 1033, Int) \
	M(C, Cap_GL_MAX_FRAGMENT_INPUT_COMPONENTS,                    0x9125, 1034, Int) \
	M(C, Cap_GL_MIN_SAMPLE_SHADING_VALUE,                         0x8C37, 1035, Float) \
	M(C, Cap_GL_MAX_PROGRAM_TEXTURE_GATHER_COMPONENTS_ARB,        0x8F9F, 1036, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_SHADER_INVOCATIONS,                  0x8E5A, 1037, Int) \
	M(C, Cap_GL_MIN_FRAGMENT_INTERPOLATION_OFFSET,                0x8E5B, 1038, Float) \
	M(C, Cap_GL_MAX_FRAGMENT_INTERPOLATION_OFFSET,                0x8E5C, 1039, Float) \
	M(C, Cap_GL_MIN_PROGRAM_TEXTURE_GATHER_OFFSET,                0x8E5E, 1040, Int) \
	M(C, Cap_GL_MAX_PROGRAM_TEXTURE_GATHER_OFFSET,                0x8E5F, 1041, Int) \
	M(C, Cap_GL_NUM_SHADING_LANGUAGE_VERSIONS,                    0x82E9, 1042, Int) \
	M(C, Cap_GL_MAX_VERTEX_ATTRIB_STRIDE,                         0x82E5, 1043, Int) \
	M(C, Cap_GL_MAX_TEXTURE_SIZE,                                 0x0D33, 1044, Int) \
	M(C, Cap_GL_SUBPIXEL_BITS,                                    0x0D50, 1045, Int) \
	M(C, Cap_GL_MAX_COLOR_TEXTURE_SAMPLES,                        0x910E, 1046, Int) \
	M(C, Cap_GL_MAX_DEPTH_TEXTURE_SAMPLES,                        0x910F, 1047, Int) \
	M(C, Cap_GL_MAX_INTEGER_SAMPLES,                              0x9110, 1048, Int) \
	M(C, Cap_GL_MAX_SAMPLE_MASK_WORDS,                            0x8E59, 1049, Int) \
	M(C, Cap_GL_MAX_SUBROUTINES,                                  0x8DE7, 1050, Int) \
	M(C, Cap_GL_MAX_SUBROUTINE_UNIFORM_LOCATIONS,                 0x8DE8, 1051, Int) \
	M(C, Cap_GL_MAX_TESS_GEN_LEVEL,                               0x8E7E, 1052, Int) \
	M(C, Cap_GL_MAX_PATCH_VERTICES,                               0x8E7D, 1053, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_UNIFORM_COMPONENTS,              0x8E7F, 1054, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_TEXTURE_IMAGE_UNITS,             0x8E81, 1055, Int) \
	M(C, Cap_GL_MAX_TESS_EVALUATION_TEXTURE_IMAGE_UNITS,          0x8E82, 1056, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_OUTPUT_COMPONENTS,               0x8E83, 1057, Int) \
	M(C, Cap_GL_MAX_TESS_PATCH_COMPONENTS,                        0x8E84, 1058, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_TOTAL_OUTPUT_COMPONENTS,         0x8E85, 1059, Int) \
	M(C, Cap_GL_MAX_TESS_EVALUATION_OUTPUT_COMPONENTS,            0x8E86, 1060, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_INPUT_COMPONENTS,                0x886C, 1061, Int) \
	M(C, Cap_GL_MAX_TESS_EVALUATION_INPUT_COMPONENTS,             0x886D, 1062, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_UNIFORM_BLOCKS,                  0x8E89, 1063, Int) \
	M(C, Cap_GL_MAX_TESS_EVALUATION_UNIFORM_BLOCKS,               0x8E8A, 1064, Int) \
	M(C, Cap_GL_MAX_COMBINED_TESS_CONTROL_UNIFORM_COMPONENTS,     0x8E1E, 1065, Int) \
	M(C, Cap_GL_MAX_COMBINED_TESS_EVALUATION_UNIFORM_COMPONENTS,  0x8E1F, 1066, Int) \
	M(C, Cap_GL_MAX_TRANSFORM_FEEDBACK_BUFFERS,                   0x8E70, 1067, Int) \
	M(C, Cap_GL_MAX_VERTEX_UNIFORM_BLOCKS,                        0x8A2B, 1068, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_UNIFORM_BLOCKS,                      0x8A2C, 1069, Int) \
	M(C, Cap_GL_MAX_FRAGMENT_UNIFORM_BLOCKS,                      0x8A2D, 1070, Int) \
	M(C, Cap_GL_MAX_COMBINED_UNIFORM_BLOCKS,                      0x8A2E, 1071, Int) \
	M(C, Cap_GL_MAX_UNIFORM_BUFFER_BINDINGS,                      0x8A2F, 1072, Int) \
	M(C, Cap_GL_MAX_UNIFORM_BLOCK_SIZE,                           0x8A30, 1073, Int) \
	M(C, Cap_GL_MAX_COMBINED_VERTEX_UNIFORM_COMPONENTS,           0x8A31, 1074, Int) \
	M(C, Cap_GL_MAX_COMBINED_GEOMETRY_UNIFORM_COMPONENTS,         0x8A32, 1075, Int) \
	M(C, Cap_GL_MAX_COMBINED_FRAGMENT_UNIFORM_COMPONENTS,         0x8A33, 1076, Int) \
	M(C, Cap_GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT,                  0x8A34, 1077, Int) \
	M(C, Cap_GL_MAX_VARYING_VECTORS,                              0x8DFC, 1078, Int) \
	M(C, Cap_GL_MAX_VERTEX_UNIFORM_VECTORS,                       0x8DFB, 1079, Int) \
	M(C, Cap_GL_MAX_FRAGMENT_UNIFORM_VECTORS,                     0x8DFD, 1080, Int) \
	M(C, Cap_GL_NUM_SHADER_BINARY_FORMATS,                        0x8DF9, 1081, Int) \
	M(C, Cap_GL_MAX_ELEMENT_INDEX,                                0x8D6B, 1082, Int64) \
	M(C, Cap_GL_MAX_VERTEX_ATOMIC_COUNTER_BUFFERS,                0x92CC, 1083, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_ATOMIC_COUNTER_BUFFERS,          0x92CD, 1084, Int) \
	M(C, Cap_GL_MAX_TESS_EVALUATION_ATOMIC_COUNTER_BUFFERS,       0x92CE, 1085, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_ATOMIC_COUNTER_BUFFERS,              0x92CF, 1086, Int) \
	M(C, Cap_GL_MAX_FRAGMENT_ATOMIC_COUNTER_BUFFERS,              0x92D0, 1087, Int) \
	M(C, Cap_GL_MAX_COMBINED_ATOMIC_COUNTER_BUFFERS,              0x92D1, 1088, Int) \
	M(C, Cap_GL_MAX_VERTEX_ATOMIC_COUNTERS,                       0x92D2, 1089, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_ATOMIC_COUNTERS,                 0x92D3, 1090, Int) \
	M(C, Cap_GL_MAX_TESS_EVALUATION_ATOMIC_COUNTERS,              0x92D4, 1091, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_ATOMIC_COUNTERS,                     0x92D5, 1092, Int) \
	M(C, Cap_GL_MAX_FRAGMENT_ATOMIC_COUNTERS,                     0x92D6, 1093, Int) \
	M(C, Cap_GL_MAX_COMBINED_ATOMIC_COUNTERS,                     0x92D7, 1094, Int) \
	M(C, Cap_GL_MAX_ATOMIC_COUNTER_BUFFER_SIZE,                   0x92D8, 1095, Int) \
	M(C, Cap_GL_MAX_ATOMIC_COUNTER_BUFFER_BINDINGS,               0x92DC, 1096, Int) \
	M(C, Cap_GL_MIN_MAP_BUFFER_ALIGNMENT,                         0x90BC, 1097, Int) \
	M(C, Cap_GL_MAX_VERTEX_ATTRIB_RELATIVE_OFFSET,                0x82D9, 1098, Int) \
	M(C, Cap_GL_MAX_VERTEX_ATTRIB_BINDINGS,                       0x82DA, 1099, Int) \
	M(C, Cap_GL_MAX_COMBINED_SHADER_OUTPUT_RESOURCES,             0x8F39, 1100, Int) \
	M(C, Cap_GL_MAX_VERTEX_SHADER_STORAGE_BLOCKS,                 0x90D6, 1101, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_SHADER_STORAGE_BLOCKS,               0x90D7, 1102, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_SHADER_STORAGE_BLOCKS,           0x90D8, 1103, Int) \
	M(C, Cap_GL_MAX_TESS_EVALUATION_SHADER_STORAGE_BLOCKS,        0x90D9, 1104, Int) \
	M(C, Cap_GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS,               0x90DA, 1105, Int) \
	M(C, Cap_GL_MAX_COMPUTE_SHADER_STORAGE_BLOCKS,                0x90DB, 1106, Int) \
	M(C, Cap_GL_MAX_COMBINED_SHADER_STORAGE_BLOCKS,               0x90DC, 1107, Int) \
	M(C, Cap_GL_MAX_SHADER_STORAGE_BUFFER_BINDINGS,               0x90DD, 1108, Int) \
	M(C, Cap_GL_MAX_SHADER_STORAGE_BLOCK_SIZE,                    0x90DE, 1109, Int64) \
	M(C, Cap_GL_SHADER_STORAGE_BUFFER_OFFSET_ALIGNMENT,           0x90DF, 1110, Int) \
	M(C, Cap_GL_TEXTURE_BUFFER_OFFSET_ALIGNMENT,                  0x919F, 1111, Int) \
	M(C, Cap_GL_MAX_COMPUTE_SHARED_MEMORY_SIZE,                   0x8262, 1112, Int) \
	M(C, Cap_GL_MAX_COMPUTE_UNIFORM_COMPONENTS,                   0x8263, 1113, Int) \
	M(C, Cap_GL_MAX_COMPUTE_ATOMIC_COUNTER_BUFFERS,               0x8264, 1114, Int) \
	M(C, Cap_GL_MAX_COMPUTE_ATOMIC_COUNTERS,                      0x8265, 1115, Int) \
	M(C, Cap_GL_MAX_COMBINED_COMPUTE_UNIFORM_COMPONENTS,          0x8266, 1116, Int) \
	M(C, Cap_GL_MAX_COMPUTE_WORK_GROUP_INVOCATIONS,               0x90EB, 1117, Int) \
	M(C, Cap_GL_MAX_COMPUTE_UNIFORM_BLOCKS,                       0x91BB, 1118, Int) \
	M(C, Cap_GL_MAX_COMPUTE_TEXTURE_IMAGE_UNITS,                  0x91BC, 1119, Int) \
	M(C, Cap_GL_MAX_COMPUTE_IMAGE_UNIFORMS,                       0x91BD, 1120, Int) \
	M(C, Cap_GL_MAX_DEBUG_MESSAGE_LENGTH,                         0x9143, 1121, Int) \
	M(C, Cap_GL_MAX_DEBUG_LOGGED_MESSAGES,                        0x9144, 1122, Int) \
	M(C, Cap_GL_MAX_DEBUG_GROUP_STACK_DEPTH,                      0x826C, 1123, Int) \
	M(C, Cap_GL_MAX_LABEL_LENGTH,                                 0x82E8, 1124, Int) \
	M(C, Cap_GL_MAX_UNIFORM_LOCATIONS,                            0x826E, 1125, Int) \
	M(C, Cap_GL_MAX_FRAMEBUFFER_WIDTH,                            0x9315, 1126, Int) \
	M(C, Cap_GL_MAX_FRAMEBUFFER_HEIGHT,                           0x9316, 1127, Int) \
	M(C, Cap_GL_MAX_FRAMEBUFFER_LAYERS,                           0x9317, 1128, Int) \
	M(C, Cap_GL_MAX_FRAMEBUFFER_SAMPLES,                          0x9318, 1129, Int) \
	M(C, Cap_GL_MAX_RENDERBUFFER_SIZE,                            0x84E8, 1130, Int) \
	M(C, Cap_GL_MAX_COLOR_ATTACHMENTS,                            0x8CDF, 1131, Int) \
	M(C, Cap_GL_MAX_SAMPLES,                                      0x8D57, 1132, Int) \
	M(C, Cap_GL_NUM_PROGRAM_BINARY_FORMATS,                       0x87FE, 1133, Int) \
	M(C, Cap_GL_MAX_VERTEX_STREAMS,                               0x8E71, 1134, Int) \
	M(C, Cap_GL_MAX_IMAGE_UNITS,                                  0x8F38, 1135, Int) \
	M(C, Cap_GL_MAX_VERTEX_IMAGE_UNIFORMS,                        0x90CA, 1136, Int) \
	M(C, Cap_GL_MAX_TESS_CONTROL_IMAGE_UNIFORMS,                  0x90CB, 1137, Int) \
	M(C, Cap_GL_MAX_TESS_EVALUATION_IMAGE_UNIFORMS,               0x90CC, 1138, Int) \
	M(C, Cap_GL_MAX_GEOMETRY_IMAGE_UNIFORMS,                      0x90CD, 1139, Int) \
	M(C, Cap_GL_MAX_FRAGMENT_IMAGE_UNIFORMS,                      0x90CE, 1140, Int) \
	M(C, Cap_GL_MAX_COMBINED_IMAGE_UNIFORMS,                      0x90CF, 1141, Int) \
	M(C, Cap_GL_MAX_SPARSE_TEXTURE_SIZE_ARB,                      0x9198, 1142, Int) \
	M(C, Cap_GL_MAX_SPARSE_3D_TEXTURE_SIZE_ARB,                   0x9199, 1143, Int) \
	M(C, Cap_GL_MAX_SPARSE_ARRAY_TEXTURE_LAYERS_ARB,              0x919A, 1144, Int) \
	M(C, Cap_GL_MAX_SERVER_WAIT_TIMEOUT,                          0x9111, 1145, Int64) \
	M(C, Cap_GL_MAX_VIEWPORTS,                                    0x825B, 1146, Int) \
	M(C, Cap_GL_VIEWPORT_SUBPIXEL_BITS,                           0x825C, 1147, Int) \
	M(C, Cap_GL_MAX_DUAL_SOURCE_DRAW_BUFFERS,                     0x88FC, 1148, Int) \
	M(C, Cap_GL_NUM_COMPRESSED_TEXTURE_FORMATS,                   0x86A2, 1149, Int) \
	M(C, Cap_GL_NUM_EXTENSIONS,                                   0x821D, 1150, Int) \
	M(C, Cap_GL_MAX_COMPUTE_VARIABLE_GROUP_INVOCATIONS_ARB,       0x9344, 1151, Int) \
	M(C, Ctx_GL_CONTEXT_PROFILE_MASK,                             0x9126, 1152, Int) \
	M(C, Ctx_GL_CONTEXT_FLAGS,                                    0x821E, 1153, Int) \
	M(C, Ctx_GL_RESET_NOTIFICATION_STRATEGY,                      0x8256, 1154, Int)

#define GL_DEVICE_ANALYTICS_KEYS_INDEXED3(M, C) \
	M(C, Cap_GL_MAX_COMPUTE_WORK_GROUP_COUNT,         0x91BE, 1300) \
	M(C, Cap_GL_MAX_COMPUTE_WORK_GROUP_SIZE,          0x91BF, 1303) \
	M(C, Cap_GL_MAX_COMPUTE_VARIABLE_GROUP_SIZE_ARB,  0x9345, 1306)


#define GL_DEVICE_ANALYTICS_KEYS_COMPRESSED(M, C) \
	M(C, Compressed_GL_COMPRESSED_RED,                               0x8225, 1400) \
	M(C, Compressed_GL_COMPRESSED_RG,                                0x8226, 1401) \
	M(C, Compressed_GL_COMPRESSED_RGB_S3TC_DXT1_EXT,                 0x83F0, 1402) \
	M(C, Compressed_GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,                0x83F1, 1403) \
	M(C, Compressed_GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,                0x83F2, 1404) \
	M(C, Compressed_GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,                0x83F3, 1405) \
	M(C, Compressed_GL_COMPRESSED_ALPHA_ARB,                         0x84E9, 1406) \
	M(C, Compressed_GL_COMPRESSED_LUMINANCE_ARB,                     0x84EA, 1407) \
	M(C, Compressed_GL_COMPRESSED_LUMINANCE_ALPHA_ARB,               0x84EB, 1408) \
	M(C, Compressed_GL_COMPRESSED_INTENSITY_ARB,                     0x84EC, 1409) \
	M(C, Compressed_GL_COMPRESSED_RGB_ARB,                           0x84ED, 1410) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ARB,                          0x84EE, 1411) \
	M(C, Compressed_GL_COMPRESSED_TEXTURE_FORMATS_ARB,               0x86A3, 1412) \
	M(C, Compressed_GL_COMPRESSED_RGB_FXT1_3DFX,                     0x86B0, 1413) \
	M(C, Compressed_GL_COMPRESSED_RGBA_FXT1_3DFX,                    0x86B1, 1414) \
	M(C, Compressed_GL_COMPRESSED_LUMINANCE_ALPHA_3DC_ATI,           0x8837, 1415) \
	M(C, Compressed_GL_COMPRESSED_SRGB_PVRTC_2BPPV1_EXT,             0x8A54, 1416) \
	M(C, Compressed_GL_COMPRESSED_SRGB_PVRTC_4BPPV1_EXT,             0x8A55, 1417) \
	M(C, Compressed_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV1_EXT,       0x8A56, 1418) \
	M(C, Compressed_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV1_EXT,       0x8A57, 1419) \
	M(C, Compressed_GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG,              0x8C00, 1420) \
	M(C, Compressed_GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG,              0x8C01, 1421) \
	M(C, Compressed_GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG,             0x8C02, 1422) \
	M(C, Compressed_GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG,             0x8C03, 1423) \
	M(C, Compressed_GL_COMPRESSED_SRGB_EXT,                          0x8C48, 1424) \
	M(C, Compressed_GL_COMPRESSED_SRGB_ALPHA_EXT,                    0x8C49, 1425) \
	M(C, Compressed_GL_COMPRESSED_SLUMINANCE_EXT,                    0x8C4A, 1426) \
	M(C, Compressed_GL_COMPRESSED_SLUMINANCE_ALPHA_EXT,              0x8C4B, 1427) \
	M(C, Compressed_GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,                0x8C4C, 1428) \
	M(C, Compressed_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT,          0x8C4D, 1429) \
	M(C, Compressed_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT,          0x8C4E, 1430) \
	M(C, Compressed_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT,          0x8C4F, 1431) \
	M(C, Compressed_GL_COMPRESSED_LUMINANCE_LATC1_EXT,               0x8C70, 1432) \
	M(C, Compressed_GL_COMPRESSED_SIGNED_LUMINANCE_LATC1_EXT,        0x8C71, 1433) \
	M(C, Compressed_GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT,         0x8C72, 1434) \
	M(C, Compressed_GL_COMPRESSED_SIGNED_LUMINANCE_ALPHA_LATC2_EXT,  0x8C73, 1435) \
	M(C, Compressed_GL_COMPRESSED_RED_RGTC1,                         0x8DBB, 1436) \
	M(C, Compressed_GL_COMPRESSED_SIGNED_RED_RGTC1,                  0x8DBC, 1437) \
	M(C, Compressed_GL_COMPRESSED_RG_RGTC2,                          0x8DBD, 1438) \
	M(C, Compressed_GL_COMPRESSED_SIGNED_RG_RGTC2,                   0x8DBE, 1439) \
	M(C, Compressed_GL_COMPRESSED_RGBA_BPTC_UNORM_ARB,               0x8E8C, 1440) \
	M(C, Compressed_GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB,         0x8E8D, 1441) \
	M(C, Compressed_GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT_ARB,         0x8E8E, 1442) \
	M(C, Compressed_GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_ARB,       0x8E8F, 1443) \
	M(C, Compressed_GL_COMPRESSED_RGBA_PVRTC_2BPPV2_IMG,             0x9137, 1444) \
	M(C, Compressed_GL_COMPRESSED_RGBA_PVRTC_4BPPV2_IMG,             0x9138, 1445) \
	M(C, Compressed_GL_COMPRESSED_R11_EAC,                           0x9270, 1446) \
	M(C, Compressed_GL_COMPRESSED_SIGNED_R11_EAC,                    0x9271, 1447) \
	M(C, Compressed_GL_COMPRESSED_RG11_EAC,                          0x9272, 1448) \
	M(C, Compressed_GL_COMPRESSED_SIGNED_RG11_EAC,                   0x9273, 1449) \
	M(C, Compressed_GL_COMPRESSED_RGB8_ETC2,                         0x9274, 1450) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ETC2,                        0x9275, 1451) \
	M(C, Compressed_GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,     0x9276, 1452) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,    0x9277, 1453) \
	M(C, Compressed_GL_COMPRESSED_RGBA8_ETC2_EAC,                    0x9278, 1454) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,             0x9279, 1455) \
	M(C, Compressed_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV2_IMG,       0x93F0, 1456) \
	M(C, Compressed_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV2_IMG,       0x93F1, 1457) \
	M(C, Compressed_GL_ETC1_RGB8_OES,                                0x8D64, 1458) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_4x4_KHR,                 0x93B0, 1459) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_5x4_KHR,                 0x93B1, 1460) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_5x5_KHR,                 0x93B2, 1461) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_6x5_KHR,                 0x93B3, 1462) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_6x6_KHR,                 0x93B4, 1463) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_8x5_KHR,                 0x93B5, 1464) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_8x6_KHR,                 0x93B6, 1465) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_8x8_KHR,                 0x93B7, 1466) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_10x5_KHR,                0x93B8, 1467) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_10x6_KHR,                0x93B9, 1468) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_10x8_KHR,                0x93BA, 1469) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_10x10_KHR,               0x93BB, 1470) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_12x10_KHR,               0x93BC, 1471) \
	M(C, Compressed_GL_COMPRESSED_RGBA_ASTC_12x12_KHR,               0x93BD, 1472) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_4x4_KHR,         0x93D0, 1473) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_5x4_KHR,         0x93D1, 1474) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_5x5_KHR,         0x93D2, 1475) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_6x5_KHR,         0x93D3, 1476) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_6x6_KHR,         0x93D4, 1477) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_8x5_KHR,         0x93D5, 1478) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_8x6_KHR,         0x93D6, 1479) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_8x8_KHR,         0x93D7, 1480) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_10x5_KHR,        0x93D8, 1481) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_10x6_KHR,        0x93D9, 1482) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_10x8_KHR,        0x93DA, 1483) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_10x10_KHR,       0x93DB, 1484) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_12x10_KHR,       0x93DC, 1485) \
	M(C, Compressed_GL_COMPRESSED_SRGB8_ALPHA8_ASTC_12x12_KHR,       0x93DD, 1486)

#define GL_DEVICE_ANALYTICS_KEYS_FMT_CAPS(M, C) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RED,                                  0x0DE1, 0x8225, 2000) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RG,                                   0x0DE1, 0x8226, 2001) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGB_S3TC_DXT1_EXT,                    0x0DE1, 0x83F0, 2002) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,                   0x0DE1, 0x83F1, 2003) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,                   0x0DE1, 0x83F2, 2004) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,                   0x0DE1, 0x83F3, 2005) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_ALPHA_ARB,                            0x0DE1, 0x84E9, 2006) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_LUMINANCE_ARB,                        0x0DE1, 0x84EA, 2007) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_LUMINANCE_ALPHA_ARB,                  0x0DE1, 0x84EB, 2008) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_INTENSITY_ARB,                        0x0DE1, 0x84EC, 2009) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGB_ARB,                              0x0DE1, 0x84ED, 2010) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_ARB,                             0x0DE1, 0x84EE, 2011) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_TEXTURE_FORMATS_ARB,                  0x0DE1, 0x86A3, 2012) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGB_FXT1_3DFX,                        0x0DE1, 0x86B0, 2013) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_FXT1_3DFX,                       0x0DE1, 0x86B1, 2014) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_LUMINANCE_ALPHA_3DC_ATI,              0x0DE1, 0x8837, 2015) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_PVRTC_2BPPV1_EXT,                0x0DE1, 0x8A54, 2016) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_PVRTC_4BPPV1_EXT,                0x0DE1, 0x8A55, 2017) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV1_EXT,          0x0DE1, 0x8A56, 2018) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV1_EXT,          0x0DE1, 0x8A57, 2019) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG,                 0x0DE1, 0x8C00, 2020) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG,                 0x0DE1, 0x8C01, 2021) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG,                0x0DE1, 0x8C02, 2022) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG,                0x0DE1, 0x8C03, 2023) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_EXT,                             0x0DE1, 0x8C48, 2024) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_ALPHA_EXT,                       0x0DE1, 0x8C49, 2025) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SLUMINANCE_EXT,                       0x0DE1, 0x8C4A, 2026) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SLUMINANCE_ALPHA_EXT,                 0x0DE1, 0x8C4B, 2027) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,                   0x0DE1, 0x8C4C, 2028) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT,             0x0DE1, 0x8C4D, 2029) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT,             0x0DE1, 0x8C4E, 2030) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT,             0x0DE1, 0x8C4F, 2031) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_LUMINANCE_LATC1_EXT,                  0x0DE1, 0x8C70, 2032) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SIGNED_LUMINANCE_LATC1_EXT,           0x0DE1, 0x8C71, 2033) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT,            0x0DE1, 0x8C72, 2034) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SIGNED_LUMINANCE_ALPHA_LATC2_EXT,     0x0DE1, 0x8C73, 2035) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RED_RGTC1,                            0x0DE1, 0x8DBB, 2036) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SIGNED_RED_RGTC1,                     0x0DE1, 0x8DBC, 2037) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RG_RGTC2,                             0x0DE1, 0x8DBD, 2038) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SIGNED_RG_RGTC2,                      0x0DE1, 0x8DBE, 2039) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_BPTC_UNORM_ARB,                  0x0DE1, 0x8E8C, 2040) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB,            0x0DE1, 0x8E8D, 2041) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT_ARB,            0x0DE1, 0x8E8E, 2042) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_ARB,          0x0DE1, 0x8E8F, 2043) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_PVRTC_2BPPV2_IMG,                0x0DE1, 0x9137, 2044) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA_PVRTC_4BPPV2_IMG,                0x0DE1, 0x9138, 2045) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_R11_EAC,                              0x0DE1, 0x9270, 2046) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SIGNED_R11_EAC,                       0x0DE1, 0x9271, 2047) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RG11_EAC,                             0x0DE1, 0x9272, 2048) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SIGNED_RG11_EAC,                      0x0DE1, 0x9273, 2049) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGB8_ETC2,                            0x0DE1, 0x9274, 2050) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB8_ETC2,                           0x0DE1, 0x9275, 2051) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,        0x0DE1, 0x9276, 2052) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,       0x0DE1, 0x9277, 2053) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_RGBA8_ETC2_EAC,                       0x0DE1, 0x9278, 2054) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,                0x0DE1, 0x9279, 2055) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV2_IMG,          0x0DE1, 0x93F0, 2056) \
	M(C, FmtCaps_Tex2D_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV2_IMG,          0x0DE1, 0x93F1, 2057) \
	M(C, FmtCaps_Tex2D_GL_R8,                                              0x0DE1, 0x8229, 2058) \
	M(C, FmtCaps_Tex2D_GL_R8_SNORM,                                        0x0DE1, 0x8F94, 2059) \
	M(C, FmtCaps_Tex2D_GL_R16,                                             0x0DE1, 0x822A, 2060) \
	M(C, FmtCaps_Tex2D_GL_R16_SNORM,                                       0x0DE1, 0x8F98, 2061) \
	M(C, FmtCaps_Tex2D_GL_R16F,                                            0x0DE1, 0x822D, 2062) \
	M(C, FmtCaps_Tex2D_GL_R32F,                                            0x0DE1, 0x822E, 2063) \
	M(C, FmtCaps_Tex2D_GL_R8I,                                             0x0DE1, 0x8231, 2064) \
	M(C, FmtCaps_Tex2D_GL_R16I,                                            0x0DE1, 0x8233, 2065) \
	M(C, FmtCaps_Tex2D_GL_R32I,                                            0x0DE1, 0x8235, 2066) \
	M(C, FmtCaps_Tex2D_GL_R8UI,                                            0x0DE1, 0x8232, 2067) \
	M(C, FmtCaps_Tex2D_GL_R16UI,                                           0x0DE1, 0x8234, 2068) \
	M(C, FmtCaps_Tex2D_GL_R32UI,                                           0x0DE1, 0x8236, 2069) \
	M(C, FmtCaps_Tex2D_GL_RG8,                                             0x0DE1, 0x822B, 2070) \
	M(C, FmtCaps_Tex2D_GL_RG16,                                            0x0DE1, 0x822C, 2071) \
	M(C, FmtCaps_Tex2D_GL_RG16F,                                           0x0DE1, 0x822F, 2072) \
	M(C, FmtCaps_Tex2D_GL_RG32F,                                           0x0DE1, 0x8230, 2073) \
	M(C, FmtCaps_Tex2D_GL_RG8I,                                            0x0DE1, 0x8237, 2074) \
	M(C, FmtCaps_Tex2D_GL_RG16I,                                           0x0DE1, 0x8239, 2075) \
	M(C, FmtCaps_Tex2D_GL_RG32I,                                           0x0DE1, 0x823B, 2076) \
	M(C, FmtCaps_Tex2D_GL_RG8UI,                                           0x0DE1, 0x8238, 2077) \
	M(C, FmtCaps_Tex2D_GL_RG16UI,                                          0x0DE1, 0x823A, 2078) \
	M(C, FmtCaps_Tex2D_GL_RG32UI,                                          0x0DE1, 0x823C, 2079) \
	M(C, FmtCaps_Tex2D_GL_RGB8,                                            0x0DE1, 0x8051, 2080) \
	M(C, FmtCaps_Tex2D_GL_SRGB8,                                           0x0DE1, 0x8C41, 2081) \
	M(C, FmtCaps_Tex2D_GL_RGB565,                                          0x0DE1, 0x8D62, 2082) \
	M(C, FmtCaps_Tex2D_GL_R11F_G11F_B10F,                                  0x0DE1, 0x8C3A, 2083) \
	M(C, FmtCaps_Tex2D_GL_RGB9_E5,                                         0x0DE1, 0x8C3D, 2084) \
	M(C, FmtCaps_Tex2D_GL_RGB16F,                                          0x0DE1, 0x881B, 2085) \
	M(C, FmtCaps_Tex2D_GL_RGB32F,                                          0x0DE1, 0x8815, 2086) \
	M(C, FmtCaps_Tex2D_GL_RGBA8,                                           0x0DE1, 0x8058, 2087) \
	M(C, FmtCaps_Tex2D_GL_SRGB8_ALPHA8,                                    0x0DE1, 0x8C43, 2088) \
	M(C, FmtCaps_Tex2D_GL_RGB10_A2,                                        0x0DE1, 0x8059, 2089) \
	M(C, FmtCaps_Tex2D_GL_RGB10_A2UI,                                      0x0DE1, 0x906F, 2090) \
	M(C, FmtCaps_Tex2D_GL_RGBA16,                                          0x0DE1, 0x805B, 2091) \
	M(C, FmtCaps_Tex2D_GL_RGBA16F,                                         0x0DE1, 0x881A, 2092) \
	M(C, FmtCaps_Tex2D_GL_RGBA32F,                                         0x0DE1, 0x8814, 2093) \
	M(C, FmtCaps_Tex2D_GL_RGBA8I,                                          0x0DE1, 0x8D8E, 2094) \
	M(C, FmtCaps_Tex2D_GL_RGBA16I,                                         0x0DE1, 0x8D88, 2095) \
	M(C, FmtCaps_Tex2D_GL_RGBA32I,                                         0x0DE1, 0x8D82, 2096) \
	M(C, FmtCaps_Tex2D_GL_RGBA8UI,                                         0x0DE1, 0x8D7C, 2097) \
	M(C, FmtCaps_Tex2D_GL_RGBA16UI,                                        0x0DE1, 0x8D76, 2098) \
	M(C, FmtCaps_Tex2D_GL_RGBA32UI,                                        0x0DE1, 0x8D70, 2099) \
	M(C, FmtCaps_Tex2D_GL_DEPTH_COMPONENT16,                               0x0DE1, 0x81A5, 2100) \
	M(C, FmtCaps_Tex2D_GL_DEPTH_COMPONENT24,                               0x0DE1, 0x81A6, 2101) \
	M(C, FmtCaps_Tex2D_GL_DEPTH_COMPONENT32,                               0x0DE1, 0x81A7, 2102) \
	M(C, FmtCaps_Tex2D_GL_DEPTH_COMPONENT32F,                              0x0DE1, 0x8CAC, 2103) \
	M(C, FmtCaps_Tex2D_GL_DEPTH24_STENCIL8,                                0x0DE1, 0x88F0, 2104) \
	M(C, FmtCaps_Tex2D_GL_DEPTH32F_STENCIL8,                               0x0DE1, 0x8CAD, 2105) \
	M(C, FmtCaps_Tex2D_GL_STENCIL_INDEX8,                                  0x0DE1, 0x8D48, 2106) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RED,                                  0x806F, 0x8225, 2107) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RG,                                   0x806F, 0x8226, 2108) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGB_S3TC_DXT1_EXT,                    0x806F, 0x83F0, 2109) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,                   0x806F, 0x83F1, 2110) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,                   0x806F, 0x83F2, 2111) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,                   0x806F, 0x83F3, 2112) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_ALPHA_ARB,                            0x806F, 0x84E9, 2113) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_LUMINANCE_ARB,                        0x806F, 0x84EA, 2114) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_LUMINANCE_ALPHA_ARB,                  0x806F, 0x84EB, 2115) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_INTENSITY_ARB,                        0x806F, 0x84EC, 2116) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGB_ARB,                              0x806F, 0x84ED, 2117) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_ARB,                             0x806F, 0x84EE, 2118) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_TEXTURE_FORMATS_ARB,                  0x806F, 0x86A3, 2119) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGB_FXT1_3DFX,                        0x806F, 0x86B0, 2120) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_FXT1_3DFX,                       0x806F, 0x86B1, 2121) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_LUMINANCE_ALPHA_3DC_ATI,              0x806F, 0x8837, 2122) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_PVRTC_2BPPV1_EXT,                0x806F, 0x8A54, 2123) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_PVRTC_4BPPV1_EXT,                0x806F, 0x8A55, 2124) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV1_EXT,          0x806F, 0x8A56, 2125) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV1_EXT,          0x806F, 0x8A57, 2126) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG,                 0x806F, 0x8C00, 2127) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG,                 0x806F, 0x8C01, 2128) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG,                0x806F, 0x8C02, 2129) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG,                0x806F, 0x8C03, 2130) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_EXT,                             0x806F, 0x8C48, 2131) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_ALPHA_EXT,                       0x806F, 0x8C49, 2132) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SLUMINANCE_EXT,                       0x806F, 0x8C4A, 2133) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SLUMINANCE_ALPHA_EXT,                 0x806F, 0x8C4B, 2134) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,                   0x806F, 0x8C4C, 2135) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT,             0x806F, 0x8C4D, 2136) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT,             0x806F, 0x8C4E, 2137) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT,             0x806F, 0x8C4F, 2138) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_LUMINANCE_LATC1_EXT,                  0x806F, 0x8C70, 2139) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SIGNED_LUMINANCE_LATC1_EXT,           0x806F, 0x8C71, 2140) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT,            0x806F, 0x8C72, 2141) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SIGNED_LUMINANCE_ALPHA_LATC2_EXT,     0x806F, 0x8C73, 2142) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RED_RGTC1,                            0x806F, 0x8DBB, 2143) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SIGNED_RED_RGTC1,                     0x806F, 0x8DBC, 2144) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RG_RGTC2,                             0x806F, 0x8DBD, 2145) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SIGNED_RG_RGTC2,                      0x806F, 0x8DBE, 2146) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_BPTC_UNORM_ARB,                  0x806F, 0x8E8C, 2147) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB,            0x806F, 0x8E8D, 2148) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT_ARB,            0x806F, 0x8E8E, 2149) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_ARB,          0x806F, 0x8E8F, 2150) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_PVRTC_2BPPV2_IMG,                0x806F, 0x9137, 2151) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA_PVRTC_4BPPV2_IMG,                0x806F, 0x9138, 2152) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_R11_EAC,                              0x806F, 0x9270, 2153) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SIGNED_R11_EAC,                       0x806F, 0x9271, 2154) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RG11_EAC,                             0x806F, 0x9272, 2155) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SIGNED_RG11_EAC,                      0x806F, 0x9273, 2156) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGB8_ETC2,                            0x806F, 0x9274, 2157) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB8_ETC2,                           0x806F, 0x9275, 2158) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,        0x806F, 0x9276, 2159) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,       0x806F, 0x9277, 2160) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_RGBA8_ETC2_EAC,                       0x806F, 0x9278, 2161) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,                0x806F, 0x9279, 2162) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV2_IMG,          0x806F, 0x93F0, 2163) \
	M(C, FmtCaps_Tex3D_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV2_IMG,          0x806F, 0x93F1, 2164) \
	M(C, FmtCaps_Tex3D_GL_R8,                                              0x806F, 0x8229, 2165) \
	M(C, FmtCaps_Tex3D_GL_R8_SNORM,                                        0x806F, 0x8F94, 2166) \
	M(C, FmtCaps_Tex3D_GL_R16,                                             0x806F, 0x822A, 2167) \
	M(C, FmtCaps_Tex3D_GL_R16_SNORM,                                       0x806F, 0x8F98, 2168) \
	M(C, FmtCaps_Tex3D_GL_R16F,                                            0x806F, 0x822D, 2169) \
	M(C, FmtCaps_Tex3D_GL_R32F,                                            0x806F, 0x822E, 2170) \
	M(C, FmtCaps_Tex3D_GL_R8I,                                             0x806F, 0x8231, 2171) \
	M(C, FmtCaps_Tex3D_GL_R16I,                                            0x806F, 0x8233, 2172) \
	M(C, FmtCaps_Tex3D_GL_R32I,                                            0x806F, 0x8235, 2173) \
	M(C, FmtCaps_Tex3D_GL_R8UI,                                            0x806F, 0x8232, 2174) \
	M(C, FmtCaps_Tex3D_GL_R16UI,                                           0x806F, 0x8234, 2175) \
	M(C, FmtCaps_Tex3D_GL_R32UI,                                           0x806F, 0x8236, 2176) \
	M(C, FmtCaps_Tex3D_GL_RG8,                                             0x806F, 0x822B, 2177) \
	M(C, FmtCaps_Tex3D_GL_RG16,                                            0x806F, 0x822C, 2178) \
	M(C, FmtCaps_Tex3D_GL_RG16F,                                           0x806F, 0x822F, 2179) \
	M(C, FmtCaps_Tex3D_GL_RG32F,                                           0x806F, 0x8230, 2180) \
	M(C, FmtCaps_Tex3D_GL_RG8I,                                            0x806F, 0x8237, 2181) \
	M(C, FmtCaps_Tex3D_GL_RG16I,                                           0x806F, 0x8239, 2182) \
	M(C, FmtCaps_Tex3D_GL_RG32I,                                           0x806F, 0x823B, 2183) \
	M(C, FmtCaps_Tex3D_GL_RG8UI,                                           0x806F, 0x8238, 2184) \
	M(C, FmtCaps_Tex3D_GL_RG16UI,                                          0x806F, 0x823A, 2185) \
	M(C, FmtCaps_Tex3D_GL_RG32UI,                                          0x806F, 0x823C, 2186) \
	M(C, FmtCaps_Tex3D_GL_RGB8,                                            0x806F, 0x8051, 2187) \
	M(C, FmtCaps_Tex3D_GL_SRGB8,                                           0x806F, 0x8C41, 2188) \
	M(C, FmtCaps_Tex3D_GL_RGB565,                                          0x806F, 0x8D62, 2189) \
	M(C, FmtCaps_Tex3D_GL_R11F_G11F_B10F,                                  0x806F, 0x8C3A, 2190) \
	M(C, FmtCaps_Tex3D_GL_RGB9_E5,                                         0x806F, 0x8C3D, 2191) \
	M(C, FmtCaps_Tex3D_GL_RGB16F,                                          0x806F, 0x881B, 2192) \
	M(C, FmtCaps_Tex3D_GL_RGB32F,                                          0x806F, 0x8815, 2193) \
	M(C, FmtCaps_Tex3D_GL_RGBA8,                                           0x806F, 0x8058, 2194) \
	M(C, FmtCaps_Tex3D_GL_SRGB8_ALPHA8,                                    0x806F, 0x8C43, 2195) \
	M(C, FmtCaps_Tex3D_GL_RGB10_A2,                                        0x806F, 0x8059, 2196) \
	M(C, FmtCaps_Tex3D_GL_RGB10_A2UI,                                      0x806F, 0x906F, 2197) \
	M(C, FmtCaps_Tex3D_GL_RGBA16,                                          0x806F, 0x805B, 2198) \
	M(C, FmtCaps_Tex3D_GL_RGBA16F,                                         0x806F, 0x881A, 2199) \
	M(C, FmtCaps_Tex3D_GL_RGBA32F,                                         0x806F, 0x8814, 2200) \
	M(C, FmtCaps_Tex3D_GL_RGBA8I,                                          0x806F, 0x8D8E, 2201) \
	M(C, FmtCaps_Tex3D_GL_RGBA16I,                                         0x806F, 0x8D88, 2202) \
	M(C, FmtCaps_Tex3D_GL_RGBA32I,                                         0x806F, 0x8D82, 2203) \
	M(C, FmtCaps_Tex3D_GL_RGBA8UI,                                         0x806F, 0x8D7C, 2204) \
	M(C, FmtCaps_Tex3D_GL_RGBA16UI,                                        0x806F, 0x8D76, 2205) \
	M(C, FmtCaps_Tex3D_GL_RGBA32UI,                                        0x806F, 0x8D70, 2206) \
	M(C, FmtCaps_Tex3D_GL_DEPTH_COMPONENT16,                               0x806F, 0x81A5, 2207) \
	M(C, FmtCaps_Tex3D_GL_DEPTH_COMPONENT24,                               0x806F, 0x81A6, 2208) \
	M(C, FmtCaps_Tex3D_GL_DEPTH_COMPONENT32,                               0x806F, 0x81A7, 2209) \
	M(C, FmtCaps_Tex3D_GL_DEPTH_COMPONENT32F,                              0x806F, 0x8CAC, 2210) \
	M(C, FmtCaps_Tex3D_GL_DEPTH24_STENCIL8,                                0x806F, 0x88F0, 2211) \
	M(C, FmtCaps_Tex3D_GL_DEPTH32F_STENCIL8,                               0x806F, 0x8CAD, 2212) \
	M(C, FmtCaps_Tex3D_GL_STENCIL_INDEX8,                                  0x806F, 0x8D48, 2213) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RED,                               0x8C1A, 0x8225, 2214) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RG,                                0x8C1A, 0x8226, 2215) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGB_S3TC_DXT1_EXT,                 0x8C1A, 0x83F0, 2216) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,                0x8C1A, 0x83F1, 2217) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,                0x8C1A, 0x83F2, 2218) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,                0x8C1A, 0x83F3, 2219) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_ALPHA_ARB,                         0x8C1A, 0x84E9, 2220) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_LUMINANCE_ARB,                     0x8C1A, 0x84EA, 2221) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_LUMINANCE_ALPHA_ARB,               0x8C1A, 0x84EB, 2222) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_INTENSITY_ARB,                     0x8C1A, 0x84EC, 2223) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGB_ARB,                           0x8C1A, 0x84ED, 2224) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_ARB,                          0x8C1A, 0x84EE, 2225) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_TEXTURE_FORMATS_ARB,               0x8C1A, 0x86A3, 2226) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGB_FXT1_3DFX,                     0x8C1A, 0x86B0, 2227) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_FXT1_3DFX,                    0x8C1A, 0x86B1, 2228) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_LUMINANCE_ALPHA_3DC_ATI,           0x8C1A, 0x8837, 2229) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_PVRTC_2BPPV1_EXT,             0x8C1A, 0x8A54, 2230) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_PVRTC_4BPPV1_EXT,             0x8C1A, 0x8A55, 2231) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV1_EXT,       0x8C1A, 0x8A56, 2232) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV1_EXT,       0x8C1A, 0x8A57, 2233) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG,              0x8C1A, 0x8C00, 2234) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG,              0x8C1A, 0x8C01, 2235) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG,             0x8C1A, 0x8C02, 2236) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG,             0x8C1A, 0x8C03, 2237) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_EXT,                          0x8C1A, 0x8C48, 2238) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_ALPHA_EXT,                    0x8C1A, 0x8C49, 2239) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SLUMINANCE_EXT,                    0x8C1A, 0x8C4A, 2240) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SLUMINANCE_ALPHA_EXT,              0x8C1A, 0x8C4B, 2241) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,                0x8C1A, 0x8C4C, 2242) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT,          0x8C1A, 0x8C4D, 2243) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT,          0x8C1A, 0x8C4E, 2244) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT,          0x8C1A, 0x8C4F, 2245) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_LUMINANCE_LATC1_EXT,               0x8C1A, 0x8C70, 2246) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SIGNED_LUMINANCE_LATC1_EXT,        0x8C1A, 0x8C71, 2247) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT,         0x8C1A, 0x8C72, 2248) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SIGNED_LUMINANCE_ALPHA_LATC2_EXT,  0x8C1A, 0x8C73, 2249) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RED_RGTC1,                         0x8C1A, 0x8DBB, 2250) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SIGNED_RED_RGTC1,                  0x8C1A, 0x8DBC, 2251) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RG_RGTC2,                          0x8C1A, 0x8DBD, 2252) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SIGNED_RG_RGTC2,                   0x8C1A, 0x8DBE, 2253) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_BPTC_UNORM_ARB,               0x8C1A, 0x8E8C, 2254) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB,         0x8C1A, 0x8E8D, 2255) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT_ARB,         0x8C1A, 0x8E8E, 2256) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_ARB,       0x8C1A, 0x8E8F, 2257) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_PVRTC_2BPPV2_IMG,             0x8C1A, 0x9137, 2258) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA_PVRTC_4BPPV2_IMG,             0x8C1A, 0x9138, 2259) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_R11_EAC,                           0x8C1A, 0x9270, 2260) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SIGNED_R11_EAC,                    0x8C1A, 0x9271, 2261) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RG11_EAC,                          0x8C1A, 0x9272, 2262) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SIGNED_RG11_EAC,                   0x8C1A, 0x9273, 2263) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGB8_ETC2,                         0x8C1A, 0x9274, 2264) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB8_ETC2,                        0x8C1A, 0x9275, 2265) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,     0x8C1A, 0x9276, 2266) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,    0x8C1A, 0x9277, 2267) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_RGBA8_ETC2_EAC,                    0x8C1A, 0x9278, 2268) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,             0x8C1A, 0x9279, 2269) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV2_IMG,       0x8C1A, 0x93F0, 2270) \
	M(C, FmtCaps_Tex2DArr_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV2_IMG,       0x8C1A, 0x93F1, 2271) \
	M(C, FmtCaps_Tex2DArr_GL_R8,                                           0x8C1A, 0x8229, 2272) \
	M(C, FmtCaps_Tex2DArr_GL_R8_SNORM,                                     0x8C1A, 0x8F94, 2273) \
	M(C, FmtCaps_Tex2DArr_GL_R16,                                          0x8C1A, 0x822A, 2274) \
	M(C, FmtCaps_Tex2DArr_GL_R16_SNORM,                                    0x8C1A, 0x8F98, 2275) \
	M(C, FmtCaps_Tex2DArr_GL_R16F,                                         0x8C1A, 0x822D, 2276) \
	M(C, FmtCaps_Tex2DArr_GL_R32F,                                         0x8C1A, 0x822E, 2277) \
	M(C, FmtCaps_Tex2DArr_GL_R8I,                                          0x8C1A, 0x8231, 2278) \
	M(C, FmtCaps_Tex2DArr_GL_R16I,                                         0x8C1A, 0x8233, 2279) \
	M(C, FmtCaps_Tex2DArr_GL_R32I,                                         0x8C1A, 0x8235, 2280) \
	M(C, FmtCaps_Tex2DArr_GL_R8UI,                                         0x8C1A, 0x8232, 2281) \
	M(C, FmtCaps_Tex2DArr_GL_R16UI,                                        0x8C1A, 0x8234, 2282) \
	M(C, FmtCaps_Tex2DArr_GL_R32UI,                                        0x8C1A, 0x8236, 2283) \
	M(C, FmtCaps_Tex2DArr_GL_RG8,                                          0x8C1A, 0x822B, 2284) \
	M(C, FmtCaps_Tex2DArr_GL_RG16,                                         0x8C1A, 0x822C, 2285) \
	M(C, FmtCaps_Tex2DArr_GL_RG16F,                                        0x8C1A, 0x822F, 2286) \
	M(C, FmtCaps_Tex2DArr_GL_RG32F,                                        0x8C1A, 0x8230, 2287) \
	M(C, FmtCaps_Tex2DArr_GL_RG8I,                                         0x8C1A, 0x8237, 2288) \
	M(C, FmtCaps_Tex2DArr_GL_RG16I,                                        0x8C1A, 0x8239, 2289) \
	M(C, FmtCaps_Tex2DArr_GL_RG32I,                                        0x8C1A, 0x823B, 2290) \
	M(C, FmtCaps_Tex2DArr_GL_RG8UI,                                        0x8C1A, 0x8238, 2291) \
	M(C, FmtCaps_Tex2DArr_GL_RG16UI,                                       0x8C1A, 0x823A, 2292) \
	M(C, FmtCaps_Tex2DArr_GL_RG32UI,                                       0x8C1A, 0x823C, 2293) \
	M(C, FmtCaps_Tex2DArr_GL_RGB8,                                         0x8C1A, 0x8051, 2294) \
	M(C, FmtCaps_Tex2DArr_GL_SRGB8,                                        0x8C1A, 0x8C41, 2295) \
	M(C, FmtCaps_Tex2DArr_GL_RGB565,                                       0x8C1A, 0x8D62, 2296) \
	M(C, FmtCaps_Tex2DArr_GL_R11F_G11F_B10F,                               0x8C1A, 0x8C3A, 2297) \
	M(C, FmtCaps_Tex2DArr_GL_RGB9_E5,                                      0x8C1A, 0x8C3D, 2298) \
	M(C, FmtCaps_Tex2DArr_GL_RGB16F,                                       0x8C1A, 0x881B, 2299) \
	M(C, FmtCaps_Tex2DArr_GL_RGB32F,                                       0x8C1A, 0x8815, 2300) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA8,                                        0x8C1A, 0x8058, 2301) \
	M(C, FmtCaps_Tex2DArr_GL_SRGB8_ALPHA8,                                 0x8C1A, 0x8C43, 2302) \
	M(C, FmtCaps_Tex2DArr_GL_RGB10_A2,                                     0x8C1A, 0x8059, 2303) \
	M(C, FmtCaps_Tex2DArr_GL_RGB10_A2UI,                                   0x8C1A, 0x906F, 2304) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA16,                                       0x8C1A, 0x805B, 2305) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA16F,                                      0x8C1A, 0x881A, 2306) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA32F,                                      0x8C1A, 0x8814, 2307) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA8I,                                       0x8C1A, 0x8D8E, 2308) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA16I,                                      0x8C1A, 0x8D88, 2309) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA32I,                                      0x8C1A, 0x8D82, 2310) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA8UI,                                      0x8C1A, 0x8D7C, 2311) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA16UI,                                     0x8C1A, 0x8D76, 2312) \
	M(C, FmtCaps_Tex2DArr_GL_RGBA32UI,                                     0x8C1A, 0x8D70, 2313) \
	M(C, FmtCaps_Tex2DArr_GL_DEPTH_COMPONENT16,                            0x8C1A, 0x81A5, 2314) \
	M(C, FmtCaps_Tex2DArr_GL_DEPTH_COMPONENT24,                            0x8C1A, 0x81A6, 2315) \
	M(C, FmtCaps_Tex2DArr_GL_DEPTH_COMPONENT32,                            0x8C1A, 0x81A7, 2316) \
	M(C, FmtCaps_Tex2DArr_GL_DEPTH_COMPONENT32F,                           0x8C1A, 0x8CAC, 2317) \
	M(C, FmtCaps_Tex2DArr_GL_DEPTH24_STENCIL8,                             0x8C1A, 0x88F0, 2318) \
	M(C, FmtCaps_Tex2DArr_GL_DEPTH32F_STENCIL8,                            0x8C1A, 0x8CAD, 2319) \
	M(C, FmtCaps_Tex2DArr_GL_STENCIL_INDEX8,                               0x8C1A, 0x8D48, 2320) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RED,                                0x8513, 0x8225, 2321) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RG,                                 0x8513, 0x8226, 2322) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGB_S3TC_DXT1_EXT,                  0x8513, 0x83F0, 2323) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,                 0x8513, 0x83F1, 2324) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,                 0x8513, 0x83F2, 2325) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,                 0x8513, 0x83F3, 2326) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_ALPHA_ARB,                          0x8513, 0x84E9, 2327) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_LUMINANCE_ARB,                      0x8513, 0x84EA, 2328) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_LUMINANCE_ALPHA_ARB,                0x8513, 0x84EB, 2329) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_INTENSITY_ARB,                      0x8513, 0x84EC, 2330) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGB_ARB,                            0x8513, 0x84ED, 2331) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_ARB,                           0x8513, 0x84EE, 2332) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_TEXTURE_FORMATS_ARB,                0x8513, 0x86A3, 2333) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGB_FXT1_3DFX,                      0x8513, 0x86B0, 2334) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_FXT1_3DFX,                     0x8513, 0x86B1, 2335) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_LUMINANCE_ALPHA_3DC_ATI,            0x8513, 0x8837, 2336) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_PVRTC_2BPPV1_EXT,              0x8513, 0x8A54, 2337) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_PVRTC_4BPPV1_EXT,              0x8513, 0x8A55, 2338) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV1_EXT,        0x8513, 0x8A56, 2339) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV1_EXT,        0x8513, 0x8A57, 2340) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG,               0x8513, 0x8C00, 2341) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG,               0x8513, 0x8C01, 2342) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG,              0x8513, 0x8C02, 2343) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG,              0x8513, 0x8C03, 2344) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_EXT,                           0x8513, 0x8C48, 2345) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_ALPHA_EXT,                     0x8513, 0x8C49, 2346) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SLUMINANCE_EXT,                     0x8513, 0x8C4A, 2347) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SLUMINANCE_ALPHA_EXT,               0x8513, 0x8C4B, 2348) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,                 0x8513, 0x8C4C, 2349) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT,           0x8513, 0x8C4D, 2350) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT,           0x8513, 0x8C4E, 2351) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT,           0x8513, 0x8C4F, 2352) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_LUMINANCE_LATC1_EXT,                0x8513, 0x8C70, 2353) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SIGNED_LUMINANCE_LATC1_EXT,         0x8513, 0x8C71, 2354) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT,          0x8513, 0x8C72, 2355) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SIGNED_LUMINANCE_ALPHA_LATC2_EXT,   0x8513, 0x8C73, 2356) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RED_RGTC1,                          0x8513, 0x8DBB, 2357) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SIGNED_RED_RGTC1,                   0x8513, 0x8DBC, 2358) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RG_RGTC2,                           0x8513, 0x8DBD, 2359) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SIGNED_RG_RGTC2,                    0x8513, 0x8DBE, 2360) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_BPTC_UNORM_ARB,                0x8513, 0x8E8C, 2361) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB,          0x8513, 0x8E8D, 2362) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT_ARB,          0x8513, 0x8E8E, 2363) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_ARB,        0x8513, 0x8E8F, 2364) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_PVRTC_2BPPV2_IMG,              0x8513, 0x9137, 2365) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA_PVRTC_4BPPV2_IMG,              0x8513, 0x9138, 2366) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_R11_EAC,                            0x8513, 0x9270, 2367) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SIGNED_R11_EAC,                     0x8513, 0x9271, 2368) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RG11_EAC,                           0x8513, 0x9272, 2369) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SIGNED_RG11_EAC,                    0x8513, 0x9273, 2370) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGB8_ETC2,                          0x8513, 0x9274, 2371) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB8_ETC2,                         0x8513, 0x9275, 2372) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,      0x8513, 0x9276, 2373) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,     0x8513, 0x9277, 2374) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_RGBA8_ETC2_EAC,                     0x8513, 0x9278, 2375) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,              0x8513, 0x9279, 2376) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV2_IMG,        0x8513, 0x93F0, 2377) \
	M(C, FmtCaps_TexCube_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV2_IMG,        0x8513, 0x93F1, 2378) \
	M(C, FmtCaps_TexCube_GL_R8,                                            0x8513, 0x8229, 2379) \
	M(C, FmtCaps_TexCube_GL_R8_SNORM,                                      0x8513, 0x8F94, 2380) \
	M(C, FmtCaps_TexCube_GL_R16,                                           0x8513, 0x822A, 2381) \
	M(C, FmtCaps_TexCube_GL_R16_SNORM,                                     0x8513, 0x8F98, 2382) \
	M(C, FmtCaps_TexCube_GL_R16F,                                          0x8513, 0x822D, 2383) \
	M(C, FmtCaps_TexCube_GL_R32F,                                          0x8513, 0x822E, 2384) \
	M(C, FmtCaps_TexCube_GL_R8I,                                           0x8513, 0x8231, 2385) \
	M(C, FmtCaps_TexCube_GL_R16I,                                          0x8513, 0x8233, 2386) \
	M(C, FmtCaps_TexCube_GL_R32I,                                          0x8513, 0x8235, 2387) \
	M(C, FmtCaps_TexCube_GL_R8UI,                                          0x8513, 0x8232, 2388) \
	M(C, FmtCaps_TexCube_GL_R16UI,                                         0x8513, 0x8234, 2389) \
	M(C, FmtCaps_TexCube_GL_R32UI,                                         0x8513, 0x8236, 2390) \
	M(C, FmtCaps_TexCube_GL_RG8,                                           0x8513, 0x822B, 2391) \
	M(C, FmtCaps_TexCube_GL_RG16,                                          0x8513, 0x822C, 2392) \
	M(C, FmtCaps_TexCube_GL_RG16F,                                         0x8513, 0x822F, 2393) \
	M(C, FmtCaps_TexCube_GL_RG32F,                                         0x8513, 0x8230, 2394) \
	M(C, FmtCaps_TexCube_GL_RG8I,                                          0x8513, 0x8237, 2395) \
	M(C, FmtCaps_TexCube_GL_RG16I,                                         0x8513, 0x8239, 2396) \
	M(C, FmtCaps_TexCube_GL_RG32I,                                         0x8513, 0x823B, 2397) \
	M(C, FmtCaps_TexCube_GL_RG8UI,                                         0x8513, 0x8238, 2398) \
	M(C, FmtCaps_TexCube_GL_RG16UI,                                        0x8513, 0x823A, 2399) \
	M(C, FmtCaps_TexCube_GL_RG32UI,                                        0x8513, 0x823C, 2400) \
	M(C, FmtCaps_TexCube_GL_RGB8,                                          0x8513, 0x8051, 2401) \
	M(C, FmtCaps_TexCube_GL_SRGB8,                                         0x8513, 0x8C41, 2402) \
	M(C, FmtCaps_TexCube_GL_RGB565,                                        0x8513, 0x8D62, 2403) \
	M(C, FmtCaps_TexCube_GL_R11F_G11F_B10F,                                0x8513, 0x8C3A, 2404) \
	M(C, FmtCaps_TexCube_GL_RGB9_E5,                                       0x8513, 0x8C3D, 2405) \
	M(C, FmtCaps_TexCube_GL_RGB16F,                                        0x8513, 0x881B, 2406) \
	M(C, FmtCaps_TexCube_GL_RGB32F,                                        0x8513, 0x8815, 2407) \
	M(C, FmtCaps_TexCube_GL_RGBA8,                                         0x8513, 0x8058, 2408) \
	M(C, FmtCaps_TexCube_GL_SRGB8_ALPHA8,                                  0x8513, 0x8C43, 2409) \
	M(C, FmtCaps_TexCube_GL_RGB10_A2,                                      0x8513, 0x8059, 2410) \
	M(C, FmtCaps_TexCube_GL_RGB10_A2UI,                                    0x8513, 0x906F, 2411) \
	M(C, FmtCaps_TexCube_GL_RGBA16,                                        0x8513, 0x805B, 2412) \
	M(C, FmtCaps_TexCube_GL_RGBA16F,                                       0x8513, 0x881A, 2413) \
	M(C, FmtCaps_TexCube_GL_RGBA32F,                                       0x8513, 0x8814, 2414) \
	M(C, FmtCaps_TexCube_GL_RGBA8I,                                        0x8513, 0x8D8E, 2415) \
	M(C, FmtCaps_TexCube_GL_RGBA16I,                                       0x8513, 0x8D88, 2416) \
	M(C, FmtCaps_TexCube_GL_RGBA32I,                                       0x8513, 0x8D82, 2417) \
	M(C, FmtCaps_TexCube_GL_RGBA8UI,                                       0x8513, 0x8D7C, 2418) \
	M(C, FmtCaps_TexCube_GL_RGBA16UI,                                      0x8513, 0x8D76, 2419) \
	M(C, FmtCaps_TexCube_GL_RGBA32UI,                                      0x8513, 0x8D70, 2420) \
	M(C, FmtCaps_TexCube_GL_DEPTH_COMPONENT16,                             0x8513, 0x81A5, 2421) \
	M(C, FmtCaps_TexCube_GL_DEPTH_COMPONENT24,                             0x8513, 0x81A6, 2422) \
	M(C, FmtCaps_TexCube_GL_DEPTH_COMPONENT32,                             0x8513, 0x81A7, 2423) \
	M(C, FmtCaps_TexCube_GL_DEPTH_COMPONENT32F,                            0x8513, 0x8CAC, 2424) \
	M(C, FmtCaps_TexCube_GL_DEPTH24_STENCIL8,                              0x8513, 0x88F0, 2425) \
	M(C, FmtCaps_TexCube_GL_DEPTH32F_STENCIL8,                             0x8513, 0x8CAD, 2426) \
	M(C, FmtCaps_TexCube_GL_STENCIL_INDEX8,                                0x8513, 0x8D48, 2427) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RED,                                0x9100, 0x8225, 2428) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RG,                                 0x9100, 0x8226, 2429) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGB_S3TC_DXT1_EXT,                  0x9100, 0x83F0, 2430) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,                 0x9100, 0x83F1, 2431) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,                 0x9100, 0x83F2, 2432) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,                 0x9100, 0x83F3, 2433) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_ALPHA_ARB,                          0x9100, 0x84E9, 2434) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_LUMINANCE_ARB,                      0x9100, 0x84EA, 2435) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_LUMINANCE_ALPHA_ARB,                0x9100, 0x84EB, 2436) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_INTENSITY_ARB,                      0x9100, 0x84EC, 2437) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGB_ARB,                            0x9100, 0x84ED, 2438) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_ARB,                           0x9100, 0x84EE, 2439) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_TEXTURE_FORMATS_ARB,                0x9100, 0x86A3, 2440) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGB_FXT1_3DFX,                      0x9100, 0x86B0, 2441) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_FXT1_3DFX,                     0x9100, 0x86B1, 2442) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_LUMINANCE_ALPHA_3DC_ATI,            0x9100, 0x8837, 2443) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_PVRTC_2BPPV1_EXT,              0x9100, 0x8A54, 2444) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_PVRTC_4BPPV1_EXT,              0x9100, 0x8A55, 2445) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV1_EXT,        0x9100, 0x8A56, 2446) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV1_EXT,        0x9100, 0x8A57, 2447) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG,               0x9100, 0x8C00, 2448) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG,               0x9100, 0x8C01, 2449) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG,              0x9100, 0x8C02, 2450) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG,              0x9100, 0x8C03, 2451) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_EXT,                           0x9100, 0x8C48, 2452) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_ALPHA_EXT,                     0x9100, 0x8C49, 2453) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SLUMINANCE_EXT,                     0x9100, 0x8C4A, 2454) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SLUMINANCE_ALPHA_EXT,               0x9100, 0x8C4B, 2455) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,                 0x9100, 0x8C4C, 2456) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT,           0x9100, 0x8C4D, 2457) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT,           0x9100, 0x8C4E, 2458) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT,           0x9100, 0x8C4F, 2459) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_LUMINANCE_LATC1_EXT,                0x9100, 0x8C70, 2460) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SIGNED_LUMINANCE_LATC1_EXT,         0x9100, 0x8C71, 2461) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT,          0x9100, 0x8C72, 2462) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SIGNED_LUMINANCE_ALPHA_LATC2_EXT,   0x9100, 0x8C73, 2463) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RED_RGTC1,                          0x9100, 0x8DBB, 2464) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SIGNED_RED_RGTC1,                   0x9100, 0x8DBC, 2465) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RG_RGTC2,                           0x9100, 0x8DBD, 2466) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SIGNED_RG_RGTC2,                    0x9100, 0x8DBE, 2467) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_BPTC_UNORM_ARB,                0x9100, 0x8E8C, 2468) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB,          0x9100, 0x8E8D, 2469) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT_ARB,          0x9100, 0x8E8E, 2470) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_ARB,        0x9100, 0x8E8F, 2471) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_PVRTC_2BPPV2_IMG,              0x9100, 0x9137, 2472) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA_PVRTC_4BPPV2_IMG,              0x9100, 0x9138, 2473) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_R11_EAC,                            0x9100, 0x9270, 2474) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SIGNED_R11_EAC,                     0x9100, 0x9271, 2475) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RG11_EAC,                           0x9100, 0x9272, 2476) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SIGNED_RG11_EAC,                    0x9100, 0x9273, 2477) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGB8_ETC2,                          0x9100, 0x9274, 2478) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB8_ETC2,                         0x9100, 0x9275, 2479) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,      0x9100, 0x9276, 2480) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,     0x9100, 0x9277, 2481) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_RGBA8_ETC2_EAC,                     0x9100, 0x9278, 2482) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,              0x9100, 0x9279, 2483) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV2_IMG,        0x9100, 0x93F0, 2484) \
	M(C, FmtCaps_Tex2DMS_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV2_IMG,        0x9100, 0x93F1, 2485) \
	M(C, FmtCaps_Tex2DMS_GL_R8,                                            0x9100, 0x8229, 2486) \
	M(C, FmtCaps_Tex2DMS_GL_R8_SNORM,                                      0x9100, 0x8F94, 2487) \
	M(C, FmtCaps_Tex2DMS_GL_R16,                                           0x9100, 0x822A, 2488) \
	M(C, FmtCaps_Tex2DMS_GL_R16_SNORM,                                     0x9100, 0x8F98, 2489) \
	M(C, FmtCaps_Tex2DMS_GL_R16F,                                          0x9100, 0x822D, 2490) \
	M(C, FmtCaps_Tex2DMS_GL_R32F,                                          0x9100, 0x822E, 2491) \
	M(C, FmtCaps_Tex2DMS_GL_R8I,                                           0x9100, 0x8231, 2492) \
	M(C, FmtCaps_Tex2DMS_GL_R16I,                                          0x9100, 0x8233, 2493) \
	M(C, FmtCaps_Tex2DMS_GL_R32I,                                          0x9100, 0x8235, 2494) \
	M(C, FmtCaps_Tex2DMS_GL_R8UI,                                          0x9100, 0x8232, 2495) \
	M(C, FmtCaps_Tex2DMS_GL_R16UI,                                         0x9100, 0x8234, 2496) \
	M(C, FmtCaps_Tex2DMS_GL_R32UI,                                         0x9100, 0x8236, 2497) \
	M(C, FmtCaps_Tex2DMS_GL_RG8,                                           0x9100, 0x822B, 2498) \
	M(C, FmtCaps_Tex2DMS_GL_RG16,                                          0x9100, 0x822C, 2499) \
	M(C, FmtCaps_Tex2DMS_GL_RG16F,                                         0x9100, 0x822F, 2500) \
	M(C, FmtCaps_Tex2DMS_GL_RG32F,                                         0x9100, 0x8230, 2501) \
	M(C, FmtCaps_Tex2DMS_GL_RG8I,                                          0x9100, 0x8237, 2502) \
	M(C, FmtCaps_Tex2DMS_GL_RG16I,                                         0x9100, 0x8239, 2503) \
	M(C, FmtCaps_Tex2DMS_GL_RG32I,                                         0x9100, 0x823B, 2504) \
	M(C, FmtCaps_Tex2DMS_GL_RG8UI,                                         0x9100, 0x8238, 2505) \
	M(C, FmtCaps_Tex2DMS_GL_RG16UI,                                        0x9100, 0x823A, 2506) \
	M(C, FmtCaps_Tex2DMS_GL_RG32UI,                                        0x9100, 0x823C, 2507) \
	M(C, FmtCaps_Tex2DMS_GL_RGB8,                                          0x9100, 0x8051, 2508) \
	M(C, FmtCaps_Tex2DMS_GL_SRGB8,                                         0x9100, 0x8C41, 2509) \
	M(C, FmtCaps_Tex2DMS_GL_RGB565,                                        0x9100, 0x8D62, 2510) \
	M(C, FmtCaps_Tex2DMS_GL_R11F_G11F_B10F,                                0x9100, 0x8C3A, 2511) \
	M(C, FmtCaps_Tex2DMS_GL_RGB9_E5,                                       0x9100, 0x8C3D, 2512) \
	M(C, FmtCaps_Tex2DMS_GL_RGB16F,                                        0x9100, 0x881B, 2513) \
	M(C, FmtCaps_Tex2DMS_GL_RGB32F,                                        0x9100, 0x8815, 2514) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA8,                                         0x9100, 0x8058, 2515) \
	M(C, FmtCaps_Tex2DMS_GL_SRGB8_ALPHA8,                                  0x9100, 0x8C43, 2516) \
	M(C, FmtCaps_Tex2DMS_GL_RGB10_A2,                                      0x9100, 0x8059, 2517) \
	M(C, FmtCaps_Tex2DMS_GL_RGB10_A2UI,                                    0x9100, 0x906F, 2518) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA16,                                        0x9100, 0x805B, 2519) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA16F,                                       0x9100, 0x881A, 2520) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA32F,                                       0x9100, 0x8814, 2521) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA8I,                                        0x9100, 0x8D8E, 2522) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA16I,                                       0x9100, 0x8D88, 2523) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA32I,                                       0x9100, 0x8D82, 2524) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA8UI,                                       0x9100, 0x8D7C, 2525) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA16UI,                                      0x9100, 0x8D76, 2526) \
	M(C, FmtCaps_Tex2DMS_GL_RGBA32UI,                                      0x9100, 0x8D70, 2527) \
	M(C, FmtCaps_Tex2DMS_GL_DEPTH_COMPONENT16,                             0x9100, 0x81A5, 2528) \
	M(C, FmtCaps_Tex2DMS_GL_DEPTH_COMPONENT24,                             0x9100, 0x81A6, 2529) \
	M(C, FmtCaps_Tex2DMS_GL_DEPTH_COMPONENT32,                             0x9100, 0x81A7, 2530) \
	M(C, FmtCaps_Tex2DMS_GL_DEPTH_COMPONENT32F,                            0x9100, 0x8CAC, 2531) \
	M(C, FmtCaps_Tex2DMS_GL_DEPTH24_STENCIL8,                              0x9100, 0x88F0, 2532) \
	M(C, FmtCaps_Tex2DMS_GL_DEPTH32F_STENCIL8,                             0x9100, 0x8CAD, 2533) \
	M(C, FmtCaps_Tex2DMS_GL_STENCIL_INDEX8,                                0x9100, 0x8D48, 2534) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RED,                                    0x8D41, 0x8225, 2535) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RG,                                     0x8D41, 0x8226, 2536) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGB_S3TC_DXT1_EXT,                      0x8D41, 0x83F0, 2537) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,                     0x8D41, 0x83F1, 2538) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_S3TC_DXT3_EXT,                     0x8D41, 0x83F2, 2539) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_S3TC_DXT5_EXT,                     0x8D41, 0x83F3, 2540) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_ALPHA_ARB,                              0x8D41, 0x84E9, 2541) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_LUMINANCE_ARB,                          0x8D41, 0x84EA, 2542) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_LUMINANCE_ALPHA_ARB,                    0x8D41, 0x84EB, 2543) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_INTENSITY_ARB,                          0x8D41, 0x84EC, 2544) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGB_ARB,                                0x8D41, 0x84ED, 2545) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_ARB,                               0x8D41, 0x84EE, 2546) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_TEXTURE_FORMATS_ARB,                    0x8D41, 0x86A3, 2547) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGB_FXT1_3DFX,                          0x8D41, 0x86B0, 2548) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_FXT1_3DFX,                         0x8D41, 0x86B1, 2549) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_LUMINANCE_ALPHA_3DC_ATI,                0x8D41, 0x8837, 2550) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_PVRTC_2BPPV1_EXT,                  0x8D41, 0x8A54, 2551) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_PVRTC_4BPPV1_EXT,                  0x8D41, 0x8A55, 2552) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV1_EXT,            0x8D41, 0x8A56, 2553) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV1_EXT,            0x8D41, 0x8A57, 2554) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGB_PVRTC_4BPPV1_IMG,                   0x8D41, 0x8C00, 2555) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGB_PVRTC_2BPPV1_IMG,                   0x8D41, 0x8C01, 2556) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_PVRTC_4BPPV1_IMG,                  0x8D41, 0x8C02, 2557) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_PVRTC_2BPPV1_IMG,                  0x8D41, 0x8C03, 2558) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_EXT,                               0x8D41, 0x8C48, 2559) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_ALPHA_EXT,                         0x8D41, 0x8C49, 2560) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SLUMINANCE_EXT,                         0x8D41, 0x8C4A, 2561) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SLUMINANCE_ALPHA_EXT,                   0x8D41, 0x8C4B, 2562) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_S3TC_DXT1_EXT,                     0x8D41, 0x8C4C, 2563) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT1_EXT,               0x8D41, 0x8C4D, 2564) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT3_EXT,               0x8D41, 0x8C4E, 2565) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_ALPHA_S3TC_DXT5_EXT,               0x8D41, 0x8C4F, 2566) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_LUMINANCE_LATC1_EXT,                    0x8D41, 0x8C70, 2567) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SIGNED_LUMINANCE_LATC1_EXT,             0x8D41, 0x8C71, 2568) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_LUMINANCE_ALPHA_LATC2_EXT,              0x8D41, 0x8C72, 2569) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SIGNED_LUMINANCE_ALPHA_LATC2_EXT,       0x8D41, 0x8C73, 2570) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RED_RGTC1,                              0x8D41, 0x8DBB, 2571) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SIGNED_RED_RGTC1,                       0x8D41, 0x8DBC, 2572) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RG_RGTC2,                               0x8D41, 0x8DBD, 2573) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SIGNED_RG_RGTC2,                        0x8D41, 0x8DBE, 2574) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_BPTC_UNORM_ARB,                    0x8D41, 0x8E8C, 2575) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB,              0x8D41, 0x8E8D, 2576) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGB_BPTC_SIGNED_FLOAT_ARB,              0x8D41, 0x8E8E, 2577) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGB_BPTC_UNSIGNED_FLOAT_ARB,            0x8D41, 0x8E8F, 2578) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_PVRTC_2BPPV2_IMG,                  0x8D41, 0x9137, 2579) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA_PVRTC_4BPPV2_IMG,                  0x8D41, 0x9138, 2580) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_R11_EAC,                                0x8D41, 0x9270, 2581) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SIGNED_R11_EAC,                         0x8D41, 0x9271, 2582) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RG11_EAC,                               0x8D41, 0x9272, 2583) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SIGNED_RG11_EAC,                        0x8D41, 0x9273, 2584) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGB8_ETC2,                              0x8D41, 0x9274, 2585) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB8_ETC2,                             0x8D41, 0x9275, 2586) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGB8_PUNCHTHROUGH_ALPHA1_ETC2,          0x8D41, 0x9276, 2587) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB8_PUNCHTHROUGH_ALPHA1_ETC2,         0x8D41, 0x9277, 2588) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_RGBA8_ETC2_EAC,                         0x8D41, 0x9278, 2589) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB8_ALPHA8_ETC2_EAC,                  0x8D41, 0x9279, 2590) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_ALPHA_PVRTC_2BPPV2_IMG,            0x8D41, 0x93F0, 2591) \
	M(C, FmtCaps_RBO_GL_COMPRESSED_SRGB_ALPHA_PVRTC_4BPPV2_IMG,            0x8D41, 0x93F1, 2592) \
	M(C, FmtCaps_RBO_GL_R8,                                                0x8D41, 0x8229, 2593) \
	M(C, FmtCaps_RBO_GL_R8_SNORM,                                          0x8D41, 0x8F94, 2594) \
	M(C, FmtCaps_RBO_GL_R16,                                               0x8D41, 0x822A, 2595) \
	M(C, FmtCaps_RBO_GL_R16_SNORM,                                         0x8D41, 0x8F98, 2596) \
	M(C, FmtCaps_RBO_GL_R16F,                                              0x8D41, 0x822D, 2597) \
	M(C, FmtCaps_RBO_GL_R32F,                                              0x8D41, 0x822E, 2598) \
	M(C, FmtCaps_RBO_GL_R8I,                                               0x8D41, 0x8231, 2599) \
	M(C, FmtCaps_RBO_GL_R16I,                                              0x8D41, 0x8233, 2600) \
	M(C, FmtCaps_RBO_GL_R32I,                                              0x8D41, 0x8235, 2601) \
	M(C, FmtCaps_RBO_GL_R8UI,                                              0x8D41, 0x8232, 2602) \
	M(C, FmtCaps_RBO_GL_R16UI,                                             0x8D41, 0x8234, 2603) \
	M(C, FmtCaps_RBO_GL_R32UI,                                             0x8D41, 0x8236, 2604) \
	M(C, FmtCaps_RBO_GL_RG8,                                               0x8D41, 0x822B, 2605) \
	M(C, FmtCaps_RBO_GL_RG16,                                              0x8D41, 0x822C, 2606) \
	M(C, FmtCaps_RBO_GL_RG16F,                                             0x8D41, 0x822F, 2607) \
	M(C, FmtCaps_RBO_GL_RG32F,                                             0x8D41, 0x8230, 2608) \
	M(C, FmtCaps_RBO_GL_RG8I,                                              0x8D41, 0x8237, 2609) \
	M(C, FmtCaps_RBO_GL_RG16I,                                             0x8D41, 0x8239, 2610) \
	M(C, FmtCaps_RBO_GL_RG32I,                                             0x8D41, 0x823B, 2611) \
	M(C, FmtCaps_RBO_GL_RG8UI,                                             0x8D41, 0x8238, 2612) \
	M(C, FmtCaps_RBO_GL_RG16UI,                                            0x8D41, 0x823A, 2613) \
	M(C, FmtCaps_RBO_GL_RG32UI,                                            0x8D41, 0x823C, 2614) \
	M(C, FmtCaps_RBO_GL_RGB8,                                              0x8D41, 0x8051, 2615) \
	M(C, FmtCaps_RBO_GL_SRGB8,                                             0x8D41, 0x8C41, 2616) \
	M(C, FmtCaps_RBO_GL_RGB565,                                            0x8D41, 0x8D62, 2617) \
	M(C, FmtCaps_RBO_GL_R11F_G11F_B10F,                                    0x8D41, 0x8C3A, 2618) \
	M(C, FmtCaps_RBO_GL_RGB9_E5,                                           0x8D41, 0x8C3D, 2619) \
	M(C, FmtCaps_RBO_GL_RGB16F,                                            0x8D41, 0x881B, 2620) \
	M(C, FmtCaps_RBO_GL_RGB32F,                                            0x8D41, 0x8815, 2621) \
	M(C, FmtCaps_RBO_GL_RGBA8,                                             0x8D41, 0x8058, 2622) \
	M(C, FmtCaps_RBO_GL_SRGB8_ALPHA8,                                      0x8D41, 0x8C43, 2623) \
	M(C, FmtCaps_RBO_GL_RGB10_A2,                                          0x8D41, 0x8059, 2624) \
	M(C, FmtCaps_RBO_GL_RGB10_A2UI,                                        0x8D41, 0x906F, 2625) \
	M(C, FmtCaps_RBO_GL_RGBA16,                                            0x8D41, 0x805B, 2626) \
	M(C, FmtCaps_RBO_GL_RGBA16F,                                           0x8D41, 0x881A, 2627) \
	M(C, FmtCaps_RBO_GL_RGBA32F,                                           0x8D41, 0x8814, 2628) \
	M(C, FmtCaps_RBO_GL_RGBA8I,                                            0x8D41, 0x8D8E, 2629) \
	M(C, FmtCaps_RBO_GL_RGBA16I,                                           0x8D41, 0x8D88, 2630) \
	M(C, FmtCaps_RBO_GL_RGBA32I,                                           0x8D41, 0x8D82, 2631) \
	M(C, FmtCaps_RBO_GL_RGBA8UI,                                           0x8D41, 0x8D7C, 2632) \
	M(C, FmtCaps_RBO_GL_RGBA16UI,                                          0x8D41, 0x8D76, 2633) \
	M(C, FmtCaps_RBO_GL_RGBA32UI,                                          0x8D41, 0x8D70, 2634) \
	M(C, FmtCaps_RBO_GL_DEPTH_COMPONENT16,                                 0x8D41, 0x81A5, 2635) \
	M(C, FmtCaps_RBO_GL_DEPTH_COMPONENT24,                                 0x8D41, 0x81A6, 2636) \
	M(C, FmtCaps_RBO_GL_DEPTH_COMPONENT32,                                 0x8D41, 0x81A7, 2637) \
	M(C, FmtCaps_RBO_GL_DEPTH_COMPONENT32F,                                0x8D41, 0x8CAC, 2638) \
	M(C, FmtCaps_RBO_GL_DEPTH24_STENCIL8,                                  0x8D41, 0x88F0, 2639) \
	M(C, FmtCaps_RBO_GL_DEPTH32F_STENCIL8,                                 0x8D41, 0x8CAD, 2640) \
	M(C, FmtCaps_RBO_GL_STENCIL_INDEX8,                                    0x8D41, 0x8D48, 2641)

#define GL_DEVICE_ANALYTICS_KEYS_EXT(M, C) \
	M(C, Ext_, 3DFX_multisample,                                3000) \
	M(C, Ext_, 3DFX_tbuffer,                                    3001) \
	M(C, Ext_, 3DFX_texture_compression_FXT1,                   3002) \
	M(C, Ext_, AMD_blend_minmax_factor,                         3003) \
	M(C, Ext_, AMD_compressed_3DC_texture,                      3004) \
	M(C, Ext_, AMD_compressed_ATC_texture,                      3005) \
	M(C, Ext_, AMD_conservative_depth,                          3006) \
	M(C, Ext_, AMD_debug_output,                                3007) \
	M(C, Ext_, AMD_depth_clamp_separate,                        3008) \
	M(C, Ext_, AMD_draw_buffers_blend,                          3009) \
	M(C, Ext_, AMD_framebuffer_multisample_advanced,            3010) \
	M(C, Ext_, AMD_framebuffer_sample_positions,                3011) \
	M(C, Ext_, AMD_gcn_shader,                                  3012) \
	M(C, Ext_, AMD_gpu_shader_half_float,                       3013) \
	M(C, Ext_, AMD_gpu_shader_int16,                            3014) \
	M(C, Ext_, AMD_gpu_shader_int64,                            3015) \
	M(C, Ext_, AMD_interleaved_elements,                        3016) \
	M(C, Ext_, AMD_multi_draw_indirect,                         3017) \
	M(C, Ext_, AMD_name_gen_delete,                             3018) \
	M(C, Ext_, AMD_occlusion_query_event,                       3019) \
	M(C, Ext_, AMD_performance_monitor,                         3020) \
	M(C, Ext_, AMD_pinned_memory,                               3021) \
	M(C, Ext_, AMD_program_binary_Z400,                         3022) \
	M(C, Ext_, AMD_query_buffer_object,                         3023) \
	M(C, Ext_, AMD_sample_positions,                            3024) \
	M(C, Ext_, AMD_seamless_cubemap_per_texture,                3025) \
	M(C, Ext_, AMD_shader_atomic_counter_ops,                   3026) \
	M(C, Ext_, AMD_shader_ballot,                               3027) \
	M(C, Ext_, AMD_shader_explicit_vertex_parameter,            3028) \
	M(C, Ext_, AMD_shader_gpu_shader_half_float_fetch,          3029) \
	M(C, Ext_, AMD_shader_image_load_store_lod,                 3030) \
	M(C, Ext_, AMD_shader_stencil_export,                       3031) \
	M(C, Ext_, AMD_shader_trinary_minmax,                       3032) \
	M(C, Ext_, AMD_sparse_texture,                              3033) \
	M(C, Ext_, AMD_stencil_operation_extended,                  3034) \
	M(C, Ext_, AMD_texture_gather_bias_lod,                     3035) \
	M(C, Ext_, AMD_texture_texture4,                            3036) \
	M(C, Ext_, AMD_transform_feedback3_lines_triangles,         3037) \
	M(C, Ext_, AMD_transform_feedback4,                         3038) \
	M(C, Ext_, AMD_vertex_shader_layer,                         3039) \
	M(C, Ext_, AMD_vertex_shader_tessellator,                   3040) \
	M(C, Ext_, AMD_vertex_shader_viewport_index,                3041) \
	M(C, Ext_, ANDROID_extension_pack_es31a,                    3042) \
	M(C, Ext_, ANGLE_depth_texture,                             3043) \
	M(C, Ext_, ANGLE_framebuffer_blit,                          3044) \
	M(C, Ext_, ANGLE_framebuffer_multisample,                   3045) \
	M(C, Ext_, ANGLE_instanced_arrays,                          3046) \
	M(C, Ext_, ANGLE_pack_reverse_row_order,                    3047) \
	M(C, Ext_, ANGLE_program_binary,                            3048) \
	M(C, Ext_, ANGLE_texture_compression_dxt3,                  3049) \
	M(C, Ext_, ANGLE_texture_compression_dxt5,                  3050) \
	M(C, Ext_, ANGLE_texture_usage,                             3051) \
	M(C, Ext_, ANGLE_translated_shader_source,                  3052) \
	M(C, Ext_, APPLE_aux_depth_stencil,                         3053) \
	M(C, Ext_, APPLE_client_storage,                            3054) \
	M(C, Ext_, APPLE_clip_distance,                             3055) \
	M(C, Ext_, APPLE_color_buffer_packed_float,                 3056) \
	M(C, Ext_, APPLE_copy_texture_levels,                       3057) \
	M(C, Ext_, APPLE_element_array,                             3058) \
	M(C, Ext_, APPLE_fence,                                     3059) \
	M(C, Ext_, APPLE_float_pixels,                              3060) \
	M(C, Ext_, APPLE_flush_buffer_range,                        3061) \
	M(C, Ext_, APPLE_framebuffer_multisample,                   3062) \
	M(C, Ext_, APPLE_object_purgeable,                          3063) \
	M(C, Ext_, APPLE_rgb_422,                                   3064) \
	M(C, Ext_, APPLE_row_bytes,                                 3065) \
	M(C, Ext_, APPLE_specular_vector,                           3066) \
	M(C, Ext_, APPLE_sync,                                      3067) \
	M(C, Ext_, APPLE_texture_2D_limited_npot,                   3068) \
	M(C, Ext_, APPLE_texture_format_BGRA8888,                   3069) \
	M(C, Ext_, APPLE_texture_max_level,                         3070) \
	M(C, Ext_, APPLE_texture_packed_float,                      3071) \
	M(C, Ext_, APPLE_texture_range,                             3072) \
	M(C, Ext_, APPLE_transform_hint,                            3073) \
	M(C, Ext_, APPLE_vertex_array_object,                       3074) \
	M(C, Ext_, APPLE_vertex_array_range,                        3075) \
	M(C, Ext_, APPLE_vertex_program_evaluators,                 3076) \
	M(C, Ext_, APPLE_ycbcr_422,                                 3077) \
	M(C, Ext_, ARB_ES2_compatibility,                           3078) \
	M(C, Ext_, ARB_ES3_1_compatibility,                         3079) \
	M(C, Ext_, ARB_ES3_2_compatibility,                         3080) \
	M(C, Ext_, ARB_ES3_compatibility,                           3081) \
	M(C, Ext_, ARB_arrays_of_arrays,                            3082) \
	M(C, Ext_, ARB_base_instance,                               3083) \
	M(C, Ext_, ARB_bindless_texture,                            3084) \
	M(C, Ext_, ARB_blend_func_extended,                         3085) \
	M(C, Ext_, ARB_buffer_storage,                              3086) \
	M(C, Ext_, ARB_cl_event,                                    3087) \
	M(C, Ext_, ARB_clear_buffer_object,                         3088) \
	M(C, Ext_, ARB_clear_texture,                               3089) \
	M(C, Ext_, ARB_clip_control,                                3090) \
	M(C, Ext_, ARB_color_buffer_float,                          3091) \
	M(C, Ext_, ARB_compatibility,                               3092) \
	M(C, Ext_, ARB_compressed_texture_pixel_storage,            3093) \
	M(C, Ext_, ARB_compute_shader,                              3094) \
	M(C, Ext_, ARB_compute_variable_group_size,                 3095) \
	M(C, Ext_, ARB_conditional_render_inverted,                 3096) \
	M(C, Ext_, ARB_conservative_depth,                          3097) \
	M(C, Ext_, ARB_copy_buffer,                                 3098) \
	M(C, Ext_, ARB_copy_image,                                  3099) \
	M(C, Ext_, ARB_cull_distance,                               3100) \
	M(C, Ext_, ARB_debug_output,                                3101) \
	M(C, Ext_, ARB_depth_buffer_float,                          3102) \
	M(C, Ext_, ARB_depth_clamp,                                 3103) \
	M(C, Ext_, ARB_depth_texture,                               3104) \
	M(C, Ext_, ARB_derivative_control,                          3105) \
	M(C, Ext_, ARB_direct_state_access,                         3106) \
	M(C, Ext_, ARB_draw_buffers,                                3107) \
	M(C, Ext_, ARB_draw_buffers_blend,                          3108) \
	M(C, Ext_, ARB_draw_elements_base_vertex,                   3109) \
	M(C, Ext_, ARB_draw_indirect,                               3110) \
	M(C, Ext_, ARB_draw_instanced,                              3111) \
	M(C, Ext_, ARB_enhanced_layouts,                            3112) \
	M(C, Ext_, ARB_explicit_attrib_location,                    3113) \
	M(C, Ext_, ARB_explicit_uniform_location,                   3114) \
	M(C, Ext_, ARB_fragment_coord_conventions,                  3115) \
	M(C, Ext_, ARB_fragment_layer_viewport,                     3116) \
	M(C, Ext_, ARB_fragment_program,                            3117) \
	M(C, Ext_, ARB_fragment_program_shadow,                     3118) \
	M(C, Ext_, ARB_fragment_shader,                             3119) \
	M(C, Ext_, ARB_fragment_shader_interlock,                   3120) \
	M(C, Ext_, ARB_framebuffer_no_attachments,                  3121) \
	M(C, Ext_, ARB_framebuffer_object,                          3122) \
	M(C, Ext_, ARB_framebuffer_sRGB,                            3123) \
	M(C, Ext_, ARB_geometry_shader4,                            3124) \
	M(C, Ext_, ARB_get_program_binary,                          3125) \
	M(C, Ext_, ARB_get_texture_sub_image,                       3126) \
	M(C, Ext_, ARB_gl_spirv,                                    3127) \
	M(C, Ext_, ARB_gpu_shader5,                                 3128) \
	M(C, Ext_, ARB_gpu_shader_fp64,                             3129) \
	M(C, Ext_, ARB_gpu_shader_int64,                            3130) \
	M(C, Ext_, ARB_half_float_pixel,                            3131) \
	M(C, Ext_, ARB_half_float_vertex,                           3132) \
	M(C, Ext_, ARB_imaging,                                     3133) \
	M(C, Ext_, ARB_indirect_parameters,                         3134) \
	M(C, Ext_, ARB_instanced_arrays,                            3135) \
	M(C, Ext_, ARB_internalformat_query,                        3136) \
	M(C, Ext_, ARB_internalformat_query2,                       3137) \
	M(C, Ext_, ARB_invalidate_subdata,                          3138) \
	M(C, Ext_, ARB_map_buffer_alignment,                        3139) \
	M(C, Ext_, ARB_map_buffer_range,                            3140) \
	M(C, Ext_, ARB_matrix_palette,                              3141) \
	M(C, Ext_, ARB_multi_bind,                                  3142) \
	M(C, Ext_, ARB_multi_draw_indirect,                         3143) \
	M(C, Ext_, ARB_multisample,                                 3144) \
	M(C, Ext_, ARB_multitexture,                                3145) \
	M(C, Ext_, ARB_occlusion_query,                             3146) \
	M(C, Ext_, ARB_occlusion_query2,                            3147) \
	M(C, Ext_, ARB_parallel_shader_compile,                     3148) \
	M(C, Ext_, ARB_pipeline_statistics_query,                   3149) \
	M(C, Ext_, ARB_pixel_buffer_object,                         3150) \
	M(C, Ext_, ARB_point_parameters,                            3151) \
	M(C, Ext_, ARB_point_sprite,                                3152) \
	M(C, Ext_, ARB_polygon_offset_clamp,                        3153) \
	M(C, Ext_, ARB_post_depth_coverage,                         3154) \
	M(C, Ext_, ARB_program_interface_query,                     3155) \
	M(C, Ext_, ARB_provoking_vertex,                            3156) \
	M(C, Ext_, ARB_query_buffer_object,                         3157) \
	M(C, Ext_, ARB_robust_buffer_access_behavior,               3158) \
	M(C, Ext_, ARB_robustness,                                  3159) \
	M(C, Ext_, ARB_robustness_isolation,                        3160) \
	M(C, Ext_, ARB_sample_locations,                            3161) \
	M(C, Ext_, ARB_sample_shading,                              3162) \
	M(C, Ext_, ARB_sampler_objects,                             3163) \
	M(C, Ext_, ARB_seamless_cube_map,                           3164) \
	M(C, Ext_, ARB_seamless_cubemap_per_texture,                3165) \
	M(C, Ext_, ARB_separate_shader_objects,                     3166) \
	M(C, Ext_, ARB_shader_atomic_counter_ops,                   3167) \
	M(C, Ext_, ARB_shader_atomic_counters,                      3168) \
	M(C, Ext_, ARB_shader_ballot,                               3169) \
	M(C, Ext_, ARB_shader_bit_encoding,                         3170) \
	M(C, Ext_, ARB_shader_clock,                                3171) \
	M(C, Ext_, ARB_shader_draw_parameters,                      3172) \
	M(C, Ext_, ARB_shader_group_vote,                           3173) \
	M(C, Ext_, ARB_shader_image_load_store,                     3174) \
	M(C, Ext_, ARB_shader_image_size,                           3175) \
	M(C, Ext_, ARB_shader_objects,                              3176) \
	M(C, Ext_, ARB_shader_precision,                            3177) \
	M(C, Ext_, ARB_shader_stencil_export,                       3178) \
	M(C, Ext_, ARB_shader_storage_buffer_object,                3179) \
	M(C, Ext_, ARB_shader_subroutine,                           3180) \
	M(C, Ext_, ARB_shader_texture_image_samples,                3181) \
	M(C, Ext_, ARB_shader_texture_lod,                          3182) \
	M(C, Ext_, ARB_shader_viewport_layer_array,                 3183) \
	M(C, Ext_, ARB_shading_language_100,                        3184) \
	M(C, Ext_, ARB_shading_language_420pack,                    3185) \
	M(C, Ext_, ARB_shading_language_include,                    3186) \
	M(C, Ext_, ARB_shading_language_packing,                    3187) \
	M(C, Ext_, ARB_shadow,                                      3188) \
	M(C, Ext_, ARB_shadow_ambient,                              3189) \
	M(C, Ext_, ARB_sparse_buffer,                               3190) \
	M(C, Ext_, ARB_sparse_texture,                              3191) \
	M(C, Ext_, ARB_sparse_texture2,                             3192) \
	M(C, Ext_, ARB_sparse_texture_clamp,                        3193) \
	M(C, Ext_, ARB_spirv_extensions,                            3194) \
	M(C, Ext_, ARB_stencil_texturing,                           3195) \
	M(C, Ext_, ARB_sync,                                        3196) \
	M(C, Ext_, ARB_tessellation_shader,                         3197) \
	M(C, Ext_, ARB_texture_barrier,                             3198) \
	M(C, Ext_, ARB_texture_border_clamp,                        3199) \
	M(C, Ext_, ARB_texture_buffer_object,                       3200) \
	M(C, Ext_, ARB_texture_buffer_object_rgb32,                 3201) \
	M(C, Ext_, ARB_texture_buffer_range,                        3202) \
	M(C, Ext_, ARB_texture_compression,                         3203) \
	M(C, Ext_, ARB_texture_compression_bptc,                    3204) \
	M(C, Ext_, ARB_texture_compression_rgtc,                    3205) \
	M(C, Ext_, ARB_texture_cube_map,                            3206) \
	M(C, Ext_, ARB_texture_cube_map_array,                      3207) \
	M(C, Ext_, ARB_texture_env_add,                             3208) \
	M(C, Ext_, ARB_texture_env_combine,                         3209) \
	M(C, Ext_, ARB_texture_env_crossbar,                        3210) \
	M(C, Ext_, ARB_texture_env_dot3,                            3211) \
	M(C, Ext_, ARB_texture_filter_anisotropic,                  3212) \
	M(C, Ext_, ARB_texture_filter_minmax,                       3213) \
	M(C, Ext_, ARB_texture_float,                               3214) \
	M(C, Ext_, ARB_texture_gather,                              3215) \
	M(C, Ext_, ARB_texture_mirror_clamp_to_edge,                3216) \
	M(C, Ext_, ARB_texture_mirrored_repeat,                     3217) \
	M(C, Ext_, ARB_texture_multisample,                         3218) \
	M(C, Ext_, ARB_texture_non_power_of_two,                    3219) \
	M(C, Ext_, ARB_texture_query_levels,                        3220) \
	M(C, Ext_, ARB_texture_query_lod,                           3221) \
	M(C, Ext_, ARB_texture_rectangle,                           3222) \
	M(C, Ext_, ARB_texture_rg,                                  3223) \
	M(C, Ext_, ARB_texture_rgb10_a2ui,                          3224) \
	M(C, Ext_, ARB_texture_stencil8,                            3225) \
	M(C, Ext_, ARB_texture_storage,                             3226) \
	M(C, Ext_, ARB_texture_storage_multisample,                 3227) \
	M(C, Ext_, ARB_texture_swizzle,                             3228) \
	M(C, Ext_, ARB_texture_view,                                3229) \
	M(C, Ext_, ARB_timer_query,                                 3230) \
	M(C, Ext_, ARB_transform_feedback2,                         3231) \
	M(C, Ext_, ARB_transform_feedback3,                         3232) \
	M(C, Ext_, ARB_transform_feedback_instanced,                3233) \
	M(C, Ext_, ARB_transform_feedback_overflow_query,           3234) \
	M(C, Ext_, ARB_transpose_matrix,                            3235) \
	M(C, Ext_, ARB_uniform_buffer_object,                       3236) \
	M(C, Ext_, ARB_vertex_array_bgra,                           3237) \
	M(C, Ext_, ARB_vertex_array_object,                         3238) \
	M(C, Ext_, ARB_vertex_attrib_64bit,                         3239) \
	M(C, Ext_, ARB_vertex_attrib_binding,                       3240) \
	M(C, Ext_, ARB_vertex_blend,                                3241) \
	M(C, Ext_, ARB_vertex_buffer_object,                        3242) \
	M(C, Ext_, ARB_vertex_program,                              3243) \
	M(C, Ext_, ARB_vertex_shader,                               3244) \
	M(C, Ext_, ARB_vertex_type_10f_11f_11f_rev,                 3245) \
	M(C, Ext_, ARB_vertex_type_2_10_10_10_rev,                  3246) \
	M(C, Ext_, ARB_viewport_array,                              3247) \
	M(C, Ext_, ARB_window_pos,                                  3248) \
	M(C, Ext_, ARM_mali_program_binary,                         3249) \
	M(C, Ext_, ARM_mali_shader_binary,                          3250) \
	M(C, Ext_, ARM_rgba8,                                       3251) \
	M(C, Ext_, ARM_shader_core_properties,                      3252) \
	M(C, Ext_, ARM_shader_framebuffer_fetch,                    3253) \
	M(C, Ext_, ARM_shader_framebuffer_fetch_depth_stencil,      3254) \
	M(C, Ext_, ARM_texture_unnormalized_coordinates,            3255) \
	M(C, Ext_, ATI_draw_buffers,                                3256) \
	M(C, Ext_, ATI_element_array,                               3257) \
	M(C, Ext_, ATI_envmap_bumpmap,                              3258) \
	M(C, Ext_, ATI_fragment_shader,                             3259) \
	M(C, Ext_, ATI_map_object_buffer,                           3260) \
	M(C, Ext_, ATI_meminfo,                                     3261) \
	M(C, Ext_, ATI_pixel_format_float,                          3262) \
	M(C, Ext_, ATI_pn_triangles,                                3263) \
	M(C, Ext_, ATI_separate_stencil,                            3264) \
	M(C, Ext_, ATI_text_fragment_shader,                        3265) \
	M(C, Ext_, ATI_texture_env_combine3,                        3266) \
	M(C, Ext_, ATI_texture_float,                               3267) \
	M(C, Ext_, ATI_texture_mirror_once,                         3268) \
	M(C, Ext_, ATI_vertex_array_object,                         3269) \
	M(C, Ext_, ATI_vertex_attrib_array_object,                  3270) \
	M(C, Ext_, ATI_vertex_streams,                              3271) \
	M(C, Ext_, DMP_program_binary,                              3272) \
	M(C, Ext_, DMP_shader_binary,                               3273) \
	M(C, Ext_, EXT_422_pixels,                                  3274) \
	M(C, Ext_, EXT_EGL_image_array,                             3275) \
	M(C, Ext_, EXT_EGL_image_storage,                           3276) \
	M(C, Ext_, EXT_EGL_image_storage_compression,               3277) \
	M(C, Ext_, EXT_EGL_sync,                                    3278) \
	M(C, Ext_, EXT_YUV_target,                                  3279) \
	M(C, Ext_, EXT_abgr,                                        3280) \
	M(C, Ext_, EXT_base_instance,                               3281) \
	M(C, Ext_, EXT_bgra,                                        3282) \
	M(C, Ext_, EXT_bindable_uniform,                            3283) \
	M(C, Ext_, EXT_blend_color,                                 3284) \
	M(C, Ext_, EXT_blend_equation_separate,                     3285) \
	M(C, Ext_, EXT_blend_func_extended,                         3286) \
	M(C, Ext_, EXT_blend_func_separate,                         3287) \
	M(C, Ext_, EXT_blend_logic_op,                              3288) \
	M(C, Ext_, EXT_blend_minmax,                                3289) \
	M(C, Ext_, EXT_blend_subtract,                              3290) \
	M(C, Ext_, EXT_buffer_storage,                              3291) \
	M(C, Ext_, EXT_clear_texture,                               3292) \
	M(C, Ext_, EXT_clip_control,                                3293) \
	M(C, Ext_, EXT_clip_cull_distance,                          3294) \
	M(C, Ext_, EXT_clip_volume_hint,                            3295) \
	M(C, Ext_, EXT_cmyka,                                       3296) \
	M(C, Ext_, EXT_color_buffer_float,                          3297) \
	M(C, Ext_, EXT_color_buffer_half_float,                     3298) \
	M(C, Ext_, EXT_color_subtable,                              3299) \
	M(C, Ext_, EXT_compiled_vertex_array,                       3300) \
	M(C, Ext_, EXT_conservative_depth,                          3301) \
	M(C, Ext_, EXT_convolution,                                 3302) \
	M(C, Ext_, EXT_coordinate_frame,                            3303) \
	M(C, Ext_, EXT_copy_image,                                  3304) \
	M(C, Ext_, EXT_copy_texture,                                3305) \
	M(C, Ext_, EXT_cull_vertex,                                 3306) \
	M(C, Ext_, EXT_debug_label,                                 3307) \
	M(C, Ext_, EXT_debug_marker,                                3308) \
	M(C, Ext_, EXT_depth_bounds_test,                           3309) \
	M(C, Ext_, EXT_depth_clamp,                                 3310) \
	M(C, Ext_, EXT_direct_state_access,                         3311) \
	M(C, Ext_, EXT_discard_framebuffer,                         3312) \
	M(C, Ext_, EXT_disjoint_timer_query,                        3313) \
	M(C, Ext_, EXT_draw_buffers,                                3314) \
	M(C, Ext_, EXT_draw_buffers2,                               3315) \
	M(C, Ext_, EXT_draw_buffers_indexed,                        3316) \
	M(C, Ext_, EXT_draw_elements_base_vertex,                   3317) \
	M(C, Ext_, EXT_draw_instanced,                              3318) \
	M(C, Ext_, EXT_draw_range_elements,                         3319) \
	M(C, Ext_, EXT_draw_transform_feedback,                     3320) \
	M(C, Ext_, EXT_external_buffer,                             3321) \
	M(C, Ext_, EXT_float_blend,                                 3322) \
	M(C, Ext_, EXT_fog_coord,                                   3323) \
	M(C, Ext_, EXT_fragment_shading_rate,                       3324) \
	M(C, Ext_, EXT_framebuffer_blit,                            3325) \
	M(C, Ext_, EXT_framebuffer_blit_layers,                     3326) \
	M(C, Ext_, EXT_framebuffer_multisample,                     3327) \
	M(C, Ext_, EXT_framebuffer_multisample_blit_scaled,         3328) \
	M(C, Ext_, EXT_framebuffer_object,                          3329) \
	M(C, Ext_, EXT_framebuffer_sRGB,                            3330) \
	M(C, Ext_, EXT_geometry_point_size,                         3331) \
	M(C, Ext_, EXT_geometry_shader,                             3332) \
	M(C, Ext_, EXT_geometry_shader4,                            3333) \
	M(C, Ext_, EXT_gpu_program_parameters,                      3334) \
	M(C, Ext_, EXT_gpu_shader4,                                 3335) \
	M(C, Ext_, EXT_gpu_shader5,                                 3336) \
	M(C, Ext_, EXT_histogram,                                   3337) \
	M(C, Ext_, EXT_index_array_formats,                         3338) \
	M(C, Ext_, EXT_index_func,                                  3339) \
	M(C, Ext_, EXT_index_material,                              3340) \
	M(C, Ext_, EXT_index_texture,                               3341) \
	M(C, Ext_, EXT_instanced_arrays,                            3342) \
	M(C, Ext_, EXT_light_texture,                               3343) \
	M(C, Ext_, EXT_map_buffer_range,                            3344) \
	M(C, Ext_, EXT_memory_object,                               3345) \
	M(C, Ext_, EXT_memory_object_fd,                            3346) \
	M(C, Ext_, EXT_memory_object_win32,                         3347) \
	M(C, Ext_, EXT_mesh_shader,                                 3348) \
	M(C, Ext_, EXT_misc_attribute,                              3349) \
	M(C, Ext_, EXT_multi_draw_arrays,                           3350) \
	M(C, Ext_, EXT_multi_draw_indirect,                         3351) \
	M(C, Ext_, EXT_multisample,                                 3352) \
	M(C, Ext_, EXT_multisampled_compatibility,                  3353) \
	M(C, Ext_, EXT_multisampled_render_to_texture,              3354) \
	M(C, Ext_, EXT_multisampled_render_to_texture2,             3355) \
	M(C, Ext_, EXT_multiview_draw_buffers,                      3356) \
	M(C, Ext_, EXT_multiview_tessellation_geometry_shader,      3357) \
	M(C, Ext_, EXT_multiview_texture_multisample,               3358) \
	M(C, Ext_, EXT_multiview_timer_query,                       3359) \
	M(C, Ext_, EXT_occlusion_query_boolean,                     3360) \
	M(C, Ext_, EXT_packed_depth_stencil,                        3361) \
	M(C, Ext_, EXT_packed_float,                                3362) \
	M(C, Ext_, EXT_packed_pixels,                               3363) \
	M(C, Ext_, EXT_paletted_texture,                            3364) \
	M(C, Ext_, EXT_pixel_buffer_object,                         3365) \
	M(C, Ext_, EXT_pixel_transform,                             3366) \
	M(C, Ext_, EXT_pixel_transform_color_table,                 3367) \
	M(C, Ext_, EXT_point_parameters,                            3368) \
	M(C, Ext_, EXT_polygon_offset,                              3369) \
	M(C, Ext_, EXT_polygon_offset_clamp,                        3370) \
	M(C, Ext_, EXT_post_depth_coverage,                         3371) \
	M(C, Ext_, EXT_primitive_bounding_box,                      3372) \
	M(C, Ext_, EXT_protected_textures,                          3373) \
	M(C, Ext_, EXT_provoking_vertex,                            3374) \
	M(C, Ext_, EXT_pvrtc_sRGB,                                  3375) \
	M(C, Ext_, EXT_raster_multisample,                          3376) \
	M(C, Ext_, EXT_read_format_bgra,                            3377) \
	M(C, Ext_, EXT_render_snorm,                                3378) \
	M(C, Ext_, EXT_rescale_normal,                              3379) \
	M(C, Ext_, EXT_robustness,                                  3380) \
	M(C, Ext_, EXT_sRGB,                                        3381) \
	M(C, Ext_, EXT_sRGB_write_control,                          3382) \
	M(C, Ext_, EXT_secondary_color,                             3383) \
	M(C, Ext_, EXT_semaphore,                                   3384) \
	M(C, Ext_, EXT_semaphore_fd,                                3385) \
	M(C, Ext_, EXT_semaphore_win32,                             3386) \
	M(C, Ext_, EXT_separate_depth_stencil,                      3387) \
	M(C, Ext_, EXT_separate_shader_objects,                     3388) \
	M(C, Ext_, EXT_separate_specular_color,                     3389) \
	M(C, Ext_, EXT_shader_framebuffer_fetch,                    3390) \
	M(C, Ext_, EXT_shader_framebuffer_fetch_non_coherent,       3391) \
	M(C, Ext_, EXT_shader_group_vote,                           3392) \
	M(C, Ext_, EXT_shader_image_load_formatted,                 3393) \
	M(C, Ext_, EXT_shader_image_load_store,                     3394) \
	M(C, Ext_, EXT_shader_implicit_conversions,                 3395) \
	M(C, Ext_, EXT_shader_integer_mix,                          3396) \
	M(C, Ext_, EXT_shader_io_blocks,                            3397) \
	M(C, Ext_, EXT_shader_non_constant_global_initializers,     3398) \
	M(C, Ext_, EXT_shader_pixel_local_storage,                  3399) \
	M(C, Ext_, EXT_shader_pixel_local_storage2,                 3400) \
	M(C, Ext_, EXT_shader_samples_identical,                    3401) \
	M(C, Ext_, EXT_shader_texture_lod,                          3402) \
	M(C, Ext_, EXT_shader_texture_samples,                      3403) \
	M(C, Ext_, EXT_shadow_funcs,                                3404) \
	M(C, Ext_, EXT_shadow_samplers,                             3405) \
	M(C, Ext_, EXT_shared_texture_palette,                      3406) \
	M(C, Ext_, EXT_sparse_texture,                              3407) \
	M(C, Ext_, EXT_sparse_texture2,                             3408) \
	M(C, Ext_, EXT_stencil_clear_tag,                           3409) \
	M(C, Ext_, EXT_stencil_two_side,                            3410) \
	M(C, Ext_, EXT_stencil_wrap,                                3411) \
	M(C, Ext_, EXT_subtexture,                                  3412) \
	M(C, Ext_, EXT_tessellation_point_size,                     3413) \
	M(C, Ext_, EXT_tessellation_shader,                         3414) \
	M(C, Ext_, EXT_texture,                                     3415) \
	M(C, Ext_, EXT_texture3D,                                   3416) \
	M(C, Ext_, EXT_texture_array,                               3417) \
	M(C, Ext_, EXT_texture_border_clamp,                        3418) \
	M(C, Ext_, EXT_texture_buffer,                              3419) \
	M(C, Ext_, EXT_texture_buffer_object,                       3420) \
	M(C, Ext_, EXT_texture_compression_astc_decode_mode,        3421) \
	M(C, Ext_, EXT_texture_compression_bptc,                    3422) \
	M(C, Ext_, EXT_texture_compression_dxt1,                    3423) \
	M(C, Ext_, EXT_texture_compression_latc,                    3424) \
	M(C, Ext_, EXT_texture_compression_rgtc,                    3425) \
	M(C, Ext_, EXT_texture_compression_s3tc,                    3426) \
	M(C, Ext_, EXT_texture_compression_s3tc_srgb,               3427) \
	M(C, Ext_, EXT_texture_cube_map,                            3428) \
	M(C, Ext_, EXT_texture_cube_map_array,                      3429) \
	M(C, Ext_, EXT_texture_env_add,                             3430) \
	M(C, Ext_, EXT_texture_env_combine,                         3431) \
	M(C, Ext_, EXT_texture_env_dot3,                            3432) \
	M(C, Ext_, EXT_texture_filter_anisotropic,                  3433) \
	M(C, Ext_, EXT_texture_filter_minmax,                       3434) \
	M(C, Ext_, EXT_texture_format_BGRA8888,                     3435) \
	M(C, Ext_, EXT_texture_format_sRGB_override,                3436) \
	M(C, Ext_, EXT_texture_integer,                             3437) \
	M(C, Ext_, EXT_texture_lod_bias,                            3438) \
	M(C, Ext_, EXT_texture_mirror_clamp,                        3439) \
	M(C, Ext_, EXT_texture_mirror_clamp_to_edge,                3440) \
	M(C, Ext_, EXT_texture_norm16,                              3441) \
	M(C, Ext_, EXT_texture_object,                              3442) \
	M(C, Ext_, EXT_texture_perturb_normal,                      3443) \
	M(C, Ext_, EXT_texture_query_lod,                           3444) \
	M(C, Ext_, EXT_texture_rg,                                  3445) \
	M(C, Ext_, EXT_texture_sRGB,                                3446) \
	M(C, Ext_, EXT_texture_sRGB_R8,                             3447) \
	M(C, Ext_, EXT_texture_sRGB_RG8,                            3448) \
	M(C, Ext_, EXT_texture_sRGB_decode,                         3449) \
	M(C, Ext_, EXT_texture_shadow_lod,                          3450) \
	M(C, Ext_, EXT_texture_shared_exponent,                     3451) \
	M(C, Ext_, EXT_texture_snorm,                               3452) \
	M(C, Ext_, EXT_texture_storage,                             3453) \
	M(C, Ext_, EXT_texture_storage_compression,                 3454) \
	M(C, Ext_, EXT_texture_swizzle,                             3455) \
	M(C, Ext_, EXT_texture_type_2_10_10_10_REV,                 3456) \
	M(C, Ext_, EXT_texture_view,                                3457) \
	M(C, Ext_, EXT_timer_query,                                 3458) \
	M(C, Ext_, EXT_transform_feedback,                          3459) \
	M(C, Ext_, EXT_unpack_subimage,                             3460) \
	M(C, Ext_, EXT_vertex_array,                                3461) \
	M(C, Ext_, EXT_vertex_array_bgra,                           3462) \
	M(C, Ext_, EXT_vertex_attrib_64bit,                         3463) \
	M(C, Ext_, EXT_vertex_shader,                               3464) \
	M(C, Ext_, EXT_vertex_weighting,                            3465) \
	M(C, Ext_, EXT_win32_keyed_mutex,                           3466) \
	M(C, Ext_, EXT_window_rectangles,                           3467) \
	M(C, Ext_, EXT_x11_sync_object,                             3468) \
	M(C, Ext_, FJ_shader_binary_GCCSO,                          3469) \
	M(C, Ext_, GREMEDY_frame_terminator,                        3470) \
	M(C, Ext_, GREMEDY_string_marker,                           3471) \
	M(C, Ext_, HP_convolution_border_modes,                     3472) \
	M(C, Ext_, HP_image_transform,                              3473) \
	M(C, Ext_, HP_occlusion_test,                               3474) \
	M(C, Ext_, HP_texture_lighting,                             3475) \
	M(C, Ext_, HUAWEI_program_binary,                           3476) \
	M(C, Ext_, HUAWEI_shader_binary,                            3477) \
	M(C, Ext_, IBM_cull_vertex,                                 3478) \
	M(C, Ext_, IBM_multimode_draw_arrays,                       3479) \
	M(C, Ext_, IBM_rasterpos_clip,                              3480) \
	M(C, Ext_, IBM_static_data,                                 3481) \
	M(C, Ext_, IBM_texture_mirrored_repeat,                     3482) \
	M(C, Ext_, IBM_vertex_array_lists,                          3483) \
	M(C, Ext_, IMG_bindless_texture,                            3484) \
	M(C, Ext_, IMG_framebuffer_downsample,                      3485) \
	M(C, Ext_, IMG_multisampled_render_to_texture,              3486) \
	M(C, Ext_, IMG_program_binary,                              3487) \
	M(C, Ext_, IMG_pvric_end_to_end_signature,                  3488) \
	M(C, Ext_, IMG_read_format,                                 3489) \
	M(C, Ext_, IMG_shader_binary,                               3490) \
	M(C, Ext_, IMG_texture_compression_pvrtc,                   3491) \
	M(C, Ext_, IMG_texture_compression_pvrtc2,                  3492) \
	M(C, Ext_, IMG_texture_env_enhanced_fixed_function,         3493) \
	M(C, Ext_, IMG_texture_filter_cubic,                        3494) \
	M(C, Ext_, IMG_tile_region_protection,                      3495) \
	M(C, Ext_, IMG_user_clip_plane,                             3496) \
	M(C, Ext_, INGR_blend_func_separate,                        3497) \
	M(C, Ext_, INGR_color_clamp,                                3498) \
	M(C, Ext_, INGR_interlace_read,                             3499) \
	M(C, Ext_, INTEL_blackhole_render,                          3500) \
	M(C, Ext_, INTEL_conservative_rasterization,                3501) \
	M(C, Ext_, INTEL_fragment_shader_ordering,                  3502) \
	M(C, Ext_, INTEL_framebuffer_CMAA,                          3503) \
	M(C, Ext_, INTEL_map_texture,                               3504) \
	M(C, Ext_, INTEL_parallel_arrays,                           3505) \
	M(C, Ext_, INTEL_performance_query,                         3506) \
	M(C, Ext_, KHR_blend_equation_advanced,                     3507) \
	M(C, Ext_, KHR_blend_equation_advanced_coherent,            3508) \
	M(C, Ext_, KHR_context_flush_control,                       3509) \
	M(C, Ext_, KHR_debug,                                       3510) \
	M(C, Ext_, KHR_no_error,                                    3511) \
	M(C, Ext_, KHR_parallel_shader_compile,                     3512) \
	M(C, Ext_, KHR_robust_buffer_access_behavior,               3513) \
	M(C, Ext_, KHR_robustness,                                  3514) \
	M(C, Ext_, KHR_shader_subgroup,                             3515) \
	M(C, Ext_, KHR_texture_compression_astc_hdr,                3516) \
	M(C, Ext_, KHR_texture_compression_astc_ldr,                3517) \
	M(C, Ext_, KHR_texture_compression_astc_sliced_3d,          3518) \
	M(C, Ext_, MESAX_texture_stack,                             3519) \
	M(C, Ext_, MESA_bgra,                                       3520) \
	M(C, Ext_, MESA_framebuffer_flip_x,                         3521) \
	M(C, Ext_, MESA_framebuffer_flip_y,                         3522) \
	M(C, Ext_, MESA_framebuffer_swap_xy,                        3523) \
	M(C, Ext_, MESA_map_buffer_client_pointer,                  3524) \
	M(C, Ext_, MESA_pack_invert,                                3525) \
	M(C, Ext_, MESA_program_binary_formats,                     3526) \
	M(C, Ext_, MESA_resize_buffers,                             3527) \
	M(C, Ext_, MESA_sampler_objects,                            3528) \
	M(C, Ext_, MESA_shader_integer_functions,                   3529) \
	M(C, Ext_, MESA_texture_const_bandwidth,                    3530) \
	M(C, Ext_, MESA_tile_raster_order,                          3531) \
	M(C, Ext_, MESA_window_pos,                                 3532) \
	M(C, Ext_, MESA_ycbcr_texture,                              3533) \
	M(C, Ext_, NVX_blend_equation_advanced_multi_draw_buffers,  3534) \
	M(C, Ext_, NVX_conditional_render,                          3535) \
	M(C, Ext_, NVX_cross_process_interop,                       3536) \
	M(C, Ext_, NVX_gpu_memory_info,                             3537) \
	M(C, Ext_, NVX_gpu_multicast2,                              3538) \
	M(C, Ext_, NVX_linked_gpu_multicast,                        3539) \
	M(C, Ext_, NVX_progress_fence,                              3540) \
	M(C, Ext_, NV_alpha_to_coverage_dither_control,             3541) \
	M(C, Ext_, NV_bindless_multi_draw_indirect,                 3542) \
	M(C, Ext_, NV_bindless_multi_draw_indirect_count,           3543) \
	M(C, Ext_, NV_bindless_texture,                             3544) \
	M(C, Ext_, NV_blend_equation_advanced,                      3545) \
	M(C, Ext_, NV_blend_equation_advanced_coherent,             3546) \
	M(C, Ext_, NV_blend_minmax_factor,                          3547) \
	M(C, Ext_, NV_blend_square,                                 3548) \
	M(C, Ext_, NV_clip_space_w_scaling,                         3549) \
	M(C, Ext_, NV_command_list,                                 3550) \
	M(C, Ext_, NV_compute_program5,                             3551) \
	M(C, Ext_, NV_compute_shader_derivatives,                   3552) \
	M(C, Ext_, NV_conditional_render,                           3553) \
	M(C, Ext_, NV_conservative_raster,                          3554) \
	M(C, Ext_, NV_conservative_raster_dilate,                   3555) \
	M(C, Ext_, NV_conservative_raster_pre_snap,                 3556) \
	M(C, Ext_, NV_conservative_raster_pre_snap_triangles,       3557) \
	M(C, Ext_, NV_conservative_raster_underestimation,          3558) \
	M(C, Ext_, NV_copy_buffer,                                  3559) \
	M(C, Ext_, NV_copy_depth_to_color,                          3560) \
	M(C, Ext_, NV_copy_image,                                   3561) \
	M(C, Ext_, NV_coverage_sample,                              3562) \
	M(C, Ext_, NV_deep_texture3D,                               3563) \
	M(C, Ext_, NV_depth_buffer_float,                           3564) \
	M(C, Ext_, NV_depth_clamp,                                  3565) \
	M(C, Ext_, NV_depth_nonlinear,                              3566) \
	M(C, Ext_, NV_draw_buffers,                                 3567) \
	M(C, Ext_, NV_draw_instanced,                               3568) \
	M(C, Ext_, NV_draw_texture,                                 3569) \
	M(C, Ext_, NV_draw_vulkan_image,                            3570) \
	M(C, Ext_, NV_evaluators,                                   3571) \
	M(C, Ext_, NV_explicit_attrib_location,                     3572) \
	M(C, Ext_, NV_explicit_multisample,                         3573) \
	M(C, Ext_, NV_fbo_color_attachments,                        3574) \
	M(C, Ext_, NV_fence,                                        3575) \
	M(C, Ext_, NV_fill_rectangle,                               3576) \
	M(C, Ext_, NV_float_buffer,                                 3577) \
	M(C, Ext_, NV_fog_distance,                                 3578) \
	M(C, Ext_, NV_fragment_coverage_to_color,                   3579) \
	M(C, Ext_, NV_fragment_program,                             3580) \
	M(C, Ext_, NV_fragment_program2,                            3581) \
	M(C, Ext_, NV_fragment_program4,                            3582) \
	M(C, Ext_, NV_fragment_program_option,                      3583) \
	M(C, Ext_, NV_fragment_shader_barycentric,                  3584) \
	M(C, Ext_, NV_fragment_shader_interlock,                    3585) \
	M(C, Ext_, NV_framebuffer_blit,                             3586) \
	M(C, Ext_, NV_framebuffer_mixed_samples,                    3587) \
	M(C, Ext_, NV_framebuffer_multisample,                      3588) \
	M(C, Ext_, NV_framebuffer_multisample_coverage,             3589) \
	M(C, Ext_, NV_generate_mipmap_sRGB,                         3590) \
	M(C, Ext_, NV_geometry_program4,                            3591) \
	M(C, Ext_, NV_geometry_shader4,                             3592) \
	M(C, Ext_, NV_geometry_shader_passthrough,                  3593) \
	M(C, Ext_, NV_gpu_multicast,                                3594) \
	M(C, Ext_, NV_gpu_program4,                                 3595) \
	M(C, Ext_, NV_gpu_program5,                                 3596) \
	M(C, Ext_, NV_gpu_program5_mem_extended,                    3597) \
	M(C, Ext_, NV_gpu_shader5,                                  3598) \
	M(C, Ext_, NV_half_float,                                   3599) \
	M(C, Ext_, NV_image_formats,                                3600) \
	M(C, Ext_, NV_instanced_arrays,                             3601) \
	M(C, Ext_, NV_internalformat_sample_query,                  3602) \
	M(C, Ext_, NV_light_max_exponent,                           3603) \
	M(C, Ext_, NV_memory_attachment,                            3604) \
	M(C, Ext_, NV_memory_object_sparse,                         3605) \
	M(C, Ext_, NV_mesh_shader,                                  3606) \
	M(C, Ext_, NV_multisample_coverage,                         3607) \
	M(C, Ext_, NV_multisample_filter_hint,                      3608) \
	M(C, Ext_, NV_non_square_matrices,                          3609) \
	M(C, Ext_, NV_occlusion_query,                              3610) \
	M(C, Ext_, NV_pack_subimage,                                3611) \
	M(C, Ext_, NV_packed_depth_stencil,                         3612) \
	M(C, Ext_, NV_parameter_buffer_object,                      3613) \
	M(C, Ext_, NV_parameter_buffer_object2,                     3614) \
	M(C, Ext_, NV_path_rendering,                               3615) \
	M(C, Ext_, NV_path_rendering_shared_edge,                   3616) \
	M(C, Ext_, NV_pixel_buffer_object,                          3617) \
	M(C, Ext_, NV_pixel_data_range,                             3618) \
	M(C, Ext_, NV_point_sprite,                                 3619) \
	M(C, Ext_, NV_polygon_mode,                                 3620) \
	M(C, Ext_, NV_present_video,                                3621) \
	M(C, Ext_, NV_primitive_restart,                            3622) \
	M(C, Ext_, NV_primitive_shading_rate,                       3623) \
	M(C, Ext_, NV_query_resource,                               3624) \
	M(C, Ext_, NV_query_resource_tag,                           3625) \
	M(C, Ext_, NV_read_buffer,                                  3626) \
	M(C, Ext_, NV_read_buffer_front,                            3627) \
	M(C, Ext_, NV_read_depth,                                   3628) \
	M(C, Ext_, NV_read_depth_stencil,                           3629) \
	M(C, Ext_, NV_read_stencil,                                 3630) \
	M(C, Ext_, NV_register_combiners,                           3631) \
	M(C, Ext_, NV_register_combiners2,                          3632) \
	M(C, Ext_, NV_representative_fragment_test,                 3633) \
	M(C, Ext_, NV_robustness_video_memory_purge,                3634) \
	M(C, Ext_, NV_sRGB_formats,                                 3635) \
	M(C, Ext_, NV_sample_locations,                             3636) \
	M(C, Ext_, NV_sample_mask_override_coverage,                3637) \
	M(C, Ext_, NV_scissor_exclusive,                            3638) \
	M(C, Ext_, NV_shader_atomic_counters,                       3639) \
	M(C, Ext_, NV_shader_atomic_float,                          3640) \
	M(C, Ext_, NV_shader_atomic_float64,                        3641) \
	M(C, Ext_, NV_shader_atomic_fp16_vector,                    3642) \
	M(C, Ext_, NV_shader_atomic_int64,                          3643) \
	M(C, Ext_, NV_shader_buffer_load,                           3644) \
	M(C, Ext_, NV_shader_buffer_store,                          3645) \
	M(C, Ext_, NV_shader_noperspective_interpolation,           3646) \
	M(C, Ext_, NV_shader_storage_buffer_object,                 3647) \
	M(C, Ext_, NV_shader_subgroup_partitioned,                  3648) \
	M(C, Ext_, NV_shader_texture_footprint,                     3649) \
	M(C, Ext_, NV_shader_thread_group,                          3650) \
	M(C, Ext_, NV_shader_thread_shuffle,                        3651) \
	M(C, Ext_, NV_shading_rate_image,                           3652) \
	M(C, Ext_, NV_shadow_samplers_array,                        3653) \
	M(C, Ext_, NV_shadow_samplers_cube,                         3654) \
	M(C, Ext_, NV_stereo_view_rendering,                        3655) \
	M(C, Ext_, NV_tessellation_program5,                        3656) \
	M(C, Ext_, NV_texgen_emboss,                                3657) \
	M(C, Ext_, NV_texgen_reflection,                            3658) \
	M(C, Ext_, NV_texture_barrier,                              3659) \
	M(C, Ext_, NV_texture_border_clamp,                         3660) \
	M(C, Ext_, NV_texture_compression_s3tc_update,              3661) \
	M(C, Ext_, NV_texture_compression_vtc,                      3662) \
	M(C, Ext_, NV_texture_env_combine4,                         3663) \
	M(C, Ext_, NV_texture_expand_normal,                        3664) \
	M(C, Ext_, NV_texture_multisample,                          3665) \
	M(C, Ext_, NV_texture_npot_2D_mipmap,                       3666) \
	M(C, Ext_, NV_texture_rectangle,                            3667) \
	M(C, Ext_, NV_texture_rectangle_compressed,                 3668) \
	M(C, Ext_, NV_texture_shader,                               3669) \
	M(C, Ext_, NV_texture_shader2,                              3670) \
	M(C, Ext_, NV_texture_shader3,                              3671) \
	M(C, Ext_, NV_timeline_semaphore,                           3672) \
	M(C, Ext_, NV_transform_feedback,                           3673) \
	M(C, Ext_, NV_transform_feedback2,                          3674) \
	M(C, Ext_, NV_uniform_buffer_std430_layout,                 3675) \
	M(C, Ext_, NV_uniform_buffer_unified_memory,                3676) \
	M(C, Ext_, NV_vdpau_interop,                                3677) \
	M(C, Ext_, NV_vdpau_interop2,                               3678) \
	M(C, Ext_, NV_vertex_array_range,                           3679) \
	M(C, Ext_, NV_vertex_array_range2,                          3680) \
	M(C, Ext_, NV_vertex_attrib_integer_64bit,                  3681) \
	M(C, Ext_, NV_vertex_buffer_unified_memory,                 3682) \
	M(C, Ext_, NV_vertex_program,                               3683) \
	M(C, Ext_, NV_vertex_program1_1,                            3684) \
	M(C, Ext_, NV_vertex_program2,                              3685) \
	M(C, Ext_, NV_vertex_program2_option,                       3686) \
	M(C, Ext_, NV_vertex_program3,                              3687) \
	M(C, Ext_, NV_vertex_program4,                              3688) \
	M(C, Ext_, NV_video_capture,                                3689) \
	M(C, Ext_, NV_viewport_array,                               3690) \
	M(C, Ext_, NV_viewport_array2,                              3691) \
	M(C, Ext_, NV_viewport_swizzle,                             3692) \
	M(C, Ext_, OES_EGL_image,                                   3693) \
	M(C, Ext_, OES_EGL_image_external,                          3694) \
	M(C, Ext_, OES_EGL_image_external_essl3,                    3695) \
	M(C, Ext_, OES_blend_equation_separate,                     3696) \
	M(C, Ext_, OES_blend_func_separate,                         3697) \
	M(C, Ext_, OES_blend_subtract,                              3698) \
	M(C, Ext_, OES_byte_coordinates,                            3699) \
	M(C, Ext_, OES_compressed_ETC1_RGB8_sub_texture,            3700) \
	M(C, Ext_, OES_compressed_ETC1_RGB8_texture,                3701) \
	M(C, Ext_, OES_compressed_paletted_texture,                 3702) \
	M(C, Ext_, OES_copy_image,                                  3703) \
	M(C, Ext_, OES_depth24,                                     3704) \
	M(C, Ext_, OES_depth32,                                     3705) \
	M(C, Ext_, OES_depth_texture,                               3706) \
	M(C, Ext_, OES_draw_buffers_indexed,                        3707) \
	M(C, Ext_, OES_draw_elements_base_vertex,                   3708) \
	M(C, Ext_, OES_draw_texture,                                3709) \
	M(C, Ext_, OES_element_index_uint,                          3710) \
	M(C, Ext_, OES_extended_matrix_palette,                     3711) \
	M(C, Ext_, OES_fbo_render_mipmap,                           3712) \
	M(C, Ext_, OES_fixed_point,                                 3713) \
	M(C, Ext_, OES_fragment_precision_high,                     3714) \
	M(C, Ext_, OES_framebuffer_object,                          3715) \
	M(C, Ext_, OES_geometry_point_size,                         3716) \
	M(C, Ext_, OES_geometry_shader,                             3717) \
	M(C, Ext_, OES_get_program_binary,                          3718) \
	M(C, Ext_, OES_gpu_shader5,                                 3719) \
	M(C, Ext_, OES_mapbuffer,                                   3720) \
	M(C, Ext_, OES_matrix_get,                                  3721) \
	M(C, Ext_, OES_matrix_palette,                              3722) \
	M(C, Ext_, OES_packed_depth_stencil,                        3723) \
	M(C, Ext_, OES_point_size_array,                            3724) \
	M(C, Ext_, OES_point_sprite,                                3725) \
	M(C, Ext_, OES_primitive_bounding_box,                      3726) \
	M(C, Ext_, OES_query_matrix,                                3727) \
	M(C, Ext_, OES_read_format,                                 3728) \
	M(C, Ext_, OES_required_internalformat,                     3729) \
	M(C, Ext_, OES_rgb8_rgba8,                                  3730) \
	M(C, Ext_, OES_sample_shading,                              3731) \
	M(C, Ext_, OES_sample_variables,                            3732) \
	M(C, Ext_, OES_shader_image_atomic,                         3733) \
	M(C, Ext_, OES_shader_io_blocks,                            3734) \
	M(C, Ext_, OES_shader_multisample_interpolation,            3735) \
	M(C, Ext_, OES_single_precision,                            3736) \
	M(C, Ext_, OES_standard_derivatives,                        3737) \
	M(C, Ext_, OES_stencil1,                                    3738) \
	M(C, Ext_, OES_stencil4,                                    3739) \
	M(C, Ext_, OES_stencil8,                                    3740) \
	M(C, Ext_, OES_stencil_wrap,                                3741) \
	M(C, Ext_, OES_surfaceless_context,                         3742) \
	M(C, Ext_, OES_tessellation_point_size,                     3743) \
	M(C, Ext_, OES_tessellation_shader,                         3744) \
	M(C, Ext_, OES_texture_3D,                                  3745) \
	M(C, Ext_, OES_texture_border_clamp,                        3746) \
	M(C, Ext_, OES_texture_buffer,                              3747) \
	M(C, Ext_, OES_texture_compression_astc,                    3748) \
	M(C, Ext_, OES_texture_cube_map,                            3749) \
	M(C, Ext_, OES_texture_cube_map_array,                      3750) \
	M(C, Ext_, OES_texture_env_crossbar,                        3751) \
	M(C, Ext_, OES_texture_float,                               3752) \
	M(C, Ext_, OES_texture_float_linear,                        3753) \
	M(C, Ext_, OES_texture_half_float,                          3754) \
	M(C, Ext_, OES_texture_half_float_linear,                   3755) \
	M(C, Ext_, OES_texture_mirrored_repeat,                     3756) \
	M(C, Ext_, OES_texture_npot,                                3757) \
	M(C, Ext_, OES_texture_stencil8,                            3758) \
	M(C, Ext_, OES_texture_storage_multisample_2d_array,        3759) \
	M(C, Ext_, OES_texture_view,                                3760) \
	M(C, Ext_, OES_vertex_array_object,                         3761) \
	M(C, Ext_, OES_vertex_half_float,                           3762) \
	M(C, Ext_, OES_vertex_type_10_10_10_2,                      3763) \
	M(C, Ext_, OES_viewport_array,                              3764) \
	M(C, Ext_, OML_interlace,                                   3765) \
	M(C, Ext_, OML_resample,                                    3766) \
	M(C, Ext_, OML_subsample,                                   3767) \
	M(C, Ext_, OVR_multiview,                                   3768) \
	M(C, Ext_, OVR_multiview2,                                  3769) \
	M(C, Ext_, OVR_multiview_multisampled_render_to_texture,    3770) \
	M(C, Ext_, PGI_misc_hints,                                  3771) \
	M(C, Ext_, PGI_vertex_hints,                                3772) \
	M(C, Ext_, QCOM_YUV_texture_gather,                         3773) \
	M(C, Ext_, QCOM_alpha_test,                                 3774) \
	M(C, Ext_, QCOM_binning_control,                            3775) \
	M(C, Ext_, QCOM_driver_control,                             3776) \
	M(C, Ext_, QCOM_extended_get,                               3777) \
	M(C, Ext_, QCOM_extended_get2,                              3778) \
	M(C, Ext_, QCOM_frame_extrapolation,                        3779) \
	M(C, Ext_, QCOM_framebuffer_foveated,                       3780) \
	M(C, Ext_, QCOM_motion_estimation,                          3781) \
	M(C, Ext_, QCOM_perfmon_global_mode,                        3782) \
	M(C, Ext_, QCOM_render_sRGB_R8_RG8,                         3783) \
	M(C, Ext_, QCOM_render_shared_exponent,                     3784) \
	M(C, Ext_, QCOM_shader_framebuffer_fetch_noncoherent,       3785) \
	M(C, Ext_, QCOM_shader_framebuffer_fetch_rate,              3786) \
	M(C, Ext_, QCOM_shading_rate,                               3787) \
	M(C, Ext_, QCOM_texture_foveated,                           3788) \
	M(C, Ext_, QCOM_texture_foveated2,                          3789) \
	M(C, Ext_, QCOM_texture_foveated_subsampled_layout,         3790) \
	M(C, Ext_, QCOM_texture_lod_bias,                           3791) \
	M(C, Ext_, QCOM_tiled_rendering,                            3792) \
	M(C, Ext_, QCOM_writeonly_rendering,                        3793) \
	M(C, Ext_, QCOM_ycbcr_degamma,                              3794) \
	M(C, Ext_, REND_screen_coordinates,                         3795) \
	M(C, Ext_, S3_s3tc,                                         3796) \
	M(C, Ext_, SGIS_detail_texture,                             3797) \
	M(C, Ext_, SGIS_fog_function,                               3798) \
	M(C, Ext_, SGIS_generate_mipmap,                            3799) \
	M(C, Ext_, SGIS_multisample,                                3800) \
	M(C, Ext_, SGIS_pixel_texture,                              3801) \
	M(C, Ext_, SGIS_point_line_texgen,                          3802) \
	M(C, Ext_, SGIS_point_parameters,                           3803) \
	M(C, Ext_, SGIS_sharpen_texture,                            3804) \
	M(C, Ext_, SGIS_texture4D,                                  3805) \
	M(C, Ext_, SGIS_texture_border_clamp,                       3806) \
	M(C, Ext_, SGIS_texture_color_mask,                         3807) \
	M(C, Ext_, SGIS_texture_edge_clamp,                         3808) \
	M(C, Ext_, SGIS_texture_filter4,                            3809) \
	M(C, Ext_, SGIS_texture_lod,                                3810) \
	M(C, Ext_, SGIS_texture_select,                             3811) \
	M(C, Ext_, SGIX_async,                                      3812) \
	M(C, Ext_, SGIX_async_histogram,                            3813) \
	M(C, Ext_, SGIX_async_pixel,                                3814) \
	M(C, Ext_, SGIX_blend_alpha_minmax,                         3815) \
	M(C, Ext_, SGIX_calligraphic_fragment,                      3816) \
	M(C, Ext_, SGIX_clipmap,                                    3817) \
	M(C, Ext_, SGIX_convolution_accuracy,                       3818) \
	M(C, Ext_, SGIX_depth_pass_instrument,                      3819) \
	M(C, Ext_, SGIX_depth_texture,                              3820) \
	M(C, Ext_, SGIX_flush_raster,                               3821) \
	M(C, Ext_, SGIX_fog_offset,                                 3822) \
	M(C, Ext_, SGIX_fragment_lighting,                          3823) \
	M(C, Ext_, SGIX_framezoom,                                  3824) \
	M(C, Ext_, SGIX_igloo_interface,                            3825) \
	M(C, Ext_, SGIX_instruments,                                3826) \
	M(C, Ext_, SGIX_interlace,                                  3827) \
	M(C, Ext_, SGIX_ir_instrument1,                             3828) \
	M(C, Ext_, SGIX_list_priority,                              3829) \
	M(C, Ext_, SGIX_pixel_texture,                              3830) \
	M(C, Ext_, SGIX_pixel_tiles,                                3831) \
	M(C, Ext_, SGIX_polynomial_ffd,                             3832) \
	M(C, Ext_, SGIX_reference_plane,                            3833) \
	M(C, Ext_, SGIX_resample,                                   3834) \
	M(C, Ext_, SGIX_scalebias_hint,                             3835) \
	M(C, Ext_, SGIX_shadow,                                     3836) \
	M(C, Ext_, SGIX_shadow_ambient,                             3837) \
	M(C, Ext_, SGIX_sprite,                                     3838) \
	M(C, Ext_, SGIX_subsample,                                  3839) \
	M(C, Ext_, SGIX_tag_sample_buffer,                          3840) \
	M(C, Ext_, SGIX_texture_add_env,                            3841) \
	M(C, Ext_, SGIX_texture_coordinate_clamp,                   3842) \
	M(C, Ext_, SGIX_texture_lod_bias,                           3843) \
	M(C, Ext_, SGIX_texture_multi_buffer,                       3844) \
	M(C, Ext_, SGIX_texture_scale_bias,                         3845) \
	M(C, Ext_, SGIX_vertex_preclip,                             3846) \
	M(C, Ext_, SGIX_ycrcb,                                      3847) \
	M(C, Ext_, SGIX_ycrcb_subsample,                            3848) \
	M(C, Ext_, SGIX_ycrcba,                                     3849) \
	M(C, Ext_, SGI_color_matrix,                                3850) \
	M(C, Ext_, SGI_color_table,                                 3851) \
	M(C, Ext_, SGI_texture_color_table,                         3852) \
	M(C, Ext_, SUNX_constant_data,                              3853) \
	M(C, Ext_, SUN_convolution_border_modes,                    3854) \
	M(C, Ext_, SUN_global_alpha,                                3855) \
	M(C, Ext_, SUN_mesh_array,                                  3856) \
	M(C, Ext_, SUN_slice_accum,                                 3857) \
	M(C, Ext_, SUN_triangle_list,                               3858) \
	M(C, Ext_, SUN_vertex,                                      3859) \
	M(C, Ext_, VIV_shader_binary,                               3860) \
	M(C, Ext_, WIN_phong_shading,                               3861) \
	M(C, Ext_, WIN_specular_fog,                                3862) \
	M(C, Ext_, EXT_compressed_ETC1_RGB8_sub_texture,            3863) \
	M(C, Ext_, EXT_fragment_shading_rate_attachment,            3864) \
	M(C, Ext_, EXT_fragment_shading_rate_primitive,             3865) \
	M(C, Ext_, IMG_texture_format_BGRA8888,                     3866) \
	M(C, Ext_, IMG_texture_npot,                                3867) \
	M(C, Ext_, OES_EGL_sync,                                    3868) \
	M(C, Ext_, OES_depth_texture_cube_map,                      3869)

#define GL_DEVICE_ANALYTICS_KEYS_SPV_EXT(M, C) \
	M(C, SpvExt_, ALTERA_arbitrary_precision_fixed_point,        5000) \
	M(C, SpvExt_, ALTERA_arbitrary_precision_floating_point,     5001) \
	M(C, SpvExt_, ALTERA_arbitrary_precision_integers,           5002) \
	M(C, SpvExt_, ALTERA_blocking_pipes,                         5003) \
	M(C, SpvExt_, ALTERA_fpga_argument_interfaces,               5004) \
	M(C, SpvExt_, ALTERA_fpga_buffer_location,                   5005) \
	M(C, SpvExt_, ALTERA_fpga_cluster_attributes,                5006) \
	M(C, SpvExt_, ALTERA_fpga_dsp_control,                       5007) \
	M(C, SpvExt_, ALTERA_fpga_invocation_pipelining_attributes,  5008) \
	M(C, SpvExt_, ALTERA_fpga_latency_control,                   5009) \
	M(C, SpvExt_, ALTERA_fpga_loop_controls,                     5010) \
	M(C, SpvExt_, ALTERA_fpga_memory_accesses,                   5011) \
	M(C, SpvExt_, ALTERA_fpga_memory_attributes,                 5012) \
	M(C, SpvExt_, ALTERA_fpga_reg,                               5013) \
	M(C, SpvExt_, ALTERA_global_variable_fpga_decorations,       5014) \
	M(C, SpvExt_, ALTERA_io_pipes,                               5015) \
	M(C, SpvExt_, ALTERA_loop_fuse,                              5016) \
	M(C, SpvExt_, ALTERA_runtime_aligned,                        5017) \
	M(C, SpvExt_, ALTERA_task_sequence,                          5018) \
	M(C, SpvExt_, ALTERA_usm_storage_classes,                    5019) \
	M(C, SpvExt_, AMDX_shader_enqueue,                           5020) \
	M(C, SpvExt_, AMD_gcn_shader,                                5021) \
	M(C, SpvExt_, AMD_gpu_shader_half_float,                     5022) \
	M(C, SpvExt_, AMD_gpu_shader_half_float_fetch,               5023) \
	M(C, SpvExt_, AMD_gpu_shader_int16,                          5024) \
	M(C, SpvExt_, AMD_shader_ballot,                             5025) \
	M(C, SpvExt_, AMD_shader_early_and_late_fragment_tests,      5026) \
	M(C, SpvExt_, AMD_shader_explicit_vertex_parameter,          5027) \
	M(C, SpvExt_, AMD_shader_fragment_mask,                      5028) \
	M(C, SpvExt_, AMD_shader_image_load_store_lod,               5029) \
	M(C, SpvExt_, AMD_shader_trinary_minmax,                     5030) \
	M(C, SpvExt_, AMD_texture_gather_bias_lod,                   5031) \
	M(C, SpvExt_, AMD_weak_linkage,                              5032) \
	M(C, SpvExt_, ARM_cooperative_matrix_layouts,                5033) \
	M(C, SpvExt_, ARM_core_builtins,                             5034) \
	M(C, SpvExt_, ARM_graph,                                     5035) \
	M(C, SpvExt_, ARM_tensors,                                   5036) \
	M(C, SpvExt_, EXT_arithmetic_fence,                          5037) \
	M(C, SpvExt_, EXT_demote_to_helper_invocation,               5038) \
	M(C, SpvExt_, EXT_descriptor_heap,                           5039) \
	M(C, SpvExt_, EXT_descriptor_indexing,                       5040) \
	M(C, SpvExt_, EXT_float8,                                    5041) \
	M(C, SpvExt_, EXT_fragment_fully_covered,                    5042) \
	M(C, SpvExt_, EXT_fragment_invocation_density,               5043) \
	M(C, SpvExt_, EXT_fragment_shader_interlock,                 5044) \
	M(C, SpvExt_, EXT_image_raw10_raw12,                         5045) \
	M(C, SpvExt_, EXT_long_vector,                               5046) \
	M(C, SpvExt_, EXT_mesh_shader,                               5047) \
	M(C, SpvExt_, EXT_opacity_micromap,                          5048) \
	M(C, SpvExt_, EXT_optnone,                                   5049) \
	M(C, SpvExt_, EXT_physical_storage_buffer,                   5050) \
	M(C, SpvExt_, EXT_relaxed_printf_string_address_space,       5051) \
	M(C, SpvExt_, EXT_replicated_composites,                     5052) \
	M(C, SpvExt_, EXT_shader_64bit_indexing,                     5053) \
	M(C, SpvExt_, EXT_shader_atomic_float16_add,                 5054) \
	M(C, SpvExt_, EXT_shader_atomic_float_add,                   5055) \
	M(C, SpvExt_, EXT_shader_atomic_float_min_max,               5056) \
	M(C, SpvExt_, EXT_shader_image_int64,                        5057) \
	M(C, SpvExt_, EXT_shader_invocation_reorder,                 5058) \
	M(C, SpvExt_, EXT_shader_stencil_export,                     5059) \
	M(C, SpvExt_, EXT_shader_subgroup_partitioned,               5060) \
	M(C, SpvExt_, EXT_shader_tile_image,                         5061) \
	M(C, SpvExt_, EXT_shader_viewport_index_layer,               5062) \
	M(C, SpvExt_, EXT_split_barrier,                             5063) \
	M(C, SpvExt_, GOOGLE_decorate_string,                        5064) \
	M(C, SpvExt_, GOOGLE_hlsl_functionality1,                    5065) \
	M(C, SpvExt_, GOOGLE_user_type,                              5066) \
	M(C, SpvExt_, HUAWEI_cluster_culling_shader,                 5067) \
	M(C, SpvExt_, HUAWEI_subpass_shading,                        5068) \
	M(C, SpvExt_, INTEL_2d_block_io,                             5069) \
	M(C, SpvExt_, INTEL_arbitrary_precision_fixed_point,         5070) \
	M(C, SpvExt_, INTEL_arbitrary_precision_floating_point,      5071) \
	M(C, SpvExt_, INTEL_arbitrary_precision_integers,            5072) \
	M(C, SpvExt_, INTEL_bfloat16_conversion,                     5073) \
	M(C, SpvExt_, INTEL_blocking_pipes,                          5074) \
	M(C, SpvExt_, INTEL_cache_controls,                          5075) \
	M(C, SpvExt_, INTEL_device_side_avc_motion_estimation,       5076) \
	M(C, SpvExt_, INTEL_fp_fast_math_mode,                       5077) \
	M(C, SpvExt_, INTEL_fp_max_error,                            5078) \
	M(C, SpvExt_, INTEL_fpga_argument_interfaces,                5079) \
	M(C, SpvExt_, INTEL_fpga_buffer_location,                    5080) \
	M(C, SpvExt_, INTEL_fpga_cluster_attributes,                 5081) \
	M(C, SpvExt_, INTEL_fpga_dsp_control,                        5082) \
	M(C, SpvExt_, INTEL_fpga_invocation_pipelining_attributes,   5083) \
	M(C, SpvExt_, INTEL_fpga_latency_control,                    5084) \
	M(C, SpvExt_, INTEL_fpga_loop_controls,                      5085) \
	M(C, SpvExt_, INTEL_fpga_memory_accesses,                    5086) \
	M(C, SpvExt_, INTEL_fpga_memory_attributes,                  5087) \
	M(C, SpvExt_, INTEL_fpga_reg,                                5088) \
	M(C, SpvExt_, INTEL_global_variable_fpga_decorations,        5089) \
	M(C, SpvExt_, INTEL_global_variable_host_access,             5090) \
	M(C, SpvExt_, INTEL_int4,                                    5091) \
	M(C, SpvExt_, INTEL_io_pipes,                                5092) \
	M(C, SpvExt_, INTEL_kernel_attributes,                       5093) \
	M(C, SpvExt_, INTEL_long_composites,                         5094) \
	M(C, SpvExt_, INTEL_loop_fuse,                               5095) \
	M(C, SpvExt_, INTEL_masked_gather_scatter,                   5096) \
	M(C, SpvExt_, INTEL_maximum_registers,                       5097) \
	M(C, SpvExt_, INTEL_media_block_io,                          5098) \
	M(C, SpvExt_, INTEL_predicated_io,                           5099) \
	M(C, SpvExt_, INTEL_rounded_divide_sqrt,                     5100) \
	M(C, SpvExt_, INTEL_runtime_aligned,                         5101) \
	M(C, SpvExt_, INTEL_shader_integer_functions2,               5102) \
	M(C, SpvExt_, INTEL_split_barrier,                           5103) \
	M(C, SpvExt_, INTEL_subgroup_buffer_prefetch,                5104) \
	M(C, SpvExt_, INTEL_subgroup_matrix_multiply_accumulate,     5105) \
	M(C, SpvExt_, INTEL_subgroups,                               5106) \
	M(C, SpvExt_, INTEL_task_sequence,                           5107) \
	M(C, SpvExt_, INTEL_tensor_float32_conversion,               5108) \
	M(C, SpvExt_, INTEL_ternary_bitwise_function,                5109) \
	M(C, SpvExt_, INTEL_unstructured_loop_controls,              5110) \
	M(C, SpvExt_, INTEL_usm_storage_classes,                     5111) \
	M(C, SpvExt_, INTEL_variable_length_array,                   5112) \
	M(C, SpvExt_, KHR_16bit_storage,                             5113) \
	M(C, SpvExt_, KHR_8bit_storage,                              5114) \
	M(C, SpvExt_, KHR_abort,                                     5115) \
	M(C, SpvExt_, KHR_bfloat16,                                  5116) \
	M(C, SpvExt_, KHR_bit_instructions,                          5117) \
	M(C, SpvExt_, KHR_compute_shader_derivatives,                5118) \
	M(C, SpvExt_, KHR_constant_data,                             5119) \
	M(C, SpvExt_, KHR_cooperative_matrix,                        5120) \
	M(C, SpvExt_, KHR_device_group,                              5121) \
	M(C, SpvExt_, KHR_expect_assume,                             5122) \
	M(C, SpvExt_, KHR_float_controls,                            5123) \
	M(C, SpvExt_, KHR_float_controls2,                           5124) \
	M(C, SpvExt_, KHR_fma,                                       5125) \
	M(C, SpvExt_, KHR_fragment_shader_barycentric,               5126) \
	M(C, SpvExt_, KHR_fragment_shading_rate,                     5127) \
	M(C, SpvExt_, KHR_integer_dot_product,                       5128) \
	M(C, SpvExt_, KHR_linkonce_odr,                              5129) \
	M(C, SpvExt_, KHR_maximal_reconvergence,                     5130) \
	M(C, SpvExt_, KHR_multiview,                                 5131) \
	M(C, SpvExt_, KHR_no_integer_wrap_decoration,                5132) \
	M(C, SpvExt_, KHR_non_semantic_info,                         5133) \
	M(C, SpvExt_, KHR_opacity_micromap,                          5134) \
	M(C, SpvExt_, KHR_physical_storage_buffer,                   5135) \
	M(C, SpvExt_, KHR_poison_freeze,                             5136) \
	M(C, SpvExt_, KHR_post_depth_coverage,                       5137) \
	M(C, SpvExt_, KHR_quad_control,                              5138) \
	M(C, SpvExt_, KHR_ray_cull_mask,                             5139) \
	M(C, SpvExt_, KHR_ray_query,                                 5140) \
	M(C, SpvExt_, KHR_ray_tracing,                               5141) \
	M(C, SpvExt_, KHR_ray_tracing_position_fetch,                5142) \
	M(C, SpvExt_, KHR_relaxed_extended_instruction,              5143) \
	M(C, SpvExt_, KHR_shader_atomic_counter_ops,                 5144) \
	M(C, SpvExt_, KHR_shader_ballot,                             5145) \
	M(C, SpvExt_, KHR_shader_clock,                              5146) \
	M(C, SpvExt_, KHR_shader_draw_parameters,                    5147) \
	M(C, SpvExt_, KHR_storage_buffer_storage_class,              5148) \
	M(C, SpvExt_, KHR_subgroup_rotate,                           5149) \
	M(C, SpvExt_, KHR_subgroup_uniform_control_flow,             5150) \
	M(C, SpvExt_, KHR_subgroup_vote,                             5151) \
	M(C, SpvExt_, KHR_terminate_invocation,                      5152) \
	M(C, SpvExt_, KHR_uniform_group_instructions,                5153) \
	M(C, SpvExt_, KHR_untyped_pointers,                          5154) \
	M(C, SpvExt_, KHR_variable_pointers,                         5155) \
	M(C, SpvExt_, KHR_vulkan_memory_model,                       5156) \
	M(C, SpvExt_, KHR_workgroup_memory_explicit_layout,          5157) \
	M(C, SpvExt_, NVX_multiview_per_view_attributes,             5158) \
	M(C, SpvExt_, NV_bindless_texture,                           5159) \
	M(C, SpvExt_, NV_cluster_acceleration_structure,             5160) \
	M(C, SpvExt_, NV_compute_shader_derivatives,                 5161) \
	M(C, SpvExt_, NV_cooperative_matrix,                         5162) \
	M(C, SpvExt_, NV_cooperative_matrix2,                        5163) \
	M(C, SpvExt_, NV_cooperative_matrix_decode_vector,           5164) \
	M(C, SpvExt_, NV_cooperative_vector,                         5165) \
	M(C, SpvExt_, NV_displacement_micromap,                      5166) \
	M(C, SpvExt_, NV_fragment_shader_barycentric,                5167) \
	M(C, SpvExt_, NV_geometry_shader_passthrough,                5168) \
	M(C, SpvExt_, NV_linear_swept_spheres,                       5169) \
	M(C, SpvExt_, NV_mesh_shader,                                5170) \
	M(C, SpvExt_, NV_push_constant_bank,                         5171) \
	M(C, SpvExt_, NV_raw_access_chains,                          5172) \
	M(C, SpvExt_, NV_ray_tracing,                                5173) \
	M(C, SpvExt_, NV_ray_tracing_motion_blur,                    5174) \
	M(C, SpvExt_, NV_sample_mask_override_coverage,              5175) \
	M(C, SpvExt_, NV_shader_atomic_fp16_vector,                  5176) \
	M(C, SpvExt_, NV_shader_image_footprint,                     5177) \
	M(C, SpvExt_, NV_shader_invocation_reorder,                  5178) \
	M(C, SpvExt_, NV_shader_sm_builtins,                         5179) \
	M(C, SpvExt_, NV_shader_subgroup_partitioned,                5180) \
	M(C, SpvExt_, NV_shading_rate,                               5181) \
	M(C, SpvExt_, NV_stereo_view_rendering,                      5182) \
	M(C, SpvExt_, NV_tensor_addressing,                          5183) \
	M(C, SpvExt_, NV_viewport_array2,                            5184) \
	M(C, SpvExt_, QCOM_cooperative_matrix_conversion,            5185) \
	M(C, SpvExt_, QCOM_image_processing,                         5186) \
	M(C, SpvExt_, QCOM_image_processing2,                        5187) \
	M(C, SpvExt_, QCOM_image_processing3,                        5188) \
	M(C, SpvExt_, QCOM_multiple_wait_queues,                     5189) \
	M(C, SpvExt_, QCOM_tile_shading,                             5190) \
	M(C, SpvExt_, VALVE_mixed_float_dot_product,                 5191)

#define GL_EMIT(C, Name, Enum, Num, Type) \
	C(Name, Num)
#define GL_EMIT_INDEXED3(C, Name, Enum, Num) \
	C(Name##_0, Num) \
	C(Name##_1, Num + 1) \
	C(Name##_2, Num + 2)
#define GL_EMIT_EXT(C, Prefix, Name, Num) \
	C(RHI_CONCAT(Prefix, Name), Num)
#define GL_EMIT_COMPRESSED(C, Name, Enum, Num) \
	C(Name, Num)
#define GL_EMIT_FMT_CAPS(C, Name, Target, Format, Num) \
	C(Name, Num)
#define GL_EMIT_GLOBAL(C, Prefix, Name, Field, Num) \
	C(RHI_CONCAT(Prefix, Name), Num)

#define GL_DEVICE_ANALYTICS_KEYS_ALL(C) \
	RHI_DEVICE_ANALYTICS_KEYS_GLOBALS  (GL_EMIT_GLOBAL,     C) \
	GL_DEVICE_ANALYTICS_KEYS           (GL_EMIT,            C) \
	GL_DEVICE_ANALYTICS_KEYS_INDEXED3  (GL_EMIT_INDEXED3,   C) \
	GL_DEVICE_ANALYTICS_KEYS_EXT       (GL_EMIT_EXT,        C) \
	GL_DEVICE_ANALYTICS_KEYS_COMPRESSED(GL_EMIT_COMPRESSED, C) \
	GL_DEVICE_ANALYTICS_KEYS_SPV_EXT   (GL_EMIT_EXT,        C) \
	GL_DEVICE_ANALYTICS_KEYS_FMT_CAPS  (GL_EMIT_FMT_CAPS,   C)

#define GL_ISSUE_ENUM(Name, Num) Name = (Num),
enum class EOpenGLDeviceAnalyticsKey : uint32
{
	GL_DEVICE_ANALYTICS_KEYS_ALL(GL_ISSUE_ENUM)
};
#undef GL_ISSUE_ENUM

#if !UE_BUILD_SHIPPING
#define GL_ISSUE_ENUM_VALUE(Name, Num) static_cast<uint32>(Num),
inline constexpr uint32 GOpenGLDeviceAnalyticsKeyValues[] =
{
	GL_DEVICE_ANALYTICS_KEYS_ALL(GL_ISSUE_ENUM_VALUE)
};
#undef GL_ISSUE_ENUM_VALUE
#endif

#undef GL_EMIT
#undef GL_EMIT_INDEXED3
#undef GL_EMIT_EXT
#undef GL_EMIT_COMPRESSED
#undef GL_EMIT_FMT_CAPS
#undef GL_EMIT_GLOBAL

}
