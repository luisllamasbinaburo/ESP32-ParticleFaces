// ESP32_ParticleFaces simulator
// Runs the real library code on a PC and records animated GIFs of the face.
// Used to generate the images of the README, and handy to design new presets without hardware.
//
//   face_sim [output_folder]

#include <cstdio>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <algorithm>
#include <functional>
#include <chrono>

#include "Face.h"
#include "SimCanvas.h"
#include "FakeSprites.h"
#include "GifWriter.h"

unsigned long g_simMillis = 1000;

static uint32_t Rgb565To888(uint16_t c)
{
	uint32_t r = (c >> 11) & 0x1F, g = (c >> 5) & 0x3F, b = c & 0x1F;
	return ((r * 255 / 31) << 16) | ((g * 255 / 63) << 8) | (b * 255 / 31);
}

// Records what a Face draws on a SimCanvas into a GIF. Frames are kept in RGB565 and, when
// the GIF is closed, reduced to the 256 most used colours (the particles use many more).
class Recorder
{
public:
	static const int FrameMs = 50; // 20 fps: particles change every frame, so GIFs grow fast

	// mono: show it as a monochrome OLED would (any non-zero colour is a lit pixel)
	Recorder(const std::string& path, Face& face, SimCanvas& canvas, int scale, bool mono = false)
		: _path(path), _face(face), _canvas(canvas), _scale(scale), _mono(mono) {}

	// Lets the face run on its own for some time, recording every frame
	void Run(unsigned long ms)
	{
		for (unsigned long t = 0; t < ms; t += FrameMs)
		{
			_face.Update();
			_frames.push_back(_canvas.Snapshot());
			if (_mono)
				for (auto& c : _frames.back()) c = c ? 0xFFFF : 0;
			SimAdvance(FrameMs);
		}
	}

	void Close()
	{
		// Most used colours first; black (the background) always gets index 0
		std::unordered_map<uint16_t, uint32_t> counts;
		for (auto& frame : _frames)
			for (uint16_t c : frame) counts[c]++;
		counts.erase(0);
		std::vector<std::pair<uint16_t, uint32_t>> sorted(counts.begin(), counts.end());
		std::sort(sorted.begin(), sorted.end(), [](auto& a, auto& b) { return a.second > b.second; });

		std::vector<uint16_t> palette565 = { 0 };
		for (auto& entry : sorted)
		{
			if (palette565.size() == 256) break;
			palette565.push_back(entry.first);
		}

		std::vector<uint32_t> palette;
		for (uint16_t c : palette565) palette.push_back(Rgb565To888(c));

		std::unordered_map<uint16_t, uint8_t> lookup;
		auto indexOf = [&](uint16_t c) -> uint8_t {
			auto it = lookup.find(c);
			if (it != lookup.end()) return it->second;
			// Nearest colour of the palette
			const int r = c >> 11, g = (c >> 5) & 0x3F, b = c & 0x1F;
			int best = 0, bestDistance = 1 << 30;
			for (size_t i = 0; i < palette565.size(); i++)
			{
				const uint16_t p = palette565[i];
				const int dr = r - (p >> 11), dg = g - ((p >> 5) & 0x3F), db = b - (p & 0x1F);
				const int distance = 4 * dr * dr + dg * dg + 4 * db * db;
				if (distance < bestDistance) { bestDistance = distance; best = (int)i; }
			}
			lookup[c] = (uint8_t)best;
			return (uint8_t)best;
		};

		GifWriter gif;
		if (!gif.Open(_path.c_str(), _canvas.Width, _canvas.Height, _scale, palette))
		{
			printf("Cannot write %s\n", _path.c_str());
			return;
		}
		std::vector<uint8_t> indices(_canvas.Pixels.size());
		for (auto& frame : _frames)
		{
			for (size_t i = 0; i < frame.size(); i++) indices[i] = indexOf(frame[i]);
			gif.AddFrame(indices, FrameMs / 10);
		}
		gif.Close();
		printf("Wrote %s (%d frames, %d colours used)\n", _path.c_str(), (int)_frames.size(), (int)counts.size() + 1);
	}

private:
	std::string _path;
	Face& _face;
	SimCanvas& _canvas;
	int _scale;
	bool _mono;
	std::vector<std::vector<uint16_t>> _frames;
};

static void Manual(Face& face)
{
	face.RandomBehavior = false;
	face.RandomLook = false;
	face.RandomBlink = false;
	face.GoToEmotion(eEmotions::Normal);
	face.Update();
	SimAdvance(1000);
	face.Update();
}

