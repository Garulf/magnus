#include "core/effect.h"

#include <doctest/doctest.h>

#include <array>
#include <limits>

using namespace magnus;

namespace
{
	SceneVertex VertexFacing(Vec3 normal, std::uint32_t color)
	{
		SceneVertex vertex{};
		vertex.normal[0] = normal.x;
		vertex.normal[1] = normal.y;
		vertex.normal[2] = normal.z;
		vertex.texcoord[0] = 0.5f;
		vertex.texcoord[1] = 0.25f;
		vertex.color = color;
		return vertex;
	}

	SceneVertex Animate(const SceneVertex& rest, const EffectState& state, Vec3 eye)
	{
		SceneVertex out = rest;
		AnimateEffect({ &rest, 1 }, state, eye, { &out, 1 });
		return out;
	}
}

TEST_CASE("an effect at rest keeps its colours and texture position")
{
	const auto rest = VertexFacing({ 0, 0, 1 }, 0x80FF4020u);
	const auto now = Animate(rest, {}, { 0, 0, 10 });
	CHECK(now.color == rest.color);
	CHECK(now.texcoord[0] == rest.texcoord[0]);
	CHECK(now.texcoord[1] == rest.texcoord[1]);
}

TEST_CASE("tint and opacity multiply the vertex colour, scale and offset move the texture")
{
	const EffectState state{ .tint = { 0.5f, 1.0f, 0.0f }, .opacity = 0.5f, .textureOffset = { 0.1f, -0.5f }, .textureScale = { 2.0f, 1.0f } };
	const auto        now = Animate(VertexFacing({ 0, 0, 1 }, 0xC8C8C8C8u), state, { 0, 0, 10 });
	CHECK(now.color == 0x6464C800u);
	CHECK(now.texcoord[0] == doctest::Approx(1.1f));
	CHECK(now.texcoord[1] == doctest::Approx(-0.25f));
}

TEST_CASE("an effect with falloff fades where it is seen edge-on, from both sides alike")
{
	const EffectState state{ .falloff = Falloff{ 1.0f, 0.0f, 1.0f, 0.0f } };
	const auto        rest = VertexFacing({ 0, 0, 1 }, 0xFFFFFFFFu);
	CHECK((Animate(rest, state, { 0, 0, 10 }).color >> 24) == 255);
	CHECK((Animate(rest, state, { 0, 0, -10 }).color >> 24) == 255);
	CHECK((Animate(rest, state, { 10, 0, 0 }).color >> 24) == 0);
}

TEST_CASE("falloff runs smoothly between its two angles")
{
	const Falloff falloff{ 0.2f, 0.6f, 0.0f, 0.8f };
	CHECK(falloff.At(0.0f) == 0.0f);
	CHECK(falloff.At(0.4f) == doctest::Approx(0.4f));
	CHECK(falloff.At(1.0f) == doctest::Approx(0.8f));
	CHECK(Falloff{ 0.5f, 0.5f, 0.3f, 1.0f }.At(0.7f) == 0.3f);
}

TEST_CASE("a flicker keeps the intensity and changes only the tint")
{
	const SplitBrightness bright(3.9f);
	const SplitBrightness dim(2.1f);
	CHECK(bright.intensity == 4.0f);
	CHECK(dim.intensity == 4.0f);
	CHECK(dim.tint < bright.tint);
	CHECK(SplitBrightness(4.0f).tint == doctest::Approx(1.0f));
	CHECK(SplitBrightness(0.0f).tint == 0.0f);
	CHECK(SplitBrightness(std::numeric_limits<float>::quiet_NaN()).tint == 0.0f);
}

TEST_CASE("embers are lifted off the surface they lie on")
{
	SceneVertex vertices[]{ { .position = { 1, 2, 3 }, .normal = { 0, 0, 1 } }, { .position = { 0, 0, 0 }, .normal = { -1, 0, 0 } } };
	Lift(vertices, 0.5f);
	CHECK(vertices[0].position[2] == 3.5f);
	CHECK(vertices[0].position[0] == 1.0f);
	CHECK(vertices[1].position[0] == -0.5f);
	CHECK(IsHotSurface("GlowAddMesh"));
	CHECK_FALSE(IsHotSurface("Glow02:0"));
}

TEST_CASE("cards that only stand in for light are told from fire")
{
	CHECK(OnlyFakesLight("LightBeam01", "", false, false));
	CHECK(OnlyFakesLight("CloudDistant02:0", "", false, true));
	CHECK(OnlyFakesLight("Plane01", "textures\\effects\\FXMistLow01.dds", false, false));
	CHECK(OnlyFakesLight("Glow02:0", "textures\\effects\\round.dds", false, true));
	CHECK_FALSE(OnlyFakesLight("GlowAddMesh", "textures\\effects\\GlowSoft01.dds", true, true));
	CHECK_FALSE(OnlyFakesLight("glow", "textures\\effects\\embers.dds", false, false));
	CHECK_FALSE(OnlyFakesLight("Flames:0", "textures\\effects\\fxfiretile01.dds", true, true));
}

TEST_CASE("a palette shows how far an effect has dissolved, without the corners that are not there at all")
{
	const std::array<SceneVertex, 3> vertices{ VertexFacing({ 0, 0, 1 }, 0x80FFFFFFu), VertexFacing({ 0, 0, 1 }, 0x80FFFFFFu), VertexFacing({ 0, 0, 1 }, 0x00FFFFFFu) };
	CHECK(OpacityLineOf(vertices, {}) == 0.5f);
	CHECK(OpacityLineOf(vertices, { .falloff = Falloff{ 1.0f, 0.0f, 0.5f, 0.0f } }) == 0.25f);
	CHECK(OpacityLineOf(vertices, { .opacity = 0.0f }) == 0.25f);
	CHECK(OpacityLineOf({}, {}) == 1.0f);
}
