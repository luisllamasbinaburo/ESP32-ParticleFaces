/***************************************************
Copyright (c) 2020-2026 Luis Llamas
(www.luisllamas.es)

This program is free software: you can redistribute it and/or modify it under the terms of the GNU Affero General Public License as published by
the Free Software Foundation, either version 3 of the License, or (at your option) any later version.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU Affero General Public License for more details.

You should have received a copy of the GNU Affero General Public License along with this program.  If not, see <http://www.gnu.org/licenses
****************************************************/

#include "FaceParticles.h"

// ---------------------------------------------------------------- MaskCanvas

MaskCanvas::~MaskCanvas()
{
	delete[] _bits;
}

bool MaskCanvas::Begin(int16_t width, int16_t height)
{
	delete[] _bits;
	Width = width;
	Height = height;
	_bits = new uint8_t[((int32_t)width * height + 7) / 8];
	if (_bits == nullptr) return false;
	clear(0);
	return true;
}

void MaskCanvas::BeginRegion(uint8_t index)
{
	_region = index;
	_regions[index] = { Width, Height, -1, -1 };
}

void MaskCanvas::clear(uint16_t color)
{
	memset(_bits, color ? 0xFF : 0x00, ((int32_t)Width * Height + 7) / 8);
}

void MaskCanvas::fillRect(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
{
	if (!clipRect(x, y, w, h, Width, Height)) return;
	for (int16_t j = y; j < y + h; j++) HLine(x, j, w, color != 0);
}

// Same scan line algorithm as TFT_eSPI / Adafruit_GFX, so the shapes match the solid eyes
void MaskCanvas::fillTriangle(int16_t x0, int16_t y0, int16_t x1, int16_t y1, int16_t x2, int16_t y2, uint16_t color)
{
	const bool on = color != 0;
	int32_t a, b, y, last;
	int16_t t;
	if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
	if (y1 > y2) { t = y2; y2 = y1; y1 = t; t = x2; x2 = x1; x1 = t; }
	if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }

	if (y0 == y2)
	{
		a = b = x0;
		if (x1 < a) a = x1; else if (x1 > b) b = x1;
		if (x2 < a) a = x2; else if (x2 > b) b = x2;
		HLine(a, y0, b - a + 1, on);
		return;
	}

	const int32_t dx01 = x1 - x0, dy01 = y1 - y0, dx02 = x2 - x0, dy02 = y2 - y0, dx12 = x2 - x1, dy12 = y2 - y1;
	int32_t sa = 0, sb = 0;

	last = (y1 == y2) ? y1 : y1 - 1;
	for (y = y0; y <= last; y++)
	{
		a = x0 + sa / dy01;
		b = x0 + sb / dy02;
		sa += dx01;
		sb += dx02;
		if (a > b) { t = a; a = b; b = t; }
		HLine(a, y, b - a + 1, on);
	}

	sa = dx12 * (y - y1);
	sb = dx02 * (y - y0);
	for (; y <= y2; y++)
	{
		a = x1 + sa / dy12;
		b = x0 + sb / dy02;
		sa += dx12;
		sb += dx02;
		if (a > b) { t = a; a = b; b = t; }
		HLine(a, y, b - a + 1, on);
	}
}

void MaskCanvas::HLine(int32_t x, int32_t y, int32_t w, bool on)
{
	if (y < 0 || y >= Height) return;
	if (x < 0) { w += x; x = 0; }
	if (x + w > Width) w = Width - x;
	if (w <= 0) return;

	if (on)
	{
		Region& r = _regions[_region];
		if (x < r.X0) r.X0 = x;
		if (x + w - 1 > r.X1) r.X1 = x + w - 1;
		if (y < r.Y0) r.Y0 = y;
		if (y > r.Y1) r.Y1 = y;
	}

	int32_t i = y * Width + x;
	const int32_t end = i + w;
	// Bit by bit up to a byte boundary, then whole bytes
	while (i < end && (i & 7)) { if (on) _bits[i >> 3] |= 1 << (i & 7); else _bits[i >> 3] &= ~(1 << (i & 7)); i++; }
	while (i + 8 <= end) { _bits[i >> 3] = on ? 0xFF : 0x00; i += 8; }
	while (i < end) { if (on) _bits[i >> 3] |= 1 << (i & 7); else _bits[i >> 3] &= ~(1 << (i & 7)); i++; }
}

// ---------------------------------------------------------------- FaceParticles

namespace
{
	// Where the particles are drawn: straight into the frame buffer when the canvas
	// offers one, through drawPixel / fillRect otherwise
	struct PixelTarget
	{
		FaceCanvas& Canvas;
		uint16_t* Buffer;
		int16_t Width, Height;
		bool Swap;

		void Plot(int16_t x, int16_t y, uint16_t color)
		{
			if (!Buffer) { Canvas.drawPixel(x, y, color); return; }
			// Negative values become huge when cast to unsigned: one comparison per axis
			if ((uint16_t)x >= (uint16_t)Width || (uint16_t)y >= (uint16_t)Height) return;
			Buffer[(int32_t)y * Width + x] = Swap ? (uint16_t)((color >> 8) | (color << 8)) : color;
		}