// One GIF per emotion: normal -> emotion (with a blink) -> normal, loops seamlessly
static void RecordEmotion(const std::string& folder, eEmotions emotion)
{
	SimCanvas canvas(160, 80);
	Face face(canvas, 160, 80, 40);
	Manual(face);

	std::string name = GetEmotionName(emotion);
	for (auto& ch : name) ch = (char)tolower(ch);
	Recorder rec(folder + "/emotion_" + name + ".gif", face, canvas, 2);

	rec.Run(500);
	face.GoToEmotion(emotion);
	rec.Run(1400);
	face.DoBlink();
	rec.Run(1100);
	face.GoToEmotion(eEmotions::Normal);
	rec.Run(700);
	rec.Close();
}

// The hero animation of the README
static void RecordDemo(const std::string& folder, int width, int height, int eyeSize, int scale,
	const uint16_t* palette, bool mono, const char* file)
{
	SimCanvas canvas(width, height);
	Face face(canvas, width, height, eyeSize);
	face.SetPalette(palette);
	if (mono)
	{
		// Monochrome OLED: no halo, and more particles, as there are no colours to fill the shape
		face.Particles.Glow = false;
		face.Particles.Density = 0.5f;
	}
	Manual(face);

	Recorder rec(folder + "/" + file, face, canvas, scale, mono);

	struct Step { std::function<void()> action; unsigned long ms; };
	std::vector<Step> script = {
		{ [&] {}, 600 },
		{ [&] { face.DoBlink(); }, 500 },
		{ [&] { face.LookAt(-0.8f, 0.3f); }, 700 },
		{ [&] { face.LookAt(0.8f, 0.3f); }, 700 },
		{ [&] { face.LookFront(); }, 300 },
		{ [&] { face.GoToEmotion(eEmotions::Happy); }, 1200 },
		{ [&] { face.GoToEmotion(eEmotions::Glee); }, 1000 },
		{ [&] { face.GoToEmotion(eEmotions::Surprised); }, 900 },
		{ [&] { face.GoToEmotion(eEmotions::Suspicious); face.LookAt(-0.6f, 0); }, 1200 },
		{ [&] { face.LookAt(0.6f, 0); }, 900 },
		{ [&] { face.LookFront(); face.GoToEmotion(eEmotions::Angry); }, 1200 },
		{ [&] { face.GoToEmotion(eEmotions::Furious); }, 900 },
		{ [&] { face.GoToEmotion(eEmotions::Sad); face.LookAt(0, -0.6f); }, 1400 },
		{ [&] { face.GoToEmotion(eEmotions::Worried); face.LookFront(); }, 1100 },
		{ [&] { face.GoToEmotion(eEmotions::Sleepy); face.LookAt(0, -0.3f); }, 1400 },
		{ [&] { face.GoToEmotion(eEmotions::Awe); face.LookFront(); }, 1100 },
		{ [&] { face.GoToEmotion(eEmotions::Normal); }, 500 },
		{ [&] { face.DoBlink(); }, 600 },
	};

	for (auto& step : script)
	{
		step.action();
		rec.Run(step.ms);
	}
	rec.Close();
}

// Same short clip with every palette
static void RecordPalette(const std::string& folder, const char* name, const uint16_t* palette)
{
	SimCanvas canvas(160, 80);
	Face face(canvas, 160, 80, 40);
	face.SetPalette(palette);
	Manual(face);

	Recorder rec(folder + "/palette_" + name + ".gif", face, canvas, 2);
	rec.Run(700);
	face.GoToEmotion(eEmotions::Happy);
	rec.Run(1300);
	face.DoBlink();
	rec.Run(600);
	face.GoToEmotion(eEmotions::Normal);
	rec.Run(700);
	rec.Close();
}

// Same clip with different particle settings, to compare looks
static void RecordVariant(const std::string& folder, const char* name, std::function<void(FaceParticles&)> configure)
{
	SimCanvas canvas(240, 135);
	Face face(canvas, 240, 135, 60);
	configure(face.Particles);
	Manual(face);

	Recorder rec(folder + "/variant_" + name + ".gif", face, canvas, 2);
	rec.Run(800);
	face.LookAt(-0.8f, 0.2f);
	rec.Run(700);
	face.LookFront();
	face.GoToEmotion(eEmotions::Happy);
	rec.Run(1200);
	face.DoBlink();
	rec.Run(700);
	face.GoToEmotion(eEmotions::Angry);
	rec.Run(1200);
	face.GoToEmotion(eEmotions::Normal);
	rec.Run(800);
	rec.Close();
}

