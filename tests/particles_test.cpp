#include "core/particles.h"

#include <doctest/doctest.h>

#include <limits>
#include <numbers>

using namespace magnus;

namespace
{
	// Looking north from the south.
	constexpr ViewAxes kNorth{ { 0, 1, 0 }, { 0, 0, 1 }, { 1, 0, 0 } };

	std::vector<ParticleVertex> Quad(const Particle& particle, const ParticleStyle& style = {})
	{
		std::vector<ParticleVertex> out;
		AppendParticles({ &particle, 1 }, style, kNorth, out);
		return out;
	}

	void CheckAt(const ParticleVertex& vertex, Vec3 place)
	{
		CHECK(vertex.position[0] == doctest::Approx(place.x));
		CHECK(vertex.position[1] == doctest::Approx(place.y));
		CHECK(vertex.position[2] == doctest::Approx(place.z));
	}
}

TEST_CASE("a particle is a quad that faces the viewer, with its picture upright")
{
	const auto quad = Quad({ .position = { 10, 20, 30 }, .halfSize = 2 });
	REQUIRE(quad.size() == 4);
	CheckAt(quad[0], { 8, 20, 28 });
	CheckAt(quad[2], { 12, 20, 32 });
	CHECK(quad[0].texcoord[0] == 0.0f);
	CHECK(quad[0].texcoord[1] == 1.0f);
	CHECK(quad[2].texcoord[0] == 1.0f);
	CHECK(quad[2].texcoord[1] == 0.0f);
}

TEST_CASE("a spin turns the quad about the line of sight")
{
	const auto quad = Quad({ .halfSize = 1, .angle = std::numbers::pi_v<float> / 2 });
	CheckAt(quad[0], { 1, 0, -1 });
}

TEST_CASE("faint, empty and broken particles are left out")
{
	CHECK(Quad({ .color = { 1, 1, 1, 0.05f } }).empty());
	CHECK(Quad({ .halfSize = 0 }).empty());
	CHECK(Quad({ .halfSize = std::numeric_limits<float>::quiet_NaN() }).empty());
	CHECK(Quad({ .position = { std::numeric_limits<float>::infinity(), 0, 0 } }).empty());
}

TEST_CASE("colours multiply with the effect's own")
{
	CHECK(Quad({ .color = { 1, 0.5f, 1, 0.5f } }, { .tint = { 1, 1, 0, 1 } })[0].color == 0x80FF8000u);
}

TEST_CASE("a sheet plays over the particle's life unless the particle names its frame")
{
	const SheetFrame    sheet[]{ { 0, 0.5f, 0, 1 }, { 0.5f, 0.5f, 0, 1 } };
	const ParticleStyle style{ .frames = sheet };
	CHECK(Quad({ .age = 0.4f }, style)[0].texcoord[0] == 0.0f);
	CHECK(Quad({ .age = 0.6f }, style)[0].texcoord[0] == 0.5f);
	CHECK(Quad({ .age = 5.0f }, style)[0].texcoord[0] == 0.5f);
	CHECK(Quad({ .age = 0.6f, .frame = 0 }, style)[0].texcoord[0] == 0.0f);
}

TEST_CASE("sparks lie along their flight and stretch with speed")
{
	const ParticleStyle style{ .alongVelocity = true, .stretch = SpeedStretch{ 0, 10, 0.25f } };
	const auto          quad = Quad({ .velocity = { 10, 0, 0 }, .halfSize = 4 }, style);
	CheckAt(quad[2], { 4, 0, -1 });
}

TEST_CASE("the red of a particle picks its band of a palette sheet, which has the colour")
{
	const ParticleStyle style{ .paletteBands = 4, .colorFromPalette = true };
	const auto          quad = Quad({ .color = { 0.6f, 0, 0, 1 } }, style);
	CHECK(quad[0].color == 0xFFFFFFFFu);
	CHECK(quad[2].texcoord[1] >= 0.5f);
	CHECK(quad[0].texcoord[1] <= 0.75f);
	CHECK(Quad({ .color = { 1, 0, 0, 1 } }, style)[0].texcoord[1] <= 1.0f);
}

TEST_CASE("a particle that dissolves by a palette picks its band by opacity, which the band already holds")
{
	const ParticleStyle style{ .paletteBands = 4, .bandsByOpacity = true };
	const auto          quad = Quad({ .color = { 1, 0, 0, 0.3f } }, style);
	CHECK(quad[0].color == 0xFFFF0000u);
	CHECK(quad[2].texcoord[1] >= 0.25f);
	CHECK(quad[0].texcoord[1] <= 0.5f);
}
