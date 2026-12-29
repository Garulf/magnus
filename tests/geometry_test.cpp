#include "core/geometry.h"

#include <doctest/doctest.h>

using namespace magnus;

namespace
{
	void CheckNear(Vec3 actual, Vec3 expected)
	{
		CHECK(actual.x == doctest::Approx(expected.x).epsilon(1e-5));
		CHECK(actual.y == doctest::Approx(expected.y).epsilon(1e-5));
		CHECK(actual.z == doctest::Approx(expected.z).epsilon(1e-5));
	}

	// Quarter turn about Z that takes X to Y, then doubles and moves.
	GameTransform QuarterTurn()
	{
		GameTransform t;
		t.rotation[0][0] = 0;
		t.rotation[0][1] = -1;
		t.rotation[1][0] = 1;
		t.rotation[1][1] = 0;
		t.scale = 2.0f;
		t.translation = { 10, 20, 30 };
		return t;
	}
}

TEST_CASE("the inverse of a game transform leads back to the shape's own space")
{
	const Vec3 point{ 1, -2, 3 };
	CheckNear(QuarterTurn().ApplyInverse(QuarterTurn().Apply(point)), point);
}

TEST_CASE("a game transform scales, rotates and then translates")
{
	CheckNear(QuarterTurn().Apply({ 1, 0, 0 }), { 10, 22, 30 });
}

TEST_CASE("a transform's columns are where its axes point")
{
	CheckNear(QuarterTurn().Column(0), { 0, 1, 0 });
}

TEST_CASE("composing transforms equals applying them in turn")
{
	GameTransform child;
	child.translation = { 3, -4, 5 };
	child.scale = 0.5f;
	const Vec3 point{ 7, 8, 9 };
	CheckNear((QuarterTurn() * child).Apply(point), QuarterTurn().Apply(child.Apply(point)));
}

TEST_CASE("a traced matrix lands points where the swapped axes say")
{
	const Vec3 point{ 1, 2, 3 };
	CheckNear(ToTraced(QuarterTurn()).Apply(point), ToTraced(QuarterTurn().Apply(point)));
	CheckNear(ToAffine(QuarterTurn()).Apply(point), QuarterTurn().Apply(point));
	CheckNear(TracedAxes().Apply(point), { 2, 1, 3 });
}

TEST_CASE("normalizing a vector without direction gives the fallback")
{
	CheckNear(Normalize({ 0, 0, 0 }, { 0, 0, 1 }), { 0, 0, 1 });
	CheckNear(Normalize({ 0, 3, 4 }, { 1, 0, 0 }), { 0, 0.6f, 0.8f });
}

TEST_CASE("the render origin stays put near the camera and jumps on a grid when it leaves")
{
	RenderOrigin origin;
	const Vec3   start = origin.Follow({ 100'000, -50'000, 300 });
	CheckNear(start, { 98'304, -49'152, 0 });
	CheckNear(origin.Follow({ 101'000, -50'500, 900 }), start);

	const Vec3 moved = origin.Follow({ 110'000, -50'000, 300 });
	CHECK(moved.x == 110'592);
	CHECK(moved.y == start.y);
}