static void RecordVariants(const std::string& folder)
{
	RecordVariant(folder, "a_current", [](FaceParticles& p) { p.Trails = false; });
	RecordVariant(folder, "b_trails", [](FaceParticles& p) { p.Trails = true; });
	RecordVariant(folder, "c_bokeh", [](FaceParticles& p) { p.Size = 2; p.Density = 0.16f; p.SparkEvery = 4; });
	RecordVariant(folder, "d_stardust", [](FaceParticles& p) { p.Density = 0.6f; p.SparkEvery = 12; p.Jitter = 0.1f; p.Glow = false; });
	RecordVariant(folder, "e_crackle", [](FaceParticles& p) { p.Jitter = 0.5f; p.MinLife = 10; p.MaxLife = 30; p.SparkEvery = 3; });
	RecordVariant(folder, "f_floaty", [](FaceParticles& p) { p.Stiffness = 0.06f; p.Damping = 0.86f; p.MinLife = 50; p.MaxLife = 120; });
}

// Cost of the particles: draw calls per frame and time of each part (PC time, only useful as a ratio)
static void Bench(const char* name, std::function<void(FaceParticles&)> configure)
{
	SimCanvas canvas(240, 135);
	Face face(canvas, 240, 135, 60);
	configure(face.Particles);
	for (int e = 0; e < EMOTIONS_COUNT; e++) face.Behavior.SetEmotion((eEmotions)e, 1.0f);
	face.Update();

	using clock = std::chrono::high_resolution_clock;
	const int frames = 3000;
	long maxCalls = 0;
	double updateUs = 0, drawUs = 0;
	for (int i = 0; i < frames; i++)
	{
		SimAdvance(33); // ~30 fps: 2 physics steps per frame
		const long before = canvas.PixelCalls;
		face.Update();
		const long calls = canvas.PixelCalls - before;
		if (calls > maxCalls) maxCalls = calls;

		// Time the two halves separately on the same state
		auto t0 = clock::now();
		face.Particles.Update(millis() + 33);
		auto t1 = clock::now();
		face.Particles.Draw(canvas);
		auto t2 = clock::now();
		updateUs += std::chrono::duration<double, std::micro>(t1 - t0).count();
		drawUs += std::chrono::duration<double, std::micro>(t2 - t1).count();
		SimAdvance(0);
	}
	printf("%-10s particles %4d | draw calls/frame avg %5ld max %5ld | PC us/frame: physics %6.1f draw %6.1f\n",
		name, face.Particles.Count, canvas.PixelCalls / (frames + 1), maxCalls, updateUs / frames, drawUs / frames);
}

// The three ways of drawing particles (drawPixel, direct buffer, direct buffer with swapped
// bytes) must give exactly the same frames
static bool DirectDrawTest()
{
	std::vector<std::vector<uint16_t>> reference;
	const char* names[3] = { "drawPixel", "direct", "direct swapped" };
	bool ok = true;
	for (int mode = 0; mode < 3; mode++)
	{
		srand(7);
		g_simMillis = 1000;
		SimCanvas canvas(240, 135);
		canvas.Direct = mode > 0;
		canvas.SwapBytes = mode == 2;
		Face face(canvas, 240, 135, 60);
		face.Particles.Size = 2; // also exercises the 2x2 rectangles
		face.Particles.DirectDraw = mode > 0;
		for (int e = 0; e < EMOTIONS_COUNT; e++) face.Behavior.SetEmotion((eEmotions)e, 1.0f);

		long differences = 0;
		for (int i = 0; i < 1500; i++)
		{
			face.Update();
			SimAdvance(33);
			if (mode == 0) { reference.push_back(canvas.Snapshot()); continue; }
			const std::vector<uint16_t> frame = canvas.Snapshot();
			long before = differences;
			for (size_t k = 0; k < frame.size(); k++) differences += frame[k] != reference[i][k];
			if (before == 0 && differences > 0) printf("  first difference at frame %d (emotion %d)\n", i, (int)face.Behavior.CurrentEmotion);
		}
		if (mode > 0)
		{
			printf("Direct draw test (%s): %ld different pixels in 1500 frames\n", names[mode], differences);
			ok = ok && differences == 0;
		}
	}
	g_simMillis = 1000;
	return ok;
}

