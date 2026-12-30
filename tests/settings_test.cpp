#include "core/settings.h"

#include <doctest/doctest.h>

using namespace magnus;

TEST_CASE("an empty file gives the defaults")
{
	const auto settings = ParseSettings("");
	CHECK(settings.enabled);
	CHECK(settings.zeroRasterAmbient);
	CHECK(settings.lightIntensity == 1.0f);
}

TEST_CASE("values are read by section, whatever their case or spacing")
{
	const auto settings = ParseSettings(
		"[General]\r\nEnabled = off ; comment\r\n"
		"[ LIGHTS ]\nintensity=2.5\n"
		"[Materials]\nMaxTextureSize = 1024");
	CHECK_FALSE(settings.enabled);
	CHECK(settings.lightIntensity == 2.5f);
	CHECK(settings.maxTextureSize == 1024);
}

TEST_CASE("a key in the wrong section or with a broken value changes nothing")
{
	const auto settings = ParseSettings("[Sky]\nEnabled=0\n[Lights]\nEnabled=maybe\nIntensity=1.5x\n=3\n[Scene\n");
	CHECK(settings.enabled);
	CHECK(settings.lights);
	CHECK(settings.lightIntensity == 1.0f);
}

TEST_CASE("numbers are held to their range")
{
	CHECK(ParseSettings("[Materials]\nRoughness=7").roughness == 1.0f);
	CHECK(ParseSettings("[Lights]\nIntensity=nan").lightIntensity == 1.0f);
	CHECK(ParseSettings("[Picture]\nInteriorExposure=-20").interiorExposure == -8.0f);
	CHECK_FALSE(ParseSettings("[General]\nSkipGameWorld=0").skipGameWorld);
	CHECK(ParseSettings("[Materials]\nWindowGlow=0.5").windowGlow == 0.5f);
	CHECK(ParseSettings("[Materials]\nLeafLight=0").leafLight == 0.0f);
	CHECK(ParseSettings("[Scene]\nRiverFlow=2").riverFlow == 2.0f);
	CHECK(ParseSettings("[Materials]\nMetal=9").metal == 4.0f);
	CHECK_FALSE(ParseSettings("[Materials]\nRelief=0").relief);
	CHECK(ParseSettings("[Scene]\nGrassWind=0").grassWind == 0.0f);
	CHECK(ParseSettings("[Scene]\nTreeWind=0.5").treeWind == 0.5f);
	CHECK(ParseSettings("[Picture]\nNightExposure=2").nightExposure == 2.0f);
	CHECK_FALSE(ParseSettings("[Picture]\nSteadyExposure=0").steadyExposure);
	CHECK(ParseSettings("[Picture]\nDayExposure=20").dayExposure == 8.0f);
}