		// Only for the tiny rectangles of halos and big particles
		void Fill(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t color)
		{
			if (!Buffer) { Canvas.fillRect(x, y, w, h, color); return; }
			for (int16_t j = 0; j < h; j++)
				for (int16_t i = 0; i < w; i++) Plot(x + i, y + j, color);
		}
	};
}

FaceParticles::~FaceParticles()
{
	delete[] _particles;
}

bool FaceParticles::Begin(int16_t width, int16_t height, uint16_t eyeSize)
{
	if (!Mask.Begin(width, height)) return false;

	if (Count == 0)
	{
		// Two eyes of roughly eyeSize x eyeSize
		const float automatic = Density * 2.0f * eyeSize * eyeSize;
		Count = automatic < 60 ? 60 : (automatic > 3000 ? 3000 : (uint16_t)automatic);
	}

	delete[] _particles;
	_particles = new Particle[Count];
	if (_particles == nullptr) { _allocated = 0; return false; }
	memset(_particles, 0, sizeof(Particle) * Count);
	_allocated = Count;
	_started = false;
	return true;
}

void FaceParticles::Update(unsigned long nowMs)
{
	if (!_particles) return;

	if (!_started)
	{
		// Wait until both eyes have a shape (before the first emotion they are empty)
		if (Mask.GetRegion(0).IsEmpty() || Mask.GetRegion(1).IsEmpty()) return;

		// First frame: everybody is born at once, at a random point of its life so they don't blink in sync
		for (uint16_t i = 0; i < _allocated; i++)
		{
			Particle& p = _particles[i];
			p.Eye = i & 1;
			Respawn(p);
			p.Life = 1 + Random(p.TotalLife);
		}
		_lastMs = nowMs;
		_started = true;
		return;
	}

	uint32_t steps = (nowMs - _lastMs) / StepMs;
	if (steps == 0) return;
	if (steps > 6)
	{
		// Too late (the sketch was busy): skip ahead instead of trying to catch up
		steps = 6;
		_lastMs = nowMs;
	}
	else
	{
		_lastMs += steps * StepMs;
	}

	_kick = Jitter / 32767.5f;
	while (steps--)
		for (uint16_t i = 0; i < _allocated; i++) Step(_particles[i]);
}

void FaceParticles::Step(Particle& p)
{
	// The eye changed and the home is not inside it anymore: find a new one nearby
	if (!Mask.Get(p.HomeX, p.HomeY)) FindHome(p, 4);

	if (p.Life <= 1) { Respawn(p); return; }
	p.Life--;

	// One random number gives both kicks (16 bits each)
	const uint32_t r = Random();
	p.VX = p.VX * Damping + (p.HomeX - p.X) * Stiffness + ((int32_t)(r & 0xFFFF) - 32768) * _kick;
	p.VY = p.VY * Damping + (p.HomeY - p.Y) * Stiffness + ((int32_t)(r >> 16) - 32768) * _kick;
	p.X += p.VX;
	p.Y += p.VY;
}

// Born again at a random point of its eye
void FaceParticles::Respawn(Particle& p)
{
	// A dead particle is invisible, so it can be reborn right at its new home.
	// Some are born on the outline, so the shape of the eye reads clearly
	FindHome(p, 1, Random(100) < EdgePercent);
	p.X = p.HomeX;
	p.Y = p.HomeY;
	p.VX = 0;
	p.VY = 0;

	const uint8_t lo = MinLife < 4 ? 4 : MinLife;
	const uint8_t hi = MaxLife > lo ? MaxLife : lo + 1;
	p.TotalLife = lo + Random(hi - lo);
	p.Life = p.TotalLife;
	// Most particles are calm embers, one in SparkEvery is a bright spark
	p.Tone = (Random(SparkEvery) == 0) ? 36 + Random(20) : Random(24);
}

// Picks random points of the eye until "candidates" are inside the shape, and keeps
// the one closest to the particle. More candidates = shorter (more natural) flights.
// onEdge: only points of the outline count (if none is found, any point inside will do)
bool FaceParticles::FindHome(Particle& p, uint8_t candidates, bool onEdge)
{
	const MaskCanvas::Region& r = Mask.GetRegion(p.Eye);
	if (r.IsEmpty()) return false;

	const int32_t w = r.X1 - r.X0 + 1;
	const int32_t h = r.Y1 - r.Y0 + 1;

	bool found = false;
	float bestDistance = 0;
	uint8_t hits = 0;
	int16_t insideX = -1, insideY = -1;
	for (uint8_t tries = 0; tries < (onEdge ? 40 : 24) && hits < candidates; tries++)
	{
		const int16_t x = r.X0 + Random(w);
		const int16_t y = r.Y0 + Random(h);
		if (!Mask.Get(x, y)) continue;
		if (onEdge && Mask.Get(x - 1, y) && Mask.Get(x + 1, y) && Mask.Get(x, y - 1) && Mask.Get(x, y + 1))
		{
			insideX = x;
			insideY = y;
			continue;
		}
		hits++;

		const float dx = x - p.X, dy = y - p.Y;
		const float distance = dx * dx + dy * dy;
		if (!found || distance < bestDistance)
		{
			found = true;
			bestDistance = distance;
			p.HomeX = x;
			p.HomeY = y;
		}
	}
	if (!found && insideX >= 0)
	{
		p.HomeX = insideX;
		p.HomeY = insideY;
		found = true;
	}
	return found;
}

