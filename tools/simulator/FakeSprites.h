// Stand-ins for TFT_eSprite and M5Canvas / LGFX_Sprite with the same names and byte order
// (16 bit colours stored with their bytes swapped), to test canvas/TFTSpriteCanvas.h on a PC.
#ifndef SIM_FAKESPRITES_h
#define SIM_FAKESPRITES_h

#include <vector>
#include <type_traits>
#include <utility>
#include "canvas/TFTSpriteCanvas.h"

template <class TDepth>
class FakeSpriteBase
{
public:
	FakeSpriteBase(int w, int h) : W(w), H(h), Mem(w * h, 0) {}
	int W, H;
	std::vector<uint16_t> Mem;
	uint8_t Rotation = 0;

	int width() const { return W; }
	int height() const { return H; }
	TDepth getColorDepth() const { return (TDepth)16; }
	uint8_t getRotation() const { return Rotation; }

	// Like the real libraries: clipped, and stored with the bytes swapped
	void drawPixel(int32_t x, int32_t y, uint32_t color)
	{
		if (x < 0 || y < 0 || x >= W || y >= H) return;
		Mem[y * W + x] = (uint16_t)(((color >> 8) | (color << 8)) & 0xFFFF);
	}
	void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color)
	{
		for (int32_t j = y; j < y + h; j++)
			for (int32_t i = x; i < x + w; i++) drawPixel(i, j, color);
	}
	void fillTriangle(int32_t, int32_t, int32_t, int32_t, int32_t, int32_t, uint32_t) {}
	void fillSprite(uint32_t color) { fillRect(0, 0, W, H, color); }
	void pushSprite(int32_t, int32_t) {}
};

// LovyanGFX: getBuffer() and an enum colour depth
enum fake_color_depth_t { fake_rgb565_2Byte = 16 };
class FakeLgfxSprite : public FakeSpriteBase<fake_color_depth_t>
{
public:
	using FakeSpriteBase::FakeSpriteBase;
	void* getBuffer() const { return (void*)Mem.data(); }
};

// TFT_eSPI: getPointer() and an int8_t colour depth
class FakeTftSprite : public FakeSpriteBase<int8_t>
{
public:
	using FakeSpriteBase::FakeSpriteBase;
	void* getPointer() { return Mem.data(); }
};

// A library without access to its memory: must fall back to drawPixel
class FakeOpaqueSprite : public FakeSpriteBase<int8_t>
{
public:
	using FakeSpriteBase::FakeSpriteBase;
};

static_assert(std::is_same<decltype(FaceCanvasDetail::spriteBuffer(std::declval<FakeLgfxSprite&>(), 0)), void*>::value, "LGFX buffer not found");
static_assert(std::is_same<decltype(FaceCanvasDetail::spriteBuffer(std::declval<FakeTftSprite&>(), 0)), void*>::value, "TFT_eSPI buffer not found");
static_assert(std::is_same<decltype(FaceCanvasDetail::spriteBuffer(std::declval<FakeOpaqueSprite&>(), 0)), decltype(nullptr)>::value, "Fallback broken");

#endif
