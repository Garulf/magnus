#pragma once

#include <iosfwd>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace magnus::tools
{
	// A name for some options of the runtime and the values they get.
	struct Look
	{
		std::string                                      name;
		std::vector<std::pair<std::string, std::string>> settings;
	};

	// Reads the looks below "[section]", one per line as "name: option = value | option = value".
	std::vector<Look> ReadLooks(std::istream& text, std::string_view section);

	// What puts back the options of a look, with the values that the usual look gives them.
	Look Undo(const Look& look, const Look& usual);
}
