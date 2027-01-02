// The Wii U graphics chip ("Latte", a relative of AMD's R700): the numbers of its registers and commands that we use.
// From AMD's public R600/R700 register guides; which ones GX2 writes was learned from Cemu.
#pragma once
#include <cstdint>

namespace rocsu::gfx {

enum Register : uint32_t {
  VGT_PRIMITIVE_TYPE = 0x2256, SQ_CONFIG = 0x2300, PIXEL_BORDER_COLORS = 0x2900, VERTEX_BORDER_COLORS = 0x2980,  // red, green, blue, alpha for each sampler
  SQ_ESGS_RING_BASE = 0x2310, SQ_GSVS_RING_BASE = 0x2312, GEOMETRY_BORDER_COLORS = 0x2A00,
  DB_DEPTH_SIZE = 0xA000, DB_DEPTH_VIEW = 0xA001, DB_DEPTH_BASE = 0xA003, DB_DEPTH_INFO = 0xA004, DB_HTILE_DATA_BASE = 0xA005,
  DB_STENCIL_CLEAR = 0xA00A, DB_DEPTH_CLEAR = 0xA00B,
  CB_COLOR0_BASE = 0xA010, CB_COLOR0_SIZE = 0xA018, CB_COLOR0_VIEW = 0xA020, CB_COLOR0_INFO = 0xA028,
  // Ours: the chip only knows how long a line is, we also want the real width and height ((width-1) | (height-1) << 16),
  // and why we cannot draw on it, if we cannot: a part of a larger picture, or smoothed edges.
  // They travel in two registers that we have no other use for: the color mask, and a depth prefetch setting.
  OUR_COLOR0_EXTENT = 0xA040, OUR_DEPTH_EXTENT = 0xA00C,
  CB_TARGET_MASK = 0xA08E, CB_SHADER_MASK = 0xA08F,
  PA_SC_GENERIC_SCISSOR_TL = 0xA090, PA_SC_GENERIC_SCISSOR_BR = 0xA091,
  SQ_VTX_SEMANTIC_0 = 0xA0E0,
  VGT_MULTI_PRIM_IB_RESET_INDX = 0xA103, SX_ALPHA_TEST_CONTROL = 0xA104, CB_BLEND_RED = 0xA105,
  DB_STENCILREFMASK = 0xA10C, DB_STENCILREFMASK_BF = 0xA10D, SX_ALPHA_REF = 0xA10E,
  PA_CL_VPORT_XSCALE = 0xA10F,
  SPI_VS_OUT_ID_0 = 0xA185, SPI_PS_INPUT_CNTL_0 = 0xA191, SPI_VS_OUT_CONFIG = 0xA1B1, SPI_PS_IN_CONTROL_0 = 0xA1B3, SPI_PS_IN_CONTROL_1 = 0xA1B4, SPI_INPUT_Z = 0xA1B6,
  CB_BLEND0_CONTROL = 0xA1E0, CB_SHADER_CONTROL = 0xA1E8,
  DB_DEPTH_CONTROL = 0xA200, CB_COLOR_CONTROL = 0xA202, DB_SHADER_CONTROL = 0xA203, PA_CL_CLIP_CNTL = 0xA204, PA_SU_SC_MODE_CNTL = 0xA205,
  PA_CL_VTE_CNTL = 0xA206, PA_CL_VS_OUT_CNTL = 0xA207,
  SQ_PGM_START_PS = 0xA210, SQ_PGM_START_VS = 0xA216, SQ_PGM_START_FS = 0xA225, SQ_VTX_SEMANTIC_CLEAR = 0xA238,
  SQ_PGM_START_GS = 0xA21B, SQ_PGM_START_ES = 0xA220, SQ_GSVS_RING_ITEMSIZE = 0xA22B, SQ_GS_VERT_ITEMSIZE = 0xA232,
  PA_SU_POINT_SIZE = 0xA280, PA_SU_POINT_MINMAX = 0xA281, PA_SU_LINE_CNTL = 0xA282, VGT_HOS_CNTL = 0xA285, VGT_HOS_MAX_TESS_LEVEL = 0xA286, VGT_HOS_MIN_TESS_LEVEL = 0xA287,
  VGT_GS_MODE = 0xA290, VGT_GS_OUT_PRIM_TYPE = 0xA29B, VGT_PRIMITIVEID_EN = 0xA2A1, VGT_INSTANCE_STEP_RATE_0 = 0xA2A8,
  VGT_STRMOUT_EN = 0xA2AC, VGT_STRMOUT_BUFFER_SIZE_0 = 0xA2B4, VGT_STRMOUT_VTX_STRIDE_0 = 0xA2B5, VGT_STRMOUT_BUFFER_BASE_0 = 0xA2B6, VGT_STRMOUT_BUFFER_EN = 0xA2C8,  // four times each, 4 apart
  DB_RENDER_CONTROL = 0xA343,  // on the console it says what a special state does. For us: the number of that state, shifted by 24, or 0
  DB_ALPHA_TO_MASK = 0xA351,
  PA_SU_POLY_OFFSET_CLAMP = 0xA37F, PA_SU_POLY_OFFSET_FRONT_SCALE = 0xA380,
  PIXEL_CONSTANTS_START = 0xC000, VERTEX_CONSTANTS_START = 0xC400,  // 256 uniform registers with 4 parts each
  PIXEL_TEXTURES = 0xE000, VERTEX_TEXTURES = 0xE460, GEOMETRY_TEXTURES = 0xE930,  // 7 registers for each of 18 textures
  PIXEL_SAMPLERS = 0xF000, VERTEX_SAMPLERS = 0xF000 + 3 * 18, GEOMETRY_SAMPLERS = 0xF000 + 6 * 18,  // 3 registers for each of 18 ways of reading a texture
  PIXEL_BLOCKS = 0xE250, VERTEX_BLOCKS = 0xE7E0, GEOMETRY_BLOCKS = 0xECB0,  // 7 registers for each of 16 uniform blocks
  VERTEX_BUFFERS = 0xE8C0,  // the same for 16 buffers
  BASE_VERTEX = 0xF3C0,     // SQ_VTX_BASE_VTX_LOC
};

// Commands. The second group is ours: things that take the console many steps and us only one.
enum Command : uint32_t {
  DRAW_INDEX_2 = 0x27, CONTEXT_CONTROL = 0x28, INDEX_TYPE = 0x2A, DRAW_INDEX_AUTO = 0x2D, NUM_INSTANCES = 0x2F, STRMOUT_BUFFER_UPDATE = 0x34, INDIRECT_BUFFER = 0x32,
  LOAD_CONFIG_REG = 0x60, LOAD_CONTEXT_REG = 0x61, LOAD_ALU_CONST = 0x62, LOAD_LOOP_CONST = 0x64, LOAD_RESOURCE = 0x65, LOAD_SAMPLER = 0x66,
  SET_CONFIG_REG = 0x68, SET_CONTEXT_REG = 0x69, SET_ALU_CONST = 0x6A, SET_RESOURCE = 0x6D, SET_SAMPLER = 0x6E, SET_CTL_CONST = 0x6F,
  OUR_SWAP = 0xF0, OUR_COPY = 0xF1, OUR_FINISH = 0xF2, OUR_TOUCH = 0xF4, OUR_SHOW = 0xF3, OUR_CLEAR = 0xF5, OUR_COUNT = 0xF6, OUR_COUNTED = 0xF7, OUR_COUNTS = 0xF8, OUR_TIME = 0xF9,
};
constexpr uint32_t CONFIG_BASE = 0x2000, CONTEXT_BASE = 0xA000, ALU_BASE = 0xC000, RESOURCE_BASE = 0xE000, SAMPLER_BASE = 0xF000, LOOP_BASE = 0xF880, CTL_BASE = 0xF3C0;
constexpr uint32_t KEEPING_ON = 0x80000077, KEEPING_OFF = 0x80000000;  // for CONTEXT_CONTROL: write every changed register to the memory that it was loaded from
constexpr uint32_t PART = 1u << 14, SMOOTH = 1u << 15;  // in the numbers of a picture that we cannot draw on yet
constexpr uint32_t FILLER = 0x80000000;  // a command that does nothing

constexpr uint32_t header(uint32_t command, uint32_t words) { return 0xC0000000 | (words - 1) << 16 | command << 8; }

}  // namespace rocsu::gfx