// TFTSpriteCanvas with each kind of sprite: writing directly into its memory must leave
// exactly the same bytes as the library's own drawPixel would
template <class TSprite>
static bool SpriteAdapterTest(const char* name, bool expectDirect)
{
	std::vector<uint16_t> memory[2];
	bool usedDirect = false;
	for (int direct = 0; direct < 2; direct++)
	{
		srand(7);
		g_simMillis = 1000;
		TSprite sprite(160, 80);
		TFTSpriteCanvas<TSprite> canvas(sprite);
		Face face(canvas, 160, 80, 40);
		face.Particles.DirectDraw = direct == 1;
		face.GoToEmotion(eEmotions::Happy);
		for (int i = 0; i < 300; i++) { face.Update(); SimAdvance(33); }
		memory[direct] = sprite.Mem;

		int16_t w, h; bool swap;
		if (direct) usedDirect = canvas.frameBuffer(w, h, swap) != nullptr;
	}
	long differences = 0;
	for (size_t k = 0; k < memory[0].size(); k++) differences += memory[0][k] != memory[1][k];
	printf("Sprite adapter test (%s): direct access %s, %ld different pixels\n", name, usedDirect ? "yes" : "no", differences);
	g_simMillis = 1000;
	return differences == 0 && usedDirect == expectDirect;
}

// Let the automatic behaviour run for a long (simulated) time as a smoke test
static bool StressTest(FaceStyle style)
{
	SimCanvas canvas(128, 64);
	Face face(canvas, 128, 64, 40);
	face.Style = style;
	for (int e = 0; e < EMOTIONS_COUNT; e++) face.Behavior.SetEmotion((eEmotions)e, 1.0f);

	int counts[EMOTIONS_COUNT] = {};
	for (int i = 0; i < 20000; i++)
	{
		face.Update();
		SimAdvance(30);
		counts[face.Behavior.CurrentEmotion]++;
	}
	int used = 0;
	for (int e = 0; e < EMOTIONS_COUNT; e++) if (counts[e] > 0) used++;
	printf("Stress test (%s): %d frames drawn, %d/%d emotions shown\n",
		style == FaceStyle::Particles ? "particles" : "solid", canvas.Frames, used, (int)EMOTIONS_COUNT);
	return used == EMOTIONS_COUNT && face.Style == style;
}

int main(int argc, char** argv)
{
	std::string folder = argc > 1 ? argv[1] : ".";
	const std::string only = argc > 2 ? argv[2] : "";
	srand(42);

	if (!SpriteAdapterTest<FakeLgfxSprite>("M5Canvas / LGFX_Sprite", true)
		|| !SpriteAdapterTest<FakeTftSprite>("TFT_eSprite", true)
		|| !SpriteAdapterTest<FakeOpaqueSprite>("no buffer", false))
	{
		printf("Sprite adapter test FAILED\n");
		return 1;
	}
	if (!DirectDrawTest()) { printf("Direct draw test FAILED\n"); return 1; }
	if (!StressTest(FaceStyle::Particles) || !StressTest(FaceStyle::Solid)) { printf("Stress test FAILED\n"); return 1; }

	if (only == "bench")
	{
		Bench("A no trail", [](FaceParticles& p) { p.Trails = false; });
		Bench("B trails", [](FaceParticles& p) { p.Trails = true; });
		Bench("no glow", [](FaceParticles& p) { p.Trails = false; p.Glow = false; });
		Bench("C bokeh", [](FaceParticles& p) { p.Size = 2; p.Density = 0.16f; p.SparkEvery = 4; });
		return 0;
	}
	if (only == "variants") { RecordVariants(folder); return 0; }

	RecordDemo(folder, 240, 135, 60, 2, FacePalettes::Plasma, false, "demo.gif");
	if (only == "demo") return 0;
	RecordDemo(folder, 128, 64, 40, 3, FacePalettes::Plasma, true, "demo_oled.gif");

	RecordPalette(folder, "plasma", FacePalettes::Plasma);
	RecordPalette(folder, "spring", FacePalettes::Spring);
	RecordPalette(folder, "fire", FacePalettes::Fire);
	RecordPalette(folder, "aurora", FacePalettes::Aurora);
	RecordPalette(folder, "candy", FacePalettes::Candy);

	for (int e = 0; e < EMOTIONS_COUNT; e++) RecordEmotion(folder, (eEmotions)e);

	return 0;
}
