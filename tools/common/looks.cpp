#include "looks.h"

#include <algorithm>
#include <istream>

namespace magnus::tools
{
	namespace
	{
		std::string Trimmed(std::string_view text)
		{
			constexpr auto kBlank = " \t\r";
			const auto     first = text.find_first_not_of(kBlank);
			return first == std::string_view::npos ? "" : std::string(text.substr(first, text.find_last_not_of(kBlank) - first + 1));
		}

		Look ReadLook(std::string_view line)
		{
			const auto colon = line.find(':');
			Look       look{ Trimmed(line.substr(0, colon)), {} };
			auto       rest = colon == std::string_view::npos ? std::string_view{} : line.substr(colon + 1);
			while (!rest.empty()) {
				const auto end = rest.find('|');
				const auto setting = rest.substr(0, end);
				if (const auto equals = setting.find('='); equals != std::string_view::npos)
					look.settings.emplace_back(Trimmed(setting.substr(0, equals)), Trimmed(setting.substr(equals + 1)));
				rest = end == std::string_view::npos ? std::string_view{} : rest.substr(end + 1);
			}
			return look;
		}
	}

	std::vector<Look> ReadLooks(std::istream& text, std::string_view section)
	{
		std::vector<Look> looks;
		bool              inside = false;
		for (std::string line; std::getline(text, line);) {
			line = Trimmed(line);
			if (line.starts_with('['))
				inside = std::string_view(line).substr(1, line.find(']') - 1) == section;
			else if (inside && !line.empty() && !line.starts_with('#'))
				looks.push_back(ReadLook(line));
		}
		return looks;
	}

	Look Undo(const Look& look, const Look& usual)
	{
		Look undone{ usual.name, {} };
		for (const auto& [option, value] : look.settings) {
			const auto found = std::ranges::find(usual.settings, option, &std::pair<std::string, std::string>::first);
			if (found != usual.settings.end())
				undone.settings.push_back(*found);
		}
		return undone;
	}
}