// brightness: 0-256
uint16_t FaceParticles::ColorOf(const Particle& p, uint16_t& brightness) const
{
	// Quick fade in, long glow, fade out at the end of its life
	const int32_t age = p.TotalLife - p.Life;
	int32_t b = age * 256 / 4;
	const int32_t fadeOut = (int32_t)p.Life * 256 * 3 / p.TotalLife;
	if (fadeOut < b) b = fadeOut;
	if (b > 256) b = 256;
	brightness = (uint16_t)b;

	// Calm particles: lower half of the palette, by tone and brightness. Fast ones climb up
	const float speed = fabsf(p.VX) + fabsf(p.VY);
	int32_t index = p.Tone + (b * 8 >> 8) + (int32_t)(speed * SpeedToColor);
	if (p.Tone < 36)
	{
		// Calm embers are dimmer, so the sparks stand out
		brightness = (uint16_t)(b * (150 + p.Tone * 4) >> 8);
	}
	else if (((p.Life + p.Tone) & 7) < 2)
	{
		// Sparks flicker
		brightness = (uint16_t)(b >> 2);
	}
	if (index > 63) index = 63;
	return Palette[index];
}

void FaceParticles::Draw(FaceCanvas& canvas)
{
	if (!_particles || !_started) return; // nothing is born until the eyes have a shape

	PixelTarget target{ canvas, nullptr, 0, 0, false };
	if (DirectDraw) target.Buffer = canvas.frameBuffer(target.Width, target.Height, target.Swap);

	// Pass 1: work out the colour of every particle once, and draw what goes behind
	// the particles (trails and halos), so they never cover one
	for (uint16_t i = 0; i < _allocated; i++)
	{
		Particle& p = _particles[i];
		uint16_t brightness;
		const uint16_t color = ColorOf(p, brightness);

		// Too dim: skipped (on a monochrome screen it would just be "on")
		p.DrawFlags = brightness < 40 ? 0 : DRAW_VISIBLE;
		if (!p.DrawFlags) continue;
		p.DrawColor = Dim(color, brightness);
		// Big particles: only the bright ones get 2x2, so there is still a mix of sizes
		if (Size > 1 && brightness >= 160) p.DrawFlags |= DRAW_BIG;

		const int16_t x = (int16_t)(p.X + 0.5f), y = (int16_t)(p.Y + 0.5f);

		// Two fading dots behind particles that fly somewhere
		if (Trails && brightness >= 100 && fabsf(p.VX) + fabsf(p.VY) >= 0.8f)
		{
			target.Plot((int16_t)(p.X - p.VX + 0.5f), (int16_t)(p.Y - p.VY + 0.5f), Dim(color, brightness >> 1));
			target.Plot((int16_t)(p.X - 2 * p.VX + 0.5f), (int16_t)(p.Y - 2 * p.VY + 0.5f), Dim(color, brightness >> 2));
		}

		// A dim cross around the bright sparks
		if (Glow && p.Tone >= 36 && brightness >= 180)
		{
			const uint16_t halo = Dim(color, 110);
			const int16_t s = (p.DrawFlags & DRAW_BIG) ? 2 : 1;
			target.Fill(x - 1, y, s + 2, s, halo);
			target.Fill(x, y - 1, s, s + 2, halo);
		}
	}

	// Pass 2: the particles themselves
	for (uint16_t i = 0; i < _allocated; i++)
	{
		const Particle& p = _particles[i];
		if (!p.DrawFlags) continue;
		const int16_t x = (int16_t)(p.X + 0.5f), y = (int16_t)(p.Y + 0.5f);
		if (p.DrawFlags & DRAW_BIG) target.Fill(x, y, 2, 2, p.DrawColor);
		else target.Plot(x, y, p.DrawColor);
	}
}

uint16_t FaceParticles::Dim(uint16_t color, uint16_t brightness)
{
	if (brightness >= 256) return color;
	const uint16_t r = ((color >> 11) * brightness) >> 8;
	const uint16_t g = (((color >> 5) & 0x3F) * brightness) >> 8;
	const uint16_t b = ((color & 0x1F) * brightness) >> 8;
	return (r << 11) | (g << 5) | b;
}

// xorshift32: small, fast and deterministic (the simulator always produces the same images)
uint32_t FaceParticles::Random()
{
	_rng ^= _rng << 13;
	_rng ^= _rng >> 17;
	_rng ^= _rng << 5;
	return _rng;
}
